#include "reach/services/bluetooth.h"

#include "reach/ports/port_contract.h"
#include "reach/support/lazy_worker.h"
#include "reach/support/util.h"

#include <mutex>
#include <new>

struct reach_bluetooth_service
{
    reach_bluetooth_port port;
    int32_t has_port = 0;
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

    reach_bluetooth_service_command pending_command = REACH_BLUETOOTH_SERVICE_COMMAND_NONE;
    uint16_t pending_device_id[REACH_BLUETOOTH_DEVICE_ID_CAPACITY] = {};
    int32_t pending_flag = 0;
    int32_t scanning = 0;

    reach_bluetooth_snapshot snapshot = {};
};

static void reach_bluetooth_service_submit(reach_bluetooth_service *service,
                                           reach_bluetooth_service_command command,
                                           const uint16_t *device_id, int32_t flag);

static void reach_bluetooth_service_notify(reach_bluetooth_service *service)
{
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

static void reach_bluetooth_service_on_change_any_thread(void *user, uint32_t change_flags)
{
    reach_bluetooth_service *service = static_cast<reach_bluetooth_service *>(user);
    if (service == nullptr || change_flags == 0)
    {
        return;
    }
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_REFRESH, nullptr, 0);
}

static void reach_bluetooth_service_read_state(reach_bluetooth_service *service,
                                               reach_bluetooth_snapshot *snapshot)
{
    if (service->has_port)
    {
        (void)service->port.read_devices(service->port.userdata, &snapshot->devices);
        (void)service->port.read_pairing_request(service->port.userdata, &snapshot->pairing);
        (void)service->port.take_pair_result(service->port.userdata, snapshot->pair_device_id,
                                             REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                                             &snapshot->pair_result);
    }
    snapshot->scanning = service->scanning;
}

static void reach_bluetooth_service_attach_on_worker(void *user)
{
    auto *service = static_cast<reach_bluetooth_service *>(user);
    if (service != nullptr && service->has_port)
    {
        service->port.thread_attach_on_worker(service->port.userdata);
    }
}

static void reach_bluetooth_service_detach_on_worker(void *user)
{
    auto *service = static_cast<reach_bluetooth_service *>(user);
    if (service != nullptr && service->has_port)
    {
        service->port.thread_detach_on_worker(service->port.userdata);
    }
}

static void reach_bluetooth_service_keep_untaken_result(reach_bluetooth_snapshot *snapshot,
                                                        const reach_bluetooth_snapshot *untaken)
{
    snapshot->completed_command = untaken->completed_command;
    snapshot->command_succeeded = untaken->command_succeeded;
    if (snapshot->pair_result == REACH_BLUETOOTH_PAIR_RESULT_NONE)
    {
        snapshot->pair_result = untaken->pair_result;
        reach_copy_utf16(snapshot->pair_device_id, REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                         untaken->pair_device_id);
    }
}

static void reach_bluetooth_service_run_on_worker(void *user)
{
    auto *service = static_cast<reach_bluetooth_service *>(user);
    if (service == nullptr)
    {
        return;
    }

    for (;;)
    {
        reach_bluetooth_service_command command = REACH_BLUETOOTH_SERVICE_COMMAND_NONE;
        uint16_t device_id[REACH_BLUETOOTH_DEVICE_ID_CAPACITY] = {};
        int32_t flag = 0;
        uint32_t generation = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (service->stop || service->pending_command == REACH_BLUETOOTH_SERVICE_COMMAND_NONE)
            {
                break;
            }
            command = service->pending_command;
            reach_copy_utf16(device_id, REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                             service->pending_device_id);
            flag = service->pending_flag;
            generation = service->pending_generation;
            service->pending_command = REACH_BLUETOOTH_SERVICE_COMMAND_NONE;
            service->in_flight = 1;
        }

        reach_bluetooth_snapshot snapshot = {};
        snapshot.completed_command = command;
        snapshot.command_succeeded = 1;

        switch (command)
        {
        case REACH_BLUETOOTH_SERVICE_COMMAND_SET_SCAN:
            snapshot.command_succeeded =
                service->has_port &&
                service->port.set_scan_enabled(service->port.userdata, flag) == REACH_OK;
            if (snapshot.command_succeeded)
            {
                service->scanning = flag;
            }
            break;
        case REACH_BLUETOOTH_SERVICE_COMMAND_PAIR:
            snapshot.command_succeeded =
                service->has_port &&
                service->port.pair(service->port.userdata, device_id) == REACH_OK;
            break;
        case REACH_BLUETOOTH_SERVICE_COMMAND_RESPOND_PAIRING:
            snapshot.command_succeeded =
                service->has_port &&
                service->port.respond_pairing(service->port.userdata, flag) == REACH_OK;
            break;
        case REACH_BLUETOOTH_SERVICE_COMMAND_UNPAIR:
            snapshot.command_succeeded =
                service->has_port &&
                service->port.unpair(service->port.userdata, device_id) == REACH_OK;
            break;
        case REACH_BLUETOOTH_SERVICE_COMMAND_REFRESH:
        default:
            break;
        }

        reach_bluetooth_service_read_state(service, &snapshot);

        int32_t should_notify = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (service->completed && command == REACH_BLUETOOTH_SERVICE_COMMAND_REFRESH)
            {
                reach_bluetooth_service_keep_untaken_result(&snapshot, &service->snapshot);
            }
            service->snapshot = snapshot;
            service->completed_generation = generation;
            service->completed = 1;
            service->in_flight = 0;
            should_notify = !service->stop;
        }
        if (should_notify)
        {
            reach_bluetooth_service_notify(service);
        }
    }
}

