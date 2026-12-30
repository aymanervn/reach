#ifndef REACH_PORTS_POWER_SESSION_H
#define REACH_PORTS_POWER_SESSION_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_power_session reach_power_session;

    typedef void (*reach_power_session_resumed_on_worker)(void *user);

    typedef void (*reach_power_session_display_changed_on_worker)(void *user, int32_t on);

    typedef struct reach_power_session_ops
    {
        reach_result (*screen_off)(reach_power_session *session);
        reach_result (*lock)(reach_power_session *session);
        reach_result (*sleep)(reach_power_session *session);
        reach_result (*restart)(reach_power_session *session);
        reach_result (*shutdown)(reach_power_session *session);
        reach_result (*sign_out)(reach_power_session *session);
        reach_result (*input_idle_milliseconds)(reach_power_session *session,
                                                uint64_t *out_milliseconds);
        reach_result (*system_awake_required)(reach_power_session *session, int32_t *out_required);
        uint64_t (*now_milliseconds)(reach_power_session *session);
        uint64_t (*awake_milliseconds)(reach_power_session *session);
        reach_result (*start_watching_resume)(reach_power_session *session,
                                              reach_power_session_resumed_on_worker resumed,
                                              void *user);
        void (*stop_watching_resume)(reach_power_session *session);
        reach_result (*start_watching_display)(
            reach_power_session *session,
            reach_power_session_display_changed_on_worker display_changed, void *user);
        void (*stop_watching_display)(reach_power_session *session);
        void (*destroy)(reach_power_session *session);
    } reach_power_session_ops;

    typedef struct reach_power_session_port
    {
        reach_power_session *session;
        reach_power_session_ops ops;
    } reach_power_session_port;

#ifdef __cplusplus
}
#endif

#endif
