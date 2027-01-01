#include "reach/features/common/bar_visibility.h"

#include <math.h>

typedef enum reach_bar_reveal_edge_span
{
    REACH_BAR_REVEAL_EDGE_THIN = 0,
    REACH_BAR_REVEAL_EDGE_BRIDGE = 1
} reach_bar_reveal_edge_span;

float reach_bar_hidden_position(reach_bar_edge edge, reach_rect_f32 shown_bounds,
                                reach_rect_f32 monitor_bounds, float hidden_clearance)
{
    float clearance = 4.0f + (hidden_clearance > 0.0f ? hidden_clearance : 0.0f);
    if (edge == REACH_BAR_EDGE_TOP)
    {
        return monitor_bounds.y - shown_bounds.height - clearance;
    }
    if (edge == REACH_BAR_EDGE_LEFT)
    {
        return monitor_bounds.x - shown_bounds.width - clearance;
    }
    if (edge == REACH_BAR_EDGE_RIGHT)
    {
        return monitor_bounds.x + monitor_bounds.width + clearance;
    }
    return monitor_bounds.y + monitor_bounds.height + clearance;
}

float reach_bar_reveal_progress(float animated_y, float shown_y, float hidden_y)
{
    float travel = shown_y - hidden_y;
    if (travel == 0.0f)
    {
        return 1.0f;
    }
    float progress = (animated_y - hidden_y) / travel;
    if (progress < 0.0f)
    {
        return 0.0f;
    }
    return progress > 1.0f ? 1.0f : progress;
}

float reach_bar_reserved_edge(reach_bar_edge edge, reach_rect_f32 shown_bounds, float clearance)
{
    float resolved_clearance = clearance > 0.0f ? clearance : 0.0f;
    if (edge == REACH_BAR_EDGE_TOP)
    {
        return shown_bounds.y + shown_bounds.height + resolved_clearance;
    }
    if (edge == REACH_BAR_EDGE_LEFT)
    {
        return shown_bounds.x + shown_bounds.width + resolved_clearance;
    }
    if (edge == REACH_BAR_EDGE_RIGHT)
    {
        return shown_bounds.x - resolved_clearance;
    }
    return shown_bounds.y - resolved_clearance;
}

void reach_bar_trespass_cache_reset(reach_bar_trespass_cache *cache)
{
    if (cache != nullptr)
    {
        *cache = {};
    }
}

int32_t reach_bar_trespass_cache_query(reach_bar_trespass_cache *cache, reach_rect_f32 shown_bounds,
                                       reach_rect_f32 monitor_bounds, float protected_clearance,
                                       uintptr_t excluded_window, reach_bar_trespass_query_fn query,
                                       void *context)
{
    if (cache == nullptr || query == nullptr)
    {
        return 0;
    }
    if (!cache->valid || !reach_rect_equal(cache->shown_bounds, shown_bounds) ||
        !reach_rect_equal(cache->monitor_bounds, monitor_bounds) ||
        fabsf(cache->protected_clearance - protected_clearance) >= 0.5f ||
        cache->excluded_window != excluded_window)
    {
        cache->trespassed =
            query(context, shown_bounds, monitor_bounds, protected_clearance, excluded_window);
        cache->shown_bounds = shown_bounds;
        cache->monitor_bounds = monitor_bounds;
        cache->protected_clearance = protected_clearance;
        cache->excluded_window = excluded_window;
        cache->valid = 1;
    }
    return cache->trespassed;
}

reach_rect_f32 reach_bar_protected_band(reach_bar_edge edge, reach_rect_f32 shown_bounds,
                                        reach_rect_f32 monitor_bounds, float protected_clearance)
{
    float monitor_right = monitor_bounds.x + monitor_bounds.width;
    float monitor_bottom = monitor_bounds.y + monitor_bounds.height;
    float reserved_edge = reach_bar_reserved_edge(edge, shown_bounds, protected_clearance);
    float limit = reach_bar_edge_is_vertical(edge) ? monitor_bounds.width : monitor_bounds.height;
    float origin = reach_bar_edge_is_vertical(edge) ? monitor_bounds.x : monitor_bounds.y;
    float depth = edge == REACH_BAR_EDGE_TOP || edge == REACH_BAR_EDGE_LEFT
                      ? reserved_edge - origin
                      : limit - (reserved_edge - origin);
    if (depth < 0.0f)
    {
        depth = 0.0f;
    }
    if (depth > limit)
    {
        depth = limit;
    }

    reach_rect_f32 band = monitor_bounds;
    if (reach_bar_edge_is_vertical(edge))
    {
        band.width = depth;
        if (edge == REACH_BAR_EDGE_RIGHT)
        {
            band.x = monitor_right - depth;
        }
        return band;
    }
    band.height = depth;
    if (edge == REACH_BAR_EDGE_BOTTOM)
    {
        band.y = monitor_bottom - depth;
    }
    return band;
}

