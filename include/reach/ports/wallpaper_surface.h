#ifndef REACH_PORTS_WALLPAPER_SURFACE_H
#define REACH_PORTS_WALLPAPER_SURFACE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/wallpaper_look.h"
#include "reach/core/wallpaper_luminance.h"
#include "reach/core/window_id.h"
#include "reach/support/motion.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_wallpaper_surface reach_wallpaper_surface;

    typedef void (*reach_wallpaper_frame_on_worker)(void *user, const reach_wallpaper_frame *frame);

    typedef struct reach_wallpaper_surface_ops
    {
        reach_result (*show)(reach_wallpaper_surface *surface);
        reach_result (*hide)(reach_wallpaper_surface *surface);
        reach_result (*set_bounds)(reach_wallpaper_surface *surface, reach_rect_f32 bounds);
        reach_result (*set_blur)(reach_wallpaper_surface *surface, const reach_motion *blur);
        reach_result (*set_looks)(reach_wallpaper_surface *surface,
                                  const reach_wallpaper_look *shared,
                                  const reach_wallpaper_look *monitors, size_t monitor_count);
        reach_result (*set_wallpaper)(reach_wallpaper_surface *surface, const uint16_t *path);
        reach_result (*set_monitor_wallpaper)(reach_wallpaper_surface *surface,
                                              size_t monitor_index, const uint16_t *path);
        reach_result (*clear_monitor_wallpaper)(reach_wallpaper_surface *surface,
                                                size_t monitor_index);
        reach_result (*clear)(reach_wallpaper_surface *surface);
        reach_window_id (*desktop_window)(const reach_wallpaper_surface *surface);
        void (*set_frame_callback)(reach_wallpaper_surface *surface,
                                   reach_wallpaper_frame_on_worker callback, void *user);
        void (*recover_device)(reach_wallpaper_surface *surface);
        void (*destroy)(reach_wallpaper_surface *surface);
    } reach_wallpaper_surface_ops;

    typedef struct reach_wallpaper_surface_port
    {
        reach_wallpaper_surface *surface;
        reach_wallpaper_surface_ops ops;
    } reach_wallpaper_surface_port;

#ifdef __cplusplus
}
#endif

#endif
