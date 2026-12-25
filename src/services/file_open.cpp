#include "reach/services/file_open.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

typedef std::chrono::steady_clock reach_file_open_clock;

static const std::chrono::milliseconds REACH_FILE_OPEN_SYSTEM_CHOOSER_REPEAT_GUARD{1000};

enum reach_file_open_job_kind
{
    REACH_FILE_OPEN_JOB_LIST = 1,
    REACH_FILE_OPEN_JOB_OPEN,
    REACH_FILE_OPEN_JOB_CHOOSE_PROGRAM,
    REACH_FILE_OPEN_JOB_SYSTEM_CHOOSER
};

struct reach_file_open_job
{
    reach_file_open_job_kind kind;
    uint64_t generation;
    size_t handler;
};

struct reach_file_open_service
{
    reach_file_handlers_port port = {};
    void (*notify)(void *user) = nullptr;
    void *notify_user = nullptr;

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    int32_t worker_started = 0;
    int32_t watching = 0;
    int32_t stop_requested = 0;

    uint64_t generation = 0;
    std::vector<uint16_t> target;
    std::deque<reach_file_open_job> jobs;

    std::unique_ptr<reach_file_open_snapshot> published;
    size_t listing_index[REACH_FILE_HANDLER_CAPACITY] = {};

    int32_t system_chooser_shown = 0;
    reach_file_open_clock::time_point system_chooser_at = {};
};

struct reach_file_open_listed
{
    reach_file_handler handler;
    size_t listing_index;
};

static void reach_file_open_notify(reach_file_open_service *service)
{
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

static const uint16_t *reach_file_open_base_name(const std::vector<uint16_t> &path)
{
    const uint16_t *base = path.data();
    for (const uint16_t *at = path.data(); *at != 0; ++at)
    {
        if (*at == '\\' || *at == '/')
        {
            base = at + 1;
        }
    }
    return base;
}

static int32_t reach_file_open_current_locked(const reach_file_open_service *service,
                                              uint64_t generation)
{
    return generation != 0 && generation == service->generation && !service->stop_requested;
}

static void reach_file_open_show_system_chooser(reach_file_open_service *service,
                                                const std::vector<uint16_t> &target)
{
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        const reach_file_open_clock::time_point now = reach_file_open_clock::now();
        if (service->system_chooser_shown &&
            now - service->system_chooser_at < REACH_FILE_OPEN_SYSTEM_CHOOSER_REPEAT_GUARD)
        {
            return;
        }
        service->system_chooser_shown = 1;
        service->system_chooser_at = now;
    }
    if (service->port.ops.show_system_chooser != nullptr)
    {
        (void)service->port.ops.show_system_chooser(service->port.provider, target.data());
    }
}

static void reach_file_open_republish(reach_file_open_service *service, uint64_t generation,
                                      int32_t open_failed)
{
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!reach_file_open_current_locked(service, generation) ||
            service->published->generation != generation)
        {
            return;
        }
        service->published->previous_open_failed = open_failed;
    }
    reach_file_open_notify(service);
}

static void reach_file_open_list(reach_file_open_service *service, uint64_t generation,
                                 const std::vector<uint16_t> &path)
{
    std::unique_ptr<reach_file_handler_list> listing(new (std::nothrow) reach_file_handler_list{});
    if (listing == nullptr || service->port.ops.list_handlers == nullptr ||
        service->port.ops.list_handlers(service->port.provider, path.data(), listing.get()) !=
            REACH_OK)
    {
        reach_file_open_show_system_chooser(service, path);
        return;
    }

    const size_t listed =
        std::min(listing->count, static_cast<size_t>(REACH_FILE_HANDLER_LIST_CAPACITY));
    std::vector<reach_file_open_listed> entries;
    entries.reserve(listed);
    for (size_t index = 0; index < listed; ++index)
    {
        entries.push_back({listing->handlers[index], index});
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const reach_file_open_listed &left, const reach_file_open_listed &right)
                     { return left.handler.recommended > right.handler.recommended; });

    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!reach_file_open_current_locked(service, generation))
        {
            return;
        }
        reach_file_open_snapshot *snapshot = service->published.get();
        *snapshot = {};
        snapshot->generation = generation;
        reach_copy_utf16(snapshot->file_name, REACH_FILE_HANDLER_PATH_CAPACITY,
                         reach_file_open_base_name(path));
        snapshot->handler_count =
            std::min(entries.size(), static_cast<size_t>(REACH_FILE_HANDLER_CAPACITY));
        for (size_t row = 0; row < snapshot->handler_count; ++row)
        {
            snapshot->handlers[row] = entries[row].handler;
            service->listing_index[row] = entries[row].listing_index;
        }
    }
    reach_file_open_notify(service);
}

static void reach_file_open_open(reach_file_open_service *service, uint64_t generation,
                                 const std::vector<uint16_t> &path, size_t listing_index)
{
    reach_file_open_outcome outcome = service->port.ops.open_with_handler != nullptr
                                          ? service->port.ops.open_with_handler(
                                                service->port.provider, path.data(), listing_index)
                                          : REACH_FILE_OPEN_FAILED;
    if (outcome == REACH_FILE_OPEN_FAILED)
    {
        reach_file_open_republish(service, generation, 1);
    }
}

static void reach_file_open_choose_program(reach_file_open_service *service, uint64_t generation,
                                           const std::vector<uint16_t> &path)
{
    uint16_t program[REACH_FILE_HANDLER_PATH_CAPACITY] = {};
    if (service->port.ops.pick_program == nullptr ||
        !service->port.ops.pick_program(service->port.provider, program,
                                        REACH_FILE_HANDLER_PATH_CAPACITY))
    {
        reach_file_open_republish(service, generation, 0);
        return;
    }
    reach_file_open_outcome outcome =
        service->port.ops.open_with_program != nullptr
            ? service->port.ops.open_with_program(service->port.provider, path.data(), program)
            : REACH_FILE_OPEN_FAILED;
    if (outcome == REACH_FILE_OPEN_FAILED)
    {
        reach_file_open_republish(service, generation, 1);
    }
}

