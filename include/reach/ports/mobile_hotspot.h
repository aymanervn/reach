#ifndef REACH_PORTS_MOBILE_HOTSPOT_H
#define REACH_PORTS_MOBILE_HOTSPOT_H

#include "reach/core/system_state.h"
#include "reach/support/util.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_mobile_hotspot_change_callback_any_thread)(void *user);

    typedef struct reach_mobile_hotspot_port
    {
        void *userdata;

        void (*thread_attach_on_worker)(void *userdata);

        void (*thread_detach_on_worker)(void *userdata);

        reach_result (*read_state_on_worker)(void *userdata, reach_mobile_hotspot_state *out_state);

        reach_result (*set_enabled_on_worker)(void *userdata, int32_t enabled);

        reach_result (*start_watching)(void *userdata,
                                       reach_mobile_hotspot_change_callback_any_thread callback,
                                       void *callback_user);

        void (*stop_watching)(void *userdata);

        void (*destroy)(void *userdata);
    } reach_mobile_hotspot_port;

#ifdef __cplusplus
}
#endif

#endif