static float reach_bar_reveal_span_inset(float inset, float width)
{
    if (!(inset > 0.0f) || !(inset < width))
    {
        return 0.0f;
    }
    return inset;
}

static reach_rect_f32 reach_bar_reveal_edge_bounds(reach_bar_edge edge, int32_t mode,
                                                   float span_start_inset,
                                                   reach_rect_f32 shown_bounds,
                                                   reach_rect_f32 monitor_bounds)
{
    if (reach_bar_edge_is_vertical(edge))
    {
        float inset = reach_bar_reveal_span_inset(span_start_inset, shown_bounds.height);
        float monitor_right = monitor_bounds.x + monitor_bounds.width;
        reach_rect_f32 bounds = {};
        bounds.y = shown_bounds.y + inset;
        bounds.height = shown_bounds.height - inset;
        if (edge == REACH_BAR_EDGE_LEFT)
        {
            bounds.x =
                mode == REACH_BAR_REVEAL_EDGE_BRIDGE ? monitor_bounds.x : monitor_bounds.x - 1.0f;
            bounds.width = mode == REACH_BAR_REVEAL_EDGE_BRIDGE
                               ? shown_bounds.x + shown_bounds.width - monitor_bounds.x
                               : 3.0f;
        }
        else
        {
            bounds.x = mode == REACH_BAR_REVEAL_EDGE_BRIDGE ? shown_bounds.x : monitor_right - 2.0f;
            bounds.width =
                mode == REACH_BAR_REVEAL_EDGE_BRIDGE ? monitor_right - shown_bounds.x : 3.0f;
        }
        return bounds;
    }

    float inset = reach_bar_reveal_span_inset(span_start_inset, shown_bounds.width);

    reach_rect_f32 bounds = {};
    bounds.x = shown_bounds.x + inset;
    bounds.width = shown_bounds.width - inset;

    if (edge == REACH_BAR_EDGE_TOP)
    {
        if (mode == REACH_BAR_REVEAL_EDGE_BRIDGE)
        {
            bounds.y = monitor_bounds.y;
            bounds.height = shown_bounds.y + shown_bounds.height - monitor_bounds.y;
        }
        else
        {
            bounds.y = monitor_bounds.y - 1.0f;
            bounds.height = 3.0f;
        }
        return bounds;
    }

    float monitor_bottom = monitor_bounds.y + monitor_bounds.height;
    if (mode == REACH_BAR_REVEAL_EDGE_BRIDGE)
    {
        bounds.y = shown_bounds.y;
        bounds.height = monitor_bottom - shown_bounds.y;
    }
    else
    {
        bounds.y = monitor_bottom - 2.0f;
        bounds.height = 3.0f;
    }
    return bounds;
}

void reach_bar_visibility_reset(reach_bar_visibility_state *state)
{
    if (state != nullptr)
    {
        *state = {};
    }
}

void reach_bar_begin_reveal_session(reach_bar_visibility_state *state)
{
    if (state != nullptr)
    {
        state->reveal_session_active = 1;
    }
}

