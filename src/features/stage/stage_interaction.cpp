#include "stage_internal.h"

#include "stage_common.h"
#include "reach/core/motion_presets.h"

static int32_t reach_stage_tile_takes_pointer(const reach_stage_tile *tile)
{
    return !tile->departing && tile->presence > 0.5f;
}

enum
{
    REACH_STAGE_PRESSABLE_TILE = 1,
    REACH_STAGE_PRESSABLE_CLOSE = 2,
    REACH_STAGE_PRESSABLE_WORKSPACE = 3,
    REACH_STAGE_PRESSABLE_WORKSPACE_CLOSE = 4,
    REACH_STAGE_PRESSABLE_WORKSPACE_ADD = 5,
    REACH_STAGE_PRESSABLE_CANVAS = 6
};

static uint64_t reach_stage_pressable_encode(uint64_t kind, size_t index)
{
    return (kind << 32) | (uint64_t)index;
}

static float reach_stage_workspace_expand_value(const reach_stage *stage, double now)
{
    float value = reach_motion_value_at(&stage->workspace_bar_expand, now);
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

static uint64_t reach_stage_workspace_bar_target(const reach_stage *stage, reach_point_f32 point,
                                                 double now)
{
    float expand = reach_stage_workspace_expand_value(stage, now);
    float scale = reach_stage_dpi_scale(stage);
    int32_t in_collapsed = reach_rect_contains(stage->workspace_bar_rect, point.x, point.y);
    if (expand < 0.35f && in_collapsed)
    {
        if (reach_stage_can_add_workspace(stage) &&
            reach_rect_contains(reach_stage_workspace_collapsed_plus_rect(stage, scale), point.x,
                                point.y))
        {
            return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_WORKSPACE_ADD, 0);
        }
        for (size_t index = 0; index < stage->workspace_count; ++index)
        {
            if (reach_rect_contains(
                    reach_stage_workspace_collapsed_indicator_rect(stage, index, scale), point.x,
                    point.y))
            {
                return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_WORKSPACE, index);
            }
        }
        return REACH_PRESSABLE_TARGET_NONE;
    }
    if (!reach_rect_contains(stage->workspace_bar_expanded_rect, point.x, point.y))
    {
        return REACH_PRESSABLE_TARGET_NONE;
    }
    if (stage->workspace_count > 1)
    {
        for (size_t index = 0; index < stage->workspace_count; ++index)
        {
            if (reach_rect_contains(reach_stage_workspace_close_rect_at(stage, index, now), point.x,
                                    point.y))
            {
                return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_WORKSPACE_CLOSE, index);
            }
        }
    }
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        if (reach_rect_contains(reach_stage_workspace_card_rect_at(stage, index, now), point.x,
                                point.y))
        {
            return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_WORKSPACE, index);
        }
    }
    if (reach_stage_can_add_workspace(stage) &&
        reach_rect_contains(stage->workspace_add_button, point.x, point.y))
    {
        return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_WORKSPACE_ADD, 0);
    }
    return REACH_PRESSABLE_TARGET_NONE;
}

static uint64_t reach_stage_pressable_target(const reach_stage *stage, reach_point_f32 point)
{
    double now = reach_motion_now_seconds();
    uint64_t workspace_target = reach_stage_workspace_bar_target(stage, point, now);
    if (workspace_target != REACH_PRESSABLE_TARGET_NONE)
    {
        return workspace_target;
    }
    size_t index = 0;
    if (reach_stage_close_button_at_point(stage, point, &index))
    {
        return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_CLOSE, index);
    }
    if (reach_stage_tile_at_point(stage, point, &index))
    {
        return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_TILE, index);
    }
    if (reach_rect_contains(stage->state.bounds, point.x, point.y))
    {
        return reach_stage_pressable_encode(REACH_STAGE_PRESSABLE_CANVAS, 0);
    }
    return REACH_PRESSABLE_TARGET_NONE;
}

static void reach_stage_apply_pressable_result(const reach_pressable_result *result,
                                               reach_capsule_pointer_result *out)
{
    if (result == nullptr || out == nullptr)
    {
        return;
    }
    out->redraw |= result->redraw;
    out->capture = result->capture;
    out->sync_pointer_subscriptions = result->sync_pointer_subscriptions;
}

