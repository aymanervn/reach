#ifndef REACH_FEATURES_TOP_BAR_METRICS_H
#define REACH_FEATURES_TOP_BAR_METRICS_H

#include "reach/core/config.h"
#include "reach/core/render_commands.h"
#include "reach/core/typography.h"

static constexpr float reach_bar_pill_padding = 10.0f;

static constexpr float reach_bar_edge_inset(reach_config_top_bar_style style)
{
    return style == REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT ? 0.0f : 8.0f;
}

static constexpr int32_t reach_bar_has_border(reach_config_top_bar_style style)
{
    return style != REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT;
}

typedef enum reach_top_bar_background_style
{
    REACH_TOP_BAR_BACKGROUND_SPLIT = 0,
    REACH_TOP_BAR_BACKGROUND_UNIFIED = 1,
    REACH_TOP_BAR_BACKGROUND_TRANSPARENT = 2
} reach_top_bar_background_style;

typedef enum reach_top_bar_chip_background
{
    REACH_TOP_BAR_CHIP_FILL = 0,
    REACH_TOP_BAR_CHIP_SURFACE = 1
} reach_top_bar_chip_background;

struct reach_top_bar_style_profile
{
    float height;
    float screen_gap;
    float app_clearance;
    float edge_inset;
    reach_top_bar_background_style background;
    int32_t border;
    reach_top_bar_chip_background chip_background;
};

static constexpr float reach_top_bar_content_height_dp = 34.5f;

static constexpr reach_top_bar_style_profile
reach_top_bar_style_profile_for(reach_config_top_bar_style style)
{
    switch (style)
    {
    case REACH_CONFIG_TOP_BAR_STYLE_UNIFIED:
        return {reach_top_bar_content_height_dp,
                6.0f,
                6.0f,
                reach_bar_edge_inset(style),
                REACH_TOP_BAR_BACKGROUND_UNIFIED,
                reach_bar_has_border(style),
                REACH_TOP_BAR_CHIP_FILL};
    case REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT:
        return {28.0f,
                0.0f,
                0.0f,
                reach_bar_edge_inset(style),
                REACH_TOP_BAR_BACKGROUND_TRANSPARENT,
                reach_bar_has_border(style),
                REACH_TOP_BAR_CHIP_SURFACE};
    case REACH_CONFIG_TOP_BAR_STYLE_SPLIT:
    default:
        return {reach_top_bar_content_height_dp,
                6.0f,
                6.0f,
                reach_bar_edge_inset(style),
                REACH_TOP_BAR_BACKGROUND_SPLIT,
                reach_bar_has_border(style),
                REACH_TOP_BAR_CHIP_FILL};
    }
}

struct reach_top_bar_metrics
{
    float pill_gap;
    float pill_padding;
    float section_gap;

    float glyph_advance_ratio;

    float clock_gap;
    float clock_time_text_size;
    int32_t clock_time_text_weight;
    float clock_date_text_size;
    int32_t clock_date_text_weight;

    float now_playing_collapsed_width;
    float now_playing_collapsed_glyph_scale;

    float current_app_icon_scale;
    float workspace_gap;
    float workspace_squircle_scale;
    float workspace_squircle_radius_ratio;
    float workspace_press_scale;

    float tray_icon_scale;
    float tray_icon_gap;
    float tray_overflow_glyph_scale;
    float tray_background_padding;
    float tray_background_scale;

    float bar_button_scale;
    float bar_button_glyph_scale;
    float quick_settings_padding;
    float quick_settings_content_gap;
    float network_name_text_size;
    int32_t network_name_text_weight;
    float network_name_max_width;
    float volume_text_size;
    int32_t volume_text_weight;
    float language_padding;
    float language_text_size;
    int32_t language_text_weight;

    float stats_label_gap;
    float stats_gap;
    float stats_group_gap;
    float stats_text_size;
    int32_t stats_text_weight;

    float reach_icon_padding;
    float reach_icon_size;
    double bluetooth_absence_grace_seconds;
    double now_playing_collapse_delay_seconds;

    float tray_slot_size_ratio;
    float battery_width;
    float battery_transparent_width;
    float battery_transparent_height;
    float battery_transparent_text_size;
    float battery_low_percent;
};

static constexpr reach_top_bar_metrics reach_top_bar_make_metrics()
{
    reach_top_bar_metrics metrics = {};

    metrics.pill_gap = 6.0f;
    metrics.pill_padding = reach_bar_pill_padding;
    metrics.section_gap = 12.0f;

    metrics.glyph_advance_ratio = 0.62f;

    metrics.clock_gap = 9.0f;
    metrics.clock_time_text_size = REACH_TEXT_SIZE_MEDIUM;
    metrics.clock_time_text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    metrics.clock_date_text_size = REACH_TEXT_SIZE_MEDIUM;
    metrics.clock_date_text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;

    metrics.now_playing_collapsed_width = 44.0f;
    metrics.now_playing_collapsed_glyph_scale = 0.46f;

    metrics.current_app_icon_scale = 0.55f;
    metrics.workspace_gap = 6.0f;
    metrics.workspace_squircle_scale = 0.74f;
    metrics.workspace_squircle_radius_ratio = 0.28f;
    metrics.workspace_press_scale = 0.85f;

    metrics.tray_icon_scale = 0.52f;
    metrics.tray_icon_gap = 7.0f;
    metrics.tray_overflow_glyph_scale = 0.46f;
    metrics.tray_background_padding = 7.0f;
    metrics.tray_background_scale = 0.72f;

    metrics.bar_button_scale = 0.62f;
    metrics.bar_button_glyph_scale = 0.62f;
    metrics.quick_settings_padding = 8.0f;
    metrics.quick_settings_content_gap = 6.0f;
    metrics.network_name_text_size = REACH_TEXT_SIZE_SMALL;
    metrics.network_name_text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    metrics.network_name_max_width = 96.0f;
    metrics.volume_text_size = REACH_TEXT_SIZE_SMALL;
    metrics.volume_text_weight = REACH_TEXT_WEIGHT_BOLD;
    metrics.language_padding = 6.0f;
    metrics.language_text_size = REACH_TEXT_SIZE_SMALL;
    metrics.language_text_weight = REACH_TEXT_WEIGHT_BOLD;

    metrics.stats_label_gap = 4.0f;
    metrics.stats_gap = 8.0f;
    metrics.stats_group_gap = 12.0f;
    metrics.stats_text_size = REACH_TEXT_SIZE_SMALL;
    metrics.stats_text_weight = REACH_TEXT_WEIGHT_BOLD;

    metrics.reach_icon_padding = 6.0f;
    metrics.reach_icon_size = 20.0f;
    metrics.bluetooth_absence_grace_seconds = 2.0;
    metrics.now_playing_collapse_delay_seconds = 0.3;

    metrics.tray_slot_size_ratio = 0.605f;
    metrics.battery_width = 46.0f;
    metrics.battery_transparent_width = 40.0f;
    metrics.battery_transparent_height = 17.0f;
    metrics.battery_transparent_text_size = REACH_TEXT_SIZE_XSMALL;
    metrics.battery_low_percent = 15.0f;

    return metrics;
}

static constexpr reach_top_bar_metrics reach_top_bar_metrics_values = reach_top_bar_make_metrics();

#endif