reach_bar_visibility_result reach_bar_update_visibility(reach_bar_visibility_state *state,
                                                        reach_motion *y,
                                                        const reach_bar_visibility_request *request)
{
    reach_bar_visibility_result result = {};
    if (state == nullptr || y == nullptr || request == nullptr)
    {
        return result;
    }
    double now = reach_motion_now_seconds();
    const int32_t vertical = reach_bar_edge_is_vertical(request->edge);

    float hidden_position = reach_bar_hidden_position(
        request->edge, request->shown_bounds, request->monitor_bounds, request->hidden_clearance);
    reach_rect_f32 current_bounds = request->shown_bounds;
    if (state->animation_initialized)
    {
        if (vertical)
            current_bounds.x = reach_motion_value_at(y, now);
        else
            current_bounds.y = reach_motion_value_at(y, now);
    }
    reach_rect_f32 bridge_bounds = reach_bar_reveal_edge_bounds(
        request->edge, REACH_BAR_REVEAL_EDGE_BRIDGE, request->reveal_span_inset,
        request->shown_bounds, request->monitor_bounds);
    int32_t pointer_over_bar =
        request->pointer_valid &&
        reach_rect_contains(current_bounds, (float)request->pointer.x, (float)request->pointer.y);
    int32_t pointer_in_bridge =
        request->pointer_valid &&
        reach_rect_contains(bridge_bounds, (float)request->pointer.x, (float)request->pointer.y);

    int32_t target_hidden = 0;
    int32_t reveal_edge_shown = 0;

    if (request->force_shown)
    {
        state->reveal_session_active = 0;
        target_hidden = 0;
    }
    else if (request->force_hidden)
    {
        state->reveal_session_active = 0;
        target_hidden = 1;
    }
    else if (!request->can_hide || request->hold_shown)
    {
        state->reveal_session_active = 0;
        target_hidden = 0;
    }
    else if (request->pointer_sequence_active)
    {
        target_hidden = 0;
    }
    else if (request->hold_open && !state->target_hidden)
    {
        target_hidden = 0;
    }
    else if (state->reveal_session_active)
    {
        if (!pointer_in_bridge && !pointer_over_bar)
        {
            state->reveal_session_active = 0;
            target_hidden = 1;
            reveal_edge_shown = 1;
        }
    }
    else if (pointer_over_bar)
    {
        target_hidden = 0;
    }
    else
    {
        target_hidden = 1;
        reveal_edge_shown = 1;
    }

    float target_axis = target_hidden
                            ? hidden_position
                            : (vertical ? request->shown_bounds.x : request->shown_bounds.y);

    if (!state->animation_initialized)
    {
        state->animation_initialized = 1;
        state->target_hidden = target_hidden;
        reach_motion_set(y, target_axis);
    }

    if (state->target_hidden != target_hidden)
    {
        state->target_hidden = target_hidden;
        reach_motion_animate_spec_to_at(y, target_axis, request->reveal, now);
    }
    else if (fabsf(y->to - target_axis) >= 0.01f)
    {
        reach_motion_set(y, target_axis);
    }

    result.reveal_transition_active = reach_motion_active_at(y, now);

    reach_rect_f32 animated = request->shown_bounds;
    float animated_axis = reach_motion_value_at(y, now);
    if (vertical)
        animated.x = animated_axis;
    else
        animated.y = animated_axis;
    result.animated_bounds = animated;
    result.reveal_progress = reach_bar_reveal_progress(
        animated_axis, vertical ? request->shown_bounds.x : request->shown_bounds.y,
        hidden_position);
    if (reveal_edge_shown)
    {
        result.reveal_bounds = reach_bar_reveal_edge_bounds(
            request->edge, REACH_BAR_REVEAL_EDGE_THIN, request->reveal_span_inset,
            request->shown_bounds, request->monitor_bounds);
    }
    result.hover_revealed =
        state->reveal_session_active && (pointer_in_bridge || pointer_over_bar) ? 1 : 0;
    result.reveal_edge_shown = reveal_edge_shown;
    result.pointer_observation_active = request->can_hide && !request->force_shown &&
                                                !request->force_hidden && !request->hold_shown &&
                                                !request->pointer_sequence_active &&
                                                !request->hold_open && !target_hidden
                                            ? 1
                                            : 0;
    if (result.pointer_observation_active)
    {
        float left = current_bounds.x < bridge_bounds.x ? current_bounds.x : bridge_bounds.x;
        float top = current_bounds.y < bridge_bounds.y ? current_bounds.y : bridge_bounds.y;
        float current_right = current_bounds.x + current_bounds.width;
        float bridge_right = bridge_bounds.x + bridge_bounds.width;
        float right = current_right > bridge_right ? current_right : bridge_right;
        float current_bottom = current_bounds.y + current_bounds.height;
        float bridge_bottom = bridge_bounds.y + bridge_bounds.height;
        float bottom = current_bottom > bridge_bottom ? current_bottom : bridge_bottom;
        result.pointer_observation_bounds = {left, top, right - left, bottom - top};
    }
    result.visible = target_hidden ? 0 : 1;
    return result;
}
