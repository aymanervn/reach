#include "reach/services/icon_service.h"

#include "reach/ports/port_contract.h"
#include "reach/support/util.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <condition_variable>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

static const double REACH_ICON_FAILURE_COOLDOWN_SECONDS = 30.0;

typedef struct reach_icon_cache_entry
{
    std::wstring path;
    int32_t size_px = 0;
    int32_t monochrome = 0;
    uint64_t id = 0;
    reach_icon_handle handle = {};
    int32_t loading = 0;
    bool refresh_pending = false;
    double last_used = 0.0;
    double failed_until = 0.0;
    int32_t failed = 0;
} reach_icon_cache_entry;

typedef struct reach_icon_load_job
{
    uint16_t path[260];
    int32_t size_px;
    int32_t monochrome;
} reach_icon_load_job;

struct reach_icon_service
{
    reach_icon_provider_port provider;
    int32_t has_provider = 0;

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::vector<reach_icon_cache_entry> entries;
    std::deque<reach_icon_load_job> jobs;
    std::deque<reach_icon_handle> evicted;

    std::thread thread;
    int32_t thread_started = 0;
    int32_t stop = 0;
    int32_t in_flight = 0;

    int32_t loads_completed = 0;

    void (*notify)(void *user) = nullptr;
    void *notify_user = nullptr;
};

static double reach_icon_service_now(void)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

static int reach_icon_key_compare(const reach_icon_cache_entry &entry, const uint16_t *path,
                                  int32_t size_px, int32_t monochrome)
{
    if (entry.size_px != size_px)
        return entry.size_px < size_px ? -1 : 1;
    if (entry.monochrome != monochrome)
        return entry.monochrome < monochrome ? -1 : 1;
    size_t index = 0;
    for (; index < entry.path.size(); ++index)
    {
        if (entry.path[index] != path[index])
            return entry.path[index] < path[index] ? -1 : 1;
    }
    return path[index] == 0 ? 0 : -1;
}

template <typename Service>
static auto reach_icon_service_lower_bound(Service *service, const uint16_t *path, int32_t size_px,
                                           int32_t monochrome)
{
    return std::lower_bound(
        service->entries.begin(), service->entries.end(), path,
        [&](const reach_icon_cache_entry &entry, const uint16_t *key)
        { return reach_icon_key_compare(entry, key, size_px, monochrome) < 0; });
}

template <typename Service>
static auto reach_icon_service_find(Service *service, const uint16_t *path, int32_t size_px,
                                    int32_t monochrome)
{
    auto at = reach_icon_service_lower_bound(service, path, size_px, monochrome);
    return at != service->entries.end() &&
                   reach_icon_key_compare(*at, path, size_px, monochrome) == 0
               ? &*at
               : nullptr;
}

static void reach_icon_service_thread_main(reach_icon_service *service)
{
    for (;;)
    {
        reach_icon_load_job job = {};
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(lock, [service]() { return service->stop || !service->jobs.empty(); });

            if (service->stop)
            {
                return;
            }

            job = service->jobs.front();
            service->jobs.pop_front();
            service->in_flight = 1;
        }

        reach_icon_request request = {};
        reach_copy_utf16(request.path, sizeof(request.path) / sizeof(request.path[0]), job.path);
        request.size_px = job.size_px;
        request.monochrome = job.monochrome;
        reach_icon_handle handle = {};
        reach_result result =
            service->has_provider
                ? service->provider.ops.load(service->provider.provider, &request, &handle)
                : REACH_ERROR;

        void (*notify)(void *user) = nullptr;
        void *notify_user = nullptr;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            service->in_flight = 0;
            reach_icon_cache_entry *entry =
                reach_icon_service_find(service, job.path, job.size_px, job.monochrome);
            if (service->stop || entry == nullptr)
            {

                if (result == REACH_OK && handle.id != 0 && service->has_provider)
                {
                    service->provider.ops.release(service->provider.provider, handle);
                }
                if (service->stop)
                {
                    return;
                }
                continue;
            }

            entry->loading = 0;
            double now = reach_icon_service_now();
            if (result == REACH_OK && handle.id != 0)
            {
                if (entry->id)
                {
                    service->evicted.push_back(entry->handle);
                }
                entry->handle = handle;
                entry->id = handle.id;
                entry->last_used = now;
                entry->failed = 0;
            }
            else
            {

                entry->failed = 1;
                entry->failed_until = now + REACH_ICON_FAILURE_COOLDOWN_SECONDS;
            }
            if (entry->refresh_pending)
            {
                entry->refresh_pending = false;
                entry->loading = 1;
                service->jobs.push_back(job);
            }
            service->loads_completed = 1;
            notify = service->notify;
            notify_user = service->notify_user;
        }

        if (notify != nullptr)
        {
            notify(notify_user);
        }
    }
}