static int32_t reach_stage_set_workspace_bar_expand(reach_stage *stage, float target, double now)
{
    if (stage->workspace_bar_expand.to != target)
    {
        reach_motion_animate_spec_to_at(&stage->workspace_bar_expand, target,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
        return 1;
    }
    if (!reach_motion_active_at(&stage->workspace_bar_expand, now) &&
        fabsf(reach_motion_value_at(&stage->workspace_bar_expand, now) - target) > 0.0001f)
    {
        reach_motion_set(&stage->workspace_bar_expand, target);
        return 1;
    }
    return 0;
}

static reach_rect_f32 reach_stage_rect_span(reach_rect_f32 a, reach_rect_f32 b)
{
    if (a.width <= 0.0f)
        return b;
    if (b.width <= 0.0f)
        return a;
    const float right = fmaxf(a.x + a.width, b.x + b.width);
    const float bottom = fmaxf(a.y + a.height, b.y + b.height);
    reach_rect_f32 span = {fminf(a.x, b.x), fminf(a.y, b.y), 0.0f, 0.0f};
    span.width = right - span.x;
    span.height = bottom - span.y;
    return span;
}

static int32_t reach_stage_in_workspace_controls(const reach_stage *stage, reach_point_f32 point,
                                                 int32_t expanded, float scale, float top,
                                                 float bottom)
{
    const float padding = REACH_STAGE_WORKSPACE_TRIGGER_PADDING * scale;
    reach_rect_f32 numbers = {};
    for (size_t index = 0; index < stage->workspace_count; ++index)
        numbers = reach_stage_rect_span(
            numbers, expanded
                         ? stage->workspace_cards[index]
                         : reach_stage_workspace_collapsed_indicator_rect(stage, index, scale));
    reach_rect_f32 add = expanded
                             ? (reach_stage_can_add_workspace(stage) ? stage->workspace_add_button
                                                                     : reach_rect_f32{})
                             : reach_stage_workspace_collapsed_plus_rect(stage, scale);
    const reach_rect_f32 zones[2] = {numbers, add};
    for (const reach_rect_f32 &zone : zones)
        if (zone.width > 0.0f && point.x >= zone.x - padding &&
            point.x < zone.x + zone.width + padding && point.y >= top && point.y <= bottom)
            return 1;
    return 0;
}

static int32_t reach_stage_update_workspace_hover(reach_stage *stage, reach_point_f32 point,
                                                  double now, int32_t drag_active)
{
    float expand = reach_stage_workspace_expand_value(stage, now);
    float scale = reach_stage_dpi_scale(stage);
    int32_t expanded = expand >= 0.35f || stage->workspace_bar_expand.to > 0.0f;
    reach_rect_f32 bar = stage->workspace_bar_rect;
    float line_y = reach_stage_workspace_bar_line_y(stage, expand);
    float tolerance = REACH_STAGE_WORKSPACE_HOVER_TOLERANCE * scale;
    int32_t inside = reach_stage_in_workspace_controls(stage, point, stage->workspace_bar_expanded,
                                                       scale, bar.y - tolerance, line_y);
    int32_t changed = 0;
    if (stage->workspace_bar_hovered != inside)
    {
        stage->workspace_bar_hovered = inside;
        changed = 1;
    }
    size_t hover_index = SIZE_MAX;
    size_t close_index = SIZE_MAX;
    int32_t add_hovered = 0;
    if (expanded)
    {
        for (size_t index = 0; index < stage->workspace_count; ++index)
        {
            if (reach_rect_contains(reach_stage_workspace_card_rect_at(stage, index, now), point.x,
                                    point.y))
            {
                hover_index = index;
            }
            if (stage->workspace_count > 1 &&
                reach_rect_contains(reach_stage_workspace_close_rect_at(stage, index, now), point.x,
                                    point.y))
            {
                close_index = index;
            }
        }
        if (reach_stage_can_add_workspace(stage) &&
            reach_rect_contains(stage->workspace_add_button, point.x, point.y))
        {
            add_hovered = 1;
        }
    }
    else
    {
        for (size_t index = 0; index < stage->workspace_count; ++index)
        {
            if (reach_rect_contains(
                    reach_stage_workspace_collapsed_indicator_rect(stage, index, scale), point.x,
                    point.y))
            {
                hover_index = index;
            }
        }
        if (reach_stage_can_add_workspace(stage) &&
            reach_rect_contains(reach_stage_workspace_collapsed_plus_rect(stage, scale), point.x,
                                point.y))
        {
            add_hovered = 1;
        }
    }
    if (stage->workspace_hover_index != hover_index)
    {
        stage->workspace_hover_index = hover_index;
        changed = 1;
    }
    if (stage->workspace_close_hover_index != close_index)
    {
        stage->workspace_close_hover_index = close_index;
        changed = 1;
    }
    if (stage->workspace_add_hovered != add_hovered)
    {
        stage->workspace_add_hovered = add_hovered;
        changed = 1;
    }
    if ((inside || drag_active) && !stage->workspace_bar_expanded)
    {
        stage->workspace_bar_expanded = 1;
        reach_stage_start_reflow(stage);
        changed = 1;
    }
    if (stage->workspace_bar_expanded && reach_stage_set_workspace_bar_expand(stage, 1.0f, now))
    {
        changed = 1;
    }
    return changed;
}

static int32_t reach_stage_update_drag_drop(reach_stage *stage, reach_point_f32 point, double now)
{
    size_t workspace_index = SIZE_MAX;
    int32_t add = 0;
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        if (reach_rect_contains(reach_stage_workspace_card_rect_at(stage, index, now), point.x,
                                point.y))
        {
            workspace_index = index;
            break;
        }
    }
    if (workspace_index == SIZE_MAX && reach_stage_can_add_workspace(stage) &&
        reach_rect_contains(stage->workspace_add_button, point.x, point.y))
    {
        add = 1;
    }
    int32_t changed =
        stage->drag_drop_workspace_index != workspace_index || stage->drag_drop_add != add;
    stage->drag_drop_workspace_index = workspace_index;
    stage->drag_drop_add = add;
    return changed;
}

