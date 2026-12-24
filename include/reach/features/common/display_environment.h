#ifndef REACH_FEATURES_COMMON_DISPLAY_ENVIRONMENT_H
#define REACH_FEATURES_COMMON_DISPLAY_ENVIRONMENT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_DISPLAY_MAX_MONITORS 32
#define REACH_DESKTOP_LAYER_MAX 4

    typedef struct reach_desktop_layer
    {
        uintptr_t window;
        reach_rect_f32 bounds;
    } reach_desktop_layer;

    typedef struct reach_display_environment
    {
        reach_rect_f32 primary_bounds;
        reach_rect_f32 monitors[REACH_DISPLAY_MAX_MONITORS];
        size_t monitor_count;
        uintptr_t desktop_window;
        int32_t icon_size_px;
        float dpi_scale;
    } reach_display_environment;

#ifdef __cplusplus
}
#endif

#endif
