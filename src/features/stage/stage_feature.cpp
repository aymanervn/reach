#include "stage_internal.h"

#include "stage_common.h"

#include <math.h>
#include <new>
#include "reach/core/motion_presets.h"

static void reach_stage_set_desktop_hidden(reach_stage *stage, int32_t hidden);

static void reach_stage_clear_tile_hover(reach_stage *stage)
{
    stage->state.has_hover = 0;
    if (stage->close_hover.to != 0.0f)
    {
        reach_motion_animate_spec_to_at(&stage->close_hover, 0.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                        reach_motion_now_seconds());
    }
}

static void reach_stage_reset_workspace_bar(reach_stage *stage)
{
    reach_motion_set(&stage->workspace_bar_expand, 0.0f);
    stage->workspace_bar_expanded = 0;
    stage->workspace_bar_hovered = 0;
    stage->workspace_hover_index = SIZE_MAX;
    stage->workspace_add_hovered = 0;
    stage->workspace_close_hover_index = SIZE_MAX;
    stage->workspace_bar_rect = {};
    stage->workspace_bar_expanded_rect = {};
    stage->workspace_add_button = {};
    stage->workspace_safe_left = 0.0f;
    stage->workspace_safe_right = 0.0f;
    for (size_t index = 0; index < REACH_MAX_WORKSPACES; ++index)
    {
        stage->workspace_cards[index] = {};
        stage->workspace_close_buttons[index] = {};
        stage->workspace_ids[index] = REACH_WORKSPACE_DEFAULT;
    }
    reach_reorder_slides_reset(stage->workspace_card_centers, REACH_MAX_WORKSPACES);
    reach_reorder_slides_reset(stage->workspace_card_widths, REACH_MAX_WORKSPACES);
    reach_reorder_drag_reset(&stage->workspace_drag);
    stage->workspace_feedback_count = 0;
    reach_motion_set(&stage->workspace_add_highlight, 0.0f);
    stage->workspace_count = 0;
    stage->active_workspace_index = 0;
    reach_stage_reset_tile_drag(stage);
}

static void reach_stage_reset_workspace_interaction(reach_stage *stage)
{
    stage->workspace_bar_hovered = 0;
    stage->workspace_hover_index = SIZE_MAX;
    stage->workspace_add_hovered = 0;
    stage->workspace_close_hover_index = SIZE_MAX;
    reach_reorder_drag_reset(&stage->workspace_drag);
    reach_stage_reset_tile_drag(stage);
}

reach_result reach_stage_create(reach_stage **out_stage)
{
    REACH_ASSERT(out_stage != nullptr);
    if (out_stage == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_stage = nullptr;
    reach_stage *stage = new (std::nothrow) reach_stage();
    if (stage == nullptr)
    {
        return REACH_ERROR;
    }

    stage->state.animation_seconds = reach_stage_animation_seconds_default();
    for (reach_motion &motion : stage->motions)
        reach_motion_set(&motion, 0.0f);
    reach_pressable_init(&stage->pressable);
    reach_motion_set(&stage->close_hover, 0.0f);
    reach_motion_set(&stage->hover_pill_opacity, 0.0f);
    reach_stage_reset_hover_arm(stage);
    reach_stage_reset_workspace_bar(stage);
    reach_feature_transition_init(&stage->notice, REACH_FEATURE_TRANSITION_FROM_BELOW);
    reach_feature_transition_enable_rise(&stage->notice);
    *out_stage = stage;
    return REACH_OK;
}

void reach_stage_destroy(reach_stage *stage)
{
    delete stage;
}

const reach_stage_state *reach_stage_state_ptr(const reach_stage *stage)
{
    return stage != nullptr ? &stage->state : nullptr;
}

int32_t reach_stage_is_open(const reach_stage *stage)
{
    return stage != nullptr && stage->state.open ? 1 : 0;
}

int32_t reach_stage_animation_active(const reach_stage *stage)
{
    return stage != nullptr && stage->state.open && reach_stage_tracks_active(stage) ? 1 : 0;
}

void reach_stage_set_animation_seconds(reach_stage *stage, float seconds)
{
    if (stage != nullptr && seconds > 0.0f)
    {
        stage->state.animation_seconds = seconds;
    }
}

static int32_t reach_stage_has_apps(const reach_stage_state *state)
{
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        if (!state->tiles[index].departing)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_stage_update_notice(reach_stage *stage, int32_t fresh)
{
    if (fresh)
        reach_feature_transition_reset(&stage->notice);
    reach_feature_transition_configure(&stage->notice, stage->state.dpi_scale,
                                       REACH_FEATURE_TRANSITION_FROM_BELOW);
    (void)reach_feature_transition_set_open(&stage->notice, !reach_stage_has_apps(&stage->state));
}

reach_result reach_stage_open(reach_stage *stage, reach_rect_f32 monitor_bounds, float dpi_scale,
                              const reach_stage_open_window *windows, size_t window_count)
{
    if (stage == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (window_count > 0 && windows == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (monitor_bounds.width <= 0.0f || monitor_bounds.height <= 0.0f)
    {
        return REACH_ERROR;
    }

    reach_stage_state *state = &stage->state;
    float animation_seconds = state->animation_seconds > 0.0f
                                  ? state->animation_seconds
                                  : reach_stage_animation_seconds_default();
    *state = {};
    reach_pressable_reset(&stage->pressable, nullptr);
    stage->pressable_generation = 0;
    reach_stage_reset_hover_arm(stage);
    reach_stage_reset_workspace_bar(stage);
    state->animation_seconds = animation_seconds;
    state->bounds = monitor_bounds;
    state->available_bounds = monitor_bounds;
    state->dpi_scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;

    const size_t count = window_count;
    state->tiles.resize(count);
    for (size_t index = 0; index < count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        tile->window = windows[index].window;
        tile->icon_id = windows[index].icon_id;
        tile->offscreen = windows[index].offscreen;
        tile->every_workspace = windows[index].every_workspace;
        tile->anchor = windows[index].anchor;
        tile->presence = 1.0f;
        tile->presence_from = 1.0f;
        tile->source_rect = windows[index].frame;
        tile->current_rect = windows[index].frame;
        (void)reach_copy_utf16(tile->label, 260, windows[index].label);
    }
    state->tile_count = count;
    state->tile_generation = 1;
    stage->workspace_icons_dirty = 1;

    reach_stage_set_desktop_hidden(stage, 1);
    state->open = 1;
    state->closing = 0;
    state->open_phase = REACH_STAGE_OPEN_PRESENTING;
    state->progress = 0.0f;
    state->reflow = 1.0f;
    state->departure_progress = 1.0f;

    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_PROGRESS], 0.0f);
    reach_stage_update_notice(stage, 1);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_REFLOW], 1.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_DEPARTURE], 1.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_PAGE], 0.0f);
    stage->has_departed_notice = 0;
    reach_motion_set(&stage->close_hover, 0.0f);
    reach_motion_set(&stage->hover_pill_opacity, 0.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_RETARGET], 0.0f);

    reach_stage_rebuild_layout(stage);
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        state->tiles[index].reflow_from = state->tiles[index].target_rect;
    }
    reach_stage_apply_progress(stage);
    reach_stage_prepare_frame(stage, reach_motion_now_seconds());
    return REACH_OK;
}

