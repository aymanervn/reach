#include "reach/services/wifi.h"

#include "reach/support/lazy_worker.h"
#include "reach/support/util.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>

#define REACH_WIFI_SERVICE_SCAN_TIMEOUT_MS 6000

struct reach_wifi_service
{
    reach_wifi_port port;
    void (*notify)(void *user);
    void *notify_user;

    reach_lazy_worker *worker = nullptr;
    std::mutex mutex;
    int32_t watching = 0;
    int32_t stop = 0;
    int32_t in_flight = 0;
    int32_t completed = 0;
    uint32_t generation = 0;
    uint32_t pending_generation = 0;
    uint32_t completed_generation = 0;

    reach_wifi_service_command pending_command = REACH_WIFI_SERVICE_COMMAND_NONE;
    reach_wifi_connect_request pending_request = {};
    uint16_t pending_ssid[REACH_WIFI_SSID_CAPACITY] = {};
    int32_t pending_radio_enabled = 0;

    std::mutex scan_mutex;
    std::condition_variable scan_cv;
    int32_t scan_stopped = 0;
    int32_t scan_signalled = 0;
    reach_wifi_scan_result scan_signal_result = REACH_WIFI_SCAN_RESULT_NONE;

    reach_wifi_snapshot snapshot = {};
};

static void reach_wifi_service_submit(reach_wifi_service *service,
                                      reach_wifi_service_command command);

