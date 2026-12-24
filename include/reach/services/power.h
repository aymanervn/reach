#ifndef REACH_SERVICES_POWER_H
#define REACH_SERVICES_POWER_H

#include <stdint.h>

#include "reach/ports/power_session.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_power_service reach_power_service;

    reach_result reach_power_service_create(reach_power_session_port port,
                                            reach_power_service **out_service);
    void reach_power_service_stop(reach_power_service *service);
    void reach_power_service_destroy(reach_power_service *service);
    reach_result reach_power_service_uptime(const reach_power_service *service,
                                            uint64_t *out_milliseconds);
    reach_result reach_power_service_request_lock(reach_power_service *service);
    reach_result reach_power_service_request_sleep(reach_power_service *service);
    reach_result reach_power_service_request_restart(reach_power_service *service);
    reach_result reach_power_service_request_shutdown(reach_power_service *service);
    reach_result reach_power_service_request_sign_out(reach_power_service *service);

#ifdef __cplusplus
}
#endif

#endif