int32_t reach_stage_set_available_bounds(reach_stage *stage, reach_rect_f32 bounds)
{
    if (stage == nullptr || stage->state.closing || bounds.width <= 0.0f || bounds.height <= 0.0f ||
        reach_rect_equal(stage->state.available_bounds, bounds))
    {
        return 0;
    }

    reach_stage_sync_compositor(stage);
    stage->state.available_bounds = bounds;
    if (!stage->state.open)
    {
        return 1;
    }

    if (stage->state.progress <= 0.0f)
    {
        reach_stage_rebuild_layout(stage);
        for (size_t index = 0; index < stage->state.tile_count; ++index)
        {
            stage->state.tiles[index].reflow_from = stage->state.tiles[index].target_rect;
        }
        reach_stage_apply_progress(stage);
    }
    else if (reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS) &&
             !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_REFLOW))
    {
        for (size_t index = 0; index < stage->state.tile_count; ++index)
        {
            reach_stage_tile *tile = &stage->state.tiles[index];
            tile->open_from_rect = tile->current_rect;
            tile->open_from_progress = stage->state.progress;
            tile->reopening = 1;
        }
        reach_stage_rebuild_layout(stage);
        for (size_t index = 0; index < stage->state.tile_count; ++index)
        {
            stage->state.tiles[index].reflow_from = stage->state.tiles[index].target_rect;
        }
        reach_stage_apply_progress(stage);
    }
    else
    {
        reach_stage_start_reflow(stage);
    }
    reach_stage_clear_tile_hover(stage);
    reach_stage_update_hover_pill(stage, reach_motion_now_seconds());
    reach_stage_prepare_frame(stage, reach_motion_now_seconds());
    return 1;
}

int32_t reach_stage_set_side_reserved_bounds(reach_stage *stage, reach_rect_f32 left_bounds,
                                             reach_rect_f32 right_bounds)
{
    if (stage == nullptr || stage->state.closing ||
        (reach_rect_equal(stage->state.left_reserved_bounds, left_bounds) &&
         reach_rect_equal(stage->state.right_reserved_bounds, right_bounds)))
    {
        return 0;
    }

    if (stage->state.open)
    {
        reach_stage_sync_compositor(stage);
    }
    stage->state.left_reserved_bounds = left_bounds;
    stage->state.right_reserved_bounds = right_bounds;
    if (!stage->state.open)
    {
        return 1;
    }
    reach_stage_layout_workspace_bar(stage);
    reach_stage_prepare_frame(stage, reach_motion_now_seconds());
    return 1;
}

void reach_stage_start_reflow(reach_stage *stage)
{
    REACH_ASSERT(stage != nullptr);
    if (stage == nullptr)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    int32_t has_departing = 0;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        tile->reflow_from =
            reach_stage_interpolate_rect(tile->reflow_from, tile->target_rect, state->reflow);
        tile->presence_from = tile->presence;
        if (tile->departing)
        {
            has_departing |= reach_stage_tile_fading(tile);
            tile->target_rect = tile->reflow_from;
        }
    }

    reach_stage_rebuild_layout(stage);

    state->reflow = 0.0f;
    reach_stage_track_start(stage, REACH_STAGE_ANIMATION_REFLOW, 0.0f, 1.0f,
                            reach_stage_presentation_spec(state->animation_seconds, 1.0f));
    state->departure_progress = has_departing ? 0.0f : 1.0f;
    if (has_departing)
    {
        reach_stage_track_start(stage, REACH_STAGE_ANIMATION_DEPARTURE, 0.0f, 1.0f,
                                reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT));
    }
    else
    {
        reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_DEPARTURE], 1.0f);
    }
    reach_stage_apply_progress(stage);
    reach_stage_clear_tile_hover(stage);
}

void reach_stage_settle_reflow(reach_stage *stage)
{
    REACH_ASSERT(stage != nullptr);
    if (stage == nullptr)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    const int32_t page_leaving = state->closing ||
                                 reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PAGE) ||
                                 reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS);
    size_t kept = 0;
    int32_t dropped = 0;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        if (state->tiles[index].departing &&
            (!page_leaving || reach_stage_tile_fading(&state->tiles[index])))
        {
            dropped = 1;
            continue;
        }
        if (kept != index)
        {
            state->tiles[kept] = state->tiles[index];
        }
        state->tiles[kept].reflow_from = state->tiles[kept].target_rect;
        state->tiles[kept].presence_from = state->tiles[kept].presence;
        kept++;
    }

    state->tiles.resize(kept);
    state->tile_count = kept;

    if (dropped)
    {
        state->tile_generation++;
        stage->hover_pill_fade_at = 0.0;
        state->has_hover = 0;
        state->hover_index = 0;
        state->close_hover_index = 0;
        reach_motion_set(&stage->close_hover, 0.0f);
    }
    if (stage->dragged_tile_index != SIZE_MAX)
    {
        int32_t found = 0;
        for (size_t index = 0; index < state->tile_count; ++index)
        {
            if (state->tiles[index].window == stage->dragged_window)
            {
                stage->dragged_tile_index = index;
                found = 1;
                break;
            }
        }
        if (!found)
        {
            reach_stage_reset_tile_drag(stage);
        }
    }
    reach_stage_clear_tile_hover(stage);
}

static float reach_stage_drag_target_scale(const reach_stage *stage, reach_point_f32 point)
{
    if (stage == nullptr || stage->drag_size.x <= 0.0f || stage->drag_size.y <= 0.0f)
    {
        return 1.0f;
    }
    const float dpi = reach_stage_dpi_scale(stage);
    float card_w = stage->workspace_cards[0].width;
    float card_h = stage->workspace_cards[0].height;
    if (card_w <= 0.0f || card_h <= 0.0f)
    {
        card_w = REACH_STAGE_WORKSPACE_CARD_WIDTH * dpi;
        card_h = card_w * REACH_STAGE_WORKSPACE_CARD_ASPECT;
    }
    const float fit_x = (card_w * REACH_STAGE_DRAG_WORKSPACE_FIT) / stage->drag_size.x;
    const float fit_y = (card_h * REACH_STAGE_DRAG_WORKSPACE_FIT) / stage->drag_size.y;
    const float min_scale = fminf(1.0f, fminf(fit_x, fit_y));

    reach_rect_f32 area = stage->workspace_bar_expanded_rect.height > 0.0f
                              ? stage->workspace_bar_expanded_rect
                              : stage->workspace_bar_rect;
    const float bar_bottom = area.y + area.height;
    const float canvas_bottom = stage->state.bounds.y + stage->state.bounds.height;
    const float span = fmaxf(1.0f, (canvas_bottom - bar_bottom) * REACH_STAGE_DRAG_DISTANCE_RATIO);
    float t = (point.y - bar_bottom) / span;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float smooth = t * t * (3.0f - 2.0f * t);
    const float factor = 0.5f * t + 0.5f * smooth;
    return min_scale + (1.0f - min_scale) * factor;
}

