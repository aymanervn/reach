#ifndef REACH_SERVICES_SCREEN_TIME_H
#define REACH_SERVICES_SCREEN_TIME_H

#include <stdint.h>

#include "reach/core/application.h"
#include "reach/ports/clock.h"
#include "reach/ports/power_session.h"
#include "reach/ports/screen_time_store.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_screen_time reach_screen_time;

    reach_result reach_screen_time_create(reach_screen_time_store_port store,
                                          reach_power_session_port power_session,
                                          reach_clock_port clock, reach_screen_time **out_service);
    void reach_screen_time_start(reach_screen_time *service);
    void reach_screen_time_stop(reach_screen_time *service);
    void reach_screen_time_destroy(reach_screen_time *service);

    void reach_screen_time_set_enabled(reach_screen_time *service, int32_t enabled);
    void reach_screen_time_set_locked(reach_screen_time *service, int32_t locked);
    void reach_screen_time_save_and_wait(reach_screen_time *service);
    void reach_screen_time_note_foreground(reach_screen_time *service,
                                           const reach_application_identity *identity,
                                           const uint16_t *icon_ref, int32_t save_now);

#ifdef __cplusplus
}
#endif

#endif
