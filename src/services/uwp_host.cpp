#include "reach/services/uwp_host.h"

#include "reach/support/crash_loop.h"

#include <chrono>
#include <new>

struct reach_uwp_host_service
{
    reach_uwp_host_port port;
    reach_crash_loop starts;
};

static int32_t reach_uwp_host_service_record_start(reach_uwp_host_service *service)
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return reach_crash_loop_record_start(
        &service->starts,
        (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

static int32_t reach_uwp_host_service_should_restart_on_worker(void *user)
{
    if (reach_uwp_host_service_record_start(static_cast<reach_uwp_host_service *>(user)))
    {
        reach_log_error("uwp host keeps ending action=stay_off");
        return 0;
    }
    return 1;
}

reach_result reach_uwp_host_service_create(reach_uwp_host_port port,
                                           reach_uwp_host_service **out_service)
{
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = new (std::nothrow) reach_uwp_host_service{port, {}};
    return *out_service != nullptr ? REACH_OK : REACH_ERROR;
}

reach_result reach_uwp_host_service_start(reach_uwp_host_service *service)
{
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->port.ops.start == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    service->starts = {};
    (void)reach_uwp_host_service_record_start(service);
    return service->port.ops.start(service->port.host,
                                   reach_uwp_host_service_should_restart_on_worker, service);
}

void reach_uwp_host_service_stop(reach_uwp_host_service *service)
{
    if (service != nullptr && service->port.ops.stop != nullptr)
    {
        service->port.ops.stop(service->port.host);
    }
}

void reach_uwp_host_service_destroy(reach_uwp_host_service *service)
{
    reach_uwp_host_service_stop(service);
    delete service;
}