void reach_stage_update_tile_drag_scale(reach_stage *stage, reach_point_f32 point, double now)
{
    if (stage == nullptr || stage->drag_size.x <= 0.0f || stage->drag_size.y <= 0.0f)
    {
        return;
    }
    const float target = reach_stage_drag_target_scale(stage, point);
    if (fabsf(stage->drag_scale.to - target) > 0.001f)
    {
        reach_motion_animate_spec_to_at(&stage->drag_scale, target,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
    }
}

reach_rect_f32 reach_stage_drag_rect_at(const reach_stage *stage, double now)
{
    const reach_stage_tile *tile = stage->dragged_tile_index < stage->state.tile_count
                                       ? &stage->state.tiles[stage->dragged_tile_index]
                                       : nullptr;
    if (tile == nullptr || tile->current_rect.width <= 0.0f || stage->drag_size.x <= 0.0f ||
        stage->drag_size.y <= 0.0f)
        return {};
    const float scale = reach_motion_value_at(&stage->drag_scale, now);
    const float width = stage->drag_size.x * scale;
    const float height = stage->drag_size.y * scale;
    const float x = stage->drag_cursor.x - stage->drag_anchor.x * width;
    const float y = stage->drag_cursor.y - stage->drag_anchor.y * height;
    return {x, y, width, height};
}

void reach_stage_begin_tile_drag(reach_stage *stage, size_t index, reach_point_f32 point)
{
    reach_stage_state *state = &stage->state;
    if (index >= state->tile_count)
        return;
    reach_stage_tile *tile = &state->tiles[index];
    if (tile->current_rect.width <= 0.0f || tile->current_rect.height <= 0.0f)
        return;
    stage->dragged_tile_index = index;
    stage->dragged_window = tile->window;
    stage->drag_cursor = point;
    stage->drag_anchor = {(point.x - tile->current_rect.x) / tile->current_rect.width,
                          (point.y - tile->current_rect.y) / tile->current_rect.height};
    const float scale = state->dpi_scale > 0.0f ? state->dpi_scale : 1.0f;
    const float fit_w = (REACH_STAGE_DRAG_MAX_WIDTH * scale) / tile->current_rect.width;
    const float fit_h = (REACH_STAGE_DRAG_MAX_HEIGHT * scale) / tile->current_rect.height;
    const float max_fit = fminf(REACH_STAGE_DRAG_SIZE_RATIO, fminf(fit_w, fit_h));
    const float width = tile->current_rect.width * max_fit;
    const float height = tile->current_rect.height * max_fit;
    stage->drag_size = {width, height};
    const float start_scale = width > 0.0f ? tile->current_rect.width / width : 1.0f;
    const double now = reach_motion_now_seconds();
    reach_motion_set(&stage->drag_scale, start_scale);
    const float target_scale = reach_stage_drag_target_scale(stage, point);
    reach_motion_animate_spec_to_at(&stage->drag_scale, target_scale,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
    if (tile->departing)
        return;
    tile->dragged = 1;
    reach_stage_start_reflow(stage);
}

void reach_stage_end_tile_drag(reach_stage *stage)
{
    reach_stage_state *state = &stage->state;
    const size_t index = stage->dragged_tile_index;
    const int32_t held = index < state->tile_count && state->tiles[index].dragged;
    const reach_rect_f32 dropped = reach_stage_drag_rect_at(stage, reach_motion_now_seconds());
    reach_rect_f32 drop_slot = {};
    if (stage->drag_drop_workspace_index < stage->workspace_count)
        drop_slot = stage->workspace_cards[stage->drag_drop_workspace_index];
    else if (stage->drag_drop_add)
        drop_slot = stage->workspace_add_button;
    reach_stage_reset_tile_drag(stage);
    if (!held)
        return;
    reach_stage_tile *tile = &state->tiles[index];
    if (!state->open || state->closing || dropped.width <= 0.0f)
    {
        reach_stage_rebuild_layout(stage);
        return;
    }
    if (!tile->departing)
    {
        tile->target_rect = dropped;
        tile->reflow_from = dropped;
    }
    reach_stage_start_reflow(stage);
    if (!tile->departing || drop_slot.width <= 0.0f || drop_slot.height <= 0.0f)
        return;
    const float fit =
        fminf(1.0f, fminf(drop_slot.width / dropped.width, drop_slot.height / dropped.height));
    const float width = dropped.width * fit;
    const float height = dropped.height * fit;
    tile->dropping = 1;
    tile->reflow_from = dropped;
    tile->target_rect = {drop_slot.x + (drop_slot.width - width) * 0.5f,
                         drop_slot.y + (drop_slot.height - height) * 0.5f, width, height};
    const reach_motion_spec drop_spec =
        reach_stage_presentation_spec(state->animation_seconds, REACH_STAGE_DROP_DURATION_FACTOR);
    reach_stage_track_start(stage, REACH_STAGE_ANIMATION_REFLOW, 0.0f, 1.0f, drop_spec);
    reach_stage_track_start(stage, REACH_STAGE_ANIMATION_DEPARTURE, 0.0f, 1.0f, drop_spec);
    reach_stage_apply_progress(stage);
}

void reach_stage_depart_tile(reach_stage *stage, size_t index)
{
    if (stage == nullptr || index >= stage->state.tile_count)
    {
        return;
    }

    reach_stage_tile *tile = &stage->state.tiles[index];
    if (tile->departing)
    {
        return;
    }

    tile->departing = 1;
    stage->hover_pill_fade_at = 0.0;
    stage->state.has_hover = 0;
    reach_stage_start_reflow(stage);
    reach_stage_update_notice(stage, 0);
}

static reach_rect_f32 reach_stage_close_destination(const reach_stage_state *state,
                                                    const reach_stage_tile *tile,
                                                    reach_rect_f32 offscreen_rect)
{
    return tile->offscreen ? reach_stage_offscreen_rect(state, offscreen_rect) : tile->source_rect;
}

static void reach_stage_drive_presentation(reach_stage *stage, float target)
{
    reach_stage_track_to(stage, REACH_STAGE_ANIMATION_PROGRESS, target,
                         reach_stage_presentation_spec(stage->state.animation_seconds, 1.0f));
}

static void reach_stage_set_desktop_hidden(reach_stage *stage, int32_t hidden)
{
    if (stage->desktop_hidden == hidden)
        return;
    stage->desktop_hidden = hidden;
    if (stage->routes.desktop_hidden != nullptr)
        stage->routes.desktop_hidden(stage->routes.user, hidden);
}

void reach_stage_set_routes(reach_stage *stage, const reach_stage_routes *routes)
{
    if (stage != nullptr)
        stage->routes = routes != nullptr ? *routes : reach_stage_routes{};
}

void reach_stage_begin_close(reach_stage *stage)
{
    if (stage == nullptr || !stage->state.open || stage->state.closing)
    {
        return;
    }

    reach_stage_set_desktop_hidden(stage, 0);
    stage->state.closing = 1;
    stage->state.close_phase = REACH_STAGE_CLOSE_MOVING;
    stage->state.close_aligned_committed = 0;
    stage->state.retarget_progress = 0.0f;
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_RETARGET], 0.0f);
    for (size_t index = 0; index < stage->state.tile_count; ++index)
    {
        reach_stage_tile *tile = &stage->state.tiles[index];
        tile->close_from_rect = tile->current_rect;
        tile->close_destination_rect =
            reach_stage_close_destination(&stage->state, tile, tile->close_from_rect);
        if (tile->departing && !reach_stage_tile_fading(tile))
        {
            tile->close_destination_rect = tile->target_rect;
            tile->close_destination_rect.x += tile->page_offset;
        }
        tile->close_from_progress = stage->state.progress;
        tile->close_retargeting = 0;
    }
    reach_pressable_reset(&stage->pressable, nullptr);
    stage->pressable_generation = 0;
    reach_stage_reset_hover_arm(stage);
    stage->state.has_hover = 0;
    reach_stage_reset_workspace_interaction(stage);
    double close_now = reach_motion_now_seconds();
    reach_motion_animate_spec_to_at(&stage->close_hover, 0.0f,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                    close_now);
    if (stage->state.progress > 0.0f ||
        reach_motion_active_at(&stage->motions[REACH_STAGE_ANIMATION_PROGRESS], close_now))
    {
        reach_stage_drive_presentation(stage, 0.0f);
    }
    reach_stage_update_hover_pill(stage, close_now);
    reach_stage_update_workspace_highlights(stage, close_now);
    reach_stage_prepare_frame(stage, close_now);
}

