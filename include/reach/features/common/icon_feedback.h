#ifndef REACH_FEATURES_COMMON_ICON_FEEDBACK_H
#define REACH_FEATURES_COMMON_ICON_FEEDBACK_H

#include <stdint.h>

#include "reach/core/render_commands.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_push_icon_press_feedback_motion(reach_render_command_buffer *commands,
                                                       uint64_t id, reach_rect_f32 rect,
                                                       float radius, uint64_t icon_id,
                                                       reach_color color,
                                                       const reach_motion *opacity,
                                                       const reach_render_group *placement);

    static inline float reach_icon_box_corner_radius(float icon_box_size)
    {
        const float radius = icon_box_size * 0.28f;
        return radius < 14.0f ? radius : 14.0f;
    }

#ifdef __cplusplus
}
#endif

#endif