static void reach_icon_service_refresh(void *user, const uint16_t *path)
{
    REACH_ASSERT_UI_THREAD();
    auto *service = static_cast<reach_icon_service *>(user);
    if (!service || !path || !path[0])
        return;
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->thread_started || service->stop)
        return;
    bool queued = false;
    for (auto &entry : service->entries)
    {
        if (!reach_path_equals(reinterpret_cast<const uint16_t *>(entry.path.c_str()), path) &&
            !reach_path_equals(entry.handle.debug_name, path))
            continue;
        if (entry.loading)
        {
            entry.refresh_pending = true;
            continue;
        }
        reach_icon_load_job job = {};
        reach_copy_utf16(job.path, 260, reinterpret_cast<const uint16_t *>(entry.path.c_str()));
        job.size_px = entry.size_px;
        job.monochrome = entry.monochrome;
        service->jobs.push_back(job);
        entry.loading = 1;
        entry.failed_until = 0;
        queued = true;
    }
    if (queued)
        service->cv.notify_one();
}

reach_result reach_icon_service_create(reach_icon_provider_port provider,
                                       reach_icon_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_service = nullptr;

    reach_icon_service *service = new (std::nothrow) reach_icon_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }

    service->provider = provider;
    service->has_provider = REACH_PORT_PRESENT(service->provider);
    if (service->has_provider)
        provider.ops.watch(provider.provider, reach_icon_service_refresh, service);
    *out_service = service;
    return REACH_OK;
}

void reach_icon_service_stop(reach_icon_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->thread_started)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
        service->jobs.clear();
    }
    service->cv.notify_one();

    if (service->thread.joinable())
    {
        service->thread.join();
    }

    service->thread_started = 0;
    service->stop = 0;
    service->in_flight = 0;
}

static void reach_icon_service_clear(reach_icon_service *service)
{
    if (service == nullptr)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    for (reach_icon_cache_entry &entry : service->entries)
    {
        if (entry.id != 0 && service->has_provider)
        {
            service->provider.ops.release(service->provider.provider, entry.handle);
        }
    }
    service->entries.clear();
    service->jobs.clear();

    if (service->has_provider)
    {
        for (const auto &handle : service->evicted)
            service->provider.ops.release(service->provider.provider, handle);
    }
    service->evicted.clear();
}

void reach_icon_service_destroy(reach_icon_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }

    reach_icon_service_stop(service);
    reach_icon_service_clear(service);

    if (service->has_provider)
    {
        service->provider.ops.destroy(service->provider.provider);
    }

    delete service;
}

void reach_icon_service_set_notify(reach_icon_service *service,
                                   void (*notify_any_thread)(void *user), void *notify_user)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
}

static reach_result reach_icon_service_start_worker(reach_icon_service *service)
{
    if (service->thread_started)
    {
        return REACH_OK;
    }
    service->stop = 0;
    try
    {
        service->thread = std::thread(reach_icon_service_thread_main, service);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    service->thread_started = 1;
    return REACH_OK;
}

static uint64_t reach_icon_service_get_internal(reach_icon_service *service, const uint16_t *path,
                                                int32_t size_px, int32_t monochrome)
{
    if (service == nullptr || path == nullptr || path[0] == 0 || !service->has_provider)
    {
        return 0;
    }

    size_t path_length = 0;
    while (path[path_length] != 0)
    {
        ++path_length;
        if (path_length >= sizeof(reach_icon_request::path) / sizeof(reach_icon_request::path[0]))
        {
            return 0;
        }
    }

    int32_t queued = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        double now = reach_icon_service_now();
        reach_icon_cache_entry *entry = reach_icon_service_find(service, path, size_px, monochrome);
        if (entry != nullptr)
        {
            if (entry->id != 0)
            {
                entry->last_used = now;
                return entry->id;
            }
            if (entry->loading || entry->failed_until > now)
            {
                return 0;
            }

            entry->loading = 1;
            entry->failed_until = 0.0;
        }
        else
        {
            reach_icon_cache_entry fresh;
            fresh.path.assign(path, path + path_length);
            fresh.size_px = size_px;
            fresh.monochrome = monochrome;
            fresh.loading = 1;
            fresh.last_used = now;
            service->entries.insert(
                reach_icon_service_lower_bound(service, path, size_px, monochrome),
                std::move(fresh));
        }

        reach_icon_load_job job = {};
        reach_copy_utf16(job.path, 260, path);
        job.size_px = size_px;
        job.monochrome = monochrome;
        service->jobs.push_back(job);
        queued = 1;
    }

    if (queued)
    {
        if (reach_icon_service_start_worker(service) != REACH_OK)
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            for (const reach_icon_load_job &pending : service->jobs)
            {
                reach_icon_cache_entry *pending_entry = reach_icon_service_find(
                    service, pending.path, pending.size_px, pending.monochrome);
                if (pending_entry != nullptr)
                {
                    pending_entry->loading = 0;
                }
            }
            service->jobs.clear();
        }
        service->cv.notify_one();
    }
    return 0;
}

