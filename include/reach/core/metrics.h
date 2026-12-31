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
#define REACH_SHELL_EDGE_INSET 4.0f
#define REACH_TOP_BAR_MAX_RESERVED_HEIGHT 36.0f
#define REACH_DOCK_MAX_HEIGHT 64.0f
#define REACH_DOCK_BOTTOM_MARGIN 4.0f
#define REACH_DOCK_MAX_RESERVED_HEIGHT (REACH_DOCK_MAX_HEIGHT + REACH_DOCK_BOTTOM_MARGIN * 2.0f)
#define REACH_TOP_BAR_TRANSPARENT_SCRIM_HEIGHT 42.0f
#define REACH_DESKTOP_EDGE_INSET 14.0f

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

    static inline reach_rect_f32 reach_desktop_available_rect(reach_rect_f32 monitor, float scale)
    {
        const float top = REACH_TOP_BAR_MAX_RESERVED_HEIGHT * scale;
        const float height = monitor.height - top - REACH_DOCK_MAX_RESERVED_HEIGHT * scale;
        const reach_rect_f32 available = {0.0f, top, monitor.width, height > 0.0f ? height : 0.0f};
        return available;
    }

    static inline reach_rect_f32 reach_desktop_placement_rect(reach_rect_f32 available, float scale)
    {
        const float edge = REACH_DESKTOP_EDGE_INSET * scale;
        const float width = available.width - edge - REACH_SHELL_EDGE_INSET * scale;
        const float height = available.height - 2.0f * edge;
        const reach_rect_f32 placement = {available.x + edge, available.y + edge,
                                          width > 0.0f ? width : 0.0f,
                                          height > 0.0f ? height : 0.0f};
        return placement;
    }

#ifdef __cplusplus
}
#endif

#endif
