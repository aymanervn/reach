#ifndef REACH_FEATURES_COMMON_DISPLAY_ENVIRONMENT_H
#define REACH_FEATURES_COMMON_DISPLAY_ENVIRONMENT_H

#include <stddef.h>
#include <stdint.h>
#include <math.h>

#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_DISPLAY_MAX_MONITORS 32

    typedef struct reach_display_environment
    {
        reach_rect_f32 primary_bounds;
        reach_rect_f32 monitors[REACH_DISPLAY_MAX_MONITORS];
        size_t monitor_count;
        uintptr_t desktop_window;
        int32_t icon_size_px;
        float dpi_scale;
    } reach_display_environment;

    static inline reach_rect_f32
    reach_display_environment_union_bounds(const reach_display_environment *display)
    {
        if (display == 0 || display->monitor_count == 0)
        {
            reach_rect_f32 empty = {0};
            return display != 0 ? display->primary_bounds : empty;
        }

        reach_rect_f32 bounds = display->monitors[0];
        for (size_t index = 1; index < display->monitor_count; ++index)
        {
            const reach_rect_f32 monitor = display->monitors[index];
            const float right = fmaxf(bounds.x + bounds.width, monitor.x + monitor.width);
            const float bottom = fmaxf(bounds.y + bounds.height, monitor.y + monitor.height);
            bounds.x = fminf(bounds.x, monitor.x);
            bounds.y = fminf(bounds.y, monitor.y);
            bounds.width = right - bounds.x;
            bounds.height = bottom - bounds.y;
        }
        return bounds;
    }

#ifdef __cplusplus
}
#endif

#endif