static void reach_bluetooth_service_submit(reach_bluetooth_service *service,
                                           reach_bluetooth_service_command command,
                                           const uint16_t *device_id, int32_t flag)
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
        if (command == REACH_BLUETOOTH_SERVICE_COMMAND_REFRESH &&
            service->pending_command != REACH_BLUETOOTH_SERVICE_COMMAND_NONE)
        {
            return;
        }
        ++service->generation;
        service->pending_generation = service->generation;
        service->pending_command = command;
        service->pending_flag = flag;
        service->pending_device_id[0] = 0;
        if (device_id != nullptr)
        {
            reach_copy_utf16(service->pending_device_id, REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                             device_id);
        }
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

reach_result reach_bluetooth_service_create(reach_bluetooth_port port,
                                            void (*notify_any_thread)(void *user),
                                            void *notify_user,
                                            reach_bluetooth_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;

    reach_bluetooth_service *service = new (std::nothrow) reach_bluetooth_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_FLAT_PORT_PRESENT(service->port, thread_attach_on_worker);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;

    reach_lazy_worker_ops worker_ops = {};
    worker_ops.attach_on_worker = reach_bluetooth_service_attach_on_worker;
    worker_ops.detach_on_worker = reach_bluetooth_service_detach_on_worker;
    worker_ops.run_on_worker = reach_bluetooth_service_run_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }

    (void)reach_bluetooth_service_start(service);

    *out_service = service;
    return REACH_OK;
}

reach_result reach_bluetooth_service_start(reach_bluetooth_service *service)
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
        if (service->port.start_watching(service->port.userdata,
                                         reach_bluetooth_service_on_change_any_thread,
                                         service) == REACH_OK)
        {
            service->watching = 1;
        }
    }
    return REACH_OK;
}

void reach_bluetooth_service_stop(reach_bluetooth_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->watching && service->has_port)
    {
        service->port.stop_watching(service->port.userdata);
    }
    service->watching = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    reach_lazy_worker_stop(service->worker);
    service->scanning = 0;
}

void reach_bluetooth_service_destroy(reach_bluetooth_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_bluetooth_service_stop(service);
    reach_lazy_worker_destroy(service->worker);
    service->worker = nullptr;
    if (service->has_port)
    {
        service->port.destroy(service->port.userdata);
    }
    delete service;
}

void reach_bluetooth_service_refresh(reach_bluetooth_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_REFRESH, nullptr, 0);
}

void reach_bluetooth_service_set_scan_enabled(reach_bluetooth_service *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_SET_SCAN, nullptr,
                                   enabled);
}

void reach_bluetooth_service_pair(reach_bluetooth_service *service, const uint16_t *device_id)
{
    REACH_ASSERT_UI_THREAD();
    if (device_id == nullptr || device_id[0] == 0)
    {
        return;
    }
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_PAIR, device_id, 0);
}

void reach_bluetooth_service_respond_pairing(reach_bluetooth_service *service, int32_t accept)
{
    REACH_ASSERT_UI_THREAD();
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_RESPOND_PAIRING,
                                   nullptr, accept);
}

void reach_bluetooth_service_unpair(reach_bluetooth_service *service, const uint16_t *device_id)
{
    REACH_ASSERT_UI_THREAD();
    if (device_id == nullptr || device_id[0] == 0)
    {
        return;
    }
    reach_bluetooth_service_submit(service, REACH_BLUETOOTH_SERVICE_COMMAND_UNPAIR, device_id, 0);
}

int32_t reach_bluetooth_service_take(reach_bluetooth_service *service,
                                     reach_bluetooth_snapshot *out_snapshot)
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
    if (service->completed_generation != service->generation)
    {
        return 0;
    }
    service->completed = 0;
    *out_snapshot = service->snapshot;
    return 1;
}
