#ifndef REACH_FEATURES_STAGE_COMMON_H
#define REACH_FEATURES_STAGE_COMMON_H

#include "stage_internal.h"

#include "reach/core/theme.h"
#include "reach/features/common/page_track.h"
#include "reach/features/common/reorder.h"
#include "reach/features/common/presentation.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/selection_pill.h"
#include "reach/support/motion.h"

#include <math.h>
#include "reach/core/motion_presets.h"

#define REACH_STAGE_PRESENCE_MIN_SCALE 0.88f
#define REACH_STAGE_TILE_MARGIN 4.0f
#define REACH_STAGE_DESKTOP_BLUR_DP 24.0f
#define REACH_STAGE_WORKSPACE_BAR_STRIP_HEIGHT 36.0f
#define REACH_STAGE_WORKSPACE_BAR_EXPANDED_HEIGHT 112.0f
#define REACH_STAGE_WORKSPACE_BAR_PADDING 12.0f
#define REACH_STAGE_WORKSPACE_BAR_COLLAPSED_PADDING 12.0f
#define REACH_STAGE_WORKSPACE_CARD_WIDTH 120.0f
#define REACH_STAGE_WORKSPACE_CARD_ASPECT (9.0f / 16.0f)
#define REACH_STAGE_WORKSPACE_BAR_GAP 12.0f
#define REACH_STAGE_WORKSPACE_COLLAPSED_BUTTON_WIDTH 32.0f
#define REACH_STAGE_WORKSPACE_COLLAPSED_BUTTON_HEIGHT 28.0f
#define REACH_STAGE_WORKSPACE_COLLAPSED_GAP 6.0f
#define REACH_STAGE_WORKSPACE_COLLAPSED_PLUS_SIZE 24.0f
#define REACH_STAGE_WORKSPACE_CLOSE_SIZE 20.0f
#define REACH_STAGE_WORKSPACE_CLOSE_INSET 4.0f
#define REACH_STAGE_WORKSPACE_ICON_SIZE 18.0f
#define REACH_STAGE_WORKSPACE_ICON_COLUMNS 3
#define REACH_STAGE_WORKSPACE_MAX_ICONS 6
#define REACH_STAGE_WORKSPACE_HOVER_TOLERANCE 6.0f
#define REACH_STAGE_WORKSPACE_TRIGGER_PADDING 24.0f
#define REACH_STAGE_DRAG_SIZE_RATIO 0.95f
#define REACH_STAGE_DRAG_MAX_WIDTH 520.0f
#define REACH_STAGE_DRAG_MAX_HEIGHT 340.0f
#define REACH_STAGE_DRAG_WORKSPACE_FIT 0.78f
#define REACH_STAGE_DRAG_DISTANCE_RATIO 0.75f
#define REACH_STAGE_DROP_DURATION_FACTOR 0.6f

static inline float reach_stage_animation_seconds_default(void)
{
    return REACH_PAGE_ANIMATION_SECONDS;
}

static inline reach_motion_spec reach_stage_presentation_spec(float animation_seconds, float factor)
{
    reach_motion_spec spec = reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH);
    float seconds =
        animation_seconds > 0.0f ? animation_seconds : reach_stage_animation_seconds_default();
    return reach_motion_spec_scaled(spec, reach_page_motion_scale(seconds * factor));
}

enum
{
    REACH_STAGE_ANIMATION_PROGRESS = 0,
    REACH_STAGE_ANIMATION_REFLOW,
    REACH_STAGE_ANIMATION_DEPARTURE,
    REACH_STAGE_ANIMATION_RETARGET,
    REACH_STAGE_ANIMATION_PAGE,
    REACH_STAGE_ANIMATION_COUNT
};

struct reach_stage_tile_motion;

struct reach_stage
{
    reach_motion motions[REACH_STAGE_ANIMATION_COUNT];
    double sampled_seconds;
    reach_stage_state state;
    reach_motion close_hover;
    reach_selection_pill hover_pill;
    reach_motion hover_pill_opacity;
    double hover_pill_fade_at;
    reach_feature_transition notice;
    int32_t has_departed_notice;
    float departed_notice_offset;
    reach_pressable pressable;
    size_t pressable_generation;
    int32_t hover_armed;
    int32_t has_hover_anchor;
    reach_point_f32 hover_anchor;

