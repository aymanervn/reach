#include "reach/features/dock.h"

#include "dock_common_state.h"
#include "dock_interaction.h"

#include "dock_common.h"
#include "dock_metrics.h"

#include <math.h>

static int32_t reach_dock_rect_contains(reach_rect_f32 rect, int32_t x, int32_t y)
{
    return (float)x >= rect.x && (float)x <= rect.x + rect.width && (float)y >= rect.y &&
           (float)y <= rect.y + rect.height;
}

reach_rect_f32 reach_dock_resize_edge_rect(const reach_theme *theme,
                                           const reach_dock_layout *layout)
{
    reach_rect_f32 none = {};
    if (layout == nullptr)
    {
        return none;
    }

    float content_top = layout->trigger_button.y;
    for (size_t index = 0; index < layout->app_slot_count; ++index)
    {
        if (layout->app_slots[index].y < content_top)
        {
            content_top = layout->app_slots[index].y;
        }
    }

    float height = layout->native_height * reach_dock_metrics_values.resize_edge_height_ratio;
    if (content_top < height)
    {
        height = content_top;
    }

    float radius = reach_theme_dock_corner_radius(theme, layout->bounds.height);
    float width = layout->bounds.width - radius * 2.0f;
    if (height <= 0.0f || width <= 0.0f)
    {
        return none;
    }

    return {radius, 0.0f, width, height};
}

reach_dock_hit_result reach_dock_hit_test(const reach_dock_layout *layout, int32_t x, int32_t y)
{
    reach_dock_hit_result result = {};
    result.type = REACH_DOCK_HIT_NONE;
    result.index = REACH_MAX_DOCK_ITEMS;

    if (layout == nullptr)
    {
        return result;
    }

    const reach_rect_f32 edge = layout->resize_edge;
    if ((float)x >= edge.x && (float)x < edge.x + edge.width && (float)y >= edge.y &&
        (float)y < edge.y + edge.height)
    {
        result.type = REACH_DOCK_HIT_RESIZE_EDGE;
        return result;
    }

    if (reach_dock_rect_contains(layout->trigger_button, x, y))
    {
        result.type = REACH_DOCK_HIT_TRIGGER;
        return result;
    }

    if (layout->recycle_bin.width > 0.0f && reach_dock_rect_contains(layout->recycle_bin, x, y))
    {
        result.type = REACH_DOCK_HIT_RECYCLE_BIN;
        result.index = REACH_DOCK_RECYCLE_BIN_INDEX;
        return result;
    }

    for (size_t index = 0; index < layout->app_slot_count; ++index)
    {
        if (reach_dock_rect_contains(layout->app_slots[index], x, y))
        {
            result.type = REACH_DOCK_HIT_ITEM;
            result.index = index;
            return result;
        }
    }

    return result;
}

reach_dock_item_action reach_dock_item_action_for_index(const reach_dock_feature_model *model,
                                                        size_t item_index)
{
    reach_dock_item_action action = {};
    action.type = REACH_DOCK_ITEM_ACTION_NONE;

    if (model == nullptr || item_index >= model->item_count)
    {
        return action;
    }

    const reach_dock_item_model *item = &model->items[item_index];

    if (item->window != 0)
    {
        action.type = REACH_DOCK_ITEM_ACTION_FOCUS_WINDOW;
        action.window = item->window;
        return action;
    }

    if (item->application.launch.path[0] != 0)
    {
        action.type = REACH_DOCK_ITEM_ACTION_OPEN_APP;
    }

    return action;
}

float reach_dock_slot_box_x(const reach_theme *theme, const reach_dock_layout *layout, size_t index)
{
    if (theme == nullptr || layout == nullptr || index >= layout->app_slot_count)
    {
        return 0.0f;
    }

    float icon_box_size = reach_theme_icon_box_size(theme, layout->bounds.height);
    return reach_dock_icon_box_for_slot(layout->app_slots[index], icon_box_size).x;
}

