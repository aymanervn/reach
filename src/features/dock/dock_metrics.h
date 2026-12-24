#ifndef REACH_FEATURES_DOCK_METRICS_H
#define REACH_FEATURES_DOCK_METRICS_H

#include "reach/core/render_commands.h"

struct reach_dock_metrics
{
    float running_indicator_size;
    float running_indicator_gap;
    float running_indicator_bottom_inset;
    float running_indicator_alpha;
    float attention_badge_size;
    float attention_badge_overhang;
    float attention_hop_height_ratio;
    int32_t attention_bounce_count;
    int32_t attention_bounce_cycles;
    float attention_bounce_heights[3];
    float trigger_glyph_scale;

    float resize_edge_height_ratio;
    float separator_height_ratio;
    float corner_radius_ratio;
    float icon_box_height_ratio;

    double hover_reveal_delay_seconds;
    double resize_edge_dwell_seconds;
    double attention_hold_linger_seconds;
    double attention_hidden_hop_delay_seconds;
    double attention_bounce_seconds;
    double attention_bounce_rest_seconds;
    reach_motion_spec attention_hop_settle;
};

static constexpr reach_dock_metrics reach_dock_make_metrics()
{
    reach_dock_metrics metrics = {};

    metrics.running_indicator_size = 5.0f;
    metrics.running_indicator_gap = 4.0f;
    metrics.running_indicator_bottom_inset = 2.0f;
    metrics.running_indicator_alpha = 1.0f;
    metrics.attention_badge_size = 11.0f;
    metrics.attention_badge_overhang = 2.0f;
    metrics.attention_hop_height_ratio = 0.5f;
    metrics.attention_bounce_count = 3;
    metrics.attention_bounce_heights[0] = 1.0f;
    metrics.attention_bounce_heights[1] = 0.55f;
    metrics.attention_bounce_heights[2] = 0.3f;
    metrics.attention_bounce_cycles = 3;
    metrics.trigger_glyph_scale = 0.9f;

    metrics.resize_edge_height_ratio = 6.0f / 64.0f;
    metrics.separator_height_ratio = 1.15f;
    metrics.corner_radius_ratio = 0.355f;
    metrics.icon_box_height_ratio = 0.60f;

    metrics.hover_reveal_delay_seconds = 0.2;
    metrics.resize_edge_dwell_seconds = 0.2;
    metrics.attention_hold_linger_seconds = 1.0;
    metrics.attention_hidden_hop_delay_seconds = 0.1;
    metrics.attention_bounce_seconds = 0.45;
    metrics.attention_bounce_rest_seconds = 0.2;
    metrics.attention_hop_settle.easing = REACH_EASING_SPRING;
    metrics.attention_hop_settle.response_seconds = 0.25f;
    metrics.attention_hop_settle.damping = 1.0f;

    return metrics;
}

static constexpr reach_dock_metrics reach_dock_metrics_values = reach_dock_make_metrics();

static inline float reach_dock_corner_radius(float dock_height)
{
    return dock_height * reach_dock_metrics_values.corner_radius_ratio;
}

static inline float reach_dock_icon_box_size(float dock_height)
{
    return dock_height * reach_dock_metrics_values.icon_box_height_ratio;
}

#endif