    reach_motion workspace_bar_expand;
    int32_t workspace_bar_expanded;
    int32_t workspace_bar_hovered;
    size_t workspace_hover_index;
    int32_t workspace_add_hovered;
    size_t workspace_close_hover_index;
    reach_rect_f32 workspace_bar_rect;
    reach_rect_f32 workspace_bar_expanded_rect;
    float workspace_safe_left;
    float workspace_safe_right;
    reach_rect_f32 workspace_cards[REACH_MAX_WORKSPACES];
    reach_reorder_slide workspace_card_centers[REACH_MAX_WORKSPACES];
    reach_reorder_slide workspace_card_widths[REACH_MAX_WORKSPACES];
    reach_reorder_drag workspace_drag;
    reach_workspace_id workspace_feedback_ids[REACH_MAX_WORKSPACES];
    reach_motion workspace_highlight[REACH_MAX_WORKSPACES];
    reach_motion workspace_close_highlight[REACH_MAX_WORKSPACES];
    size_t workspace_feedback_count;
    reach_motion workspace_add_highlight;
    reach_rect_f32 workspace_close_buttons[REACH_MAX_WORKSPACES];
    reach_workspace_id workspace_ids[REACH_MAX_WORKSPACES];
    size_t workspace_count;
    size_t active_workspace_index;
    reach_rect_f32 workspace_add_button;

    reach_draggable tile_drag;
    size_t dragged_tile_index;
    uintptr_t dragged_window;
    reach_point_f32 drag_cursor;
    reach_point_f32 drag_anchor;
    reach_point_f32 drag_size;
    reach_motion drag_scale;
    size_t drag_drop_workspace_index;
    int32_t drag_drop_add;

    reach_window_tracking *windows;
    reach_icon_service *icons;
    reach_display_environment display;
    reach_stage_routes routes;
    int32_t desktop_hidden;
    int32_t workspace_icons_dirty;

    std::vector<reach_stage_tile_motion> prepared_motions;
    size_t prepared_motion_count;
    int32_t frame_prepared;
    double prepared_seconds;

    int32_t compositor_sampled;
    double compositor_event_seconds;
};

struct reach_stage_tile_motion
{
    reach_rect_motion rect;
    reach_motion alpha;
    reach_motion presence;
    uint32_t tracks;
};

int32_t reach_stage_tile_motion_at(const reach_stage *stage, size_t index, double now,
                                   reach_stage_tile_motion *out);
double reach_stage_motion_event_seconds(const reach_stage *stage, double now);
void reach_stage_sample_at(reach_stage *stage, double now);
void reach_stage_prepare_frame(reach_stage *stage, double now);
int32_t reach_stage_hover_pill_moving(const reach_stage *stage);
void reach_stage_sync_compositor(reach_stage *stage);
void reach_stage_update_hover_pill(reach_stage *stage, double now);
void reach_stage_update_workspace_highlights(reach_stage *stage, double now);
void reach_stage_prepare_surface(reach_stage *stage, float dpi_scale,
                                 const reach_text_measure_port *text_measure);

static inline int32_t reach_stage_tile_paged(const reach_stage_tile *tile)
{
    return !tile->every_workspace;
}

static inline int32_t reach_stage_tile_fading(const reach_stage_tile *tile)
{
    return tile->departing && tile->page_offset == 0.0f;
}

static inline int32_t reach_stage_rect_within(reach_rect_f32 a, reach_rect_f32 b, float tolerance)
{
    return fabsf(a.x - b.x) <= tolerance && fabsf(a.y - b.y) <= tolerance &&
           fabsf(a.width - b.width) <= tolerance && fabsf(a.height - b.height) <= tolerance;
}

reach_rect_f32 reach_stage_interpolate_rect(reach_rect_f32 from, reach_rect_f32 to, float factor);
reach_rect_f32 reach_stage_offscreen_rect(const reach_stage_state *state, reach_rect_f32 rect);
void reach_stage_rebuild_layout(reach_stage *stage);
void reach_stage_layout_workspace_bar(reach_stage *stage);

static inline float reach_stage_dpi_scale(const reach_stage *stage)
{
    return stage != nullptr && stage->state.dpi_scale > 0.0f ? stage->state.dpi_scale : 1.0f;
}

static inline int32_t reach_stage_can_add_workspace(const reach_stage *stage)
{
    return stage != nullptr && stage->workspace_count < REACH_MAX_WORKSPACES;
}

