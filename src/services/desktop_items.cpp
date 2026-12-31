#include "reach/services/desktop_items.h"

#include "reach/ports/port_contract.h"
#include "reach/support/lazy_worker.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

static constexpr int REACH_DESKTOP_ITEMS_FILE_ATTEMPTS = 5;
static constexpr std::chrono::milliseconds REACH_DESKTOP_ITEMS_FILE_RETRY(40);
static constexpr size_t REACH_DESKTOP_ITEMS_BUFFER_START = 256;
static constexpr size_t REACH_DESKTOP_ITEMS_BUFFER_CEILING = (size_t)1 << 20;

struct reach_desktop_items
{
    reach_desktop_items_port port;
    int32_t has_port = 0;
    void (*notify)(void *user);
    void *notify_user;
    reach_lazy_worker *worker = nullptr;

    std::mutex mutex;
    std::condition_variable cv;
    int32_t stop = 0;
    int32_t pending = 0;
    int32_t active = 0;
    int32_t watching = 0;
    bool load_tried = false;
    bool save_failed = false;
    bool list_failed = false;
    uint32_t generation = 0;
    std::vector<reach_desktop_item> items;
    std::vector<reach_desktop_cell> cells;
    size_t total = 0;
    std::vector<reach_desktop_placement> placements;
    int32_t placements_loaded = 0;
    int32_t placements_dirty = 0;
};

static void reach_desktop_items_changed_any_thread(void *user)
{
    auto *service = static_cast<reach_desktop_items *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->pending = 1;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

static bool reach_desktop_items_stopping(reach_desktop_items *service)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    return service->stop != 0;
}

static void reach_desktop_items_wait_retry(reach_desktop_items *service)
{
    std::unique_lock<std::mutex> lock(service->mutex);
    service->cv.wait_for(lock, REACH_DESKTOP_ITEMS_FILE_RETRY,
                         [service] { return service->stop != 0; });
}

static bool reach_desktop_items_equal(const std::vector<reach_desktop_item> &left,
                                      const std::vector<reach_desktop_item> &right)
{
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [](const reach_desktop_item &a, const reach_desktop_item &b)
                      {
                          return a.kind == b.kind && a.menu_extras == b.menu_extras &&
                                 reach_utf16_equal(a.path, b.path) &&
                                 reach_utf16_equal(a.name, b.name) && a.size == b.size &&
                                 a.modified == b.modified;
                      });
}

static std::u16string reach_desktop_items_key(int32_t kind, const uint16_t *path)
{
    std::u16string key(1, static_cast<char16_t>(kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ? 1 : 0));
    key.append(reinterpret_cast<const char16_t *>(path));
    return key;
}

