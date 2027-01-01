#ifndef REACH_PORTS_FILE_PICKER_H
#define REACH_PORTS_FILE_PICKER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_file_picker_callback_any_thread)(void *user);

    typedef enum reach_file_picker_folder
    {
        REACH_FILE_PICKER_FOLDER_DEFAULT = 0,
        REACH_FILE_PICKER_FOLDER_SYSTEM_SOUNDS = 1
    } reach_file_picker_folder;

    typedef struct reach_file_picker_request
    {
        reach_window_id owner;
        const uint16_t *title;
        const uint16_t *filter_label;
        const uint16_t *filter_pattern;
        reach_file_picker_folder folder;
        int32_t multiple;
    } reach_file_picker_request;

    typedef struct reach_file_picker_port
    {
        void *userdata;

        reach_result (*open)(void *userdata, const reach_file_picker_request *request,
                             reach_file_picker_callback_any_thread notify, void *user);

        int32_t (*take)(void *userdata, uint16_t *out_path, size_t capacity);

        void (*destroy)(void *userdata);
    } reach_file_picker_port;

#ifdef __cplusplus
}
#endif
#endif