static int32_t reach_stage_reopen(reach_stage *stage, const reach_stage_open_window *windows,
                                  size_t window_count)
{
    reach_stage_state *state = &stage->state;
    if (state->close_phase >= REACH_STAGE_CLOSE_TRANSPARENT)
    {
        reach_stage_force_close(stage);
        return reach_stage_open(stage, stage->display.primary_bounds, stage->display.dpi_scale,
                                windows, window_count) == REACH_OK;
    }

    const int32_t resume = state->open_phase == REACH_STAGE_OPEN_MOVING;
    reach_stage_set_desktop_hidden(stage, 1);
    state->closing = 0;
    state->open_phase = resume ? REACH_STAGE_OPEN_MOVING : REACH_STAGE_OPEN_PRESENTING;
    state->close_phase = REACH_STAGE_CLOSE_NONE;
    state->close_aligned_committed = 0;
    state->close_handoff_pending = 0;
    state->retarget_progress = 0.0f;
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_RETARGET], 0.0f);
    reach_stage_reset_hover_arm(stage);
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        tile->open_from_rect = tile->current_rect;
        tile->open_from_progress = state->progress;
        tile->reopening = 1;
        tile->close_retargeting = 0;
    }
    if (resume)
    {
        reach_stage_drive_presentation(stage, 1.0f);
    }
    (void)reach_stage_update_windows(stage, windows, window_count);
    reach_stage_apply_progress(stage);
    reach_stage_prepare_frame(stage, reach_motion_now_seconds());
    return 1;
}

void reach_stage_force_close(reach_stage *stage)
{
    if (stage == nullptr)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    float animation_seconds = state->animation_seconds;
    *state = {};
    reach_pressable_reset(&stage->pressable, nullptr);
    stage->pressable_generation = 0;
    reach_stage_reset_workspace_bar(stage);
    state->animation_seconds = animation_seconds;
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_PROGRESS], 0.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_REFLOW], 0.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_DEPARTURE], 0.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_PAGE], 0.0f);
    stage->has_departed_notice = 0;
    reach_motion_set(&stage->close_hover, 0.0f);
    reach_motion_set(&stage->hover_pill_opacity, 0.0f);
    reach_motion_set(&stage->motions[REACH_STAGE_ANIMATION_RETARGET], 0.0f);
    reach_feature_transition_reset(&stage->notice);
    reach_stage_reset_hover_arm(stage);
    std::vector<reach_stage_tile_motion>().swap(stage->prepared_motions);
    stage->prepared_motion_count = 0;
    stage->frame_prepared = 0;
    stage->compositor_sampled = 0;
    stage->compositor_event_seconds = 0.0;
    stage->workspace_icons_dirty = 0;
    reach_stage_set_desktop_hidden(stage, 0);
}

static int32_t reach_stage_update_closing_windows(reach_stage *stage,
                                                  const reach_stage_open_window *windows,
                                                  size_t window_count)
{
    reach_stage_state *state = &stage->state;
    int32_t changed = 0;
    int32_t restart_retarget = 0;
    int32_t presentation_changed = 0;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        const reach_stage_open_window *source = nullptr;
        for (size_t candidate = 0; candidate < window_count; ++candidate)
        {
            if (windows[candidate].window == tile->window)
            {
                source = &windows[candidate];
                break;
            }
        }
        if (source == nullptr)
        {
            continue;
        }

        int32_t frame_changed = !reach_rect_equal(tile->source_rect, source->frame);
        int32_t offscreen_changed = tile->offscreen != source->offscreen;
        if (frame_changed)
        {
            tile->source_rect = source->frame;
            changed = 1;
        }
        if (offscreen_changed)
        {
            tile->offscreen = source->offscreen;
            presentation_changed = 1;
            changed = 1;
        }
        reach_rect_f32 destination = tile->source_rect;
        if (tile->offscreen)
        {
            destination = offscreen_changed ? reach_stage_offscreen_rect(state, tile->current_rect)
                                            : tile->close_destination_rect;
        }
        if (!reach_rect_equal(tile->close_destination_rect, destination))
        {
            float progress = state->progress;
            tile->close_from_rect = tile->current_rect;
            tile->close_from_progress = progress;
            tile->close_destination_rect = destination;
            if (progress <= 0.0f || tile->close_retargeting)
            {
                tile->close_retargeting = 1;
                restart_retarget = 1;
            }
        }
        if (tile->icon_id != source->icon_id)
        {
            tile->icon_id = source->icon_id;
            presentation_changed = 1;
            changed = 1;
        }
    }

    if (restart_retarget)
    {
        for (size_t index = 0; index < state->tile_count; ++index)
        {
            reach_stage_tile *tile = &state->tiles[index];
            if (tile->close_retargeting)
            {
                tile->close_from_rect = tile->current_rect;
            }
        }
        state->close_phase = REACH_STAGE_CLOSE_MOVING;
        state->close_aligned_committed = 0;
        state->retarget_progress = 1.0f;
        reach_stage_track_start(stage, REACH_STAGE_ANIMATION_RETARGET, 1.0f, 0.0f,
                                reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT));
    }
    else if (presentation_changed && state->close_phase == REACH_STAGE_CLOSE_ALIGNED)
    {
        state->close_aligned_committed = 0;
    }
    return changed;
}

