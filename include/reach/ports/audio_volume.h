#ifndef REACH_PORTS_AUDIO_VOLUME_H
#define REACH_PORTS_AUDIO_VOLUME_H

#include "reach/core/audio.h"
#include "reach/support/util.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_audio_volume_change_callback_any_thread)(void *user);

    typedef struct reach_audio_volume_port
    {
        void *userdata;

        reach_result (*get_state)(void *userdata, reach_audio_volume_state *out_state);

        reach_result (*set_level)(void *userdata, float level);

        reach_result (*set_muted)(void *userdata, int32_t muted);

        reach_result (*get_input_state)(void *userdata, reach_audio_volume_state *out_state);

        reach_result (*set_input_level)(void *userdata, float level);

        reach_result (*set_input_muted)(void *userdata, int32_t muted);

        reach_result (*list_sessions)(void *userdata, reach_audio_volume_session_list *out_list);

        reach_result (*list_output_devices)(void *userdata,
                                            reach_audio_output_device_list *out_list);

        reach_result (*set_session_level)(void *userdata, const uint16_t *session_instance_id,
                                          float level);

        reach_result (*set_session_muted)(void *userdata, const uint16_t *session_instance_id,
                                          int32_t muted);

        reach_result (*set_default_output_device)(void *userdata, const uint16_t *device_id);

        reach_result (*start_watching)(void *userdata,
                                       reach_audio_volume_change_callback_any_thread callback,
                                       void *user);

        void (*stop_watching)(void *userdata);

        void (*destroy)(void *userdata);
    } reach_audio_volume_port;

#ifdef __cplusplus
}
#endif

#endif
