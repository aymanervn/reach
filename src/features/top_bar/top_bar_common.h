#ifndef REACH_FEATURES_TOP_BAR_COMMON_H
#define REACH_FEATURES_TOP_BAR_COMMON_H

#include "reach/features/common/reorder.h"
#include "top_bar_internal.h"

#include "top_bar_metrics.h"
#include "top_bar_now_playing.h"
#include "top_bar_tray.h"
#include "top_bar_window_push.h"

#include <vector>

#define REACH_TOP_BAR_STATS_SLOT_COUNT 4

enum reach_top_bar_animation_id
{
    REACH_TOP_BAR_ANIM_Y = 0,
    REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH,
    REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH,
    REACH_TOP_BAR_ANIM_TRAY_WIDTH,
    REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH,
    REACH_TOP_BAR_ANIM_COUNT
};

struct reach_top_bar_gpu_motion
{
    int32_t cpu_fallback;
    int32_t any_active;
    double deadline_seconds;

    int32_t power_clock_active;
    reach_rect_motion power_clock_pill;
    reach_rect_motion now_playing_bounds;
    float now_playing_content_width;

    int32_t current_app_active;
    reach_rect_motion current_app_pill;

    int32_t right_active;
    int32_t qs_active;
    int32_t tray_active;
    reach_rect_motion right_pill;
    reach_rect_motion tray_pill;
    reach_motion qs_left_dx;
    reach_motion tray_dx;
    reach_rect_motion qs_button_bounds;
    float qs_content_width;
};

struct reach_top_bar
{
    reach_motion motions[REACH_TOP_BAR_ANIM_COUNT];
    double sampled_seconds;
    reach_top_bar_state state;
    reach_top_bar_gpu_motion gpu;
    reach_motion shade_opacity;
    reach_motion press_feedback;
    reach_motion menu_backgrounds[REACH_TOP_BAR_CONTROL_COUNT];
    reach_motion workspace_scale[REACH_MAX_WORKSPACES];
    reach_motion workspace_openings[REACH_MAX_WORKSPACES];
    reach_reorder_slide workspace_slides[REACH_MAX_WORKSPACES];
    reach_reorder_position workspace_positions[REACH_MAX_WORKSPACES];
    size_t workspace_position_count;
    size_t pressed_workspace_slot;
    reach_top_bar_now_playing *now_playing_subfeature;
    reach_top_bar_window_push *window_push;
    reach_top_bar_tray_popup *tray_popup;
    reach_now_playing_service *now_playing;
    reach_icon_service *icons;
    reach_window_tracking *windows;
    reach_app_control *apps;
    reach_clock *clock;
    reach_input_language_service *input_language;
    reach_system_status *status;
    reach_tray_service *tray;
    reach_notification_service *notifications;
    reach_wallpaper_tone_service *wallpaper_tone;
    uint32_t wallpaper_tone_target;
    reach_top_bar_routes routes;
    std::vector<uint32_t> tray_order;
    std::vector<size_t> tray_provider_indices;
    reach_reorder_drag tray_drag;
    reach_reorder_slide tray_slides[REACH_TOP_BAR_MAX_TRAY_ICONS];
    float now_playing_target_width;
    int32_t now_playing_snap_width;
    float current_app_target_width;
    float tray_target_width;
    float quick_settings_target_width;
    reach_text_measure_port stats_measure;
    float stats_measure_scale;
    float stats_minimum[REACH_TOP_BAR_STATS_SLOT_COUNT];
    uint16_t stats_layout_text[REACH_TOP_BAR_STATS_SLOT_COUNT][16];
    float stats_advances[REACH_TOP_BAR_STATS_SLOT_COUNT];
    float stats_label_advances[REACH_TOP_BAR_STATS_SLOT_COUNT];
    reach_rect_f32 push_monitor_bounds;
    reach_rect_f32 push_shown_bounds;
    float push_hidden_clearance;
    float push_depth;
    int32_t push_can_hide;
    int32_t push_hover_revealed;
    uintptr_t push_excluded_window;
    reach_bar_trespass_cache trespass;
};

reach_top_bar_state *reach_top_bar_state_mut(reach_top_bar *top_bar);
reach_top_bar_now_playing *reach_top_bar_now_playing_subfeature(reach_top_bar *top_bar);
reach_icon_service *reach_top_bar_icons(reach_top_bar *top_bar);
reach_pressable_feedback_style reach_top_bar_pressable_feedback(reach_top_bar *top_bar);
int32_t reach_top_bar_set_open_menus(reach_top_bar *top_bar, uint32_t slots);
void reach_top_bar_reset_menu_backgrounds(reach_top_bar *top_bar);
int32_t reach_top_bar_settle_menu_backgrounds(reach_top_bar *top_bar, double now_seconds);
double reach_top_bar_menu_background_deadline(const reach_top_bar *top_bar);
void reach_top_bar_reconcile_tray_order(reach_top_bar *top_bar);
void reach_top_bar_sync_tray_items(reach_top_bar *top_bar);
size_t reach_top_bar_ordered_tray_item_count(const reach_top_bar *top_bar);
const reach_tray_item *reach_top_bar_ordered_tray_item_at(const reach_top_bar *top_bar,
                                                          size_t index);
float reach_top_bar_tray_item_current_x(const reach_top_bar *top_bar, size_t index);
size_t reach_top_bar_tray_dragged_index(const reach_top_bar *top_bar);

reach_top_bar_pointer_region reach_top_bar_hit_test(const reach_top_bar_layout *layout,
                                                    int32_t local_x, int32_t local_y);
size_t reach_top_bar_tray_icon_at(const reach_top_bar_layout *layout, int32_t local_x,
                                  int32_t local_y);
typedef struct reach_top_bar_event_result
{
    int32_t handled;
    int32_t redraw;
    int32_t relayout;
    int32_t capture;
    int32_t sync_pointer_subscriptions;
    reach_capsule_action action;
    reach_feature_control control;
} reach_top_bar_event_result;

void reach_top_bar_pointer_down(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                                reach_pointer_button button, reach_top_bar_event_result *out);
void reach_top_bar_pointer_up(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                              reach_pointer_button button, reach_top_bar_event_result *out);
void reach_top_bar_pointer_move(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                                reach_top_bar_event_result *out);
void reach_top_bar_pointer_cancel(reach_top_bar *top_bar, reach_top_bar_event_result *out);
void reach_top_bar_pointer_leave(reach_top_bar *top_bar, reach_top_bar_event_result *out);

static inline reach_rect_f32 reach_top_bar_rect(float x, float y, float width, float height)
{
    reach_rect_f32 rect = {};
    rect.x = x;
    rect.y = y;
    rect.width = width;
    rect.height = height;
    return rect;
}

static inline float reach_top_bar_text_advance(const reach_text_measure_port *measure,
                                               const uint16_t *text, float text_size,
                                               int32_t text_weight)
{
    return ceilf(reach_text_width_or_estimate(measure, text, text_size, text_weight,
                                              reach_top_bar_metrics_values.glyph_advance_ratio));
}

static inline reach_rect_f32 reach_top_bar_text_run(float left, float height, float advance)
{
    return reach_top_bar_rect(left, 0.0f, advance, height);
}

static inline int32_t reach_top_bar_now_playing_icon_size_px(float dpi_scale)
{
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    int32_t size_px =
        static_cast<int32_t>(reach_top_bar_metrics_values.now_playing_icon_size * scale + 0.5f);
    return size_px < 10 ? 10 : size_px;
}

#endif
