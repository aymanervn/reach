#ifndef REACH_FEATURES_TOP_BAR_METRICS_H
#define REACH_FEATURES_TOP_BAR_METRICS_H

#include "reach/core/config.h"
#include "reach/core/metrics.h"
#include "reach/core/render_commands.h"
#include "reach/core/typography.h"

typedef enum reach_top_bar_background_style
{
    REACH_TOP_BAR_BACKGROUND_SPLIT = 0,
    REACH_TOP_BAR_BACKGROUND_UNIFIED = 1,
    REACH_TOP_BAR_BACKGROUND_TRANSPARENT = 2
} reach_top_bar_background_style;

struct reach_top_bar_style_profile
{
    float height;
    float screen_gap;
    float app_clearance;
    float edge_inset;
    float scrim_height;
    reach_top_bar_background_style background;
    int32_t border;
    int32_t glass;
    int32_t text_shadow;
};

static constexpr reach_top_bar_style_profile
reach_top_bar_style_profile_for(reach_config_top_bar_style style)
{
    switch (style)
    {
    case REACH_CONFIG_TOP_BAR_STYLE_UNIFIED:
        return {32.0f, 2.0f, 2.0f, REACH_SHELL_EDGE_INSET, 0.0f, REACH_TOP_BAR_BACKGROUND_UNIFIED,
                1,     1,    0};
    case REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT:
        return {28.0f,
                0.0f,
                0.0f,
                8.0f,
                REACH_TOP_BAR_TRANSPARENT_SCRIM_HEIGHT,
                REACH_TOP_BAR_BACKGROUND_TRANSPARENT,
                0,
                0,
                1};
    case REACH_CONFIG_TOP_BAR_STYLE_SPLIT:
    default:
        return {32.0f, 2.0f, 2.0f, REACH_SHELL_EDGE_INSET, 0.0f, REACH_TOP_BAR_BACKGROUND_SPLIT,
                1,     1,    0};
    }
}

static_assert(
    reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_SPLIT).screen_gap +
            reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_SPLIT).height +
            reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_SPLIT).app_clearance <=
        REACH_TOP_BAR_MAX_RESERVED_HEIGHT,
    "top bar max reserved height must cover split profile");
static_assert(
    reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_UNIFIED).screen_gap +
            reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_UNIFIED).height +
            reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_UNIFIED).app_clearance <=
        REACH_TOP_BAR_MAX_RESERVED_HEIGHT,
    "top bar max reserved height must cover unified profile");

struct reach_top_bar_metrics
{
    float glyph_advance_ratio;
    float text_size;

    float pill_padding;
    float group_gap;
    float group_margin;
    float divider_extent;

    float reach_icon_size;
    float power_button_padding;

    float clock_gap;
    int32_t clock_time_text_weight;
    int32_t clock_date_text_weight;

    float now_playing_height;
    float now_playing_icon_size;
    float now_playing_gap;
    float now_playing_pill_padding;
    float now_playing_controls_size;
    float now_playing_controls_gap;
    double now_playing_collapse_delay_seconds;

    float workspace_pill_width;
    float workspace_pill_height;
    float workspace_icon_size;
    float workspace_dot_size;
    float workspace_press_scale;

    float tray_icon_size;
    float tray_icon_gap;
    float tray_overflow_glyph_scale;
    float tray_popup_slot_size;

    float stats_label_gap;
    float stats_value_width;
    int32_t stats_label_text_weight;
    int32_t stats_text_weight;

    float network_icon_size;
    float bluetooth_icon_size;
    float quick_settings_height;
    float quick_settings_padding;
    float quick_settings_gap;
    float quick_settings_margin_left;
    float quick_settings_margin_right;
    int32_t network_name_text_weight;
    float network_name_max_width;
    int32_t volume_text_weight;

    float language_padding;
    int32_t language_text_weight;

    double bluetooth_absence_grace_seconds;

    float battery_width;
    float battery_height;
    float battery_background_margin;
    float battery_low_percent;

    float notifications_icon_size;
    float notifications_padding;
    float notification_dot_size;
};

static constexpr reach_top_bar_metrics reach_top_bar_make_metrics()
{
    reach_top_bar_metrics metrics = {};

    metrics.glyph_advance_ratio = 0.62f;
    metrics.text_size = REACH_TEXT_SIZE_SMALL;

    metrics.pill_padding = 10.0f;
    metrics.group_gap = 13.0f;
    metrics.group_margin = 6.0f;
    metrics.divider_extent = 11.0f;

    metrics.reach_icon_size = 18.0f;
    metrics.power_button_padding = 4.0f;

    metrics.clock_gap = 8.0f;
    metrics.clock_time_text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
    metrics.clock_date_text_weight = REACH_TEXT_WEIGHT_NORMAL;

    metrics.now_playing_height = 22.0f;
    metrics.now_playing_icon_size = 11.0f;
    metrics.now_playing_gap = 6.0f;
    metrics.now_playing_pill_padding = 6.0f;
    metrics.now_playing_controls_size = 11.0f;
    metrics.now_playing_controls_gap = 11.0f;
    metrics.now_playing_collapse_delay_seconds = 0.3;

    metrics.workspace_pill_width = 26.0f;
    metrics.workspace_pill_height = 14.0f;
    metrics.workspace_icon_size = 14.0f;
    metrics.workspace_dot_size = 6.0f;
    metrics.workspace_press_scale = 0.85f;

    metrics.tray_icon_size = 14.0f;
    metrics.tray_icon_gap = 10.0f;
    metrics.tray_overflow_glyph_scale = 0.72f;
    metrics.tray_popup_slot_size = 20.0f;

    metrics.stats_label_gap = 3.0f;
    metrics.stats_value_width = 24.0f;
    metrics.stats_label_text_weight = REACH_TEXT_WEIGHT_NORMAL;
    metrics.stats_text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;

    metrics.network_icon_size = 11.0f;
    metrics.bluetooth_icon_size = 13.0f;
    metrics.quick_settings_height = 22.0f;
    metrics.quick_settings_padding = 8.0f;
    metrics.quick_settings_gap = 6.0f;
    metrics.quick_settings_margin_left = 5.0f;
    metrics.quick_settings_margin_right = 4.0f;
    metrics.network_name_text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
    metrics.network_name_max_width = 76.0f;
    metrics.volume_text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;

    metrics.language_padding = 5.0f;
    metrics.language_text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;

    metrics.bluetooth_absence_grace_seconds = 2.0;

    metrics.battery_width = 42.0f;
    metrics.battery_height = 20.0f;
    metrics.battery_background_margin = 2.0f;
    metrics.battery_low_percent = 15.0f;

    metrics.notifications_icon_size = 11.0f;
    metrics.notifications_padding = 4.0f;
    metrics.notification_dot_size = 6.0f;

    return metrics;
}

static constexpr reach_top_bar_metrics reach_top_bar_metrics_values = reach_top_bar_make_metrics();

#endif