static reach_rect_f32 reach_stage_tile_pill_rect(const reach_stage *stage, size_t index,
                                                 int32_t resting)
{
    reach_rect_f32 rect = {};
    if (stage == nullptr || index >= stage->state.tile_count)
    {
        return rect;
    }

    const reach_stage_tile *tile = &stage->state.tiles[index];
    reach_rect_f32 tile_rect = resting ? tile->target_rect : tile->current_rect;
    if (tile->departing || tile_rect.width <= 0.0f || tile_rect.height <= 0.0f)
    {
        return rect;
    }

    float scale = stage->state.dpi_scale > 0.0f ? stage->state.dpi_scale : 1.0f;
    reach_rect_f32 container = reach_stage_pill_container_bounds(&stage->state);
    float pill_width = tile->pill_width > 0.0f
                           ? tile->pill_width
                           : reach_stage_tile_pill_width(tile, container.width, scale, nullptr);
    float pill_height = 28.0f * scale;
    if (pill_width <= 0.0f || pill_height <= 0.0f)
    {
        return rect;
    }

    float pill_offset_x = reach_stage_tile_pill_offset_x(&stage->state, tile, pill_width, scale);
    rect.x = tile_rect.x + tile_rect.width * 0.5f + pill_offset_x;
    rect.y = tile_rect.y + (tile_rect.height - pill_height) * 0.5f;
    rect.width = pill_width;
    rect.height = pill_height;
    return rect;
}

reach_rect_f32 reach_stage_tile_close_button_rect(const reach_stage *stage, size_t index)
{
    reach_rect_f32 rect = {};
    reach_rect_f32 pill = reach_stage_tile_pill_rect(stage, index, 0);
    if (pill.width <= 0.0f || pill.height <= 0.0f)
    {
        return rect;
    }

    float scale = stage->state.dpi_scale > 0.0f ? stage->state.dpi_scale : 1.0f;
    float size = 20.0f * scale;
    float right_inset = 4.0f * scale;
    if (pill.width < size + right_inset * 2.0f)
    {
        return rect;
    }

    rect.x = pill.x + pill.width - right_inset - size;
    rect.y = pill.y + (pill.height - size) * 0.5f;
    rect.width = size;
    rect.height = size;
    return rect;
}

