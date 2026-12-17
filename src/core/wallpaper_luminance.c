#include "reach/core/wallpaper_luminance.h"

#include <math.h>

static float reach_srgb_byte_to_linear(uint8_t channel)
{
    float s = (float)channel / 255.0f;
    return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
}

static float reach_fp16_to_float(uint16_t half)
{
    uint32_t sign = (uint32_t)(half >> 15) & 0x1u;
    uint32_t exp = (uint32_t)(half >> 10) & 0x1Fu;
    uint32_t frac = (uint32_t)(half & 0x03FFu);
    float value = 0.0f;
    if (exp == 0)
    {
        value = ldexpf((float)frac, -24);
    }
    else if (exp < 31)
    {
        value = ldexpf((float)(frac + 1024u), (int)exp - 25);
    }
    if (sign != 0)
    {
        value = -value;
    }
    return value;
}

static float reach_clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

float reach_wallpaper_strip_mean_luminance_bgra(const uint8_t *bgra, uint32_t width,
                                                uint32_t height, size_t stride)
{
    if (bgra == NULL || width == 0 || height == 0 || stride < (size_t)width * 4u)
    {
        return 0.0f;
    }
    double sum = 0.0;
    uint64_t count = (uint64_t)width * (uint64_t)height;
    for (uint32_t y = 0; y < height; ++y)
    {
        const uint8_t *row = bgra + (size_t)y * stride;
        for (uint32_t x = 0; x < width; ++x)
        {
            float b = reach_srgb_byte_to_linear(row[x * 4u + 0u]);
            float g = reach_srgb_byte_to_linear(row[x * 4u + 1u]);
            float r = reach_srgb_byte_to_linear(row[x * 4u + 2u]);
            sum += 0.2126 * (double)r + 0.7152 * (double)g + 0.0722 * (double)b;
        }
    }
    return (float)(sum / (double)count);
}

float reach_wallpaper_strip_mean_luminance_fp16(const uint16_t *rgba_fp16, uint32_t width,
                                                uint32_t height, size_t stride)
{
    if (rgba_fp16 == NULL || width == 0 || height == 0 || stride < (size_t)width * 8u)
    {
        return 0.0f;
    }
    const uint8_t *bytes = (const uint8_t *)rgba_fp16;
    double sum = 0.0;
    uint64_t count = (uint64_t)width * (uint64_t)height;
    for (uint32_t y = 0; y < height; ++y)
    {
        const uint16_t *row = (const uint16_t *)(bytes + (size_t)y * stride);
        for (uint32_t x = 0; x < width; ++x)
        {
            float r = reach_clamp01(reach_fp16_to_float(row[x * 4u + 0u]));
            float g = reach_clamp01(reach_fp16_to_float(row[x * 4u + 1u]));
            float b = reach_clamp01(reach_fp16_to_float(row[x * 4u + 2u]));
            sum += 0.2126 * (double)r + 0.7152 * (double)g + 0.0722 * (double)b;
        }
    }
    return (float)(sum / (double)count);
}

reach_top_bar_tone reach_wallpaper_tone_from_luminance(float luminance, reach_top_bar_tone current)
{
    if (current == REACH_TOP_BAR_TONE_UNSET)
    {
        return luminance < 0.18f ? REACH_TOP_BAR_TONE_LIGHT_TEXT : REACH_TOP_BAR_TONE_DARK_TEXT;
    }
    if (luminance < 0.15f)
    {
        return REACH_TOP_BAR_TONE_LIGHT_TEXT;
    }
    if (luminance > 0.21f)
    {
        return REACH_TOP_BAR_TONE_DARK_TEXT;
    }
    return current;
}