float reach_dock_drag_clamped_x(const reach_theme *theme, const reach_dock_layout *layout,
                                int32_t local_cursor_x, float grab_offset_x)
{
    if (theme == nullptr || layout == nullptr || layout->app_slot_count == 0)
    {
        return 0.0f;
    }

    float min_x = reach_dock_slot_box_x(theme, layout, 0);
    float max_x = reach_dock_slot_box_x(theme, layout, layout->app_slot_count - 1);
    float wanted_local_x = (float)local_cursor_x - grab_offset_x;

    if (wanted_local_x < min_x)
    {
        return min_x;
    }
    if (wanted_local_x > max_x)
    {
        return max_x;
    }

    return wanted_local_x;
}

static void reach_dock_drag_begin(reach_dock *dock, size_t index, int32_t x, int32_t y,
                                  const reach_dock_interaction_context *ctx,
                                  reach_dock_interaction_result *out)
{
    reach_dock_state *state = reach_dock_state_mut(dock);

    if (index >= state->model.item_count || reach_draggable_tracking(&state->drag.gesture))
    {
        return;
    }

    float box_x = reach_dock_item_current_x(dock, ctx->theme, ctx->layout, index);
    uint32_t key = reach_dock_item_key_at(&state->model, index);
    uint64_t target = (uint64_t)key;
    reach_draggable_begin(&state->drag.gesture, target, x, y);
    state->drag.target_index = index;
    state->drag.key = key;

    state->drag.grab_offset_x = (float)x - (ctx->layout->bounds.x + box_x);

    state->drag.x = box_x;
    state->drag.preview_active = 1;
    state->drag.preview_pinned = state->model.items[index].pinned;
    state->drag.started_pinned = state->model.items[index].pinned;
    state->drag.started_pin_id =
        state->model.items[index].pinned ? state->model.items[index].pin_id : 0;
    state->drag.pending_active = 0;
    state->drag.pending_key = 0;
    state->drag.pending_pinned = 0;
    reach_drag_velocity_reset(&state->drag.velocity, box_x, reach_motion_now_seconds());
    reach_motion_set(&state->drag.snap, state->drag.x);
}

static size_t reach_dock_drag_reorder_target(const reach_dock_feature_model *model,
                                             const reach_dock_layout *layout, size_t current_index,
                                             float dragged_box_x, int32_t allow_cross_to_pinned,
                                             int32_t *out_pinned)
{
    if (model == nullptr || layout == nullptr || model->item_count == 0 ||
        layout->app_slot_count == 0)
    {
        return REACH_MAX_DOCK_ITEMS;
    }

    size_t count =
        model->item_count < layout->app_slot_count ? model->item_count : layout->app_slot_count;
    if (current_index >= count)
    {
        return REACH_MAX_DOCK_ITEMS;
    }

    size_t pinned_count = 0;
    for (size_t index = 0; index < count; ++index)
    {
        if (model->items[index].pinned)
        {
            ++pinned_count;
        }
    }
    const int32_t current_pinned = model->items[current_index].pinned;
    if (out_pinned != nullptr)
    {
        *out_pinned = current_pinned;
    }

    if (layout->running_separator.width > 0.0f && pinned_count > 0 && pinned_count < count &&
        (current_pinned || allow_cross_to_pinned))
    {
        reach_rect_f32 slots[REACH_MAX_DOCK_ITEMS + 1] = {};
        for (size_t index = 0; index < pinned_count; ++index)
        {
            slots[index] = layout->app_slots[index];
        }
        const float icon_width = layout->app_slots[0].width;
        const float sep_center =
            layout->running_separator.x + layout->running_separator.width * 0.5f;
        slots[pinned_count] = {sep_center - icon_width * 0.5f, layout->app_slots[0].y, icon_width,
                               layout->app_slots[0].height};
        for (size_t index = pinned_count; index < count; ++index)
        {
            slots[index + 1] = layout->app_slots[index];
        }

        const size_t visual_current = current_pinned ? current_index : current_index + 1;
        const size_t visual_target = reach_horizontal_reorder_target(
            slots, count + 1, visual_current, dragged_box_x,
            reach_dock_metrics_values.reorder_neighbor_threshold_ratio);
        if (visual_target == SIZE_MAX)
        {
            return REACH_MAX_DOCK_ITEMS;
        }
        if (current_pinned)
        {
            if (visual_target < pinned_count)
            {
                if (out_pinned != nullptr)
                {
                    *out_pinned = 1;
                }
                return visual_target;
            }
            if (out_pinned != nullptr)
            {
                *out_pinned = 0;
            }
            return visual_target - 1;
        }
        if (visual_target > pinned_count)
        {
            if (out_pinned != nullptr)
            {
                *out_pinned = 0;
            }
            return visual_target - 1;
        }
        if (out_pinned != nullptr)
        {
            *out_pinned = 1;
        }
        return visual_target;
    }

    return reach_dock_reorder_target(model, layout, current_index, dragged_box_x);
}

