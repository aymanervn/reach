#ifndef REACH_SERVICES_NIGHT_LIGHT_H
#define REACH_SERVICES_NIGHT_LIGHT_H

#include <stdint.h>

#include "reach/core/config.h"
#include "reach/ports/display_tint.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NIGHT_LIGHT_OFF 0

    typedef struct reach_night_light_service reach_night_light_service;

    reach_result reach_night_light_service_create(reach_display_tint_port port,
                                                  void (*notify_any_thread)(void *user),
                                                  void *notify_user,
                                                  reach_night_light_service **out_service);
    void reach_night_light_service_stop(reach_night_light_service *service);
    void reach_night_light_service_destroy(reach_night_light_service *service);

    void reach_night_light_service_set_temperature(reach_night_light_service *service,
                                                   int32_t kelvin);
    void reach_night_light_service_reapply(reach_night_light_service *service);
    int32_t reach_night_light_service_take(reach_night_light_service *service,
                                           int32_t *out_available);

    int32_t reach_night_light_schedule_valid(const reach_config_night_light_schedule *schedule);
    void reach_night_light_service_set_schedule(reach_night_light_service *service,
                                                const reach_config_night_light_schedule *schedule,
                                                int32_t next_change);
    int32_t reach_night_light_service_schedule_due(const reach_night_light_service *service,
                                                   int32_t local_minutes);
    uint32_t reach_night_light_service_schedule_wait_ms(const reach_night_light_service *service,
                                                        int32_t local_minutes,
                                                        uint32_t next_minute_ms);
    int32_t reach_night_light_service_follow_schedule(reach_night_light_service *service,
                                                      int32_t local_minutes, int32_t *out_enabled,
                                                      int32_t *out_next_change);

#ifdef __cplusplus
}
#endif

#endif
