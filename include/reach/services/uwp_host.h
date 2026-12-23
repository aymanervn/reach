#ifndef REACH_SERVICES_UWP_HOST_H
#define REACH_SERVICES_UWP_HOST_H

#include "reach/ports/uwp_host.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_uwp_host_service reach_uwp_host_service;

    reach_result reach_uwp_host_service_create(reach_uwp_host_port port,
                                               reach_uwp_host_service **out_service);
    reach_result reach_uwp_host_service_start(reach_uwp_host_service *service);
    void reach_uwp_host_service_stop(reach_uwp_host_service *service);
    void reach_uwp_host_service_destroy(reach_uwp_host_service *service);

#ifdef __cplusplus
}
#endif

#endif
