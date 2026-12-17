#include "reach/core/monochrome_icon.h"

#include <math.h>

static float reach_monochrome_srgb_to_linear(float channel)
{
    if (channel <= 0.04045f)
    {
        return channel / 12.92f;
    }
    return powf((channel + 0.055f) / 1.055f, 2.4f);
}

static float reach_monochrome_clamp01(float value)
{
    if (value < 0.0f)
    {
        return 0.0f;
    }
    if (value > 1.0f)
    {
        return 1.0f;
    }
    return value;
}

static float reach_monochrome_pixel_lightness(const uint8_t *pixel, int32_t src_premultiplied,
                                              float *out_alpha)
{
    float alpha = (float)pixel[3] / 255.0f;
    *out_alpha = alpha;
    if (alpha <= 0.0f)
    {
        return 0.0f;
    }
    float b = (float)pixel[0] / 255.0f;
    float g = (float)pixel[1] / 255.0f;
    float r = (float)pixel[2] / 255.0f;
    if (src_premultiplied)
    {
        r = reach_monochrome_clamp01(r / alpha);
        g = reach_monochrome_clamp01(g / alpha);
        b = reach_monochrome_clamp01(b / alpha);
    }
    float y = 0.2126f * reach_monochrome_srgb_to_linear(r) +
              0.7152f * reach_monochrome_srgb_to_linear(g) +
              0.0722f * reach_monochrome_srgb_to_linear(b);
    return cbrtf(reach_monochrome_clamp01(y));
}

void reach_monochrome_icon_mask_bgra(const uint8_t *src_bgra, uint8_t *dst_pbgra,
                                     size_t pixel_count, int32_t src_premultiplied)
{
    if (src_bgra == 0 || dst_pbgra == 0 || pixel_count == 0)
    {
        return;
    }

    uint32_t histogram[64] = {0};
    uint32_t total = 0;
    for (size_t i = 0; i < pixel_count; ++i)
    {
        float alpha = 0.0f;
        float lightness =
            reach_monochrome_pixel_lightness(src_bgra + i * 4, src_premultiplied, &alpha);
        if (alpha <= 0.5f)
        {
            continue;
        }
        int32_t bin = (int32_t)(lightness * 64.0f);
        if (bin < 0)
        {
            bin = 0;
        }
        if (bin > 63)
        {
            bin = 63;
        }
        histogram[bin] += 1;
        total += 1;
    }

    float threshold = 0.5f;
    if (total > 0)
    {
        double sum_all = 0.0;
        for (int32_t bin = 0; bin < 64; ++bin)
        {
            sum_all += (double)bin * (double)histogram[bin];
        }
        double sum_back = 0.0;
        uint32_t weight_back = 0;
        double best_variance = -1.0;
        int32_t best_bin = 31;
        for (int32_t bin = 0; bin < 63; ++bin)
        {
            weight_back += histogram[bin];
            if (weight_back == 0)
            {
                continue;
            }
            uint32_t weight_fore = total - weight_back;
            if (weight_fore == 0)
            {
                break;
            }
            sum_back += (double)bin * (double)histogram[bin];
            double mean_back = sum_back / (double)weight_back;
            double mean_fore = (sum_all - sum_back) / (double)weight_fore;
            double diff = mean_back - mean_fore;
            double variance = (double)weight_back * (double)weight_fore * diff * diff;
            if (variance > best_variance)
            {
                best_variance = variance;
                best_bin = bin;
            }
        }
        threshold = ((float)best_bin + 1.0f) / 64.0f;
    }

    double light_alpha = 0.0;
    double dark_alpha = 0.0;
    for (size_t i = 0; i < pixel_count; ++i)
    {
        float alpha = 0.0f;
        float lightness =
            reach_monochrome_pixel_lightness(src_bgra + i * 4, src_premultiplied, &alpha);
        if (alpha <= 0.0f)
        {
            continue;
        }
        if (lightness >= threshold)
        {
            light_alpha += (double)alpha;
        }
        else
        {
            dark_alpha += (double)alpha;
        }
    }
    int32_t invert = light_alpha > dark_alpha ? 1 : 0;

    for (size_t i = 0; i < pixel_count; ++i)
    {
        float alpha = 0.0f;
        float lightness =
            reach_monochrome_pixel_lightness(src_bgra + i * 4, src_premultiplied, &alpha);
        float keep = 1.0f - reach_monochrome_clamp01((lightness - (threshold - 0.06f)) / 0.12f);
        if (invert)
        {
            keep = 1.0f - keep;
        }
        float coverage = reach_monochrome_clamp01(alpha * keep);
        uint8_t value = (uint8_t)(coverage * 255.0f + 0.5f);
        dst_pbgra[i * 4 + 0] = value;
        dst_pbgra[i * 4 + 1] = value;
        dst_pbgra[i * 4 + 2] = value;
        dst_pbgra[i * 4 + 3] = value;
    }
}
