#ifndef REACH_SERVICES_MOBILE_HOTSPOT_H
#define REACH_SERVICES_MOBILE_HOTSPOT_H

#include <stdint.h>

#include "reach/ports/mobile_hotspot.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_mobile_hotspot_service reach_mobile_hotspot_service;

    typedef struct reach_mobile_hotspot_snapshot
    {
        reach_mobile_hotspot_state state;
        int32_t switching;
        int32_t switching_to;
    } reach_mobile_hotspot_snapshot;

    reach_result reach_mobile_hotspot_service_create(reach_mobile_hotspot_port port,
                                                     void (*notify_any_thread)(void *user),
                                                     void *notify_user,
                                                     reach_mobile_hotspot_service **out_service);
    void reach_mobile_hotspot_service_destroy(reach_mobile_hotspot_service *service);
    reach_result reach_mobile_hotspot_service_start(reach_mobile_hotspot_service *service);
    void reach_mobile_hotspot_service_stop(reach_mobile_hotspot_service *service);

    void reach_mobile_hotspot_service_refresh(reach_mobile_hotspot_service *service);
    reach_result reach_mobile_hotspot_service_set_enabled(reach_mobile_hotspot_service *service,
                                                          int32_t enabled);

    int32_t reach_mobile_hotspot_service_take(reach_mobile_hotspot_service *service,
                                              reach_mobile_hotspot_snapshot *out_snapshot);

#ifdef __cplusplus
}
#endif
#endif
