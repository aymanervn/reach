#include "reach/services/desktop_items.h"

#include "reach/ports/port_contract.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

static constexpr int REACH_DESKTOP_ITEMS_FILE_ATTEMPTS = 5;
static constexpr std::chrono::milliseconds REACH_DESKTOP_ITEMS_FILE_RETRY(40);

struct reach_desktop_items
{
    reach_desktop_items_port port;
    int32_t has_port = 0;
    void (*notify)(void *user);
    void *notify_user;

    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t stop = 0;
    int32_t pending = 0;
    int32_t active = 0;
    int32_t watching = 0;
    uint32_t generation = 0;
    std::vector<reach_desktop_item> items;
    std::vector<reach_desktop_cell> cells;
    size_t total = 0;
    std::vector<reach_desktop_placement> placements;
    int32_t placements_loaded = 0;
    int32_t placements_dirty = 0;
};

static void reach_desktop_items_changed(void *user)
{
    auto *service = static_cast<reach_desktop_items *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->pending = 1;
    }
    service->cv.notify_one();
}

static bool reach_desktop_items_equal(const std::vector<reach_desktop_item> &left,
                                      const std::vector<reach_desktop_item> &right)
{
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [](const reach_desktop_item &a, const reach_desktop_item &b)
                      {
                          return a.kind == b.kind && reach_utf16_equal(a.path, b.path) &&
                                 reach_utf16_equal(a.name, b.name) && a.size == b.size &&
                                 a.modified == b.modified;
                      });
}

template <typename left_type, typename right_type>
static bool reach_desktop_items_same_target(const left_type &left, const right_type &right)
{
    return left.kind == right.kind && reach_utf16_equal(left.path, right.path);
}

template <typename list_type, typename target_type>
static auto reach_desktop_items_find(const list_type &list, const target_type &target)
{
    return std::find_if(list.begin(), list.end(), [&](const auto &entry)
                        { return reach_desktop_items_same_target(entry, target); });
}

static void reach_desktop_items_merge(std::vector<reach_desktop_placement> *placements,
                                      const std::vector<reach_desktop_placement> &older)
{
    for (const reach_desktop_placement &placement : older)
    {
        if (placements->size() < REACH_MAX_DESKTOP_PLACEMENTS &&
            reach_desktop_items_find(*placements, placement) == placements->end())
        {
            placements->push_back(placement);
        }
    }
}

static void reach_desktop_items_load_placements(reach_desktop_items *service)
{
    std::vector<reach_desktop_placement> loaded(REACH_MAX_DESKTOP_PLACEMENTS);
    size_t count = 0;
    bool read = false;
    for (int attempt = 0; attempt < REACH_DESKTOP_ITEMS_FILE_ATTEMPTS && !read; ++attempt)
    {
        if (attempt > 0)
        {
            std::this_thread::sleep_for(REACH_DESKTOP_ITEMS_FILE_RETRY);
        }
        read = service->port.ops.load_placements_on_worker(service->port.source, loaded.data(),
                                                           loaded.size(), &count) == REACH_OK;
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
    const auto gone_from = [](const std::vector<reach_desktop_item> &items,
                              const std::vector<reach_desktop_item> &other)
    {
        std::vector<const reach_desktop_item *> gone;
        for (const reach_desktop_item &item : items)
        {
            if (reach_desktop_items_find(other, item) == other.end())
            {
                gone.push_back(&item);
            }
        }
        return gone;
    };
    const auto vanished = gone_from(service->items, listed);
    const auto appeared = gone_from(listed, service->items);
    if (vanished.size() != 1 || appeared.size() != 1)
    {
        return;
    }
    const auto old = reach_desktop_items_find(service->placements, *vanished[0]);
    if (old == service->placements.end() ||
        reach_desktop_items_find(service->placements, *appeared[0]) != service->placements.end())
    {
        return;
    }
    reach_desktop_placement &placement = service->placements[old - service->placements.begin()];
    (void)reach_copy_utf16(placement.path, REACH_DESKTOP_ITEM_TEXT_CAPACITY, appeared[0]->path);
    service->placements_dirty = 1;
}

static void reach_desktop_items_update_cells(reach_desktop_items *service)
{
    service->cells.assign(service->items.size(), {});
    for (size_t index = 0; index < service->items.size(); ++index)
    {
        const auto placement = reach_desktop_items_find(service->placements, service->items[index]);
        if (placement != service->placements.end())
        {
            service->cells[index] = placement->cell;
        }
    }
}

static bool reach_desktop_items_publish(reach_desktop_items *service,
                                        std::vector<reach_desktop_item> *listed, size_t total)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->total == service->items.size() && total == listed->size())
    {
        reach_desktop_items_follow_rename(service, *listed);
    }
    if (service->placements_loaded && listed->size() < REACH_MAX_DESKTOP_ITEMS)
    {
        const auto gone = std::remove_if(
            service->placements.begin(), service->placements.end(),
            [&](const reach_desktop_placement &placement)
            { return reach_desktop_items_find(*listed, placement) == listed->end(); });
        if (gone != service->placements.end())
        {
            service->placements.erase(gone, service->placements.end());
            service->placements_dirty = 1;
        }
    }
    if (!service->active || (service->generation != 0 && service->total == total &&
                             reach_desktop_items_equal(service->items, *listed)))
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
            std::this_thread::sleep_for(REACH_DESKTOP_ITEMS_FILE_RETRY);
        }
        if (service->port.ops.save_placements_on_worker(service->port.source, placements.data(),
                                                        placements.size()) == REACH_OK)
        {
            return true;
        }
    }
    return false;
}