int32_t reach_stage_update_windows(reach_stage *stage, const reach_stage_open_window *windows,
                                   size_t window_count)
{
    if (stage == nullptr || !stage->state.open)
    {
        return 0;
    }
    if (window_count > 0 && windows == nullptr)
    {
        return 0;
    }
    if (stage->state.closing)
    {
        return reach_stage_update_closing_windows(stage, windows, window_count);
    }

    reach_stage_state *state = &stage->state;
    std::vector<uint8_t> matched(window_count);
    int32_t changed = 0;
    int32_t tiles_changed = 0;

    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        const reach_stage_open_window *source = nullptr;
        for (size_t candidate = 0; candidate < window_count; ++candidate)
        {
            if (!matched[candidate] && windows[candidate].window == tile->window)
            {
                matched[candidate] = 1;
                source = &windows[candidate];
                break;
            }
        }

        if (source == nullptr)
        {
            tiles_changed |= !tile->departing;
            tile->departing = 1;
            continue;
        }
        if (tile->departing)
        {
            tile->departing = 0;
            tile->dropping = 0;
            tiles_changed = 1;
        }
        tile->page_offset = 0.0f;
        tile->every_workspace = source->every_workspace;

        if (source->offscreen != tile->offscreen)
        {
            tile->offscreen = source->offscreen;
            changed = 1;
        }
        if (source->icon_id != tile->icon_id)
        {
            tile->icon_id = source->icon_id;
            changed = 1;
        }
    }

    for (size_t candidate = 0; candidate < window_count; ++candidate)
    {
        if (matched[candidate])
        {
            continue;
        }

        reach_stage_tile *tile = &state->tiles.emplace_back();
        tile->window = windows[candidate].window;
        tile->icon_id = windows[candidate].icon_id;
        tile->offscreen = windows[candidate].offscreen;
        tile->every_workspace = windows[candidate].every_workspace;
        tile->anchor = windows[candidate].anchor;
        tile->source_rect = windows[candidate].frame;
        tile->target_rect = windows[candidate].frame;
        tile->reflow_from = windows[candidate].frame;
        tile->current_rect = windows[candidate].frame;
        (void)reach_copy_utf16(tile->label, 260, windows[candidate].label);
        state->tile_count++;
        tiles_changed = 1;
    }

    if (tiles_changed)
    {
        stage->workspace_icons_dirty = 1;
        state->tile_generation++;
        reach_stage_start_reflow(stage);
        reach_stage_update_notice(stage, 0);
        reach_stage_update_hover_pill(stage, reach_motion_now_seconds());
        reach_stage_prepare_frame(stage, reach_motion_now_seconds());
        return 1;
    }

    if (changed)
    {
        reach_stage_prepare_frame(stage, reach_motion_now_seconds());
    }
    return changed;
}

void reach_stage_refresh_tile_frames(reach_stage *stage, const reach_stage_open_window *windows,
                                     size_t window_count)
{
    if (stage == nullptr || !stage->state.open)
    {
        return;
    }
    if (window_count > 0 && windows == nullptr)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        if (tile->departing)
        {
            continue;
        }

        for (size_t candidate = 0; candidate < window_count; ++candidate)
        {
            if (windows[candidate].window == tile->window)
            {
                tile->source_rect = windows[candidate].frame;
                break;
            }
        }
    }
}

static void reach_stage_capsule_reset(void *capsule)
{
    reach_stage_force_close(static_cast<reach_stage *>(capsule));
}

static void reach_stage_begin_reveal(reach_stage *stage)
{
    stage->state.close_phase = REACH_STAGE_CLOSE_TRANSPARENT;
}

static void reach_stage_capsule_presentation_committed(void *capsule, reach_result result,
                                                       reach_feature_tick_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (stage->state.open && !stage->state.closing &&
        stage->state.open_phase != REACH_STAGE_OPEN_MOVING)
    {
        if (result != REACH_OK)
        {
            reach_stage_force_close(stage);
        }
        else if (stage->state.open_phase == REACH_STAGE_OPEN_PRESENTING)
        {
            stage->state.open_phase = REACH_STAGE_OPEN_RAISED;
        }
        else
        {
            stage->state.open_phase = REACH_STAGE_OPEN_MOVING;
            reach_stage_track_start(
                stage, REACH_STAGE_ANIMATION_PROGRESS, 0.0f, 1.0f,
                reach_stage_presentation_spec(stage->state.animation_seconds, 1.0f));
        }
        reach_stage_prepare_frame(stage, reach_motion_now_seconds());
        out->redraw = 1;
        out->request_update = 1;
        return;
    }
    if (result != REACH_OK && stage->state.closing &&
        stage->state.close_phase < REACH_STAGE_CLOSE_TRANSPARENT)
    {
        stage->state.close_failed = 1;
        reach_stage_begin_reveal(stage);
    }
    else if (stage->state.close_phase == REACH_STAGE_CLOSE_ALIGNED)
    {
        stage->state.close_aligned_committed = 1;
        if (!stage->state.close_handoff_pending)
        {
            reach_stage_begin_reveal(stage);
        }
    }
    else if (stage->state.close_phase == REACH_STAGE_CLOSE_TRANSPARENT)
    {
        stage->state.close_phase = REACH_STAGE_CLOSE_FINISHED;
    }
    out->redraw = 1;
    out->request_update = 1;
}

