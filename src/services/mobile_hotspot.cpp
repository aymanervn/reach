#include "reach/services/mobile_hotspot.h"

#include "reach/ports/port_contract.h"
#include "reach/support/lazy_worker.h"
#include "reach/support/util.h"

#include <mutex>
#include <new>

struct reach_mobile_hotspot_service
{
    reach_mobile_hotspot_port port = {};
    int32_t has_port = 0;
    void (*notify)(void *user) = nullptr;
    void *notify_user = nullptr;

    reach_lazy_worker *worker = nullptr;
    int32_t watching = 0;

    std::mutex mutex;
    int32_t stop = 0;
    int32_t refresh_pending = 0;
    int32_t set_pending = 0;
    int32_t published = 0;
    reach_mobile_hotspot_snapshot snapshot = {};
};

static int32_t reach_mobile_hotspot_service_equal(const reach_mobile_hotspot_snapshot *left,
                                                  const reach_mobile_hotspot_snapshot *right)
{
    return left->state.available == right->state.available &&
           left->state.enabled == right->state.enabled &&
           left->state.device_count == right->state.device_count &&
           left->switching == right->switching && left->switching_to == right->switching_to;
}

static void reach_mobile_hotspot_service_attach_on_worker(void *user)
{
    auto *service = static_cast<reach_mobile_hotspot_service *>(user);
    service->port.thread_attach_on_worker(service->port.userdata);
}

static void reach_mobile_hotspot_service_detach_on_worker(void *user)
{
    auto *service = static_cast<reach_mobile_hotspot_service *>(user);
    service->port.thread_detach_on_worker(service->port.userdata);
}

static void reach_mobile_hotspot_service_run_on_worker(void *user)
{
    auto *service = static_cast<reach_mobile_hotspot_service *>(user);
    for (;;)
    {
        int32_t set = 0;
        int32_t target = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (service->stop || (!service->refresh_pending && !service->set_pending))
            {
                return;
            }
            set = service->set_pending;
            target = service->snapshot.switching_to;
            service->set_pending = 0;
            service->refresh_pending = 0;
        }

        const int32_t switched =
            set && service->port.set_enabled_on_worker(service->port.userdata, target) == REACH_OK;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (service->stop)
            {
                return;
            }
        }
        reach_mobile_hotspot_state state = {};
        const int32_t read =
            service->port.read_state_on_worker(service->port.userdata, &state) == REACH_OK;

        int32_t should_notify = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            reach_mobile_hotspot_snapshot next = service->snapshot;
            if (switched && (!read || state.changing))
            {
                next.state = {};
                next.state.available = 1;
                next.state.enabled = target;
            }
            else if (read && state.changing)
            {
                next.state.available = 1;
            }
            else
            {
                next.state = read ? state : reach_mobile_hotspot_state{};
            }
            if (set)
            {
                next.switching = 0;
                next.switching_to = 0;
            }
            if (!reach_mobile_hotspot_service_equal(&next, &service->snapshot))
            {
                service->snapshot = next;
                service->published = 1;
                should_notify = !service->stop;
            }
        }
        if (should_notify && service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
    }
}

static void reach_mobile_hotspot_service_on_change_any_thread(void *user)
{
    auto *service = static_cast<reach_mobile_hotspot_service *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop)
        {
            return;
        }
        service->refresh_pending = 1;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

reach_result reach_mobile_hotspot_service_create(reach_mobile_hotspot_port port,
                                                 void (*notify_any_thread)(void *user),
                                                 void *notify_user,
                                                 reach_mobile_hotspot_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;

    reach_mobile_hotspot_service *service = new (std::nothrow) reach_mobile_hotspot_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_FLAT_PORT_PRESENT(service->port, thread_attach_on_worker);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;

    reach_lazy_worker_ops worker_ops = {};
    worker_ops.attach_on_worker = reach_mobile_hotspot_service_attach_on_worker;
    worker_ops.detach_on_worker = reach_mobile_hotspot_service_detach_on_worker;
    worker_ops.run_on_worker = reach_mobile_hotspot_service_run_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

reach_result reach_mobile_hotspot_service_start(reach_mobile_hotspot_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 0;
    }
    reach_lazy_worker_allow_start(service->worker);
    if (!service->watching && service->has_port)
    {
        service->watching =
            service->port.start_watching(service->port.userdata,
                                         reach_mobile_hotspot_service_on_change_any_thread,
                                         service) == REACH_OK;
    }
    reach_mobile_hotspot_service_refresh(service);
    return REACH_OK;
}

void reach_mobile_hotspot_service_stop(reach_mobile_hotspot_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    if (service->watching)
    {
        service->port.stop_watching(service->port.userdata);
        service->watching = 0;
    }
    reach_lazy_worker_stop(service->worker);
    std::lock_guard<std::mutex> lock(service->mutex);
    service->refresh_pending = 0;
    service->set_pending = 0;
    service->snapshot.switching = 0;
    service->snapshot.switching_to = 0;
}

void reach_mobile_hotspot_service_destroy(reach_mobile_hotspot_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_mobile_hotspot_service_stop(service);
    reach_lazy_worker_destroy(service->worker);
    if (service->has_port)
    {
        service->port.destroy(service->port.userdata);
    }
    delete service;
}

void reach_mobile_hotspot_service_refresh(reach_mobile_hotspot_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_port)
    {
        reach_mobile_hotspot_service_on_change_any_thread(service);
    }
}

reach_result reach_mobile_hotspot_service_set_enabled(reach_mobile_hotspot_service *service,
                                                      int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_port)
    {
        return REACH_ERROR;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop || service->snapshot.switching)
        {
            return REACH_ERROR;
        }
        service->set_pending = 1;
        service->snapshot.switching = 1;
        service->snapshot.switching_to = enabled ? 1 : 0;
    }
    if (reach_lazy_worker_wake_any_thread(service->worker) == REACH_OK)
    {
        return REACH_OK;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    service->set_pending = 0;
    service->snapshot.switching = 0;
    service->snapshot.switching_to = 0;
    return REACH_ERROR;
}

int32_t reach_mobile_hotspot_service_take(reach_mobile_hotspot_service *service,
                                          reach_mobile_hotspot_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->published)
    {
        return 0;
    }
    service->published = 0;
    *out_snapshot = service->snapshot;
    return 1;
}
