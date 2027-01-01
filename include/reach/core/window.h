#ifndef REACH_CORE_WINDOW_H
#define REACH_CORE_WINDOW_H

#include <stdint.h>
#include "reach/core/application.h"
#include "reach/core/geometry.h"
#include "reach/core/process_id.h"
#include "reach/core/window_id.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_snapshot
    {
        reach_window_id id;
        reach_process_id process_id;
        uint16_t title[260];
        reach_application_identity identity;
        uint16_t icon_ref[260];
        uint16_t window_icon_ref[80];
        reach_application_launch_target relaunch;
        int32_t pinning_prevented;
        int32_t visible;
        int32_t maximized;
        int32_t minimized;
        int32_t fullscreen;
        int32_t fullscreen_game;
        int32_t system_prompt;
        int32_t dialog;
        reach_window_id owner_window;
        int32_t topmost;
        int32_t behind_desktop;
    } reach_window_snapshot;

    typedef enum reach_window_manipulation_flag
    {
        REACH_WINDOW_MANIPULATION_MOVE = 1u << 0,
        REACH_WINDOW_MANIPULATION_RESIZE = 1u << 1,
        REACH_WINDOW_MANIPULATION_CANCELLED = 1u << 2,
        REACH_WINDOW_MANIPULATION_FROM_MAXIMIZED = 1u << 3,
        REACH_WINDOW_MANIPULATION_FROM_SPOT = 1u << 4,
        REACH_WINDOW_MANIPULATION_AT_STOP = 1u << 5,
        REACH_WINDOW_MANIPULATION_RESIZABLE = 1u << 6
    } reach_window_manipulation_flag;

    typedef struct reach_window_manipulation
    {
        reach_window_id window;
        int32_t active;
        uint32_t flags;
        uint32_t session;
        reach_point_i32 pointer;
        reach_point_i32 press;
        reach_rect_f32 start_frame;
        int32_t minimum_width;
        int32_t minimum_height;
        int32_t pointer_top;
    } reach_window_manipulation;

#ifdef __cplusplus
}
#endif

#endif
