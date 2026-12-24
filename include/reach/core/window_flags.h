#ifndef REACH_CORE_WINDOW_FLAGS_H
#define REACH_CORE_WINDOW_FLAGS_H

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_platform_window_flag
    {
        REACH_WINDOW_ACTIVATE = 1u << 0,
        REACH_WINDOW_COMPOSITION_BACKED = 1u << 1,
        REACH_WINDOW_APPLICATION = 1u << 2,
        REACH_WINDOW_SESSION_EVENTS = 1u << 3,
        REACH_WINDOW_DESKTOP_MINIMIZE_SUPPORT = 1u << 4,
        REACH_WINDOW_CLOSE_REQUEST_EVENT = 1u << 5,
        REACH_WINDOW_BOUNDS_EVENTS = 1u << 6,
        REACH_WINDOW_FOCUS_LOST_EVENT = 1u << 7,
        REACH_WINDOW_CROSSHAIR_CURSOR = 1u << 8,
        REACH_WINDOW_TEXT_INPUT = 1u << 9,
        REACH_WINDOW_CLICK_THROUGH = 1u << 10,
        REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS = 1u << 11,
        REACH_WINDOW_AMONG_APPS = 1u << 12,
        REACH_WINDOW_SHAPED_BY_INPUT = 1u << 13
    } reach_platform_window_flag;

#ifdef __cplusplus
}
#endif

#endif