static int32_t reach_stage_tile_in_rects(const reach_stage *stage, reach_point_f32 point,
                                         int32_t resting, size_t *out_index);

int32_t reach_stage_tile_at_point(const reach_stage *stage, reach_point_f32 point,
                                  size_t *out_index)
{
    return reach_stage_tile_in_rects(stage, point, 0, out_index);
}

static int32_t reach_stage_tile_in_rects(const reach_stage *stage, reach_point_f32 point,
                                         int32_t resting, size_t *out_index)
{
    if (stage == nullptr || !stage->state.open)
    {
        return 0;
    }

    for (size_t index = 0; index < stage->state.tile_count; ++index)
    {
        const reach_stage_tile *tile = &stage->state.tiles[index];
        if (!reach_stage_tile_takes_pointer(tile))
        {
            continue;
        }
        if (reach_rect_contains(reach_stage_tile_pill_rect(stage, index, resting), point.x,
                                point.y))
        {
            if (out_index != nullptr)
            {
                *out_index = index;
            }
            return 1;
        }
    }

    for (size_t index = 0; index < stage->state.tile_count; ++index)
    {
        const reach_stage_tile *tile = &stage->state.tiles[index];
        if (!reach_stage_tile_takes_pointer(tile))
        {
            continue;
        }
        if (reach_rect_contains(resting ? tile->target_rect : tile->current_rect, point.x, point.y))
        {
            if (out_index != nullptr)
            {
                *out_index = index;
            }
            return 1;
        }
    }
    return 0;
}

int32_t reach_stage_close_button_at_point(const reach_stage *stage, reach_point_f32 point,
                                          size_t *out_index)
{
    if (stage == nullptr || !stage->state.open)
    {
        return 0;
    }

    for (size_t index = 0; index < stage->state.tile_count; ++index)
    {
        if (!reach_stage_tile_takes_pointer(&stage->state.tiles[index]))
        {
            continue;
        }
        if (!reach_rect_contains(reach_stage_tile_close_button_rect(stage, index), point.x,
                                 point.y))
        {
            continue;
        }

        if (out_index != nullptr)
        {
            *out_index = index;
        }
        return 1;
    }
    return 0;
}

static float reach_stage_workspace_card_center(const reach_stage *stage, size_t index)
{
    reach_rect_f32 card = stage->workspace_cards[index];
    return card.x + card.width * 0.5f;
}

static void reach_stage_begin_workspace_drag(reach_stage *stage, size_t index,
                                             const reach_pointer_event *event)
{
    double now = reach_motion_now_seconds();
    if (index >= stage->workspace_count || stage->workspace_count <= 1 ||
        !reach_rect_contains(reach_stage_workspace_card_rect_at(stage, index, now), (float)event->x,
                             (float)event->y))
    {
        return;
    }
    const uint64_t key = stage->workspace_ids[index];
    const float rest = reach_stage_workspace_card_center(stage, index);
    reach_motion offset = reach_reorder_offset(&stage->workspace_card_centers[index],
                                               &stage->workspace_drag, key, rest);
    reach_reorder_drag_begin(&stage->workspace_drag, key, event->x, event->y, (float)event->x,
                             rest + reach_motion_value_at(&offset, now), now);
}

static void reach_stage_update_workspace_drag(reach_stage *stage, const reach_pointer_event *event,
                                              double now, reach_capsule_pointer_result *out)
{
    reach_draggable_result gesture = {};
    reach_draggable_update(&stage->workspace_drag.gesture, event->x, event->y, &gesture);
    if (gesture.started)
    {
        reach_pressable_result disarm = {};
        reach_pressable_disarm(&stage->pressable, nullptr, &disarm);
        reach_stage_apply_pressable_result(&disarm, out);
    }
    const size_t current = reach_stage_dragged_workspace_index(stage);
    if (!gesture.moved || current >= stage->workspace_count)
    {
        return;
    }
    (void)reach_reorder_drag_move(
        &stage->workspace_drag, (float)event->x, reach_stage_workspace_card_center(stage, 0),
        reach_stage_workspace_card_center(stage, stage->workspace_count - 1), now);
    out->redraw = 1;
    const size_t target = reach_horizontal_reorder_target(
        stage->workspace_cards, stage->workspace_count, current,
        stage->workspace_drag.position - stage->workspace_cards[current].width * 0.5f);
    if (target < stage->workspace_count && target != current)
    {
        out->action.kind = REACH_FEATURE_ACTION_MOVE_WORKSPACE;
        out->action.id = stage->workspace_ids[current];
        out->action.index = target;
    }
}

