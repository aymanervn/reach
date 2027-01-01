#ifndef REACH_CORE_WALLPAPER_LOOK_H
#define REACH_CORE_WALLPAPER_LOOK_H

#include "reach/core/geometry.h"
#include "reach/core/theme.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_WALLPAPER_COLOR_COUNT 6
#define REACH_WALLPAPER_COLOR_DEFAULT 0x101418u

    typedef enum reach_wallpaper_fit
    {
        REACH_WALLPAPER_FIT_FILL = 0,
        REACH_WALLPAPER_FIT_WHOLE = 1,
        REACH_WALLPAPER_FIT_CENTER = 2
    } reach_wallpaper_fit;

    typedef struct reach_wallpaper_look
    {
        reach_wallpaper_fit fit;
        uint32_t color;
    } reach_wallpaper_look;

    int32_t reach_wallpaper_look_equal(const reach_wallpaper_look *a,
                                       const reach_wallpaper_look *b);
    uint32_t reach_wallpaper_color_preset(size_t index);
    reach_color reach_wallpaper_color(uint32_t rgb);
    reach_rect_f32 reach_wallpaper_place(reach_wallpaper_fit fit, float picture_width,
                                         float picture_height, float monitor_width,
                                         float monitor_height);

#ifdef __cplusplus
}
#endif

#endif
