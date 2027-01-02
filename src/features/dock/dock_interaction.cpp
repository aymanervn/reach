#include "dock_internal.h"

#include "dock_common_state.h"
#include "dock_interaction.h"

#include "dock_common.h"
#include "dock_metrics.h"

#include <math.h>

reach_rect_f32 reach_dock_resize_edge_rect(const reach_dock_layout *layout)
{
    reach_rect_f32 none = {};
    if (layout == nullptr)
    {
        return none;
    }

    if (reach_dock_position_is_vertical(layout->position))
    {
        float content_right = layout->trigger_button.x + layout->trigger_button.width;
        float content_left = layout->trigger_button.x;
        for (size_t index = 0; index < layout->app_slot_count; ++index)
        {
            if (layout->app_slots[index].x + layout->app_slots[index].width > content_right)
            {
                content_right = layout->app_slots[index].x + layout->app_slots[index].width;
            }
            if (layout->app_slots[index].x < content_left)
            {
                content_left = layout->app_slots[index].x;
            }
        }

        float depth = layout->native_height * reach_dock_metrics_values.resize_edge_height_ratio;
        float radius = reach_dock_corner_radius(layout->bounds.width);
        float height = layout->bounds.height - radius * 2.0f;
        if (layout->position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            depth = fminf(depth, layout->bounds.width - content_right);
            if (depth <= 0.0f || height <= 0.0f)
            {
                return none;
            }
            return {layout->bounds.width - depth, radius, depth, height};
        }
        depth = fminf(depth, content_left);
        if (depth <= 0.0f || height <= 0.0f)
        {
            return none;
        }
        return {0.0f, radius, depth, height};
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

    float radius = reach_dock_corner_radius(layout->bounds.height);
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
    result.index = SIZE_MAX;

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

    if (reach_rect_contains_inclusive(layout->trigger_button, (float)x, (float)y))
    {
        result.type = REACH_DOCK_HIT_TRIGGER;
        return result;
    }

    if (layout->recycle_bin.width > 0.0f &&
        reach_rect_contains_inclusive(layout->recycle_bin, (float)x, (float)y))
    {
        result.type = REACH_DOCK_HIT_RECYCLE_BIN;
        result.index = REACH_DOCK_RECYCLE_BIN_INDEX;
        return result;
    }

    for (size_t index = 0; index < layout->app_slot_count; ++index)
    {
        if (reach_rect_contains_inclusive(layout->app_slots[index], (float)x, (float)y))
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

float reach_dock_slot_box_x(const reach_dock_layout *layout, size_t index)
{
    if (layout == nullptr || index >= layout->app_slot_count)
    {
        return 0.0f;
    }

    float icon_box_size = reach_dock_icon_box_size(reach_dock_layout_thickness(layout));
    reach_rect_f32 box = reach_dock_icon_box_for_slot(layout->app_slots[index], icon_box_size);
    return reach_dock_position_is_vertical(layout->position) ? box.y : box.x;
}

static void reach_dock_drag_begin(reach_dock *dock, size_t index, int32_t x, int32_t y,
                                  const reach_dock_interaction_context *ctx,
                                  reach_dock_interaction_result *out)
{
    reach_dock_state *state = reach_dock_state_mut(dock);

    if (index >= state->model.item_count || reach_draggable_tracking(&state->drag.item.gesture))
    {
        return;
    }

    float box_x = reach_dock_item_current_x(dock, ctx->layout, index);
    uint32_t key = reach_dock_item_key_at(&state->model, index);
    const float cursor = reach_dock_position_is_vertical(ctx->layout->position)
                             ? (float)y - ctx->layout->bounds.y
                             : (float)x - ctx->layout->bounds.x;
    reach_reorder_drag_begin(&state->drag.item, reach_dock_reorder_key(key), x, y, cursor, box_x,
                             reach_motion_now_seconds());
    state->drag.target_index = index;
    state->drag.preview_active = 1;
    state->drag.preview_pinned = state->model.items[index].pinned;
    state->drag.started_pinned = state->model.items[index].pinned;
    state->drag.started_pin_id =
        state->model.items[index].pinned ? state->model.items[index].pin_id : 0;
    state->drag.pending_active = 0;
    state->drag.pending_key = 0;
    state->drag.pending_pinned = 0;
    state->drag.pending_deadline = 0.0;
}

static size_t reach_dock_drag_reorder_target(const reach_dock_feature_model *model,
                                             const reach_dock_layout *layout, size_t current_index,
                                             float dragged_box_x, int32_t allow_cross_to_pinned,
                                             int32_t *out_pinned)
{
    if (model == nullptr || layout == nullptr || model->item_count == 0 ||
        layout->app_slot_count == 0)
    {
        return SIZE_MAX;
    }

    size_t count =
        model->item_count < layout->app_slot_count ? model->item_count : layout->app_slot_count;
    if (current_index >= count)
    {
        return SIZE_MAX;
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
        const int32_t vertical = reach_dock_position_is_vertical(layout->position);
        std::vector<reach_rect_f32> slots(count + 1);
        for (size_t index = 0; index < pinned_count; ++index)
        {
            slots[index] = layout->app_slots[index];
        }
        const float icon_width = layout->app_slots[0].width;
        if (vertical)
        {
            const float sep_center =
                layout->running_separator.y + layout->running_separator.height * 0.5f;
            slots[pinned_count] = {layout->app_slots[0].x,
                                   sep_center - layout->app_slots[0].height * 0.5f, icon_width,
                                   layout->app_slots[0].height};
        }
        else
        {
            const float sep_center =
                layout->running_separator.x + layout->running_separator.width * 0.5f;
            slots[pinned_count] = {sep_center - icon_width * 0.5f, layout->app_slots[0].y,
                                   icon_width, layout->app_slots[0].height};
        }
        for (size_t index = pinned_count; index < count; ++index)
        {
            slots[index + 1] = layout->app_slots[index];
        }

        const size_t visual_current = current_pinned ? current_index : current_index + 1;
        const size_t visual_target =
            (vertical ? reach_vertical_reorder_target(slots.data(), count + 1, visual_current,
                                                      dragged_box_x)
                      : reach_horizontal_reorder_target(slots.data(), count + 1, visual_current,
                                                        dragged_box_x));
        if (visual_target == SIZE_MAX)
        {
            return SIZE_MAX;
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
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_drag_begin(dock, index, x, y, ctx, out);
}

void reach_dock_drag_update(reach_dock *dock, int32_t x, int32_t y,
                            const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.item.gesture))
    {
        return;
    }

    reach_draggable_result gesture = {};
    reach_draggable_update(&state->drag.item.gesture, x, y, &gesture);
    if (!gesture.moved || ctx->layout->app_slot_count == 0)
    {
        return;
    }

    const int32_t local_cursor = reach_dock_position_is_vertical(ctx->layout->position)
                                     ? static_cast<int32_t>((float)y - ctx->layout->bounds.y)
                                     : static_cast<int32_t>((float)x - ctx->layout->bounds.x);
    out->redraw |= reach_reorder_drag_move(
        &state->drag.item, (float)local_cursor, reach_dock_slot_box_x(ctx->layout, 0),
        reach_dock_slot_box_x(ctx->layout, ctx->layout->app_slot_count - 1),
        reach_motion_now_seconds());

    float dragged_box_x = state->drag.item.position;
    uint32_t drag_key = reach_dock_drag_item_key(&state->drag);

    size_t current = reach_dock_feature_model_find_item_key(&state->model, drag_key);
    if (current >= state->model.item_count)
    {
        return;
    }

    const int32_t can_pin =
        state->drag.started_pinned || (!state->model.items[current].pinning_prevented &&
                                       state->model.items[current].application.launch.path[0] != 0);
    int32_t target_pinned = state->drag.preview_pinned;
    size_t target = reach_dock_drag_reorder_target(&state->model, ctx->layout, current,
                                                   dragged_box_x, can_pin, &target_pinned);

    if (target != SIZE_MAX && (target != current || target_pinned != state->drag.preview_pinned))
    {
        size_t order_current = reach_dock_feature_model_find_order_key(&state->model, drag_key);
        state->drag.preview_pinned = target_pinned;
        if (order_current != SIZE_MAX && target != order_current)
        {
            reach_dock_feature_model_move_order(&state->model, order_current, target);
        }
        state->drag.target_index = target;
        out->rebuild_items = 1;
        out->redraw = 1;
        return;
    }
}

static int32_t reach_dock_drag_release(reach_dock_state *state,
                                       const reach_dock_interaction_context *ctx,
                                       size_t target_index)
{
    int32_t has_slot = target_index < ctx->layout->app_slot_count;
    float rest = has_slot ? reach_dock_slot_box_x(ctx->layout, target_index) : 0.0f;
    int32_t moved = reach_reorder_drag_release(&state->drag.item, has_slot ? &rest : nullptr,
                                               reach_motion_now_seconds());
    if (!moved || !has_slot)
    {
        state->drag.target_index = SIZE_MAX;
    }
    return moved;
}

void reach_dock_drag_end(reach_dock *dock, const reach_dock_interaction_context *ctx,
                         reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.item.gesture))
    {
        return;
    }

    uint32_t drag_key = reach_dock_drag_item_key(&state->drag);
    size_t target_index = reach_dock_feature_model_find_item_key(&state->model, drag_key);
    int32_t started_pinned = state->drag.started_pinned;
    uint32_t pin_id = state->drag.started_pin_id;
    int32_t final_pinned = state->drag.preview_active ? state->drag.preview_pinned : started_pinned;
    int32_t moved = reach_dock_drag_release(state, ctx, target_index);
    state->drag.preview_active = 0;
    out->redraw = 1;

    if (moved && started_pinned)
    {
        if (!final_pinned && pin_id != 0)
        {
            out->unpin = 1;
            out->unpin_id = pin_id;
            state->drag.pending_active = 1;
            state->drag.pending_key = drag_key;
            state->drag.pending_pinned = 0;
            state->drag.pending_deadline = reach_motion_now_seconds() + 1.0;
        }
        else if (final_pinned && pin_id != 0)
        {
            size_t target_pinned_index =
                reach_dock_feature_model_pinned_order_index(&state->model, pin_id);
            if (target_pinned_index != SIZE_MAX)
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
        state->drag.pending_deadline = reach_motion_now_seconds() + 1.0;
    }
}

void reach_dock_drag_cancel(reach_dock *dock, const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out)
{
    if (dock == nullptr || ctx == nullptr || out == nullptr || ctx->layout == nullptr)
    {
        return;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (!reach_draggable_tracking(&state->drag.item.gesture))
    {
        return;
    }

    int32_t compartment_changed =
        state->drag.preview_active && state->drag.preview_pinned != state->drag.started_pinned;
    size_t target_index = reach_dock_feature_model_find_item_key(
        &state->model, reach_dock_drag_item_key(&state->drag));
    int32_t moved = reach_dock_drag_release(state, ctx, target_index);
    state->drag.preview_active = 0;
    state->drag.pending_active = 0;
    state->drag.pending_key = 0;
    state->drag.pending_pinned = 0;
    state->drag.pending_deadline = 0.0;
    out->redraw = 1;
    if (compartment_changed)
    {
        out->rebuild_items = 1;
    }
}

size_t reach_dock_reorder_target(const reach_dock_feature_model *model,
                                 const reach_dock_layout *layout, size_t current_index,
                                 float dragged_box_x)
{
    if (model == nullptr || layout == nullptr || model->item_count == 0 ||
        layout->app_slot_count == 0)
    {
        return SIZE_MAX;
    }

    size_t count =
        model->item_count < layout->app_slot_count ? model->item_count : layout->app_slot_count;

    if (current_index >= count)
    {
        return SIZE_MAX;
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

    size_t local_target =
        reach_dock_position_is_vertical(layout->position)
            ? reach_vertical_reorder_target(layout->app_slots.data() + begin, range_count,
                                            current_index - begin, dragged_box_x)
            : reach_horizontal_reorder_target(layout->app_slots.data() + begin, range_count,
                                              current_index - begin, dragged_box_x);
    return local_target == SIZE_MAX ? SIZE_MAX : begin + local_target;
}
