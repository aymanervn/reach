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
    reach_drag_velocity_reset(&state->drag.velocity, box_x, reach_motion_now_seconds());
    reach_motion_set(&state->drag.snap, state->drag.x);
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

    size_t current = reach_dock_feature_model_find_order_key(&state->model, state->drag.key);

    size_t target = reach_dock_reorder_target(&state->model, ctx->layout, current, dragged_box_x);

    if (target != REACH_MAX_DOCK_ITEMS && target != state->drag.target_index)
    {
        if (current != REACH_MAX_DOCK_ITEMS)
        {
            reach_dock_feature_model_move_order(&state->model, current, target);
            out->rebuild_items = 1;
        }

        state->drag.target_index = target;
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

    size_t target_index = reach_dock_feature_model_find_item_key(&state->model, state->drag.key);
    uint32_t pin_id = target_index < state->model.item_count
                          ? reach_dock_feature_model_item_pin_id(&state->model, target_index)
                          : 0;
    int32_t dragged_pinned = pin_id != 0;
    int32_t moved = reach_draggable_moved(&state->drag.gesture);
    size_t target_pinned_index =
        dragged_pinned ? reach_dock_feature_model_pinned_order_index(&state->model, pin_id)
                       : REACH_MAX_DOCK_ITEMS;

    float dragged_center_x = state->drag.x;
    if (ctx->layout->app_slot_count > 0)
    {
        dragged_center_x += ctx->layout->app_slots[0].width * 0.5f;
    }
    size_t pinned_count = 0;
    for (size_t index = 0; index < state->model.item_count; ++index)
    {
        if (state->model.items[index].pinned)
        {
            ++pinned_count;
        }
    }
    float separator_x = 0.0f;
    if (ctx->layout->running_separator.width > 0.0f)
    {
        separator_x =
            ctx->layout->running_separator.x + ctx->layout->running_separator.width * 0.5f;
    }
    else if (pinned_count > 0 && pinned_count <= ctx->layout->app_slot_count)
    {
        const reach_rect_f32 &last_pin = ctx->layout->app_slots[pinned_count - 1];
        separator_x = last_pin.x + last_pin.width;
    }
    else
    {
        separator_x = ctx->layout->trigger_button.x + ctx->layout->trigger_button.width;
    }

    reach_draggable_end(&state->drag.gesture, nullptr);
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

    if (moved && dragged_pinned)
    {
        if (dragged_center_x > separator_x)
        {
            out->unpin = 1;
            out->unpin_id = pin_id;
        }
        else if (target_pinned_index != REACH_MAX_DOCK_ITEMS)
        {
            out->move_pin = 1;
            out->move_pin_id = pin_id;
            out->move_pin_target = target_pinned_index;
        }
    }
    else if (moved && !dragged_pinned && target_index < state->model.item_count &&
             dragged_center_x < separator_x)
    {
        size_t insert_index = 0;
        for (size_t index = 0; index < pinned_count && index < ctx->layout->app_slot_count; ++index)
        {
            float slot_center =
                ctx->layout->app_slots[index].x + ctx->layout->app_slots[index].width * 0.5f;
            if (dragged_center_x > slot_center)
            {
                insert_index = index + 1;
            }
        }
        out->pin = 1;
        out->pin_item_index = target_index;
        out->pin_insert_index = insert_index;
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