static std::vector<std::u16string>
reach_desktop_items_placement_keys(const std::vector<reach_desktop_placement> &placements)
{
    std::vector<std::u16string> keys;
    keys.reserve(placements.size());
    for (const reach_desktop_placement &placement : placements)
    {
        keys.push_back(reach_desktop_items_key(placement.kind, placement.path));
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

static std::vector<std::u16string>
reach_desktop_items_item_keys(const std::vector<reach_desktop_item> &items)
{
    std::vector<std::u16string> keys;
    keys.reserve(items.size());
    for (const reach_desktop_item &item : items)
    {
        keys.push_back(reach_desktop_items_key(item.kind, item.path));
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

static void reach_desktop_items_merge(std::vector<reach_desktop_placement> *placements,
                                      const std::vector<reach_desktop_placement> &older)
{
    std::vector<std::u16string> seen = reach_desktop_items_placement_keys(*placements);
    for (const reach_desktop_placement &placement : older)
    {
        const std::u16string key = reach_desktop_items_key(placement.kind, placement.path);
        if (std::binary_search(seen.begin(), seen.end(), key))
        {
            continue;
        }
        seen.insert(std::upper_bound(seen.begin(), seen.end(), key), key);
        placements->push_back(placement);
    }
}

static void reach_desktop_items_load_placements(reach_desktop_items *service)
{
    std::vector<reach_desktop_placement> loaded;
    size_t count = 0;
    size_t capacity = REACH_DESKTOP_ITEMS_BUFFER_START;
    bool read = false;
    int attempt = 0;
    while (!read)
    {
        loaded.resize(capacity);
        size_t got = 0;
        if (service->port.ops.load_placements_on_worker(service->port.source, loaded.data(),
                                                        loaded.size(), &got) != REACH_OK)
        {
            ++attempt;
            if (attempt >= REACH_DESKTOP_ITEMS_FILE_ATTEMPTS)
            {
                break;
            }
            reach_desktop_items_wait_retry(service);
            if (reach_desktop_items_stopping(service))
            {
                return;
            }
            continue;
        }
        if (got <= loaded.size())
        {
            count = got;
            read = true;
        }
        else if (capacity >= REACH_DESKTOP_ITEMS_BUFFER_CEILING)
        {
            break;
        }
        else
        {
            capacity = std::min(std::max(got, capacity * 2), REACH_DESKTOP_ITEMS_BUFFER_CEILING);
        }
    }
    if (!read)
    {
        reach_log_error("desktop items: the saved icon positions could not be read, so changes are "
                        "not saved until Reach restarts");
        return;
    }
    loaded.resize(std::min(count, loaded.size()));
    std::lock_guard<std::mutex> lock(service->mutex);
    reach_desktop_items_merge(&service->placements, loaded);
    service->placements_loaded = 1;
}

static void reach_desktop_items_follow_rename(reach_desktop_items *service,
                                              const std::vector<reach_desktop_item> &listed)
{
    const std::vector<std::u16string> had = reach_desktop_items_item_keys(service->items);
    const std::vector<std::u16string> now = reach_desktop_items_item_keys(listed);
    const reach_desktop_item *vanished_item = nullptr;
    const reach_desktop_item *appeared_item = nullptr;
    size_t vanished_count = 0;
    size_t appeared_count = 0;
    for (const reach_desktop_item &item : service->items)
    {
        if (!std::binary_search(now.begin(), now.end(),
                                reach_desktop_items_key(item.kind, item.path)))
        {
            vanished_item = &item;
            vanished_count += 1;
        }
    }
    for (const reach_desktop_item &item : listed)
    {
        if (!std::binary_search(had.begin(), had.end(),
                                reach_desktop_items_key(item.kind, item.path)))
        {
            appeared_item = &item;
            appeared_count += 1;
        }
    }
    if (vanished_count != 1 || appeared_count != 1)
    {
        return;
    }
    if (vanished_item->kind != appeared_item->kind ||
        vanished_item->folder != appeared_item->folder)
    {
        return;
    }
    const std::vector<std::u16string> placed =
        reach_desktop_items_placement_keys(service->placements);
    if (!std::binary_search(placed.begin(), placed.end(),
                            reach_desktop_items_key(vanished_item->kind, vanished_item->path)) ||
        std::binary_search(placed.begin(), placed.end(),
                           reach_desktop_items_key(appeared_item->kind, appeared_item->path)))
    {
        return;
    }
    const std::u16string vanished =
        reach_desktop_items_key(vanished_item->kind, vanished_item->path);
    for (reach_desktop_placement &placement : service->placements)
    {
        if (reach_desktop_items_key(placement.kind, placement.path) == vanished)
        {
            (void)reach_copy_utf16(placement.path, REACH_DESKTOP_ITEM_TEXT_CAPACITY,
                                   appeared_item->path);
            service->placements_dirty = 1;
            break;
        }
    }
}

static void reach_desktop_items_update_cells(reach_desktop_items *service)
{
    std::vector<std::pair<std::u16string, size_t>> index;
    index.reserve(service->placements.size());
    for (size_t placement_index = 0; placement_index < service->placements.size();
         ++placement_index)
    {
        const reach_desktop_placement &placement = service->placements[placement_index];
        index.emplace_back(reach_desktop_items_key(placement.kind, placement.path),
                           placement_index);
    }
    std::sort(index.begin(), index.end());
    service->cells.assign(service->items.size(), {});
    for (size_t item_index = 0; item_index < service->items.size(); ++item_index)
    {
        const reach_desktop_item &item = service->items[item_index];
        const std::u16string key = reach_desktop_items_key(item.kind, item.path);
        const auto found =
            std::lower_bound(index.begin(), index.end(), key,
                             [](const std::pair<std::u16string, size_t> &entry,
                                const std::u16string &wanted) { return entry.first < wanted; });
        if (found != index.end() && found->first == key)
        {
            service->cells[item_index] = service->placements[found->second].cell;
        }
    }
}

static bool reach_desktop_items_publish(reach_desktop_items *service,
                                        std::vector<reach_desktop_item> *listed, size_t total)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->active)
    {
        return false;
    }
    if (service->total == service->items.size() && total == listed->size())
    {
        reach_desktop_items_follow_rename(service, *listed);
    }
    if (service->placements_loaded)
    {
        const std::vector<std::u16string> keys = reach_desktop_items_item_keys(*listed);
        const auto gone = std::remove_if(
            service->placements.begin(), service->placements.end(),
            [&keys](const reach_desktop_placement &placement)
            {
                return !std::binary_search(keys.begin(), keys.end(),
                                           reach_desktop_items_key(placement.kind, placement.path));
            });
        if (gone != service->placements.end())
        {
            service->placements.erase(gone, service->placements.end());
            service->placements_dirty = 1;
        }
    }
    if (service->generation != 0 && service->total == total &&
        reach_desktop_items_equal(service->items, *listed))
    {
        return false;
    }
    service->items.swap(*listed);
    service->total = total;
    reach_desktop_items_update_cells(service);
    service->generation += 1;
    return true;
}

static bool reach_desktop_items_save(reach_desktop_items *service,
                                     const std::vector<reach_desktop_placement> &placements)
{
    for (int attempt = 0; attempt < REACH_DESKTOP_ITEMS_FILE_ATTEMPTS; ++attempt)
    {
        if (attempt > 0)
        {
            reach_desktop_items_wait_retry(service);
            if (reach_desktop_items_stopping(service))
            {
                return false;
            }
        }
        if (service->port.ops.save_placements_on_worker(service->port.source, placements.data(),
                                                        placements.size()) == REACH_OK)
        {
            return true;
        }
    }
    return false;
}

static void reach_desktop_items_run_on_worker(void *user)
{
    auto *service = static_cast<reach_desktop_items *>(user);
    std::vector<reach_desktop_placement> placements;
    bool list = false;
    bool save = false;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop != 0)
        {
            return;
        }
        list = service->pending != 0;
        save = (service->placements_dirty || service->save_failed) && service->placements_loaded;
        service->pending = 0;
        if (save)
        {
            service->placements_dirty = 0;
            placements = service->placements;
        }
    }
    if (save)
    {
        const bool failed = !reach_desktop_items_save(service, placements);
        if (failed && !service->save_failed)
        {
            reach_log_error("desktop items: the icon positions could not be saved");
        }
        service->save_failed = failed;
    }
    if (!list || reach_desktop_items_stopping(service))
    {
        return;
    }
    if (!service->load_tried)
    {
        service->load_tried = true;
        reach_desktop_items_load_placements(service);
    }

    std::vector<reach_desktop_item> listed;
    size_t capacity = REACH_DESKTOP_ITEMS_BUFFER_START;
    size_t count = 0;
    bool failed = false;
    for (;;)
    {
        listed.resize(capacity);
        size_t got = 0;
        failed = service->port.ops.list_on_worker(service->port.source, listed.data(),
                                                  listed.size(), &got) != REACH_OK;
        if (failed)
        {
            break;
        }
        if (got <= listed.size())
        {
            count = got;
            break;
        }
        if (capacity >= REACH_DESKTOP_ITEMS_BUFFER_CEILING)
        {
            failed = true;
            break;
        }
        capacity = std::min(std::max(got, capacity * 2), REACH_DESKTOP_ITEMS_BUFFER_CEILING);
    }
    if (failed && !service->list_failed)
    {
        reach_log_error("desktop items: the desktop could not be listed");
    }
    service->list_failed = failed;
    if (failed)
    {
        return;
    }
    listed.resize(std::min(count, listed.size()));
    if (reach_desktop_items_publish(service, &listed, count) && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

reach_result reach_desktop_items_create(reach_desktop_items_port port,
                                        void (*notify_on_worker)(void *user), void *notify_user,
                                        reach_desktop_items **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_desktop_items *service = new (std::nothrow) reach_desktop_items();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_PORT_PRESENT(service->port);
    service->notify = notify_on_worker;
    service->notify_user = notify_user;
    reach_lazy_worker_ops worker_ops = {};
    worker_ops.run_on_worker = reach_desktop_items_run_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

void reach_desktop_items_start(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_lazy_worker_allow_start(service->worker);
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        wake = service->pending != 0 ||
               (service->placements_dirty != 0 && service->placements_loaded != 0);
    }
    if (wake)
    {
        (void)reach_lazy_worker_wake_any_thread(service->worker);
    }
}

static void reach_desktop_items_stop_watch(reach_desktop_items *service)
{
    if (service->watching)
    {
        service->port.ops.stop_watch(service->port.source);
    }
    service->watching = 0;
}

void reach_desktop_items_stop(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_desktop_items_stop_watch(service);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    service->cv.notify_all();
    reach_lazy_worker_stop(service->worker);
    std::lock_guard<std::mutex> lock(service->mutex);
    service->stop = 0;
    service->pending = 0;
    service->active = 0;
    service->load_tried = false;
    service->save_failed = false;
    service->list_failed = false;
}

void reach_desktop_items_destroy(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_desktop_items_stop(service);
    reach_lazy_worker_destroy(service->worker);
    delete service;
}

void reach_desktop_items_set_active(reach_desktop_items *service, int32_t active)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_port || service->active == (active ? 1 : 0))
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->active = active ? 1 : 0;
    }
    if (!active)
    {
        reach_desktop_items_stop_watch(service);
        std::lock_guard<std::mutex> lock(service->mutex);
        service->pending = 0;
        service->generation = 0;
        service->total = 0;
        service->items.clear();
        service->cells.clear();
        return;
    }

    service->watching =
        service->port.ops.start_watch(service->port.source, reach_desktop_items_changed_any_thread,
                                      service) == REACH_OK;
    if (!service->watching)
    {
        reach_desktop_items_changed_any_thread(service);
    }
}

void reach_desktop_items_refresh(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->active)
    {
        reach_desktop_items_changed_any_thread(service);
    }
}

uint32_t reach_desktop_items_generation(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return service->generation;
}

size_t reach_desktop_items_copy(reach_desktop_items *service, reach_desktop_item *out_items,
                                reach_desktop_cell *out_cells, size_t capacity, size_t *out_total,
                                uint32_t *out_generation)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_items == nullptr || out_cells == nullptr ||
        out_total == nullptr || out_generation == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    const size_t count = std::min(service->items.size(), capacity);
    std::copy_n(service->items.begin(), count, out_items);
    std::copy_n(service->cells.begin(), count, out_cells);
    *out_total = service->total;
    *out_generation = service->generation;
    return count;
}

void reach_desktop_items_place(reach_desktop_items *service,
                               const reach_desktop_placement *placements, size_t count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || (placements == nullptr && count > 0))
    {
        return;
    }
    std::vector<reach_desktop_placement> placed(placements, placements + count);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_desktop_items_merge(&placed, service->placements);
        service->placements.swap(placed);
        reach_desktop_items_update_cells(service);
        service->placements_dirty = 1;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}