static int32_t reach_stage_release_workspace_drag(reach_stage *stage)
{
    const size_t index = reach_stage_dragged_workspace_index(stage);
    const int32_t has_slot = index < stage->workspace_count;
    const float rest = has_slot ? reach_stage_workspace_card_center(stage, index) : 0.0f;
    return reach_reorder_drag_release(&stage->workspace_drag, has_slot ? &rest : nullptr,
                                      reach_motion_now_seconds());
}

static int32_t reach_stage_drag_active(const reach_stage *stage)
{
    return stage->dragged_tile_index != SIZE_MAX || reach_draggable_moved(&stage->tile_drag) ||
           reach_draggable_moved(&stage->workspace_drag.gesture);
}

static int32_t reach_stage_update_tile_hover(reach_stage *stage, reach_point_f32 point, double now)
{
    reach_stage_state *state = &stage->state;
    size_t index = 0;
    int32_t hit =
        stage->workspace_bar_hovered ? 0 : reach_stage_tile_in_rects(stage, point, 1, &index);
    const double previous_fade_at = stage->hover_pill_fade_at;
    if (hit || stage->workspace_bar_hovered ||
        !reach_rect_contains(state->bounds, point.x, point.y))
    {
        stage->hover_pill_fade_at = 0.0;
    }
    else if (state->has_hover)
    {
        stage->hover_pill_fade_at = now + 0.100;
    }
    const int32_t changed = hit != state->has_hover || (hit && index != state->hover_index) ||
                            previous_fade_at != stage->hover_pill_fade_at;
    state->has_hover = hit;
    if (hit)
    {
        state->hover_index = index;
    }
    return changed;
}

static void reach_stage_activate_tile(const reach_stage *stage, size_t index,
                                      reach_capsule_action *out)
{
    out->kind = REACH_FEATURE_ACTION_ACTIVATE_WINDOW;
    out->flags |= REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF;
    out->index = index;
    out->window = stage->state.tiles[index].window;
}

