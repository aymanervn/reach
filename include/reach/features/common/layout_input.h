#ifndef REACH_FEATURES_COMMON_LAYOUT_INPUT_H
#define REACH_FEATURES_COMMON_LAYOUT_INPUT_H

#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_ui_layout_input
    {
        reach_rect_f32 monitor_bounds;
        reach_rect_f32 work_area;
        float dpi_scale;
        float border_thickness;
    } reach_ui_layout_input;

#ifdef __cplusplus
}
#endif

#endif
