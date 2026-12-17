#ifndef REACH_PORTS_WALLPAPER_LUMINANCE_H
#define REACH_PORTS_WALLPAPER_LUMINANCE_H

#include "reach/core/geometry.h"
#include "reach/support/layout.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_wallpaper_strip
    {
        int32_t left;
        int32_t top;
        int32_t right;
        int32_t bottom;
    } reach_wallpaper_strip;

    typedef void (*reach_wallpaper_luminance_callback)(void *user, float luminance);

    typedef struct reach_wallpaper_luminance_ops
    {
        void (*set_callback)(void *impl, reach_wallpaper_luminance_callback callback, void *user);
        void (*set_strip)(void *impl, reach_wallpaper_strip strip_bounds);
        void (*set_enabled)(void *impl, int32_t enabled);
        void (*request_measure)(void *impl, uint32_t delay_ms);
        void (*on_wallpaper_frame)(void *impl, reach_rect_i32 monitor_bounds, uint32_t width,
                                   uint32_t height, const uint8_t *pixels, int32_t hdr);
        void (*destroy)(void *impl);
    } reach_wallpaper_luminance_ops;

    typedef struct reach_wallpaper_luminance_port
    {
        void *impl;
        reach_wallpaper_luminance_ops ops;
    } reach_wallpaper_luminance_port;

#ifdef __cplusplus
}
#endif

#endif