static void reach_stage_capsule_set_close_handoff_pending(void *capsule, int32_t pending,
                                                          reach_feature_tick_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (stage == nullptr)
    {
        return;
    }
    stage->state.close_handoff_pending = pending ? 1 : 0;
    if (!stage->state.close_handoff_pending && stage->state.closing &&
        stage->state.close_phase == REACH_STAGE_CLOSE_ALIGNED &&
        stage->state.close_aligned_committed)
    {
        reach_stage_begin_reveal(stage);
    }
    if (out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
}

static const size_t reach_stage_spring_tracks[] = {
    REACH_STAGE_ANIMATION_PROGRESS, REACH_STAGE_ANIMATION_REFLOW, REACH_STAGE_ANIMATION_PAGE};

static void reach_stage_sample_tracks(reach_stage *stage)
{
    reach_stage_state *state = &stage->state;
    state->progress = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_PROGRESS);
    state->reflow = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_REFLOW);
    state->departure_progress = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_DEPARTURE);
    state->page_slide = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_PAGE);
    state->retarget_progress = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_RETARGET);
}

void reach_stage_sample_at(reach_stage *stage, double now)
{
    stage->sampled_seconds = now;
    reach_stage_sample_tracks(stage);
    reach_stage_apply_progress(stage);
}

void reach_stage_sync_compositor(reach_stage *stage)
{
    if (stage != nullptr && stage->state.open)
        reach_stage_sample_at(stage, reach_motion_now_seconds());
}

static void reach_stage_capsule_tick(void *capsule, double delta_seconds,
                                     reach_feature_tick_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (stage == nullptr || !stage->state.open)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    if (state->close_phase == REACH_STAGE_CLOSE_FINISHED)
    {
        reach_stage_force_close(stage);
        out->redraw = 1;
        out->request_update = 1;
        return;
    }
    if (reach_feature_transition_tick(&stage->notice, delta_seconds))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    int32_t was_active = reach_stage_tracks_active(stage) ||
                         stage->sampled_seconds < reach_stage_workspace_bar_deadline(stage);
    if (!was_active && !state->closing)
    {
        double tick_now = reach_motion_now_seconds();
        if (stage->hover_pill_fade_at > 0.0 && tick_now >= stage->hover_pill_fade_at)
        {
            out->redraw = 1;
        }
        reach_stage_update_hover_pill(stage, tick_now);
        reach_stage_update_workspace_highlights(stage, tick_now);
        reach_stage_prepare_frame(stage, tick_now);
        return;
    }

    int32_t springs_active[REACH_STAGE_ANIMATION_COUNT] = {};
    for (size_t track : reach_stage_spring_tracks)
        springs_active[track] = reach_stage_track_active(stage, track);
    int32_t retarget_was_active = reach_stage_track_active(stage, REACH_STAGE_ANIMATION_RETARGET);

    stage->sampled_seconds = reach_motion_now_seconds();
    reach_stage_sample_tracks(stage);
    reach_stage_apply_progress(stage);

    if (retarget_was_active && !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_RETARGET))
    {
        for (size_t index = 0; index < state->tile_count; ++index)
        {
            state->tiles[index].close_retargeting = 0;
        }
    }

    int32_t spring_ended = 0;
    for (size_t track : reach_stage_spring_tracks)
        spring_ended |= springs_active[track] && !reach_stage_track_active(stage, track);
    if (!reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PAGE))
        stage->has_departed_notice = 0;
    if (spring_ended && !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_REFLOW))
    {
        reach_stage_settle_reflow(stage);
    }

    if (state->close_phase == REACH_STAGE_CLOSE_MOVING &&
        !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS) &&
        !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_RETARGET))
    {
        state->close_phase = REACH_STAGE_CLOSE_ALIGNED;
        state->close_aligned_committed = 0;
    }

    reach_stage_update_hover_pill(stage, stage->sampled_seconds);
    reach_stage_update_workspace_highlights(stage, stage->sampled_seconds);
    reach_stage_prepare_frame(stage, stage->sampled_seconds);

    if (out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
}

static int32_t reach_stage_is_closing(const reach_stage *stage)
{
    return stage != nullptr && stage->state.open && stage->state.closing ? 1 : 0;
}

static int32_t reach_stage_capsule_is_open(const void *capsule)
{
    const reach_stage *stage = static_cast<const reach_stage *>(capsule);
    return reach_stage_is_open(stage) && !reach_stage_is_closing(stage);
}

static int32_t reach_stage_capsule_presentation_visible(const void *capsule)
{
    return reach_stage_is_open(static_cast<const reach_stage *>(capsule));
}

static void reach_stage_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    if (enabled)
    {
        reach_stage_force_close(static_cast<reach_stage *>(capsule));
    }
}

static int32_t reach_stage_capsule_needs_frame(const void *capsule)
{
    const reach_stage *stage = static_cast<const reach_stage *>(capsule);
    if (stage == nullptr || !stage->state.open)
    {
        return 0;
    }
    int32_t compositor = !stage->compositor_sampled;
    if (!compositor && (reach_stage_animation_active(stage) ||
                        stage->sampled_seconds < reach_stage_workspace_bar_deadline(stage)))
    {
        return 1;
    }
    if (!compositor &&
        (reach_stage_hover_pill_moving(stage) || reach_feature_transition_active(&stage->notice) ||
         reach_motion_active(&stage->notice.rise)))
    {
        return 1;
    }
    if (reach_feature_transition_needs_update(&stage->notice))
    {
        return 1;
    }
    return (stage->state.close_phase == REACH_STAGE_CLOSE_MOVING &&
            (!compositor || stage->compositor_event_seconds <= 0.0)) ||
                   (stage->state.close_phase == REACH_STAGE_CLOSE_ALIGNED &&
                    !stage->state.close_aligned_committed) ||
                   stage->state.close_phase == REACH_STAGE_CLOSE_TRANSPARENT ||
                   stage->state.close_phase == REACH_STAGE_CLOSE_FINISHED ||
                   (stage->state.open && !stage->state.closing &&
                    stage->state.open_phase != REACH_STAGE_OPEN_MOVING)
               ? 1
               : 0;
}

static int32_t reach_stage_capsule_wants_pointer_move(const void *capsule)
{
    return reach_stage_is_open(static_cast<const reach_stage *>(capsule));
}

static int32_t reach_stage_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_stage *stage = static_cast<const reach_stage *>(capsule);
    return stage != nullptr && (reach_pressable_tracking(&stage->pressable) ||
                                reach_draggable_tracking(&stage->tile_drag) ||
                                reach_draggable_tracking(&stage->workspace_drag.gesture));
}

static reach_rect_f32 reach_stage_canvas(const reach_stage *stage)
{
    return stage->state.open && stage->display.monitor_count > 0
               ? reach_display_environment_union_bounds(&stage->display)
               : stage->state.bounds;
}

static size_t reach_stage_capsule_input_regions(const void *capsule, reach_rect_f32 *regions,
                                                size_t capacity)
{
    const reach_stage *stage = static_cast<const reach_stage *>(capsule);
    if (stage == nullptr || !stage->state.open || regions == nullptr || capacity == 0)
        return 0;
    const reach_rect_f32 canvas = reach_stage_canvas(stage);
    const bool transitioning = stage->state.open_phase != REACH_STAGE_OPEN_MOVING ||
                               stage->state.closing ||
                               reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS);
    regions[0] = transitioning ? canvas : stage->state.bounds;
    regions[0].x -= canvas.x;
    regions[0].y -= canvas.y;
    return 1;
}

