#ifndef REACH_PORTS_DESKTOP_HOST_H
#define REACH_PORTS_DESKTOP_HOST_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/ui_events.h"
#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_desktop_host reach_desktop_host;

    typedef void (*reach_desktop_host_display_callback_on_worker)(void *user);
    typedef void (*reach_desktop_host_wallpaper_child_callback_on_worker)(void *user,
                                                                          int32_t created);

    typedef void (*reach_desktop_host_key_callback_any_thread)(void *user, reach_ui_event event);

    typedef struct reach_desktop_host_ops
    {
        reach_window_id (*shell_window)(const reach_desktop_host *host);
        reach_window_id (*wallpaper_window)(const reach_desktop_host *host);
        reach_window_id (*parking_reference)(const reach_desktop_host *host);
        reach_window_id (*primary_surface)(const reach_desktop_host *host);
        reach_result (*set_raised)(reach_desktop_host *host, int32_t raised);
        reach_result (*sync_monitors)(reach_desktop_host *host, const reach_rect_i32 *monitors,
                                      size_t count, size_t primary_index);
        void (*request_sync)(reach_desktop_host *host);
        void (*set_display_callback)(
            reach_desktop_host *host,
            reach_desktop_host_display_callback_on_worker callback_on_worker, void *user);
        void (*set_wallpaper_child_callback)(
            reach_desktop_host *host,
            reach_desktop_host_wallpaper_child_callback_on_worker callback_on_worker, void *user);
        void (*set_key_callback)(reach_desktop_host *host,
                                 reach_desktop_host_key_callback_any_thread callback_any_thread,
                                 void *user);
        void (*destroy)(reach_desktop_host *host);
    } reach_desktop_host_ops;

    typedef struct reach_desktop_host_port
    {
        reach_desktop_host *host;
        reach_desktop_host_ops ops;
    } reach_desktop_host_port;

#ifdef __cplusplus
}
#endif

#endif
