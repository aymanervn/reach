#include "reach/services/uwp_host.h"

#include "reach/ports/port_contract.h"
#include "reach/support/crash_loop.h"

#include <chrono>
#include <mutex>
#include <new>

struct reach_uwp_host_service
{
    reach_uwp_host_port port = {};
    int32_t has_port = 0;
    std::mutex mutex;
    reach_crash_loop starts = {};
};

static int32_t reach_uwp_host_service_record_start_locked(reach_uwp_host_service *service)
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return reach_crash_loop_record_start(
        &service->starts,
        (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

static int32_t reach_uwp_host_service_should_restart_on_worker(void *user)
{
    auto *service = static_cast<reach_uwp_host_service *>(user);
    if (service == nullptr)
    {
        return 0;
    }
    int32_t tripped = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        tripped = reach_uwp_host_service_record_start_locked(service);
    }
    if (tripped)
    {
        reach_log_error("uwp host keeps ending action=stay_off");
        return 0;
    }
    return 1;
}

reach_result reach_uwp_host_service_create(reach_uwp_host_port port,
                                           reach_uwp_host_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    auto *service = new (std::nothrow) reach_uwp_host_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_PORT_PRESENT(service->port);
    *out_service = service;
    return REACH_OK;
}

reach_result reach_uwp_host_service_start(reach_uwp_host_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!service->has_port)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    reach_uwp_host_service_stop(service);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->starts = {};
        (void)reach_uwp_host_service_record_start_locked(service);
    }
    return service->port.ops.start(service->port.host,
                                   reach_uwp_host_service_should_restart_on_worker, service);
}

void reach_uwp_host_service_stop(reach_uwp_host_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_port)
    {
        service->port.ops.stop(service->port.host);
    }
}

void reach_uwp_host_service_destroy(reach_uwp_host_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_uwp_host_service_stop(service);
    delete service;
}