static void reach_stage_handle_pointer_impl(reach_stage *stage, const reach_pointer_event *event,
                                            reach_capsule_pointer_result *out)
{
    reach_stage_sync_compositor(stage);
    reach_stage_state *state = &stage->state;
    reach_point_f32 point = {(float)event->x, (float)event->y};

    switch (event->kind)
    {
    case REACH_POINTER_EVENT_MOVE:
    {
        double now = reach_motion_now_seconds();
        reach_pressable_result pressable_result = {};
        reach_pressable_update(&stage->pressable, reach_stage_pressable_target(stage, point),
                               &pressable_result);
        reach_stage_apply_pressable_result(&pressable_result, out);

        if (reach_draggable_tracking(&stage->tile_drag))
        {
            reach_draggable_result gesture = {};
            reach_draggable_update(&stage->tile_drag, event->x, event->y, &gesture);
            if (gesture.started)
            {
                reach_pressable_result disarm = {};
                reach_pressable_disarm(&stage->pressable, nullptr, &disarm);
                reach_stage_apply_pressable_result(&disarm, out);
                stage->hover_pill_fade_at = 0.0;
                state->has_hover = 0;
                reach_stage_begin_tile_drag(stage, (size_t)(stage->tile_drag.target & UINT32_MAX),
                                            point);
                stage->drag_drop_workspace_index = SIZE_MAX;
                stage->drag_drop_add = 0;
                out->redraw = 1;
            }
            if (reach_draggable_moved(&stage->tile_drag))
            {
                stage->drag_cursor = point;
                reach_stage_update_tile_drag_scale(stage, point, now);
                if (reach_stage_update_drag_drop(stage, point, now))
                {
                    out->redraw = 1;
                }
                out->redraw = 1;
            }
        }

        if (reach_draggable_tracking(&stage->workspace_drag.gesture))
        {
            reach_stage_update_workspace_drag(stage, event, now, out);
        }

        int32_t workspace_dragged = reach_draggable_moved(&stage->workspace_drag.gesture);
        int32_t drag_active = reach_stage_drag_active(stage);
        if (reach_stage_update_workspace_hover(stage, point, now, drag_active))
        {
            out->redraw = 1;
        }
        if (workspace_dragged)
        {
            stage->workspace_hover_index = reach_stage_dragged_workspace_index(stage);
            stage->workspace_close_hover_index = SIZE_MAX;
            stage->workspace_add_hovered = 0;
        }

        if (!drag_active)
        {
            int32_t changed = 0;
            size_t close_index = 0;
            int32_t close_hit = 0;
            if (reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS) ||
                reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PAGE))
            {
                stage->hover_pill_fade_at = 0.0;
                stage->hover_armed = 0;
                if (state->has_hover)
                {
                    state->has_hover = 0;
                    changed = 1;
                }
            }
            else if (!stage->hover_armed)
            {
                if (!stage->has_hover_anchor)
                {
                    stage->hover_anchor = point;
                    stage->has_hover_anchor = 1;
                }
                else
                {
                    float dx = point.x - stage->hover_anchor.x;
                    float dy = point.y - stage->hover_anchor.y;
                    float arm = 2.0f * reach_stage_dpi_scale(stage);
                    if (dx * dx + dy * dy >= arm * arm)
                    {
                        stage->hover_armed = 1;
                    }
                }
            }

            if (stage->hover_armed)
            {
                changed |= reach_stage_update_tile_hover(stage, point, now);
                close_hit = stage->workspace_bar_hovered
                                ? 0
                                : reach_stage_close_button_at_point(stage, point, &close_index);
            }
            else if (state->has_hover)
            {
                state->has_hover = 0;
                changed = 1;
            }

            float close_target = close_hit ? 1.0f : 0.0f;
            int32_t close_changed = (close_hit && state->close_hover_index != close_index) ||
                                    stage->close_hover.to != close_target ||
                                    reach_motion_active(&stage->close_hover);
            if (close_hit)
            {
                state->close_hover_index = close_index;
            }
            if (close_changed)
                reach_motion_animate_spec_to_at(
                    &stage->close_hover, close_target,
                    reach_motion_preset_spec(close_target > 0.0f ? REACH_MOTION_PRESET_FADE_IN
                                                                 : REACH_MOTION_PRESET_FADE_OUT),
                    reach_motion_now_seconds());

            out->redraw |= changed || close_changed;
        }
        else if (state->has_hover || stage->hover_pill_fade_at > 0.0)
        {
            stage->hover_pill_fade_at = 0.0;
            state->has_hover = 0;
            out->redraw = 1;
        }

        out->handled = 1;
        return;
    }

    case REACH_POINTER_EVENT_DOWN:
    {
        if (event->button != REACH_POINTER_BUTTON_PRIMARY)
        {
            return;
        }
        uint64_t target = reach_stage_pressable_target(stage, point);
        reach_pressable_result result = {};
        reach_pressable_press(&stage->pressable, REACH_POINTER_BUTTON_PRIMARY, target,
                              REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &result);
        reach_stage_apply_pressable_result(&result, out);
        stage->pressable_generation =
            target != REACH_PRESSABLE_TARGET_NONE ? state->tile_generation : 0;
        out->handled = target != REACH_PRESSABLE_TARGET_NONE;
        uint64_t kind = target >> 32;
        size_t index = (size_t)(target & UINT32_MAX);
        if (kind == REACH_STAGE_PRESSABLE_WORKSPACE && stage->workspace_bar_expand.to > 0.0f)
        {
            reach_stage_begin_workspace_drag(stage, index, event);
        }
        if (kind == REACH_STAGE_PRESSABLE_TILE && index < state->tile_count)
        {
            reach_stage_tile *tile = &state->tiles[index];
            if (!tile->departing)
            {
                reach_draggable_begin(&stage->tile_drag, target, event->x, event->y);
                stage->drag_cursor = point;
            }
        }
        return;
    }

    case REACH_POINTER_EVENT_UP:
    {
        if (event->button != REACH_POINTER_BUTTON_PRIMARY)
        {
            return;
        }
        int32_t was_tracking = reach_pressable_tracking(&stage->pressable);
        size_t pressed_generation = stage->pressable_generation;
        reach_pressable_result result = {};
        reach_pressable_release(&stage->pressable, REACH_POINTER_BUTTON_PRIMARY,
                                reach_stage_pressable_target(stage, point), nullptr, &result);
        reach_stage_apply_pressable_result(&result, out);
        stage->pressable_generation = 0;
        out->handled = was_tracking;

        if (reach_stage_release_workspace_drag(stage))
        {
            (void)reach_stage_update_workspace_hover(stage, point, reach_motion_now_seconds(), 0);
            out->redraw = 1;
            return;
        }

        if (reach_draggable_tracking(&stage->tile_drag))
        {
            int32_t moved = reach_draggable_moved(&stage->tile_drag);
            size_t dragged_index = stage->dragged_tile_index;
            uintptr_t dragged_window = stage->dragged_window;
            reach_draggable_end(&stage->tile_drag, nullptr);
            if (moved)
            {
                double now = reach_motion_now_seconds();
                stage->drag_cursor = point;
                (void)reach_stage_update_drag_drop(stage, point, now);
                if (dragged_window != 0 && dragged_index < state->tile_count)
                {
                    if (stage->drag_drop_workspace_index < stage->workspace_count)
                    {
                        size_t drop_index = stage->drag_drop_workspace_index;
                        reach_workspace_id drop_workspace = stage->workspace_ids[drop_index];
                        reach_workspace_id active_workspace =
                            stage->active_workspace_index < stage->workspace_count
                                ? stage->workspace_ids[stage->active_workspace_index]
                                : REACH_WORKSPACE_DEFAULT;
                        if (drop_workspace != active_workspace)
                        {
                            out->action.kind = REACH_FEATURE_ACTION_MOVE_WINDOW_TO_WORKSPACE;
                            out->action.window = dragged_window;
                            out->action.id = drop_workspace;
                            reach_stage_depart_tile(stage, dragged_index);
                        }
                    }
                    else if (stage->drag_drop_add && reach_stage_can_add_workspace(stage))
                    {
                        out->action.kind = REACH_FEATURE_ACTION_CREATE_WORKSPACE;
                        out->action.window = dragged_window;
                        reach_stage_depart_tile(stage, dragged_index);
                    }
                }
                reach_stage_end_tile_drag(stage);
                (void)reach_stage_update_workspace_hover(stage, point, reach_motion_now_seconds(),
                                                         0);
                out->redraw = 1;
                return;
            }
            reach_stage_end_tile_drag(stage);
        }

        if (!result.activated)
        {
            return;
        }
        size_t index = (size_t)(result.activated_target & UINT32_MAX);
        uint64_t kind = result.activated_target >> 32;
        if (kind == REACH_STAGE_PRESSABLE_WORKSPACE)
        {
            if (index >= stage->workspace_count)
            {
                return;
            }
            out->redraw = 1;
            if (index == stage->active_workspace_index)
            {
                out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
                return;
            }
            out->action.kind = REACH_FEATURE_ACTION_SWITCH_WORKSPACE;
            out->action.id = stage->workspace_ids[index];
            return;
        }
        if (kind == REACH_STAGE_PRESSABLE_WORKSPACE_CLOSE)
        {
            if (index >= stage->workspace_count || stage->workspace_count <= 1)
            {
                return;
            }
            out->redraw = 1;
            out->action.kind = REACH_FEATURE_ACTION_REMOVE_WORKSPACE;
            out->action.id = stage->workspace_ids[index];
            return;
        }
        if (kind == REACH_STAGE_PRESSABLE_WORKSPACE_ADD)
        {
            if (!reach_stage_can_add_workspace(stage))
            {
                return;
            }
            out->redraw = 1;
            out->action.kind = REACH_FEATURE_ACTION_CREATE_WORKSPACE;
            out->action.window = 0;
            return;
        }
        if (kind == REACH_STAGE_PRESSABLE_CANVAS)
        {
            out->action.kind = REACH_FEATURE_ACTION_MINIMIZE_ALL_WINDOWS;
            out->action.flags |= REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF;
            out->action.window = 0;
            return;
        }
        if (pressed_generation != state->tile_generation)
        {
            return;
        }
        if (index >= state->tile_count)
        {
            return;
        }
        if (kind == REACH_STAGE_PRESSABLE_CLOSE)
        {
            out->redraw = 1;
            out->action.kind = REACH_FEATURE_ACTION_CLOSE_WINDOW;
            out->action.index = index;
            out->action.window = state->tiles[index].window;
            reach_stage_depart_tile(stage, index);
            reach_motion_animate_spec_to_at(&stage->close_hover, 0.0f,
                                            reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                            reach_motion_now_seconds());
            return;
        }

        if (kind == REACH_STAGE_PRESSABLE_TILE)
        {
            reach_stage_activate_tile(stage, index, &out->action);
        }
        return;
    }

    case REACH_POINTER_EVENT_LEAVE:
    case REACH_POINTER_EVENT_CANCEL:
    {
        int32_t was_tracking = reach_pressable_tracking(&stage->pressable);
        reach_pressable_result result = {};
        if (event->kind == REACH_POINTER_EVENT_LEAVE)
        {
            reach_pressable_update(&stage->pressable, REACH_PRESSABLE_TARGET_NONE, &result);
        }
        else
        {
            reach_pressable_cancel(&stage->pressable, nullptr, &result);
            stage->pressable_generation = 0;
        }
        reach_stage_apply_pressable_result(&result, out);
        out->handled = was_tracking;
        out->redraw |= state->has_hover || stage->hover_pill_fade_at > 0.0;
        stage->hover_pill_fade_at = 0.0;
        state->has_hover = 0;
        out->redraw |= stage->close_hover.to != 0.0f || reach_motion_active(&stage->close_hover);
        reach_motion_animate_spec_to_at(&stage->close_hover, 0.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                        reach_motion_now_seconds());
        if (event->kind == REACH_POINTER_EVENT_CANCEL)
        {
            reach_stage_reset_hover_arm(stage);
            reach_stage_end_tile_drag(stage);
            (void)reach_stage_release_workspace_drag(stage);
        }
        else
        {
            stage->has_hover_anchor = 0;
        }
        int32_t bar_changed =
            stage->workspace_bar_hovered != 0 || stage->workspace_hover_index != SIZE_MAX ||
            stage->workspace_add_hovered != 0 || stage->workspace_close_hover_index != SIZE_MAX;
        stage->workspace_bar_hovered = 0;
        stage->workspace_hover_index = SIZE_MAX;
        stage->workspace_add_hovered = 0;
        stage->workspace_close_hover_index = SIZE_MAX;
        out->redraw |= bar_changed;
        return;
    }

    case REACH_POINTER_EVENT_WHEEL:
    default:
        return;
    }
}