static void reach_desktop_items_main(reach_desktop_items *service)
{
    bool list_failed = false;
    bool save_failed = false;
    bool load_tried = false;
    for (;;)
    {
        bool stop = false;
        bool list = false;
        bool save = false;
        std::vector<reach_desktop_placement> placements;
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(lock,
                             [service]()
                             {
                                 return service->stop || service->pending ||
                                        (service->placements_dirty && service->placements_loaded);
                             });
            stop = service->stop != 0;
            list = service->pending != 0;
            save = (service->placements_dirty || save_failed) && service->placements_loaded;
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
            if (failed && !save_failed)
            {
                reach_log_error("desktop items: the icon positions could not be saved");
            }
            save_failed = failed;
        }
        if (stop)
        {
            return;
        }
        if (!list)
        {
            continue;
        }
        if (!load_tried)
        {
            load_tried = true;
            reach_desktop_items_load_placements(service);
        }

        std::vector<reach_desktop_item> listed(REACH_MAX_DESKTOP_ITEMS);
        size_t count = 0;
        const bool failed = service->port.ops.list_on_worker(service->port.source, listed.data(),
                                                             listed.size(), &count) != REACH_OK;
        if (failed && !list_failed)
        {
            reach_log_error("desktop items: the desktop could not be listed");
        }
        list_failed = failed;
        if (failed)
        {
            continue;
        }
        listed.resize(std::min(count, listed.size()));
        if (reach_desktop_items_publish(service, &listed, count) && service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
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
    *out_service = service;
    return REACH_OK;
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
    service->cv.notify_one();
    if (service->thread.joinable())
    {
        service->thread.join();
    }
    service->stop = 0;
    service->pending = 0;
    service->active = 0;
}

void reach_desktop_items_destroy(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_desktop_items_stop(service);
    if (service->has_port)
    {
        service->port.ops.destroy(service->port.source);
    }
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
        service->items.clear();
        service->cells.clear();
        return;
    }

    if (!service->thread.joinable())
    {
        try
        {
            service->thread = std::thread(reach_desktop_items_main, service);
        }
        catch (...)
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            service->active = 0;
            return;
        }
    }
    service->watching = service->port.ops.start_watch(
                            service->port.source, reach_desktop_items_changed, service) == REACH_OK;
    if (!service->watching)
    {
        reach_desktop_items_changed(service);
    }
}

void reach_desktop_items_refresh(reach_desktop_items *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->active)
    {
        reach_desktop_items_changed(service);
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
    if (service == nullptr || placements == nullptr || count > REACH_MAX_DESKTOP_PLACEMENTS)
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
    service->cv.notify_one();
}