static void reach_file_open_worker_main(reach_file_open_service *service)
{
    for (;;)
    {
        reach_file_open_job job = {};
        std::vector<uint16_t> target;
        size_t listing_index = 0;
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(lock, [service]
                             { return service->stop_requested || !service->jobs.empty(); });
            if (service->stop_requested)
            {
                return;
            }
            job = service->jobs.front();
            service->jobs.pop_front();
            if (!reach_file_open_current_locked(service, job.generation))
            {
                continue;
            }
            if (job.kind == REACH_FILE_OPEN_JOB_OPEN)
            {
                if (service->published->generation != job.generation ||
                    job.handler >= service->published->handler_count)
                {
                    continue;
                }
                listing_index = service->listing_index[job.handler];
            }
            target = service->target;
        }

        switch (job.kind)
        {
        case REACH_FILE_OPEN_JOB_LIST:
            reach_file_open_list(service, job.generation, target);
            break;
        case REACH_FILE_OPEN_JOB_OPEN:
            reach_file_open_open(service, job.generation, target, listing_index);
            break;
        case REACH_FILE_OPEN_JOB_CHOOSE_PROGRAM:
            reach_file_open_choose_program(service, job.generation, target);
            break;
        case REACH_FILE_OPEN_JOB_SYSTEM_CHOOSER:
            reach_file_open_show_system_chooser(service, target);
            break;
        }
    }
}

static void reach_file_open_on_request_any_thread(void *user, const uint16_t *target,
                                                  int32_t is_file_path)
{
    reach_file_open_service *service = static_cast<reach_file_open_service *>(user);
    if (service == nullptr || target == nullptr || target[0] == 0)
    {
        return;
    }
    size_t length = 0;
    while (target[length] != 0)
    {
        ++length;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->stop_requested)
    {
        return;
    }
    ++service->generation;
    service->target.assign(target, target + length + 1);
    service->jobs.clear();
    service->jobs.push_back(
        {is_file_path ? REACH_FILE_OPEN_JOB_LIST : REACH_FILE_OPEN_JOB_SYSTEM_CHOOSER,
         service->generation, 0});
    service->cv.notify_one();
}

static int32_t reach_file_open_queue(reach_file_open_service *service, reach_file_open_job job)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->worker_started || !reach_file_open_current_locked(service, job.generation))
    {
        return 0;
    }
    service->jobs.push_back(job);
    service->cv.notify_one();
    return 1;
}

reach_result reach_file_open_service_create(reach_file_handlers_port file_handlers,
                                            void (*notify_any_thread)(void *user),
                                            void *notify_user,
                                            reach_file_open_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_file_open_service *service = new (std::nothrow) reach_file_open_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->published.reset(new (std::nothrow) reach_file_open_snapshot{});
    if (service->published == nullptr)
    {
        delete service;
        return REACH_ERROR;
    }
    service->port = file_handlers;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    *out_service = service;
    return REACH_OK;
}

reach_result reach_file_open_service_start(reach_file_open_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->port.ops.start_watching == nullptr)
    {
        return REACH_OK;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->worker_started)
        {
            service->stop_requested = 0;
            try
            {
                service->worker = std::thread(reach_file_open_worker_main, service);
                service->worker_started = 1;
            }
            catch (...)
            {
                return REACH_ERROR;
            }
        }
    }
    if (!service->watching)
    {
        reach_result result = service->port.ops.start_watching(
            service->port.provider, reach_file_open_on_request_any_thread, service);
        if (result != REACH_OK)
        {
            reach_file_open_service_stop(service);
            return result;
        }
        service->watching = 1;
    }
    return REACH_OK;
}

void reach_file_open_service_stop(reach_file_open_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop_requested = 1;
        service->jobs.clear();
        service->cv.notify_one();
    }
    if (service->worker.joinable())
    {
        service->worker.join();
    }
    if (service->watching && service->port.ops.stop_watching != nullptr)
    {
        service->port.ops.stop_watching(service->port.provider);
    }
    service->watching = 0;
    std::lock_guard<std::mutex> lock(service->mutex);
    service->worker_started = 0;
    service->stop_requested = 0;
    service->target.clear();
    *service->published = {};
}

void reach_file_open_service_destroy(reach_file_open_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_file_open_service_stop(service);
    delete service;
}

void reach_file_open_service_snapshot(const reach_file_open_service *service,
                                      reach_file_open_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (out_snapshot == nullptr)
    {
        return;
    }
    if (service == nullptr)
    {
        *out_snapshot = {};
        return;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    *out_snapshot = *service->published;
}

int32_t reach_file_open_service_try_open(reach_file_open_service *service, uint64_t generation,
                                         size_t handler)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->published->generation != generation ||
            handler >= service->published->handler_count)
        {
            return 0;
        }
    }
    return reach_file_open_queue(service, {REACH_FILE_OPEN_JOB_OPEN, generation, handler});
}

int32_t reach_file_open_service_try_choose_program(reach_file_open_service *service,
                                                   uint64_t generation)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    return reach_file_open_queue(service, {REACH_FILE_OPEN_JOB_CHOOSE_PROGRAM, generation, 0});
}

void reach_file_open_service_decline(reach_file_open_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        generation = service->generation;
    }
    (void)reach_file_open_queue(service, {REACH_FILE_OPEN_JOB_SYSTEM_CHOOSER, generation, 0});
}