void reach_dock_item_press(reach_dock *dock, size_t index, int32_t x, int32_t y,
                           const reach_dock_interaction_context *ctx,
                           reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->theme == nullptr ||
        ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_drag_begin(dock, index, x, y, ctx, out);
}

void reach_dock_drag_update(reach_dock *dock, int32_t x, int32_t y,
                            const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->theme == nullptr ||
        ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.gesture))
    {
        return;
    }

    reach_draggable_result gesture = {};
    reach_draggable_update(&state->drag.gesture, x, y, 36, &gesture);
    if (!gesture.moved)
    {
        return;
    }

    int32_t local_cursor_x = static_cast<int32_t>((float)x - ctx->layout->bounds.x);
    float next_drag_x = reach_dock_drag_clamped_x(ctx->theme, ctx->layout, local_cursor_x,
                                                  state->drag.grab_offset_x);

    if (fabsf(next_drag_x - state->drag.x) >= 0.5f)
    {
        state->drag.x = next_drag_x;
        out->redraw = 1;
    }
    reach_drag_velocity_sample(&state->drag.velocity, state->drag.x, reach_motion_now_seconds());

    float dragged_box_x = state->drag.x;

    size_t current = reach_dock_feature_model_find_item_key(&state->model, state->drag.key);
    if (current >= state->model.item_count)
    {
        return;
    }

    const int32_t can_pin =
        state->drag.started_pinned || state->model.items[current].application.launch.path[0] != 0;
    int32_t target_pinned = state->drag.preview_pinned;
    size_t target = reach_dock_drag_reorder_target(&state->model, ctx->layout, current,
                                                   dragged_box_x, can_pin, &target_pinned);

    if (target != REACH_MAX_DOCK_ITEMS &&
        (target != current || target_pinned != state->drag.preview_pinned))
    {
        size_t order_current =
            reach_dock_feature_model_find_order_key(&state->model, state->drag.key);
        state->drag.preview_pinned = target_pinned;
        if (order_current != REACH_MAX_DOCK_ITEMS && target != order_current)
        {
            reach_dock_feature_model_move_order(&state->model, order_current, target);
        }
        state->drag.target_index = target;
        out->rebuild_items = 1;
        out->redraw = 1;
        return;
    }
}

void reach_dock_drag_end(reach_dock *dock, const reach_dock_interaction_context *ctx,
                         reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->theme == nullptr ||
        ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.gesture))
    {
        return;
    }

    uint32_t drag_key = state->drag.key;
    size_t target_index = reach_dock_feature_model_find_item_key(&state->model, drag_key);
    int32_t started_pinned = state->drag.started_pinned;
    uint32_t pin_id = state->drag.started_pin_id;
    int32_t final_pinned = state->drag.preview_active ? state->drag.preview_pinned : started_pinned;
    int32_t moved = reach_draggable_moved(&state->drag.gesture);

    reach_draggable_end(&state->drag.gesture, nullptr);
    state->drag.preview_active = 0;
    out->redraw = 1;

    if (moved && target_index < ctx->layout->app_slot_count)
    {
        float target_x = reach_dock_slot_box_x(ctx->theme, ctx->layout, target_index);

        double now = reach_motion_now_seconds();
        reach_motion_start_spec_at(
            &state->drag.snap, state->drag.x, target_x,
            reach_drag_velocity_release(&state->drag.velocity, now),
            reach_theme_motion_preset(ctx->theme != nullptr ? ctx->theme : reach_theme_default(),
                                      REACH_MOTION_PRESET_SNAPPY),
            now);
    }
    else
    {
        state->drag.target_index = REACH_MAX_DOCK_ITEMS;
        state->drag.key = {};
        reach_motion_set(&state->drag.snap, state->drag.x);
    }

    if (moved && started_pinned)
    {
        if (!final_pinned && pin_id != 0)
        {
            out->unpin = 1;
            out->unpin_id = pin_id;
            state->drag.pending_active = 1;
            state->drag.pending_key = drag_key;
            state->drag.pending_pinned = 0;
        }
        else if (final_pinned && pin_id != 0)
        {
            size_t target_pinned_index =
                reach_dock_feature_model_pinned_order_index(&state->model, pin_id);
            if (target_pinned_index != REACH_MAX_DOCK_ITEMS)
            {
                out->move_pin = 1;
                out->move_pin_id = pin_id;
                out->move_pin_target = target_pinned_index;
            }
        }
    }
    else if (moved && !started_pinned && final_pinned && target_index < state->model.item_count)
    {
        out->pin = 1;
        out->pin_item_index = target_index;
        out->pin_insert_index = target_index;
        state->drag.pending_active = 1;
        state->drag.pending_key = drag_key;
        state->drag.pending_pinned = 1;
    }
}