void reach_stage_handle_pointer(void *capsule, const reach_pointer_event *event,
                                reach_capsule_pointer_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (out == nullptr)
    {
        return;
    }

    *out = {};

    if (stage == nullptr || event == nullptr || !stage->state.open)
    {
        return;
    }

    reach_stage_handle_pointer_impl(stage, event, out);
    double now = reach_motion_now_seconds();
    reach_stage_update_hover_pill(stage, now);
    reach_stage_update_workspace_highlights(stage, now);
    reach_stage_prepare_frame(stage, now);
}

void reach_stage_handle_event(void *capsule, const reach_ui_event *event,
                              reach_capsule_event_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (out == nullptr)
    {
        return;
    }

    *out = {};

    reach_stage_sync_compositor(stage);

    if (stage == nullptr || event == nullptr || event->type != REACH_UI_EVENT_SWIPE_DOWN ||
        !stage->state.open || stage->state.closing)
    {
        return;
    }

    const reach_stage_state *state = &stage->state;
    if (state->has_hover && stage->hover_pill_opacity.to > 0.0f &&
        state->hover_index < state->tile_count &&
        reach_stage_tile_takes_pointer(&state->tiles[state->hover_index]))
    {
        reach_stage_activate_tile(stage, state->hover_index, &out->action);
        out->handled = 1;
        return;
    }

    out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
    out->handled = 1;
}