static uint64_t reach_icon_service_lookup_internal(const reach_icon_service *service,
                                                   const uint16_t *path, int32_t size_px,
                                                   int32_t monochrome)
{
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    const auto *entry = reach_icon_service_find(service, path, size_px, monochrome);
    return entry ? entry->id : 0;
}

uint64_t reach_icon_service_lookup(const reach_icon_service *service, const uint16_t *path,
                                   int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    return reach_icon_service_lookup_internal(service, path, size_px, 0);
}

uint64_t reach_icon_service_lookup_monochrome(const reach_icon_service *service,
                                              const uint16_t *path, int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    return reach_icon_service_lookup_internal(service, path, size_px, 1);
}

void reach_icon_service_prefetch(reach_icon_service *service, const uint16_t *path, int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    (void)reach_icon_service_get_internal(service, path, size_px, 0);
}

void reach_icon_service_prefetch_monochrome(reach_icon_service *service, const uint16_t *path,
                                            int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    (void)reach_icon_service_get_internal(service, path, size_px, 1);
}

uint64_t reach_icon_service_get(reach_icon_service *service, const uint16_t *path, int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    return reach_icon_service_get_internal(service, path, size_px, 0);
}

int32_t reach_icon_service_failed(const reach_icon_service *service, const uint16_t *path,
                                  int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    const auto *entry = reach_icon_service_find(service, path, size_px, 0);
    return entry ? entry->failed : 0;
}

static void reach_icon_service_touch_internal(reach_icon_service *service, const uint16_t *path,
                                              int32_t size_px, int32_t monochrome)
{
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    reach_icon_cache_entry *entry = reach_icon_service_find(service, path, size_px, monochrome);
    if (entry != nullptr && (entry->id != 0 || entry->failed))
    {
        entry->last_used = reach_icon_service_now();
    }
}

void reach_icon_service_touch(reach_icon_service *service, const uint16_t *path, int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    reach_icon_service_touch_internal(service, path, size_px, 0);
}

void reach_icon_service_touch_monochrome(reach_icon_service *service, const uint16_t *path,
                                         int32_t size_px)
{
    REACH_ASSERT_UI_THREAD();
    reach_icon_service_touch_internal(service, path, size_px, 1);
}

template <typename Predicate>
static void reach_icon_service_evict(reach_icon_service *service, Predicate evicts)
{
    auto &entries = service->entries;
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const reach_icon_cache_entry &entry)
                                 {
                                     if (!evicts(entry))
                                         return false;
                                     if (entry.id != 0)
                                     {
                                         service->evicted.push_back(entry.handle);
                                     }
                                     return true;
                                 }),
                  entries.end());
    if (entries.size() <= entries.capacity() / 4)
        entries.shrink_to_fit();
}

void reach_icon_service_forget(reach_icon_service *service, const uint16_t *path)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    service->jobs.erase(std::remove_if(service->jobs.begin(), service->jobs.end(),
                                       [&](const reach_icon_load_job &job)
                                       { return reach_path_equals(job.path, path) != 0; }),
                        service->jobs.end());
    reach_icon_service_evict(service,
                             [&](const reach_icon_cache_entry &entry)
                             {
                                 return reach_path_equals(
                                            reinterpret_cast<const uint16_t *>(entry.path.c_str()),
                                            path) != 0;
                             });
}

void reach_icon_service_trim(reach_icon_service *service, double max_age_seconds)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    double now = reach_icon_service_now();
    reach_icon_service_evict(service, [&](const reach_icon_cache_entry &entry)
                             { return !entry.loading && now - entry.last_used > max_age_seconds; });
}

size_t reach_icon_service_take_evicted(reach_icon_service *service, uint64_t *out_icon_ids,
                                       size_t capacity)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_icon_ids == nullptr || capacity == 0)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    size_t taken = service->evicted.size() < capacity ? service->evicted.size() : capacity;
    for (size_t index = 0; index < taken; ++index)
    {
        const auto &handle = service->evicted.front();
        out_icon_ids[index] = handle.id;
        if (service->has_provider)
            service->provider.ops.release(service->provider.provider, handle);
        service->evicted.pop_front();
    }
    return taken;
}

int32_t reach_icon_service_take_loads_completed(reach_icon_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    int32_t completed = service->loads_completed;
    service->loads_completed = 0;
    return completed;
}

int32_t reach_icon_service_work_pending(const reach_icon_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    reach_icon_service *mutable_service = const_cast<reach_icon_service *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->mutex);
    return !mutable_service->jobs.empty() || mutable_service->in_flight ||
           !mutable_service->evicted.empty();
}