static void reach_stage_capsule_surface_geometry(const void *capsule,
                                                 reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_stage *stage = static_cast<const reach_stage *>(capsule);
    if (stage != nullptr)
    {
        out->visible_bounds = reach_stage_canvas(stage);
        const reach_stage_state &state = stage->state;
        const bool preparing =
            state.open && !state.closing && state.open_phase != REACH_STAGE_OPEN_MOVING;
        out->raise_desktop = state.open && state.close_phase < REACH_STAGE_CLOSE_TRANSPARENT &&
                             state.open_phase != REACH_STAGE_OPEN_PRESENTING;
        if (preparing ||
            (state.close_phase == REACH_STAGE_CLOSE_ALIGNED && !state.close_aligned_committed) ||
            state.close_phase == REACH_STAGE_CLOSE_TRANSPARENT)
        {
            out->presentation_sync = REACH_FEATURE_PRESENTATION_SYNC_AFTER_LAYOUT;
        }
        if (stage->state.open && !stage->compositor_sampled)
            out->deadline_seconds = stage->compositor_event_seconds;
        const double hover_fade = stage->hover_pill_fade_at;
        if (stage->state.open && hover_fade > 0.0 &&
            (out->deadline_seconds <= 0.0 || hover_fade < out->deadline_seconds))
            out->deadline_seconds = hover_fade;
        double notice = stage->notice.completion_seconds;
        if (stage->state.open && notice > 0.0 &&
            (out->deadline_seconds <= 0.0 || notice < out->deadline_seconds))
            out->deadline_seconds = notice;
    }
}

void reach_stage_handle_pointer(void *capsule, const reach_pointer_event *event,
                                reach_capsule_pointer_result *out);
void reach_stage_handle_event(void *capsule, const reach_ui_event *event,
                              reach_capsule_event_result *out);

void reach_stage_attach_services(reach_stage *stage, reach_window_tracking *windows,
                                 reach_icon_service *icons)
{
    if (stage != nullptr)
    {
        stage->windows = windows;
        stage->icons = icons;
    }
}

void reach_stage_set_display(reach_stage *stage, const reach_display_environment *display)
{
    if (stage != nullptr && display != nullptr)
    {
        stage->display = *display;
        stage->workspace_icons_dirty = 1;
    }
}

static reach_point_f32 reach_stage_monitor_anchor(const reach_stage *stage, reach_rect_f32 frame)
{
    reach_point_f32 center = {frame.x + frame.width * 0.5f, frame.y + frame.height * 0.5f};
    if (stage->display.monitor_count == 0)
    {
        return {0.5f, 0.5f};
    }

    size_t match = 0;
    for (size_t index = 0; index < stage->display.monitor_count; ++index)
    {
        reach_rect_f32 bounds = stage->display.monitors[index];
        if (center.x >= bounds.x && center.x < bounds.x + bounds.width && center.y >= bounds.y &&
            center.y < bounds.y + bounds.height)
        {
            match = index;
            break;
        }
    }

    reach_rect_f32 matched = stage->display.monitors[match];
    if (matched.width <= 0.0f || matched.height <= 0.0f)
    {
        return {0.5f, 0.5f};
    }
    float x = (center.x - matched.x) / matched.width;
    float y = (center.y - matched.y) / matched.height;
    return {x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x), y < 0.0f ? 0.0f : (y > 1.0f ? 1.0f : y)};
}

static size_t reach_stage_collect_windows(reach_stage *stage, reach_stage_open_window *out_windows,
                                          size_t capacity)
{
    if (stage == nullptr || out_windows == nullptr || capacity == 0)
    {
        return 0;
    }

    const reach_window_snapshot *windows = reach_window_tracking_windows(stage->windows);
    size_t window_count = reach_window_tracking_window_count(stage->windows);
    if (windows == nullptr)
    {
        return 0;
    }

    size_t collected = 0;
    for (size_t index = 0; index < window_count && collected < capacity; ++index)
    {
        const reach_window_snapshot *snapshot = &windows[index];
        if (!snapshot->visible || snapshot->id == 0 ||
            snapshot->id == stage->display.desktop_window)
        {
            continue;
        }
        if (!reach_window_tracking_window_in_active_workspace(stage->windows, snapshot))
        {
            continue;
        }

        reach_rect_f32 frame = {};
        if (reach_window_tracking_window_frame_bounds(stage->windows, snapshot->id, &frame) !=
                REACH_OK ||
            frame.width <= 0.0f || frame.height <= 0.0f)
        {
            continue;
        }

        reach_stage_open_window *entry = &out_windows[collected];
        *entry = {};
        entry->window = snapshot->id;
        entry->label = snapshot->title;
        entry->every_workspace = reach_window_tracking_window_on_every_workspace(snapshot);
        entry->offscreen = snapshot->minimized || snapshot->behind_desktop ? 1 : 0;
        entry->frame = frame;
        entry->anchor = reach_stage_monitor_anchor(stage, frame);
        entry->icon_id = reach_icon_service_get(stage->icons, snapshot->window_icon_ref,
                                                stage->display.icon_size_px);
        if (!entry->icon_id)
            entry->icon_id = reach_icon_service_get(stage->icons, snapshot->icon_ref,
                                                    stage->display.icon_size_px);
        collected++;
    }

    return collected;
}

int32_t reach_stage_set_open(reach_stage *stage, int32_t open)
{
    if (stage == nullptr)
    {
        return 0;
    }

    reach_stage_sync_compositor(stage);
    std::vector<reach_stage_open_window> collected(
        reach_window_tracking_window_count(stage->windows));
    auto *windows = collected.data();
    const size_t count = reach_stage_collect_windows(stage, windows, collected.size());

    if (!open)
    {
        if (!reach_stage_is_open(stage))
        {
            return 0;
        }
        reach_stage_refresh_tile_frames(stage, windows, count);
        reach_stage_begin_close(stage);
        return 0;
    }

    if (stage->state.closing)
    {
        return reach_stage_reopen(stage, windows, count);
    }
    if (reach_stage_is_open(stage))
    {
        return 0;
    }
    return reach_stage_open(stage, stage->display.primary_bounds, stage->display.dpi_scale, windows,
                            count) == REACH_OK;
}

static reach_motion_spec reach_stage_page_spec(const reach_stage *stage)
{
    return reach_page_track_spec(stage->state.animation_seconds);
}