static inline reach_rect_f32
reach_stage_workspace_collapsed_indicator_rect(const reach_stage *stage, size_t index, float scale)
{
    reach_rect_f32 empty = {};
    if (stage == nullptr || index >= stage->workspace_count)
        return empty;
    float width = REACH_STAGE_WORKSPACE_COLLAPSED_BUTTON_WIDTH * scale;
    float height = REACH_STAGE_WORKSPACE_COLLAPSED_BUTTON_HEIGHT * scale;
    float gap = REACH_STAGE_WORKSPACE_COLLAPSED_GAP * scale;
    float total = (float)stage->workspace_count * width +
                  (float)(stage->workspace_count > 1 ? stage->workspace_count - 1 : 0) * gap;
    float start_x = stage->workspace_bar_rect.x + (stage->workspace_bar_rect.width - total) * 0.5f;
    if (stage->workspace_safe_right > stage->workspace_safe_left)
    {
        float padding = REACH_STAGE_WORKSPACE_BAR_COLLAPSED_PADDING * scale;
        float right_span = reach_stage_can_add_workspace(stage)
                               ? padding + REACH_STAGE_WORKSPACE_COLLAPSED_PLUS_SIZE * scale + gap
                               : padding;
        float min_x = stage->workspace_safe_left + padding;
        float max_x = stage->workspace_safe_right - right_span - total;
        if (max_x < min_x)
        {
            max_x = min_x;
        }
        if (start_x > max_x)
        {
            start_x = max_x;
        }
        if (start_x < min_x)
        {
            start_x = min_x;
        }
    }
    reach_rect_f32 rect = {};
    rect.x = start_x + (float)index * (width + gap);
    rect.y = stage->workspace_bar_rect.y + (stage->workspace_bar_rect.height - height) * 0.5f;
    rect.width = width;
    rect.height = height;
    return rect;
}

static inline reach_rect_f32 reach_stage_workspace_collapsed_plus_rect(const reach_stage *stage,
                                                                       float scale)
{
    reach_rect_f32 empty = {};
    if (!reach_stage_can_add_workspace(stage))
        return empty;
    float plus = REACH_STAGE_WORKSPACE_COLLAPSED_PLUS_SIZE * scale;
    float padding = REACH_STAGE_WORKSPACE_BAR_COLLAPSED_PADDING * scale;
    reach_rect_f32 bar = stage->workspace_bar_rect;
    reach_rect_f32 rect = {};
    rect.x = stage->workspace_add_button.width > 0.0f ? stage->workspace_add_button.x
                                                      : bar.x + bar.width - padding - plus;
    rect.y = bar.y + (bar.height - plus) * 0.5f;
    rect.width = plus;
    rect.height = plus;
    return rect;
}

static inline float reach_stage_workspace_bar_line_y(const reach_stage *stage, float expand)
{
    float collapsed_bottom = stage->workspace_bar_rect.y + stage->workspace_bar_rect.height;
    float expanded_bottom =
        stage->workspace_bar_expanded_rect.y + stage->workspace_bar_expanded_rect.height;
    return collapsed_bottom + (expanded_bottom - collapsed_bottom) * expand;
}

static inline double reach_stage_workspace_bar_deadline(const reach_stage *stage)
{
    double deadline = fmax(reach_motion_deadline(&stage->workspace_bar_expand),
                           reach_motion_deadline(&stage->workspace_drag.snap));
    deadline = fmax(deadline, reach_motion_deadline(&stage->workspace_add_highlight));
    deadline = fmax(deadline, reach_motion_deadline(&stage->drag_scale));
    for (size_t index = 0; index < stage->workspace_feedback_count; ++index)
    {
        deadline = fmax(deadline, reach_motion_deadline(&stage->workspace_highlight[index]));
        deadline = fmax(deadline, reach_motion_deadline(&stage->workspace_close_highlight[index]));
    }
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        deadline =
            fmax(deadline, reach_motion_deadline(&stage->workspace_card_centers[index].offset));
        deadline =
            fmax(deadline, reach_motion_deadline(&stage->workspace_card_widths[index].offset));
    }
    return deadline;
}

