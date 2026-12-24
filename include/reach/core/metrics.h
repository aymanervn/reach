#ifndef REACH_CORE_METRICS_H
#define REACH_CORE_METRICS_H

#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_RADIUS_MIN 6.0f
#define REACH_RADIUS_SMALL 12.0f
#define REACH_RADIUS_MEDIUM 16.0f
#define REACH_RADIUS_LARGE 20.0f
#define REACH_BORDER_THICKNESS 1.0f

    static inline float reach_border_thickness(float dpi_scale)
    {
        return reach_line_thickness(REACH_BORDER_THICKNESS * (dpi_scale > 0.0f ? dpi_scale : 1.0f));
    }

    static inline reach_rect_f32 reach_border_content_rect(float dpi_scale, reach_rect_f32 bounds)
    {
        float inset = reach_border_thickness(dpi_scale);
        inset = inset > 0.0f ? inset : 0.0f;
        float width = bounds.width > 0.0f ? bounds.width : 0.0f;
        float height = bounds.height > 0.0f ? bounds.height : 0.0f;
        float horizontal = inset < width * 0.5f ? inset : width * 0.5f;
        float vertical = inset < height * 0.5f ? inset : height * 0.5f;
        bounds.x += horizontal;
        bounds.y += vertical;
        bounds.width = width - horizontal * 2.0f;
        bounds.height = height - vertical * 2.0f;
        return bounds;
    }

#ifdef __cplusplus
}
#endif

#endif