static void reach_stage_begin_page_turn(reach_stage *stage, int32_t direction)
{
    reach_stage_state *state = &stage->state;
    const float distance = (float)direction * state->bounds.width;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        tile->carried = 0;
        if (reach_stage_tile_paged(tile) && !reach_stage_tile_fading(tile))
        {
            tile->page_offset -= distance;
        }
    }
    stage->departed_notice_offset -= distance;
    if (stage->notice.target_open)
    {
        stage->has_departed_notice = 1;
        stage->departed_notice_offset = -distance;
    }
    else if (stage->departed_notice_offset == 0.0f)
    {
        stage->has_departed_notice = 0;
    }
    reach_feature_transition_reset(&stage->notice);
    state->has_hover = 0;
    reach_stage_reset_hover_arm(stage);
    reach_page_track_turn(&stage->motions[REACH_STAGE_ANIMATION_PAGE], distance,
                          reach_stage_page_spec(stage), stage->sampled_seconds);
    state->page_slide = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_PAGE);
}

static void reach_stage_finish_page_turn(reach_stage *stage, const uintptr_t *previous_windows,
                                         size_t previous_count)
{
    reach_stage_state *state = &stage->state;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        reach_stage_tile *tile = &state->tiles[index];
        int32_t known = tile->departing || !reach_stage_tile_paged(tile);
        for (size_t previous = 0; previous < previous_count && !known; ++previous)
        {
            known = previous_windows[previous] == tile->window;
        }
        if (!known)
        {
            tile->presence_from = 1.0f;
            tile->reflow_from = tile->target_rect;
        }
        else if (!tile->departing && reach_stage_tile_paged(tile))
        {
            tile->carried = 1;
        }
    }
    reach_stage_update_notice(stage, 0);
    if (!reach_stage_has_apps(state))
    {
        reach_feature_transition_show(&stage->notice);
    }
    reach_stage_apply_progress(stage);
}

int32_t reach_stage_cover_workspace_change(reach_stage *stage, int32_t direction, int32_t edge)
{
    if (stage == nullptr || !stage->state.open || stage->state.closing)
    {
        return 0;
    }
    if (!edge || direction == 0)
    {
        return 1;
    }
    reach_stage_sync_compositor(stage);
    const float distance = REACH_PAGE_TRACK_BOUNCE_DISTANCE * reach_stage_dpi_scale(stage);
    reach_page_track_bounce(&stage->motions[REACH_STAGE_ANIMATION_PAGE],
                            direction > 0 ? -distance : distance, reach_stage_page_spec(stage),
                            stage->sampled_seconds);
    stage->state.page_slide = reach_stage_track_value(stage, REACH_STAGE_ANIMATION_PAGE);
    reach_stage_prepare_frame(stage, stage->sampled_seconds);
    return 1;
}

int32_t reach_stage_sync_windows(reach_stage *stage)
{
    if (stage == nullptr || !reach_stage_is_open(stage))
    {
        return 0;
    }
    reach_stage_sync_compositor(stage);
    stage->workspace_icons_dirty = 1;
    size_t previous_count = stage->workspace_count;
    size_t previous_active = stage->active_workspace_index;
    reach_workspace_id previous_ids[REACH_MAX_WORKSPACES] = {};
    for (size_t index = 0; index < REACH_MAX_WORKSPACES; ++index)
    {
        previous_ids[index] = stage->workspace_ids[index];
    }
    reach_stage_layout_workspace_bar(stage);
    int32_t workspace_changed = previous_count != stage->workspace_count ||
                                previous_active != stage->active_workspace_index;
    for (size_t index = 0; index < REACH_MAX_WORKSPACES && !workspace_changed; ++index)
    {
        workspace_changed = previous_ids[index] != stage->workspace_ids[index];
    }
    std::vector<reach_stage_open_window> collected(
        reach_window_tracking_window_count(stage->windows));
    auto *windows = collected.data();
    const size_t count = reach_stage_collect_windows(stage, windows, collected.size());
    int32_t page_direction = 0;
    const reach_workspace_id active_id = stage->active_workspace_index < stage->workspace_count
                                             ? stage->workspace_ids[stage->active_workspace_index]
                                             : REACH_WORKSPACE_INVALID;
    for (size_t index = 0; index < previous_count && previous_active < previous_count; ++index)
    {
        if (previous_ids[index] == active_id)
        {
            page_direction = (index > previous_active) - (index < previous_active);
        }
    }
    for (size_t index = 0;
         index < stage->workspace_count && previous_active < previous_count && page_direction == 0;
         ++index)
    {
        if (stage->workspace_ids[index] == previous_ids[previous_active])
        {
            page_direction =
                (stage->active_workspace_index > index) - (stage->active_workspace_index < index);
        }
    }
    if (page_direction == 0 || stage->state.closing)
    {
        return reach_stage_update_windows(stage, windows, count) || workspace_changed;
    }

    std::vector<uintptr_t> previous_windows(stage->state.tile_count);
    const size_t previous_tile_count = stage->state.tile_count;
    for (size_t index = 0; index < previous_tile_count; ++index)
    {
        previous_windows[index] = stage->state.tiles[index].window;
    }
    reach_stage_begin_page_turn(stage, page_direction);
    (void)reach_stage_update_windows(stage, windows, count);
    reach_stage_finish_page_turn(stage, previous_windows.data(), previous_tile_count);
    reach_stage_prepare_frame(stage, stage->sampled_seconds);
    return 1;
}

const reach_ui_event_type *reach_stage_open_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_SWIPE_UP};
    if (out_count != nullptr)
    {
        *out_count = sizeof(events) / sizeof(events[0]);
    }
    return events;
}

const reach_ui_event_type *reach_stage_routed_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_SWIPE_DOWN};
    if (out_count != nullptr)
    {
        *out_count = sizeof(events) / sizeof(events[0]);
    }
    return events;
}

const reach_feature_capsule_ops *reach_stage_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_stage_capsule_reset;
        value.tick = reach_stage_capsule_tick;
        value.is_open = reach_stage_capsule_is_open;
        value.on_game_mode = reach_stage_capsule_on_game_mode;
        value.needs_frame = reach_stage_capsule_needs_frame;
        value.wants_pointer_move = reach_stage_capsule_wants_pointer_move;
        value.handle_pointer = reach_stage_handle_pointer;
        value.handle_event = reach_stage_handle_event;
        value.pointer_sequence_active = reach_stage_capsule_pointer_sequence_active;
        value.input_regions = reach_stage_capsule_input_regions;
        value.surface_geometry = reach_stage_capsule_surface_geometry;
        value.presentation_visible = reach_stage_capsule_presentation_visible;
        value.presentation_committed = reach_stage_capsule_presentation_committed;
        value.set_close_handoff_pending = reach_stage_capsule_set_close_handoff_pending;
        return value;
    }();
    return &ops;
}
