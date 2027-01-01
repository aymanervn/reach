#ifndef REACH_FEATURES_COMMON_POPUP_H
#define REACH_FEATURES_COMMON_POPUP_H

#include "reach/core/render_commands.h"
#include "reach/core/animated_rect.h"
#include "reach/core/theme.h"
#include "reach/features/common/presentation.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_popup_drop_direction
    {
        REACH_POPUP_DROP_UP = 0,
        REACH_POPUP_DROP_DOWN = 1,
        REACH_POPUP_DROP_RIGHT = 2,
        REACH_POPUP_DROP_LEFT = 3
    } reach_popup_drop_direction;

    typedef enum reach_popup_alignment
    {
        REACH_POPUP_ALIGN_OWNER = 0,
        REACH_POPUP_ALIGN_MONITOR_LEFT = 1,
        REACH_POPUP_ALIGN_MONITOR_RIGHT = 2
    } reach_popup_alignment;

    typedef struct reach_popup_anchor
    {
        reach_rect_f32 button;
        reach_rect_f32 monitor;
        float bar_edge_y;
        float bar_edge_x;
        float bar_height;
        int32_t direction;
        float bar_offset;
        int32_t has_bar_offset;
        int32_t alignment;
        float edge_gap;
        int32_t overflow_scrolls;
    } reach_popup_anchor;

    typedef struct reach_popup_placement
    {
        reach_rect_f32 bounds;
        float notch_anchor_x;
        int32_t notch_side;
    } reach_popup_placement;

    int32_t reach_popup_notch_side(int32_t direction);

    float reach_popup_anchored_height_limit(const reach_popup_anchor *anchor, float margin);
    float reach_popup_anchored_width_limit(const reach_popup_anchor *anchor, float margin);
    reach_popup_placement reach_popup_place(const reach_popup_anchor *anchor, float width,
                                            float height, float margin);
    reach_rect_f32 reach_popup_constrain_bounds(reach_rect_f32 bounds, reach_rect_f32 monitor,
                                                float margin);
    reach_result reach_popup_height_motion(const reach_popup_anchor *anchor, float width,
                                           const reach_motion *height, float margin,
                                           reach_rect_motion *out_bounds);
    reach_result reach_popup_width_motion(const reach_popup_anchor *anchor,
                                          const reach_motion *width, const reach_motion *height,
                                          float margin, float dpi_scale,
                                          reach_rect_motion *out_bounds,
                                          reach_motion *out_notch_center);

    typedef struct reach_popup_background_input
    {
        const reach_theme *theme;
        reach_rect_f32 bounds;
        float notch_center_x;
        int32_t notch_side;
        float dpi_scale;
        float corner_radius;
        reach_color background_color_override;
        int32_t has_background_color_override;
        int32_t hide_notch;
        reach_glass glass;
    } reach_popup_background_input;

    float reach_popup_radius(float dpi_scale);
    float reach_popup_notch_width(void);
    float reach_popup_notch_width_scaled(float dpi_scale);
    float reach_popup_notch_height(void);
    float reach_popup_notch_height_scaled(float dpi_scale);
    float reach_popup_bar_gap_scaled(float dpi_scale);
    float reach_popup_hidden_notch_bar_offset_scaled(float dpi_scale);
    float reach_popup_clamp_notch_center_scaled(float notch_center_x, float width, float dpi_scale);
    reach_result reach_popup_push_height_background(const reach_popup_background_input *input,
                                                    const reach_motion *height, uint64_t parent_id,
                                                    uint64_t first_group_id,
                                                    reach_render_command_buffer *out_commands);
    reach_result reach_popup_push_width_background(const reach_popup_background_input *input,
                                                   const reach_motion *width,
                                                   const reach_motion *height,
                                                   const reach_motion *notch_center,
                                                   uint64_t parent_id, uint64_t first_group_id,
                                                   reach_render_command_buffer *out_commands);
    reach_result reach_popup_push_background(const reach_popup_background_input *input,
                                             reach_render_command_buffer *out_commands);

#ifdef __cplusplus
}
#endif

#endif
