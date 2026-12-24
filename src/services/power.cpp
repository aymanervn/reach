#include "reach/services/power.h"

#include <new>

struct reach_power_service
{
    reach_power_session_port port = {};
};

reach_result reach_power_service_create(reach_power_session_port port,
                                        reach_power_service **out_service)
{
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = new (std::nothrow) reach_power_service{port};
    return *out_service != nullptr ? REACH_OK : REACH_ERROR;
}

void reach_power_service_destroy(reach_power_service *service)
{
    delete service;
}

reach_result reach_power_service_uptime(const reach_power_service *service,
                                        uint64_t *out_milliseconds)
{
    if (service == nullptr || out_milliseconds == nullptr ||
        service->port.ops.now_milliseconds == nullptr)
    {
        return REACH_ERROR;
    }
    *out_milliseconds = service->port.ops.now_milliseconds(service->port.session);
    return REACH_OK;
}

static reach_result reach_power_service_run(reach_power_service *service,
                                            reach_result (*command)(reach_power_session *session))
{
    return command != nullptr ? command(service->port.session) : REACH_ERROR;
}

reach_result reach_power_service_lock(reach_power_service *service)
{
    return service != nullptr ? reach_power_service_run(service, service->port.ops.lock)
                              : REACH_ERROR;
}

reach_result reach_power_service_sleep(reach_power_service *service)
{
    return service != nullptr ? reach_power_service_run(service, service->port.ops.sleep)
                              : REACH_ERROR;
}

reach_result reach_power_service_restart(reach_power_service *service)
{
    return service != nullptr ? reach_power_service_run(service, service->port.ops.restart)
                              : REACH_ERROR;
}

reach_result reach_power_service_shutdown(reach_power_service *service)
{
    return service != nullptr ? reach_power_service_run(service, service->port.ops.shutdown)
                              : REACH_ERROR;
}

reach_result reach_power_service_sign_out(reach_power_service *service)
{
    return service != nullptr ? reach_power_service_run(service, service->port.ops.sign_out)
                              : REACH_ERROR;
}