static void reach_wifi_service_notify(reach_wifi_service *service)
{
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

static void reach_wifi_service_on_change_any_thread(void *user, uint32_t change_flags)
{
    reach_wifi_service *service = static_cast<reach_wifi_service *>(user);
    if (service == nullptr)
    {
        return;
    }

    if ((change_flags & (REACH_WIFI_CHANGE_SCAN_COMPLETE | REACH_WIFI_CHANGE_SCAN_FAILED)) != 0)
    {
        {
            std::lock_guard<std::mutex> lock(service->scan_mutex);
            service->scan_signalled = 1;
            service->scan_signal_result = (change_flags & REACH_WIFI_CHANGE_SCAN_COMPLETE) != 0
                                              ? REACH_WIFI_SCAN_RESULT_SUCCEEDED
                                              : REACH_WIFI_SCAN_RESULT_FAILED;
        }
        service->scan_cv.notify_all();
        return;
    }

    if ((change_flags & (REACH_WIFI_CHANGE_NETWORKS | REACH_WIFI_CHANGE_CONNECTION |
                         REACH_WIFI_CHANGE_RADIO)) != 0)
    {
        reach_wifi_service_submit(service, REACH_WIFI_SERVICE_COMMAND_REFRESH);
    }
}

static reach_wifi_scan_result reach_wifi_service_wait_for_scan(reach_wifi_service *service)
{
    std::unique_lock<std::mutex> lock(service->scan_mutex);
    if (!service->scan_cv.wait_for(
            lock, std::chrono::milliseconds(REACH_WIFI_SERVICE_SCAN_TIMEOUT_MS),
            [service]() { return service->scan_stopped != 0 || service->scan_signalled != 0; }))
    {
        return REACH_WIFI_SCAN_RESULT_TIMED_OUT;
    }
    if (service->scan_stopped != 0)
    {
        return REACH_WIFI_SCAN_RESULT_FAILED;
    }
    service->scan_signalled = 0;
    return service->scan_signal_result;
}

static void reach_wifi_service_read_state(reach_wifi_service *service,
                                          reach_wifi_snapshot *snapshot)
{
    if (service->port.get_radio_state != nullptr)
    {
        (void)service->port.get_radio_state(service->port.userdata, &snapshot->radio);
    }
    if (service->port.read_networks != nullptr && snapshot->radio != REACH_WIFI_RADIO_UNAVAILABLE)
    {
        (void)service->port.read_networks(service->port.userdata, &snapshot->networks);
    }
}

static void reach_wifi_service_attach_on_worker(void *user)
{
    auto *service = static_cast<reach_wifi_service *>(user);
    if (service != nullptr && service->port.thread_attach_on_worker != nullptr)
    {
        service->port.thread_attach_on_worker(service->port.userdata);
    }
}

static void reach_wifi_service_detach_on_worker(void *user)
{
    auto *service = static_cast<reach_wifi_service *>(user);
    if (service != nullptr && service->port.thread_detach_on_worker != nullptr)
    {
        service->port.thread_detach_on_worker(service->port.userdata);
    }
}

static void reach_wifi_service_run_on_worker(void *user)
{
    auto *service = static_cast<reach_wifi_service *>(user);
    if (service == nullptr)
    {
        return;
    }

    for (;;)
    {
        reach_wifi_service_command command = REACH_WIFI_SERVICE_COMMAND_NONE;
        reach_wifi_connect_request request = {};
        uint16_t ssid[REACH_WIFI_SSID_CAPACITY] = {};
        int32_t radio_enabled = 0;
        uint32_t generation = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (service->stop || service->pending_command == REACH_WIFI_SERVICE_COMMAND_NONE)
            {
                break;
            }
            command = service->pending_command;
            request = service->pending_request;
            reach_copy_utf16(ssid, REACH_WIFI_SSID_CAPACITY, service->pending_ssid);
            radio_enabled = service->pending_radio_enabled;
            generation = service->pending_generation;
            service->pending_command = REACH_WIFI_SERVICE_COMMAND_NONE;
            service->in_flight = 1;
        }

        reach_wifi_snapshot snapshot = {};
        snapshot.completed_command = command;
        snapshot.command_succeeded = 1;

        switch (command)
        {
        case REACH_WIFI_SERVICE_COMMAND_SCAN:
        {
            std::lock_guard<std::mutex> lock(service->scan_mutex);
            service->scan_signalled = 0;
            service->scan_signal_result = REACH_WIFI_SCAN_RESULT_NONE;
        }
            if (service->port.start_scan != nullptr &&
                service->port.start_scan(service->port.userdata) == REACH_OK)
            {
                snapshot.scan_result = reach_wifi_service_wait_for_scan(service);
            }
            else
            {
                snapshot.scan_result = REACH_WIFI_SCAN_RESULT_FAILED;
            }
            snapshot.command_succeeded = snapshot.scan_result == REACH_WIFI_SCAN_RESULT_SUCCEEDED;
            break;
        case REACH_WIFI_SERVICE_COMMAND_CONNECT:
            reach_copy_utf16(snapshot.connect_ssid, REACH_WIFI_SSID_CAPACITY, request.ssid);
            if (service->port.connect != nullptr)
            {
                (void)service->port.connect(service->port.userdata, &request,
                                            &snapshot.connect_result);
            }
            else
            {
                snapshot.connect_result = REACH_WIFI_CONNECT_RESULT_FAILED;
            }
            snapshot.command_succeeded =
                snapshot.connect_result == REACH_WIFI_CONNECT_RESULT_SUCCEEDED;
            break;
        case REACH_WIFI_SERVICE_COMMAND_DISCONNECT:
            snapshot.command_succeeded =
                service->port.disconnect != nullptr &&
                service->port.disconnect(service->port.userdata) == REACH_OK;
            break;
        case REACH_WIFI_SERVICE_COMMAND_FORGET:
            snapshot.command_succeeded =
                service->port.forget != nullptr &&
                service->port.forget(service->port.userdata, ssid) == REACH_OK;
            break;
        case REACH_WIFI_SERVICE_COMMAND_SET_RADIO:
            snapshot.command_succeeded =
                service->port.set_radio_enabled != nullptr &&
                service->port.set_radio_enabled(service->port.userdata, radio_enabled) == REACH_OK;
            break;
        case REACH_WIFI_SERVICE_COMMAND_REFRESH:
        default:
            break;
        }

        reach_wifi_service_read_state(service, &snapshot);

        int32_t should_notify = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (command == REACH_WIFI_SERVICE_COMMAND_REFRESH && service->completed &&
                service->completed_generation == generation &&
                service->snapshot.completed_command != REACH_WIFI_SERVICE_COMMAND_REFRESH)
            {
                snapshot.completed_command = service->snapshot.completed_command;
                snapshot.command_succeeded = service->snapshot.command_succeeded;
                snapshot.scan_result = service->snapshot.scan_result;
                snapshot.connect_result = service->snapshot.connect_result;
                reach_copy_utf16(snapshot.connect_ssid, REACH_WIFI_SSID_CAPACITY,
                                 service->snapshot.connect_ssid);
            }
            service->snapshot = snapshot;
            service->completed_generation = generation;
            service->completed = 1;
            service->in_flight = 0;
            should_notify = !service->stop;
        }
        if (should_notify)
        {
            reach_wifi_service_notify(service);
        }
    }
}

