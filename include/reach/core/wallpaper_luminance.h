#ifndef REACH_CORE_WALLPAPER_LUMINANCE_H
#define REACH_CORE_WALLPAPER_LUMINANCE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_WALLPAPER_LIGHTNESS_BINS 64u

    typedef enum reach_wallpaper_tone
    {
        REACH_WALLPAPER_TONE_UNSET = 0,
        REACH_WALLPAPER_TONE_LIGHT_TEXT = 1,
        REACH_WALLPAPER_TONE_DARK_TEXT = 2
    } reach_wallpaper_tone;

    typedef struct reach_wallpaper_strip_sample
    {
        float luminance;
        int32_t all_black;
    } reach_wallpaper_strip_sample;

    typedef struct reach_wallpaper_row_histogram
    {
        uint16_t bins[REACH_WALLPAPER_LIGHTNESS_BINS];
    } reach_wallpaper_row_histogram;

    float reach_wallpaper_score_from_histogram(const uint32_t bins[REACH_WALLPAPER_LIGHTNESS_BINS]);
    reach_wallpaper_strip_sample reach_wallpaper_strip_sample_bgra(const uint8_t *bgra,
                                                                   uint32_t width, uint32_t height,
                                                                   size_t stride, uint32_t step_x,
                                                                   uint32_t step_y);
    void reach_wallpaper_row_histograms_bgra(const uint8_t *bgra, uint32_t width, uint32_t height,
                                             size_t stride, uint32_t step_x,
                                             reach_wallpaper_row_histogram *out_rows);
    void reach_wallpaper_row_histograms_fp16(const uint16_t *rgba_fp16, uint32_t width,
                                             uint32_t height, size_t stride, uint32_t step_x,
                                             reach_wallpaper_row_histogram *out_rows);
    reach_wallpaper_tone reach_wallpaper_tone_from_luminance(float luminance,
                                                             reach_wallpaper_tone current);

#ifdef __cplusplus
}
#endif

#endif
