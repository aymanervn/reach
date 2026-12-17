#ifndef REACH_CORE_WALLPAPER_LUMINANCE_H
#define REACH_CORE_WALLPAPER_LUMINANCE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_top_bar_tone
    {
        REACH_TOP_BAR_TONE_UNSET = 0,
        REACH_TOP_BAR_TONE_LIGHT_TEXT = 1,
        REACH_TOP_BAR_TONE_DARK_TEXT = 2
    } reach_top_bar_tone;

    float reach_wallpaper_strip_mean_luminance_bgra(const uint8_t *bgra, uint32_t width,
                                                    uint32_t height, size_t stride);
    float reach_wallpaper_strip_mean_luminance_fp16(const uint16_t *rgba_fp16, uint32_t width,
                                                    uint32_t height, size_t stride);
    reach_top_bar_tone reach_wallpaper_tone_from_luminance(float luminance,
                                                           reach_top_bar_tone current);

#ifdef __cplusplus
}
#endif

#endif
