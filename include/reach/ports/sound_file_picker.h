#ifndef REACH_PORTS_SOUND_FILE_PICKER_H
#define REACH_PORTS_SOUND_FILE_PICKER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_sound_file_picker_callback_any_thread)(void *user);

    typedef struct reach_sound_file_picker_port
    {
        void *userdata;

        reach_result (*open)(void *userdata, reach_window_id owner,
                             reach_sound_file_picker_callback_any_thread notify, void *user);

        int32_t (*take)(void *userdata, uint16_t *out_path, size_t capacity);

        void (*destroy)(void *userdata);
    } reach_sound_file_picker_port;

#ifdef __cplusplus
}
#endif
#endif
