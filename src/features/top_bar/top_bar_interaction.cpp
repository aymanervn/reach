#include "reach/features/top_bar.h"

#include "top_bar_common.h"
#include "top_bar_now_playing.h"

static int32_t reach_top_bar_rect_contains(reach_rect_f32 rect, int32_t x, int32_t y)
{
    return rect.width > 0.0f && rect.height > 0.0f && (float)x >= rect.x &&
           (float)x <= rect.x + rect.width && (float)y >= rect.y &&
           (float)y <= rect.y + rect.height;
}

static size_t reach_top_bar_workspace_slot_at(const reach_top_bar_layout *layout, int32_t local_x,
                                              int32_t local_y)
{
    if (layout == nullptr || layout->workspace_slot_count == 0 ||
        !layout->pill_visible[REACH_TOP_BAR_PILL_CURRENT_APP] || local_y < 0 ||
        (float)local_y > layout->bounds.height)
    {
        return SIZE_MAX;
    }
    for (size_t index = 0; index < layout->workspace_slot_count && index < REACH_MAX_WORKSPACES;
         ++index)
    {
        reach_rect_f32 slot = layout->workspace_slots[index];
        if (slot.width <= 0.0f || slot.height <= 0.0f)
        {
            continue;
        }
        float left = slot.x;
        float right = slot.x + slot.width;
        if (index > 0)
        {
            reach_rect_f32 previous = layout->workspace_slots[index - 1];
            left = (previous.x + previous.width + slot.x) * 0.5f;
        }
        if (index + 1 < layout->workspace_slot_count)
        {
            reach_rect_f32 next = layout->workspace_slots[index + 1];
            right = (slot.x + slot.width + next.x) * 0.5f;
        }
        if ((float)local_x >= left && (float)local_x <= right)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

reach_top_bar_pointer_region reach_top_bar_hit_test(const reach_top_bar_layout *layout,
                                                    int32_t local_x, int32_t local_y)
{
    if (layout == nullptr)
    {
        return REACH_TOP_BAR_POINTER_REGION_NONE;
    }
    if (reach_top_bar_rect_contains(layout->power_button, local_x, local_y))
    {
        return REACH_TOP_BAR_POINTER_REGION_POWER_BUTTON;
    }
    if (reach_top_bar_tray_icon_at(layout, local_x, local_y) < layout->tray_icon_count)
    {
        return REACH_TOP_BAR_POINTER_REGION_TRAY_ICON;
    }
    if (reach_top_bar_rect_contains(layout->tray_overflow_button, local_x, local_y))
    {
        return REACH_TOP_BAR_POINTER_REGION_TRAY_OVERFLOW;
    }
    if (reach_top_bar_rect_contains(layout->quick_settings_button, local_x, local_y))
    {
        return REACH_TOP_BAR_POINTER_REGION_QUICK_SETTINGS_BUTTON;
    }
    if (reach_top_bar_rect_contains(layout->language_button, local_x, local_y))
    {
        return REACH_TOP_BAR_POINTER_REGION_LANGUAGE_BUTTON;
    }
    if (reach_top_bar_rect_contains(layout->battery_button, local_x, local_y))
    {
        return REACH_TOP_BAR_POINTER_REGION_BATTERY_BUTTON;
    }
    if (reach_top_bar_workspace_slot_at(layout, local_x, local_y) < layout->workspace_slot_count)
    {
        return REACH_TOP_BAR_POINTER_REGION_WORKSPACE;
    }
    return REACH_TOP_BAR_POINTER_REGION_NONE;
}

size_t reach_top_bar_tray_icon_at(const reach_top_bar_layout *layout, int32_t local_x,
                                  int32_t local_y)
{
    if (layout == nullptr)
    {
        return REACH_TOP_BAR_MAX_TRAY_ICONS;
    }
    for (size_t index = 0; index < layout->tray_icon_count; ++index)
    {
        if (reach_top_bar_rect_contains(layout->tray_icons[index], local_x, local_y))
        {
            return index;
        }
    }
    return REACH_TOP_BAR_MAX_TRAY_ICONS;
}

reach_pressable_feedback_style reach_top_bar_pressable_feedback(reach_top_bar *top_bar)
{
    reach_pressable_feedback_style feedback = {};
    if (top_bar != nullptr)
    {
        feedback.motion = &top_bar->press_feedback;
        feedback.pressed_value = 0.50f;
    }
    return feedback;
}

static int32_t reach_top_bar_set_workspace_scale(reach_top_bar *top_bar, size_t slot, float target)
{
    if (top_bar == nullptr || slot >= REACH_MAX_WORKSPACES)
    {
        return 0;
    }
    reach_motion *motion = &top_bar->workspace_scale[slot];
    if (motion->generation != 0 && motion->to == target)
    {
        return 0;
    }
    reach_motion_animate_spec_to_at(motion, target, top_bar->snappy_spec,
                                    reach_motion_now_seconds());
    return 1;
}

static void reach_top_bar_release_workspace_scale(reach_top_bar *top_bar,
                                                  reach_top_bar_event_result *out)
{
    if (top_bar == nullptr)
    {
        return;
    }
    size_t slot = top_bar->pressed_workspace_slot;
    top_bar->pressed_workspace_slot = SIZE_MAX;
    if (slot < REACH_MAX_WORKSPACES && reach_top_bar_set_workspace_scale(top_bar, slot, 1.0f) &&
        out != nullptr)
    {
        out->redraw = 1;
    }
}

static uint64_t reach_top_bar_pressable_target(reach_top_bar_pointer_region region, uint32_t detail)
{
    return region == REACH_TOP_BAR_POINTER_REGION_NONE
               ? REACH_PRESSABLE_TARGET_NONE
               : (static_cast<uint64_t>(region) << 32) | detail;
}

static reach_top_bar_pointer_region reach_top_bar_pressable_region(uint64_t target)
{
    return target == REACH_PRESSABLE_TARGET_NONE
               ? REACH_TOP_BAR_POINTER_REGION_NONE
               : static_cast<reach_top_bar_pointer_region>(target >> 32);
}

static uint32_t reach_top_bar_pressable_detail(uint64_t target)
{
    return static_cast<uint32_t>(target);
}

static size_t reach_top_bar_inline_tray_index(const reach_top_bar *top_bar, uint32_t id)
{
    if (top_bar == nullptr)
    {
        return REACH_TOP_BAR_MAX_TRAY_ICONS;
    }
    for (size_t index = 0; index < top_bar->state.tray_item_count; ++index)
    {
        if (top_bar->state.tray_items[index].id == id)
        {
            return index;
        }
    }
    return REACH_TOP_BAR_MAX_TRAY_ICONS;
}

static size_t reach_top_bar_tray_order_index(const reach_top_bar *top_bar, uint32_t id)
{
    if (top_bar == nullptr)
    {
        return REACH_MAX_TRAY_ITEMS;
    }
    for (size_t index = 0; index < top_bar->tray_order_count; ++index)
    {
        if (top_bar->tray_order[index] == id)
        {
            return index;
        }
    }
    return REACH_MAX_TRAY_ITEMS;
}

float reach_top_bar_tray_item_current_x(const reach_top_bar *top_bar, size_t index)
{
    if (top_bar == nullptr || index >= top_bar->state.layout.tray_icon_count)
    {
        return 0.0f;
    }
    if (top_bar->state.tray_items[index].id == top_bar->tray_drag.item_id &&
        reach_motion_active(&top_bar->tray_drag.snap))
        return reach_motion_value(&top_bar->tray_drag.snap);
    return reach_motion_active(&top_bar->tray_x[index])
               ? reach_motion_value(&top_bar->tray_x[index])
               : top_bar->state.layout.tray_icons[index].x;
}

size_t reach_top_bar_tray_dragged_index(const reach_top_bar *top_bar)
{
    return top_bar != nullptr && (reach_draggable_tracking(&top_bar->tray_drag.gesture) ||
                                  reach_motion_active(&top_bar->tray_drag.snap))
               ? reach_top_bar_inline_tray_index(top_bar, top_bar->tray_drag.item_id)
               : REACH_TOP_BAR_MAX_TRAY_ICONS;
}

typedef struct reach_top_bar_tray_x_snapshot
{
    uint32_t ids[REACH_TOP_BAR_MAX_TRAY_ICONS];
    float x[REACH_TOP_BAR_MAX_TRAY_ICONS];
    size_t count;
} reach_top_bar_tray_x_snapshot;

static reach_top_bar_tray_x_snapshot reach_top_bar_tray_x_snapshot_take(reach_top_bar *top_bar)
{
    reach_top_bar_tray_x_snapshot snapshot = {};
    if (top_bar == nullptr)
    {
        return snapshot;
    }
    snapshot.count = top_bar->state.tray_item_count;
    for (size_t index = 0; index < snapshot.count; ++index)
    {
        snapshot.ids[index] = top_bar->state.tray_items[index].id;
        snapshot.x[index] = reach_top_bar_tray_item_current_x(top_bar, index);
    }
    return snapshot;
}

static float reach_top_bar_tray_x_snapshot_find(const reach_top_bar_tray_x_snapshot *snapshot,
                                                uint32_t id, float fallback)
{
    if (snapshot == nullptr)
    {
        return fallback;
    }
    for (size_t index = 0; index < snapshot->count; ++index)
    {
        if (snapshot->ids[index] == id)
        {
            return snapshot->x[index];
        }
    }
    return fallback;
}

static void reach_top_bar_move_tray_item(reach_top_bar *top_bar, size_t source, size_t target)
{
    if (top_bar == nullptr || source >= top_bar->state.tray_item_count ||
        target >= top_bar->state.tray_item_count || source == target)
    {
        return;
    }

    reach_top_bar_tray_x_snapshot snapshot = reach_top_bar_tray_x_snapshot_take(top_bar);
    reach_top_bar_tray_item moved = top_bar->state.tray_items[source];
    if (source < target)
    {
        for (size_t index = source; index < target; ++index)
        {
            top_bar->state.tray_items[index] = top_bar->state.tray_items[index + 1];
        }
    }
    else
    {
        for (size_t index = source; index > target; --index)
        {
            top_bar->state.tray_items[index] = top_bar->state.tray_items[index - 1];
        }
    }
    top_bar->state.tray_items[target] = moved;

    size_t order_source = reach_top_bar_tray_order_index(top_bar, moved.id);
    if (order_source < top_bar->tray_order_count)
    {
        uint32_t ordered_id = top_bar->tray_order[order_source];
        if (order_source < target)
        {
            for (size_t index = order_source; index < target; ++index)
            {
                top_bar->tray_order[index] = top_bar->tray_order[index + 1];
            }
        }
        else
        {
            for (size_t index = order_source; index > target; --index)
            {
                top_bar->tray_order[index] = top_bar->tray_order[index - 1];
            }
        }
        top_bar->tray_order[target] = ordered_id;
    }

    for (size_t index = 0; index < top_bar->state.tray_item_count; ++index)
    {
        float target_x = top_bar->state.layout.tray_icons[index].x;
        if (top_bar->state.tray_items[index].id == top_bar->tray_drag.item_id)
        {
            reach_motion_set(&top_bar->tray_x[index], target_x);
            continue;
        }
        float start_x = reach_top_bar_tray_x_snapshot_find(
            &snapshot, top_bar->state.tray_items[index].id, target_x);
        reach_motion_start_spec_at(&top_bar->tray_x[index], start_x, target_x, 0,
                                   top_bar->snappy_spec, reach_motion_now_seconds());
    }
}

static void reach_top_bar_tray_drag_begin(reach_top_bar *top_bar, size_t index, int32_t x,
                                          int32_t y, uint64_t target)
{
    if (top_bar == nullptr || index >= top_bar->state.tray_item_count ||
        reach_draggable_tracking(&top_bar->tray_drag.gesture))
    {
        return;
    }
    float item_x = reach_top_bar_tray_item_current_x(top_bar, index);
    reach_draggable_begin(&top_bar->tray_drag.gesture, target, x, y);
    top_bar->tray_drag.item_id = top_bar->state.tray_items[index].id;
    top_bar->tray_drag.x = item_x;
    top_bar->tray_drag.grab_offset_x = (float)x - top_bar->tray_drag.x;
    reach_drag_velocity_reset(&top_bar->tray_drag.velocity, top_bar->tray_drag.x,
                              reach_motion_now_seconds());
    reach_motion_set(&top_bar->tray_drag.snap, top_bar->tray_drag.x);
}

static int32_t reach_top_bar_tray_drag_end(reach_top_bar *top_bar)
{
    if (top_bar == nullptr || !reach_draggable_tracking(&top_bar->tray_drag.gesture))
    {
        return 0;
    }
    int32_t moved = reach_draggable_moved(&top_bar->tray_drag.gesture);
    reach_draggable_end(&top_bar->tray_drag.gesture, nullptr);
    size_t index = reach_top_bar_inline_tray_index(top_bar, top_bar->tray_drag.item_id);
    if (moved && index < top_bar->state.layout.tray_icon_count)
    {
        double now = reach_motion_now_seconds();
        reach_motion_start_spec_at(&top_bar->tray_drag.snap, top_bar->tray_drag.x,
                                   top_bar->state.layout.tray_icons[index].x,
                                   reach_drag_velocity_release(&top_bar->tray_drag.velocity, now),
                                   top_bar->snappy_spec, now);
    }
    else
    {
        top_bar->tray_drag.item_id = 0;
    }
    return moved;
}

static uint64_t reach_top_bar_pressable_target_at(reach_top_bar *top_bar, int32_t local_x,
                                                  int32_t local_y, reach_pointer_button button)
{
    if (button == REACH_POINTER_BUTTON_PRIMARY)
    {
        reach_now_playing_action media = reach_top_bar_now_playing_action_at(
            reach_top_bar_now_playing_subfeature(top_bar), local_x, local_y);
        if (media != REACH_NOW_PLAYING_ACTION_NONE)
        {
            return reach_top_bar_pressable_target(REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING,
                                                  static_cast<uint32_t>(media));
        }
        if (reach_top_bar_now_playing_source_at(reach_top_bar_now_playing_subfeature(top_bar),
                                                local_x, local_y))
        {
            return reach_top_bar_pressable_target(REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING, 0);
        }
        if (reach_top_bar_now_playing_idle_at(reach_top_bar_now_playing_subfeature(top_bar),
                                              local_x, local_y))
        {
            return reach_top_bar_pressable_target(REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING, 0xFFFF);
        }
    }
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    reach_top_bar_pointer_region region =
        reach_top_bar_hit_test(state != nullptr ? &state->layout : nullptr, local_x, local_y);
    if (button == REACH_POINTER_BUTTON_SECONDARY &&
        region != REACH_TOP_BAR_POINTER_REGION_TRAY_ICON)
    {
        return REACH_PRESSABLE_TARGET_NONE;
    }
    uint32_t detail = 0;
    if (region == REACH_TOP_BAR_POINTER_REGION_TRAY_ICON && state != nullptr)
    {
        size_t index = reach_top_bar_tray_icon_at(&state->layout, local_x, local_y);
        if (index >= state->tray_item_count)
        {
            return REACH_PRESSABLE_TARGET_NONE;
        }
        detail = state->tray_items[index].id;
    }
    if (region == REACH_TOP_BAR_POINTER_REGION_WORKSPACE)
    {
        if (button != REACH_POINTER_BUTTON_PRIMARY || state == nullptr)
        {
            return REACH_PRESSABLE_TARGET_NONE;
        }
        size_t slot = reach_top_bar_workspace_slot_at(&state->layout, local_x, local_y);
        if (slot >= state->layout.workspace_slot_count)
        {
            return REACH_PRESSABLE_TARGET_NONE;
        }
        detail = state->layout.workspace_ids[slot];
    }
    return reach_top_bar_pressable_target(region, detail);
}

static size_t reach_top_bar_pressable_feedback_index(reach_top_bar *top_bar, uint64_t target)
{
    switch (reach_top_bar_pressable_region(target))
    {
    case REACH_TOP_BAR_POINTER_REGION_POWER_BUTTON:
        return REACH_TOP_BAR_FEEDBACK_POWER_BUTTON;
    case REACH_TOP_BAR_POINTER_REGION_TRAY_ICON:
    {
        reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
        if (state == nullptr)
        {
            return REACH_PRESSABLE_FEEDBACK_NONE;
        }
        uint32_t item_id = reach_top_bar_pressable_detail(target);
        for (size_t index = 0; index < state->tray_item_count; ++index)
        {
            if (state->tray_items[index].id == item_id)
            {
                return REACH_TOP_BAR_FEEDBACK_TRAY_BASE + index;
            }
        }
        return REACH_PRESSABLE_FEEDBACK_NONE;
    }
    case REACH_TOP_BAR_POINTER_REGION_TRAY_OVERFLOW:
        return REACH_TOP_BAR_FEEDBACK_TRAY_OVERFLOW;
    case REACH_TOP_BAR_POINTER_REGION_QUICK_SETTINGS_BUTTON:
        return REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON;
    case REACH_TOP_BAR_POINTER_REGION_LANGUAGE_BUTTON:
        return REACH_TOP_BAR_FEEDBACK_LANGUAGE_BUTTON;
    case REACH_TOP_BAR_POINTER_REGION_BATTERY_BUTTON:
        return REACH_TOP_BAR_FEEDBACK_BATTERY_BUTTON;
    case REACH_TOP_BAR_POINTER_REGION_WORKSPACE:
    case REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING:
    case REACH_TOP_BAR_POINTER_REGION_NONE:
    default:
        return REACH_PRESSABLE_FEEDBACK_NONE;
    }
}

static void reach_top_bar_apply_pressable_result(const reach_pressable_result *pressable,
                                                 reach_top_bar_event_result *out)
{
    if (pressable == nullptr || out == nullptr)
    {
        return;
    }
    out->redraw = out->redraw || pressable->redraw;
    out->capture = pressable->capture;
    out->sync_pointer_subscriptions =
        out->sync_pointer_subscriptions || pressable->sync_pointer_subscriptions;
}

void reach_top_bar_pointer_down(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                                reach_pointer_button button, reach_top_bar_event_result *out)
{
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    if (state == nullptr || out == nullptr)
    {
        return;
    }
    if (button == REACH_POINTER_BUTTON_MIDDLE)
    {
        return;
    }

    uint64_t target = reach_top_bar_pressable_target_at(top_bar, local_x, local_y, button);
    reach_top_bar_pointer_region region = reach_top_bar_pressable_region(target);
    if (target == REACH_PRESSABLE_TARGET_NONE)
    {
        return;
    }
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_result pressable = {};
    reach_pressable_press(&state->pressable, button, target,
                          reach_top_bar_pressable_feedback_index(top_bar, target), &feedback,
                          &pressable);
    reach_top_bar_apply_pressable_result(&pressable, out);
    out->handled = 1;
    if (button == REACH_POINTER_BUTTON_PRIMARY && region == REACH_TOP_BAR_POINTER_REGION_WORKSPACE)
    {
        size_t slot = reach_top_bar_workspace_slot_at(&state->layout, local_x, local_y);
        if (slot < state->layout.workspace_slot_count)
        {
            top_bar->pressed_workspace_slot = slot;
            if (reach_top_bar_set_workspace_scale(
                    top_bar, slot, reach_top_bar_metrics_values.workspace_press_scale))
            {
                out->redraw = 1;
            }
        }
    }
    if (button == REACH_POINTER_BUTTON_PRIMARY && region == REACH_TOP_BAR_POINTER_REGION_TRAY_ICON)
    {
        size_t index =
            reach_top_bar_inline_tray_index(top_bar, reach_top_bar_pressable_detail(target));
        reach_top_bar_tray_drag_begin(top_bar, index, local_x, local_y, target);
    }
    if (button == REACH_POINTER_BUTTON_SECONDARY)
    {
        return;
    }
    switch (region)
    {
    case REACH_TOP_BAR_POINTER_REGION_POWER_BUTTON:
        out->control = {REACH_TOP_BAR_CONTROL_POWER, 0, 1, 1};
        return;
    case REACH_TOP_BAR_POINTER_REGION_QUICK_SETTINGS_BUTTON:
        out->control = {REACH_TOP_BAR_CONTROL_QUICK_SETTINGS, 0, 1, 1};
        return;
    case REACH_TOP_BAR_POINTER_REGION_TRAY_OVERFLOW:
        out->control = {REACH_TOP_BAR_CONTROL_TRAY, 0, 1, 1};
        return;
    case REACH_TOP_BAR_POINTER_REGION_BATTERY_BUTTON:
        out->control = {REACH_TOP_BAR_CONTROL_BATTERY, 0, 1, 1};
        return;
    case REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING:
    case REACH_TOP_BAR_POINTER_REGION_TRAY_ICON:
    case REACH_TOP_BAR_POINTER_REGION_LANGUAGE_BUTTON:
    default:
        return;
    }
}

void reach_top_bar_pointer_up(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                              reach_pointer_button button, reach_top_bar_event_result *out)
{
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    if (state == nullptr || out == nullptr)
    {
        return;
    }

    reach_top_bar_release_workspace_scale(top_bar, out);
    int32_t dragged =
        button == REACH_POINTER_BUTTON_PRIMARY ? reach_top_bar_tray_drag_end(top_bar) : 0;
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_result pressable = {};
    reach_pressable_release(&state->pressable, button,
                            reach_top_bar_pressable_target_at(top_bar, local_x, local_y, button),
                            &feedback, &pressable);
    reach_top_bar_apply_pressable_result(&pressable, out);
    if (dragged)
    {
        out->handled = 1;
        out->redraw = 1;
        return;
    }
    if (!pressable.activated)
    {
        return;
    }
    reach_top_bar_pointer_region region =
        reach_top_bar_pressable_region(pressable.activated_target);
    uint32_t detail = reach_top_bar_pressable_detail(pressable.activated_target);
    out->handled = 1;
    if (button == REACH_POINTER_BUTTON_SECONDARY)
    {
        (void)reach_top_bar_activate_tray_item(top_bar, detail, REACH_TRAY_ACTION_RIGHT_CLICK);
        return;
    }
    switch (region)
    {
    case REACH_TOP_BAR_POINTER_REGION_POWER_BUTTON:
        if (top_bar->routes.power_activated != nullptr)
        {
            top_bar->routes.power_activated(top_bar->routes.user);
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_NOW_PLAYING:
        if (detail == 0xFFFF)
        {
            const uint16_t *target = state->now_playing_target[0] != 0 ? state->now_playing_target
                                                                       : (const uint16_t *)L"last";
            auto eq_ascii_ci = [](const uint16_t *a, const char *b) -> int32_t
            {
                size_t i = 0;
                for (; a[i] != 0 && b[i] != 0; ++i)
                {
                    uint16_t ca = a[i] >= 'A' && a[i] <= 'Z' ? (uint16_t)(a[i] - 'A' + 'a') : a[i];
                    uint16_t cb =
                        b[i] >= 'A' && b[i] <= 'Z' ? (uint16_t)(b[i] - 'A' + 'a') : (uint16_t)b[i];
                    if (ca != cb)
                        return 0;
                }
                return a[i] == 0 && b[i] == 0;
            };
            auto starts_ascii_ci = [](const uint16_t *a, const char *prefix) -> int32_t
            {
                for (size_t i = 0; prefix[i] != 0; ++i)
                {
                    uint16_t ca = a[i] >= 'A' && a[i] <= 'Z' ? (uint16_t)(a[i] - 'A' + 'a') : a[i];
                    uint16_t cb = prefix[i] >= 'A' && prefix[i] <= 'Z'
                                      ? (uint16_t)(prefix[i] - 'A' + 'a')
                                      : (uint16_t)prefix[i];
                    if (ca != cb)
                        return 0;
                }
                return 1;
            };
            auto is_packaged_aumid = [](const uint16_t *value) -> int32_t
            {
                int32_t has_bang = 0;
                for (size_t i = 0; value[i] != 0; ++i)
                {
                    uint16_t ch = value[i];
                    if (ch == L'\\' || ch == L'/' || ch == L':')
                    {
                        return 0;
                    }
                    if (ch == L'!')
                    {
                        has_bang = 1;
                    }
                }
                return has_bang;
            };
            if (eq_ascii_ci(target, "last"))
            {
                if (state->last_media_app[0] != 0)
                {
                    out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
                    out->action.target.kind = REACH_FEATURE_TARGET_APP;
                    out->action.target.app_user_model_id = state->last_media_app;
                    out->action.target.launch_kind = REACH_APPLICATION_LAUNCH_NONE;
                }
                else
                {
                    out->action.kind = REACH_FEATURE_ACTION_OPEN_SETTINGS_APP;
                    out->action.target.arguments =
                        (const uint16_t *)L"--section top-bar-now-playing";
                }
            }
            else if (starts_ascii_ci(target, "https://") || starts_ascii_ci(target, "http://"))
            {
                out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
                out->action.target.kind = REACH_FEATURE_TARGET_PATH;
                out->action.target.path = target;
            }
            else if (starts_ascii_ci(target, "shell:AppsFolder\\") && target[17] != 0)
            {
                out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
                out->action.target.kind = REACH_FEATURE_TARGET_APP;
                out->action.target.path = target;
                out->action.target.app_user_model_id = target + 17;
                out->action.target.launch_kind = REACH_APPLICATION_LAUNCH_PACKAGED;
            }
            else if (is_packaged_aumid(target))
            {
                out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
                out->action.target.kind = REACH_FEATURE_TARGET_APP;
                out->action.target.app_user_model_id = target;
                out->action.target.launch_kind = REACH_APPLICATION_LAUNCH_PACKAGED;
            }
            else
            {
                out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
                out->action.target.kind = REACH_FEATURE_TARGET_APP;
                out->action.target.path = target;
                out->action.target.launch_kind = REACH_APPLICATION_LAUNCH_NONE;
            }
            return;
        }
        if (detail != REACH_NOW_PLAYING_ACTION_NONE)
        {
            out->action.kind = REACH_FEATURE_ACTION_MEDIA_CONTROL;
            out->action.id = detail;
            return;
        }
        out->action.target.app_user_model_id = reach_top_bar_now_playing_source_app_user_model_id(
            reach_top_bar_now_playing_subfeature(top_bar));
        if (out->action.target.app_user_model_id != nullptr)
        {
            out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
            out->action.target.kind = REACH_FEATURE_TARGET_APP;
            out->action.target.launch_kind = REACH_APPLICATION_LAUNCH_NONE;
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_TRAY_ICON:
        (void)reach_top_bar_activate_tray_item(top_bar, detail, REACH_TRAY_ACTION_LEFT_CLICK);
        return;
    case REACH_TOP_BAR_POINTER_REGION_TRAY_OVERFLOW:
        if (top_bar->routes.tray_overflow_activated != nullptr)
        {
            top_bar->routes.tray_overflow_activated(top_bar->routes.user);
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_QUICK_SETTINGS_BUTTON:
        if (top_bar->routes.quick_settings_activated != nullptr)
        {
            top_bar->routes.quick_settings_activated(top_bar->routes.user);
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_LANGUAGE_BUTTON:
        out->action.kind = REACH_FEATURE_ACTION_CYCLE_INPUT_LANGUAGE;
        return;
    case REACH_TOP_BAR_POINTER_REGION_WORKSPACE:
        if (state->layout.workspace_slot_count >= 2 &&
            state->layout.active_workspace_slot < state->layout.workspace_slot_count &&
            detail != state->layout.workspace_ids[state->layout.active_workspace_slot])
        {
            out->action.kind = REACH_FEATURE_ACTION_SWITCH_WORKSPACE;
            out->action.id = detail;
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_BATTERY_BUTTON:
        if (top_bar->routes.battery_activated != nullptr)
        {
            top_bar->routes.battery_activated(top_bar->routes.user);
        }
        return;
    case REACH_TOP_BAR_POINTER_REGION_NONE:
    default:
        return;
    }
}

void reach_top_bar_pointer_move(reach_top_bar *top_bar, int32_t local_x, int32_t local_y,
                                reach_top_bar_event_result *out)
{
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    if (state == nullptr || out == nullptr)
    {
        return;
    }

    reach_pressable_result pressable = {};
    reach_pressable_update(
        &state->pressable,
        reach_top_bar_pressable_target_at(top_bar, local_x, local_y,
                                          reach_pressable_button(&state->pressable)),
        &pressable);
    reach_top_bar_apply_pressable_result(&pressable, out);

    if (top_bar->pressed_workspace_slot < REACH_MAX_WORKSPACES)
    {
        float target = reach_pressable_armed(&state->pressable)
                           ? reach_top_bar_metrics_values.workspace_press_scale
                           : 1.0f;
        if (reach_top_bar_set_workspace_scale(top_bar, top_bar->pressed_workspace_slot, target))
        {
            out->redraw = 1;
        }
    }

    int32_t over_now_playing =
        state->layout.now_playing.width > 0.0f && (float)local_x >= state->layout.now_playing.x &&
        (float)local_x <= state->layout.now_playing.x + state->layout.now_playing.width &&
        (float)local_y >= state->layout.now_playing.y &&
        (float)local_y <= state->layout.now_playing.y + state->layout.now_playing.height;
    if (reach_top_bar_now_playing_set_hovered(reach_top_bar_now_playing_subfeature(top_bar),
                                              over_now_playing))
    {
        out->redraw = 1;
        out->relayout = 1;
    }

    if (reach_draggable_tracking(&top_bar->tray_drag.gesture))
    {
        int32_t was_moved = reach_draggable_moved(&top_bar->tray_drag.gesture);
        reach_draggable_result gesture = {};
        reach_draggable_update(&top_bar->tray_drag.gesture, local_x, local_y, 36, &gesture);
        if (!was_moved && gesture.started)
        {
            reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
            reach_pressable_disarm(&state->pressable, &feedback, &pressable);
            reach_top_bar_apply_pressable_result(&pressable, out);
        }
        if (gesture.moved && state->layout.tray_icon_count > 0)
        {
            float wanted_x = (float)local_x - top_bar->tray_drag.grab_offset_x;
            float min_x = state->layout.tray_icons[0].x;
            float max_x = state->layout.tray_icons[state->layout.tray_icon_count - 1].x;
            top_bar->tray_drag.x = wanted_x < min_x ? min_x : wanted_x > max_x ? max_x : wanted_x;
            reach_drag_velocity_sample(&top_bar->tray_drag.velocity, top_bar->tray_drag.x,
                                       reach_motion_now_seconds());
            size_t current = reach_top_bar_inline_tray_index(top_bar, top_bar->tray_drag.item_id);
            size_t target = reach_horizontal_reorder_target(state->layout.tray_icons,
                                                            state->layout.tray_icon_count, current,
                                                            top_bar->tray_drag.x, 0.25f);
            if (target < state->layout.tray_icon_count && target != current)
            {
                reach_top_bar_move_tray_item(top_bar, current, target);
            }
            out->redraw = 1;
        }
        out->handled = 1;
    }
}

void reach_top_bar_pointer_cancel(reach_top_bar *top_bar, reach_top_bar_event_result *out)
{
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    if (state == nullptr || out == nullptr)
    {
        return;
    }

    reach_top_bar_release_workspace_scale(top_bar, out);
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_result pressable = {};
    reach_pressable_cancel(&state->pressable, &feedback, &pressable);
    reach_top_bar_apply_pressable_result(&pressable, out);
    (void)reach_top_bar_tray_drag_end(top_bar);
}

void reach_top_bar_pointer_leave(reach_top_bar *top_bar, reach_top_bar_event_result *out)
{
    reach_top_bar_state *state = reach_top_bar_state_mut(top_bar);
    if (state == nullptr || out == nullptr)
    {
        return;
    }

    if (reach_pressable_tracking(&state->pressable))
    {
        if (top_bar->pressed_workspace_slot < REACH_MAX_WORKSPACES &&
            reach_top_bar_set_workspace_scale(top_bar, top_bar->pressed_workspace_slot, 1.0f))
        {
            out->redraw = 1;
        }
    }
    else
    {
        reach_top_bar_release_workspace_scale(top_bar, out);
    }
    reach_pressable_result pressable = {};
    reach_pressable_update(&state->pressable, REACH_PRESSABLE_TARGET_NONE, &pressable);
    reach_top_bar_apply_pressable_result(&pressable, out);
    if (reach_top_bar_now_playing_set_hovered(reach_top_bar_now_playing_subfeature(top_bar), 0))
    {
        out->redraw = 1;
        out->relayout = 1;
    }
}
