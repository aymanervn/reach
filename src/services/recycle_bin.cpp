#include "reach/services/recycle_bin.h"

#include "reach/ports/port_contract.h"

#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

struct reach_recycle_bin
{
    reach_recycle_bin_port port;
    int32_t has_port = 0;
    void (*notify)(void *user);
    void *notify_user;

    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t stop = 0;
    int32_t pending = 0;
    uint32_t viewers = 0;
    int32_t watching = 0;
    reach_recycle_bin_snapshot snapshot = {};
};

static void reach_recycle_bin_changed(void *user)
{
    auto *service = static_cast<reach_recycle_bin *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->pending = 1;
    }
    service->cv.notify_one();
}

static void reach_recycle_bin_main(reach_recycle_bin *service)
{
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(lock, [service]() { return service->stop || service->pending; });
            if (service->stop)
            {
                return;
            }
            service->pending = 0;
        }

        reach_recycle_bin_sample sample = {};
        if (!service->has_port ||
            service->port.ops.sample(service->port.source, &sample) != REACH_OK)
        {
            continue;
        }

        int32_t changed = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            changed = service->snapshot.generation == 0 ||
                      service->snapshot.sample.full != sample.full ||
                      !reach_path_equals(service->snapshot.sample.icon_ref, sample.icon_ref);
            if (changed)
            {
                service->snapshot.sample = sample;
                service->snapshot.generation += 1;
            }
        }
        if (changed && service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
    }
}

reach_result reach_recycle_bin_create(reach_recycle_bin_port port,
                                      void (*notify_on_worker)(void *user), void *notify_user,
                                      reach_recycle_bin **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_recycle_bin *service = new (std::nothrow) reach_recycle_bin();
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

static void reach_recycle_bin_stop_watch(reach_recycle_bin *service)
{
    if (service->watching && service->has_port)
    {
        service->port.ops.stop_watch(service->port.source);
    }
    service->watching = 0;
}

void reach_recycle_bin_stop(reach_recycle_bin *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_recycle_bin_stop_watch(service);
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
    service->viewers = 0;
}

void reach_recycle_bin_destroy(reach_recycle_bin *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_recycle_bin_stop(service);
    if (service->has_port)
    {
        service->port.ops.destroy(service->port.source);
    }
    delete service;
}

void reach_recycle_bin_set_viewed(reach_recycle_bin *service, reach_recycle_bin_viewer viewer,
                                  int32_t viewed)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    const uint32_t previous = service->viewers;
    service->viewers = viewed ? previous | viewer : previous & ~(uint32_t)viewer;
    if ((service->viewers != 0) == (previous != 0))
    {
        return;
    }
    if (service->viewers == 0)
    {
        reach_recycle_bin_stop_watch(service);
        return;
    }

    if (!service->thread.joinable())
    {
        try
        {
            service->thread = std::thread(reach_recycle_bin_main, service);
        }
        catch (...)
        {
            service->viewers = 0;
            return;
        }
    }
    service->watching = service->has_port &&
                        service->port.ops.start_watch(
                            service->port.source, reach_recycle_bin_changed, service) == REACH_OK;
    reach_recycle_bin_changed(service);
}

void reach_recycle_bin_snapshot_take(reach_recycle_bin *service,
                                     reach_recycle_bin_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (out_snapshot == nullptr)
    {
        return;
    }
    *out_snapshot = {};
    if (service != nullptr)
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        *out_snapshot = service->snapshot;
    }
}

reach_result reach_recycle_bin_request_empty(reach_recycle_bin *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_port
               ? service->port.ops.request_empty(service->port.source)
               : REACH_NOT_IMPLEMENTED;
}