static void reach_wifi_service_submit(reach_wifi_service *service,
                                      reach_wifi_service_command command)
{
    if (service == nullptr || service->worker == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop)
        {
            return;
        }
        if (command == REACH_WIFI_SERVICE_COMMAND_REFRESH &&
            service->pending_command != REACH_WIFI_SERVICE_COMMAND_NONE)
        {
            return;
        }
        if (command != REACH_WIFI_SERVICE_COMMAND_REFRESH)
        {
            ++service->generation;
        }
        service->pending_generation = service->generation;
        service->pending_command = command;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

reach_result reach_wifi_service_create(reach_wifi_port port, void (*notify_any_thread)(void *user),
                                       void *notify_user, reach_wifi_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;

    reach_wifi_service *service = new (std::nothrow) reach_wifi_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;

    reach_lazy_worker_ops worker_ops = {};
    worker_ops.attach_on_worker = reach_wifi_service_attach_on_worker;
    worker_ops.detach_on_worker = reach_wifi_service_detach_on_worker;
    worker_ops.run_on_worker = reach_wifi_service_run_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }

    (void)reach_wifi_service_start(service);

    *out_service = service;
    return REACH_OK;
}

reach_result reach_wifi_service_start(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(service->scan_mutex);
        service->scan_stopped = 0;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 0;
    }
    reach_lazy_worker_allow_start(service->worker);
    if (!service->watching && service->port.start_watching != nullptr)
    {
        if (service->port.start_watching(service->port.userdata,
                                         reach_wifi_service_on_change_any_thread,
                                         service) == REACH_OK)
        {
            service->watching = 1;
        }
    }
    return REACH_OK;
}

void reach_wifi_service_stop(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->watching && service->port.stop_watching != nullptr)
    {
        service->port.stop_watching(service->port.userdata);
    }
    service->watching = 0;
    {
        std::lock_guard<std::mutex> lock(service->scan_mutex);
        service->scan_stopped = 1;
        service->scan_signalled = 1;
        service->scan_signal_result = REACH_WIFI_SCAN_RESULT_FAILED;
    }
    service->scan_cv.notify_all();

    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    reach_lazy_worker_stop(service->worker);
}

void reach_wifi_service_destroy(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_wifi_service_stop(service);
    reach_lazy_worker_destroy(service->worker);
    service->worker = nullptr;
    if (service->port.destroy != nullptr)
    {
        service->port.destroy(service->port.userdata);
    }
    delete service;
}

void reach_wifi_service_refresh(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_wifi_service_submit(service, REACH_WIFI_SERVICE_COMMAND_REFRESH);
}

void reach_wifi_service_scan(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_wifi_service_submit(service, REACH_WIFI_SERVICE_COMMAND_SCAN);
}

void reach_wifi_service_connect(reach_wifi_service *service,
                                const reach_wifi_connect_request *request)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || request == nullptr || service->worker == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop)
        {
            return;
        }
        ++service->generation;
        service->pending_generation = service->generation;
        service->pending_command = REACH_WIFI_SERVICE_COMMAND_CONNECT;
        service->pending_request = *request;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

void reach_wifi_service_disconnect(reach_wifi_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_wifi_service_submit(service, REACH_WIFI_SERVICE_COMMAND_DISCONNECT);
}

void reach_wifi_service_forget(reach_wifi_service *service, const uint16_t *ssid)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || ssid == nullptr || ssid[0] == 0 || service->worker == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop)
        {
            return;
        }
        ++service->generation;
        service->pending_generation = service->generation;
        service->pending_command = REACH_WIFI_SERVICE_COMMAND_FORGET;
        reach_copy_utf16(service->pending_ssid, REACH_WIFI_SSID_CAPACITY, ssid);
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

void reach_wifi_service_set_radio_enabled(reach_wifi_service *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->worker == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stop)
        {
            return;
        }
        ++service->generation;
        service->pending_generation = service->generation;
        service->pending_command = REACH_WIFI_SERVICE_COMMAND_SET_RADIO;
        service->pending_radio_enabled = enabled;
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

int32_t reach_wifi_service_take(reach_wifi_service *service, reach_wifi_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->completed)
    {
        return 0;
    }
    service->completed = 0;
    if (service->completed_generation != service->generation)
    {
        return 0;
    }
    *out_snapshot = service->snapshot;
    return 1;
}