void reach_dock_drag_cancel(reach_dock *dock, const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->theme == nullptr ||
        ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.gesture))
    {
        return;
    }

    int32_t compartment_changed =
        state->drag.preview_active && state->drag.preview_pinned != state->drag.started_pinned;
    size_t target_index = reach_dock_feature_model_find_item_key(&state->model, state->drag.key);
    int32_t moved = reach_draggable_moved(&state->drag.gesture);

    reach_draggable_end(&state->drag.gesture, nullptr);
    state->drag.preview_active = 0;
    state->drag.pending_active = 0;
    state->drag.pending_key = 0;
    state->drag.pending_pinned = 0;
    out->redraw = 1;
    if (compartment_changed)
    {
        out->rebuild_items = 1;
    }

    if (moved && target_index < ctx->layout->app_slot_count)
    {
        float target_x = reach_dock_slot_box_x(ctx->theme, ctx->layout, target_index);
        double now = reach_motion_now_seconds();
        reach_motion_start_spec_at(
            &state->drag.snap, state->drag.x, target_x,
            reach_drag_velocity_release(&state->drag.velocity, now),
            reach_theme_motion_preset(ctx->theme != nullptr ? ctx->theme : reach_theme_default(),
                                      REACH_MOTION_PRESET_SNAPPY),
            now);
    }
    else
    {
        state->drag.target_index = REACH_MAX_DOCK_ITEMS;
        state->drag.key = {};
        reach_motion_set(&state->drag.snap, state->drag.x);
    }
}

size_t reach_dock_reorder_target(const reach_dock_feature_model *model,
                                 const reach_dock_layout *layout, size_t current_index,
                                 float dragged_box_x)
{
    if (model == nullptr || layout == nullptr || model->item_count == 0 ||
        layout->app_slot_count == 0)
    {
        return REACH_MAX_DOCK_ITEMS;
    }

    size_t count =
        model->item_count < layout->app_slot_count ? model->item_count : layout->app_slot_count;

    if (current_index >= count)
    {
        return REACH_MAX_DOCK_ITEMS;
    }

    size_t pinned_count = 0;
    for (size_t index = 0; index < count; ++index)
    {
        if (model->items[index].pinned)
        {
            ++pinned_count;
        }
    }
    const int32_t current_pinned = model->items[current_index].pinned;
    const size_t begin = current_pinned ? 0 : pinned_count;
    const size_t range_count = current_pinned ? pinned_count : count - pinned_count;
    if (range_count <= 1 || current_index < begin || current_index >= begin + range_count)
    {
        return current_index;
    }

    size_t local_target = reach_horizontal_reorder_target(
        layout->app_slots + begin, range_count, current_index - begin, dragged_box_x,
        reach_dock_metrics_values.reorder_neighbor_threshold_ratio);
    return local_target == SIZE_MAX ? REACH_MAX_DOCK_ITEMS : begin + local_target;
}