static inline size_t reach_stage_dragged_workspace_index(const reach_stage *stage)
{
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        if (reach_reorder_drag_holds(&stage->workspace_drag, stage->workspace_ids[index]))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static inline reach_rect_f32 reach_stage_workspace_card_rect_at(const reach_stage *stage,
                                                                size_t index, double now)
{
    reach_rect_f32 card = stage->workspace_cards[index];
    if (card.width <= 0.0f || card.height <= 0.0f)
    {
        return card;
    }
    uint64_t key = stage->workspace_ids[index];
    float rest_center = card.x + card.width * 0.5f;
    reach_motion center_offset = reach_reorder_offset(&stage->workspace_card_centers[index],
                                                      &stage->workspace_drag, key, rest_center);
    reach_motion width_offset =
        reach_reorder_offset(&stage->workspace_card_widths[index], nullptr, key, card.width);
    float width = fmaxf(0.0f, card.width + reach_motion_value_at(&width_offset, now));
    float center = rest_center + reach_motion_value_at(&center_offset, now);
    return {center - width * 0.5f, card.y, width, card.height};
}

static inline reach_rect_f32 reach_stage_workspace_close_rect_at(const reach_stage *stage,
                                                                 size_t index, double now)
{
    reach_rect_f32 close = stage->workspace_close_buttons[index];
    if (close.width <= 0.0f || close.height <= 0.0f)
    {
        return close;
    }
    reach_rect_f32 rest = stage->workspace_cards[index];
    reach_rect_f32 live = reach_stage_workspace_card_rect_at(stage, index, now);
    close.x = live.x + (close.x - rest.x);
    close.y = live.y + (close.y - rest.y);
    return close;
}

static inline int32_t reach_stage_tile_dropping(const reach_stage_tile *tile)
{
    return tile->departing && tile->dropping;
}

static inline void reach_stage_reset_tile_drag(reach_stage *stage)
{
    if (stage == nullptr)
        return;
    reach_draggable_init(&stage->tile_drag);
    for (size_t index = 0; index < stage->state.tile_count; ++index)
        stage->state.tiles[index].dragged = 0;
    stage->drag_size = {};
    reach_motion_set(&stage->drag_scale, 0.0f);
    stage->dragged_tile_index = SIZE_MAX;
    stage->dragged_window = 0;
    stage->drag_cursor = {};
    stage->drag_anchor = {};
    stage->drag_drop_workspace_index = SIZE_MAX;
    stage->drag_drop_add = 0;
}

static inline void reach_stage_reset_hover_arm(reach_stage *stage)
{
    if (stage == nullptr)
        return;
    stage->hover_pill_fade_at = 0.0;
    stage->hover_armed = 0;
    stage->has_hover_anchor = 0;
    stage->hover_anchor = {};
}

static inline void reach_stage_track_to(reach_stage *stage, size_t track, float target,
                                        reach_motion_spec spec)
{
    reach_motion_animate_spec_to_at(&stage->motions[track], target, spec,
                                    reach_motion_now_seconds());
}

static inline void reach_stage_track_start(reach_stage *stage, size_t track, float from, float to,
                                           reach_motion_spec spec)
{
    reach_motion_set(&stage->motions[track], from);
    reach_stage_track_to(stage, track, to, spec);
}

static inline int32_t reach_stage_track_active(const reach_stage *stage, size_t track)
{
    return reach_motion_active_at(&stage->motions[track], stage->sampled_seconds);
}

static inline float reach_stage_track_value(const reach_stage *stage, size_t track)
{
    return reach_motion_value_at(&stage->motions[track], stage->sampled_seconds);
}

static inline int32_t reach_stage_tracks_active(const reach_stage *stage)
{
    for (size_t track = 0; track < REACH_STAGE_ANIMATION_COUNT; ++track)
        if (reach_stage_track_active(stage, track))
            return 1;
    return 0;
}
void reach_stage_apply_progress(reach_stage *stage);
void reach_stage_start_reflow(reach_stage *stage);
void reach_stage_begin_tile_drag(reach_stage *stage, size_t index, reach_point_f32 point);
void reach_stage_update_tile_drag_scale(reach_stage *stage, reach_point_f32 point, double now);
void reach_stage_end_tile_drag(reach_stage *stage);
reach_rect_f32 reach_stage_drag_rect_at(const reach_stage *stage, double now);
void reach_stage_settle_reflow(reach_stage *stage);
void reach_stage_depart_tile(reach_stage *stage, size_t index);
#define REACH_STAGE_NAME_PILL_MAX_WIDTH 260.0f
#define REACH_STAGE_NAME_PILL_MARGIN 8.0f

static inline reach_rect_f32 reach_stage_pill_container_bounds(const reach_stage_state *state)
{
    if (state == nullptr)
    {
        return {};
    }
    return state->available_bounds.width > 0.0f ? state->available_bounds : state->bounds;
}

static inline float reach_stage_tile_pill_offset_x(const reach_stage_state *state,
                                                   const reach_stage_tile *tile, float pill_width,
                                                   float scale)
{
    float offset = -0.5f * pill_width;
    reach_rect_f32 container = reach_stage_pill_container_bounds(state);
    if (container.width <= 0.0f || tile == nullptr)
    {
        return offset;
    }
    float margin = REACH_STAGE_NAME_PILL_MARGIN * scale;
    float min_x = container.x + margin;
    float max_x = container.x + container.width - margin - pill_width;
    if (max_x < min_x)
    {
        max_x = min_x;
    }
    float target_x = tile->target_rect.x + (tile->target_rect.width - pill_width) * 0.5f;
    if (target_x < min_x)
    {
        offset += min_x - target_x;
    }
    else if (target_x > max_x)
    {
        offset += max_x - target_x;
    }
    return offset;
}

float reach_stage_tile_pill_width(const reach_stage_tile *tile, float container_width,
                                  float dpi_scale, const reach_text_measure_port *measure);

#endif
