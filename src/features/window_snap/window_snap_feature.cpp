#include "window_snap_internal.h"

#include <math.h>
#include <new>
#include "reach/core/motion_presets.h"

static const float REACH_WINDOW_SNAP_DRAG_START = 4.0f;
static const float REACH_WINDOW_SNAP_EDGE_SIDE = 6.0f;
static const float REACH_WINDOW_SNAP_EDGE_BOTTOM = 4.0f;
static const float REACH_WINDOW_SNAP_SHARED_EDGE = 18.0f;
static const float REACH_WINDOW_SNAP_NO_OVERSHOOT = 6.0f;
static const float REACH_WINDOW_SNAP_ARRIVED = 0.25f;
static const double REACH_WINDOW_SNAP_SHARED_STABLE = 0.15;
static const double REACH_WINDOW_SNAP_PICKER_DELAY = 0.14;
static const float REACH_WINDOW_SNAP_EXIT_TOLERANCE = 4.0f;

reach_rect_f32 reach_window_snap_rect_union(reach_rect_f32 a, reach_rect_f32 b)
{
    const float left = fminf(a.x, b.x);
    const float top = fminf(a.y, b.y);
    return {left, top, fmaxf(a.x + a.width, b.x + b.width) - left,
            fmaxf(a.y + a.height, b.y + b.height) - top};
}

void reach_window_snap_rect_set(reach_rect_motion *rect, reach_rect_f32 value)
{
    reach_motion_set(&rect->x, value.x);
    reach_motion_set(&rect->y, value.y);
    reach_motion_set(&rect->width, value.width);
    reach_motion_set(&rect->height, value.height);
}

void reach_window_snap_animate_together(reach_motion *const *motions, const float *goals,
                                        size_t count, reach_motion_preset preset, double now)
{
    const reach_motion_spec spring = reach_motion_preset_spec(preset);
    float along = 0.0f;
    float distance = 0.0f;
    for (size_t index = 0; index < count; ++index)
    {
        const float travel = goals[index] - reach_motion_value_at(motions[index], now);
        along += reach_motion_velocity_at(motions[index], now) * travel;
        distance += travel * travel;
    }
    const float settling = REACH_WINDOW_SNAP_NO_OVERSHOOT / spring.response_seconds;
    const float rate = distance > 0.0f ? fminf(along / distance, settling) : 0.0f;
    for (size_t index = 0; index < count; ++index)
    {
        const float from = reach_motion_value_at(motions[index], now);
        if (fabsf(goals[index] - from) < REACH_WINDOW_SNAP_ARRIVED)
        {
            reach_motion_set(motions[index], goals[index]);
            continue;
        }
        reach_motion_start_spec_at(motions[index], from, goals[index], (goals[index] - from) * rate,
                                   spring, now);
    }
}

void reach_window_snap_rect_animate(reach_rect_motion *rect, reach_rect_f32 target,
                                    reach_motion_preset preset, double now)
{
    reach_motion *const motions[] = {&rect->x, &rect->y, &rect->width, &rect->height};
    const float goals[] = {target.x, target.y, target.width, target.height};
    reach_window_snap_animate_together(motions, goals, 4, preset, now);
}

reach_rect_f32 reach_window_snap_all_monitors(const reach_window_snap *snap)
{
    reach_rect_i32 all = {};
    for (size_t index = 0; index < reach_window_layout_monitor_count(snap->layout); ++index)
    {
        const reach_rect_i32 bounds =
            reach_window_layout_monitor_by_index(snap->layout, index)->bounds;
        if (index == 0)
        {
            all = bounds;
            continue;
        }
        all.left = bounds.left < all.left ? bounds.left : all.left;
        all.top = bounds.top < all.top ? bounds.top : all.top;
        all.right = bounds.right > all.right ? bounds.right : all.right;
        all.bottom = bounds.bottom > all.bottom ? bounds.bottom : all.bottom;
    }
    return reach_rect_i32_to_f32(all);
}

int32_t reach_window_snap_window_visible(const reach_window_snap *snap, reach_window_id window)
{
    const reach_window_snapshot *member = reach_window_tracking_window_by_id(snap->windows, window);
    return member != nullptr && !member->behind_desktop &&
           reach_window_tracking_window_shown(snap->windows, window);
}

int32_t reach_window_snap_window_frame(const reach_window_snap *snap, reach_window_id window,
                                       reach_rect_f32 *out_frame)
{
    return window != 0 &&
           reach_app_control_window_frame_bounds(snap->apps, window, out_frame) == REACH_OK &&
           out_frame->width > 0.0f && out_frame->height > 0.0f;
}

uint64_t reach_window_snap_window_icon(reach_window_snap *snap, reach_window_id window,
                                       int32_t size_px)
{
    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(snap->windows, window);
    if (snapshot == nullptr)
    {
        return 0;
    }
    const uint16_t *path =
        snapshot->icon_ref[0] != 0
            ? snapshot->icon_ref
            : reach_application_identity_primary_runtime_path(&snapshot->identity);
    return path != nullptr && path[0] != 0 ? reach_icon_service_get(snap->icons, path, size_px) : 0;
}

reach_result reach_window_snap_create(reach_window_snap **out_snap)
{
    if (out_snap == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_snap = nullptr;
    reach_window_snap *snap = new (std::nothrow) reach_window_snap();
    if (snap == nullptr)
    {
        return REACH_ERROR;
    }
    reach_window_snap_picker_init(&snap->picker);
    reach_window_snap_fill_init(&snap->fill);
    reach_pressable_init(&snap->edges.pressable);
    *out_snap = snap;
    return REACH_OK;
}

static void reach_window_snap_release_press_hold_immediately(reach_window_snap *snap)
{
    if (snap != nullptr && snap->press_hold != REACH_WINDOW_SNAP_PRESSES_FREE)
    {
        snap->press_hold = REACH_WINDOW_SNAP_PRESSES_FREE;
        if (snap->apps != nullptr)
        {
            (void)reach_app_control_hold_presses(snap->apps, nullptr, 0);
        }
    }
}

void reach_window_snap_destroy(reach_window_snap *snap)
{
    if (snap != nullptr)
    {
        reach_window_snap_edge_cards_show_windows(snap);
    }
    reach_window_snap_release_press_hold_immediately(snap);
    delete snap;
}

void reach_window_snap_attach_services(reach_window_snap *snap, reach_window_layout *layout,
                                       reach_window_tracking *windows, reach_app_control *apps,
                                       reach_icon_service *icons)
{
    if (snap != nullptr)
    {
        snap->layout = layout;
        snap->windows = windows;
        snap->apps = apps;
        snap->icons = icons;
        reach_window_snap_backing_sync(snap, nullptr);
    }
}

void reach_window_snap_set_routes(reach_window_snap *snap, const reach_window_snap_routes *routes)
{
    if (snap != nullptr)
    {
        snap->routes = routes != nullptr ? *routes : reach_window_snap_routes{};
    }
}

static void reach_window_snap_clear_target(reach_window_snap *snap)
{
    snap->drag.has_target = 0;
    snap->drag.picked_layout = -1;
}

static void reach_window_snap_pending_clear(reach_window_snap *snap)
{
    snap->drag.shared_edge = 0;
    snap->drag.pending_deadline = 0.0;
}

void reach_window_snap_force_close(reach_window_snap *snap)
{
    if (snap == nullptr)
    {
        return;
    }
    reach_window_snap_release_press_hold_immediately(snap);
    if (snap->drag.active || ((snap->landing.phase == REACH_WINDOW_SNAP_LANDING_COVERING ||
                               snap->landing.phase == REACH_WINDOW_SNAP_LANDING_COVERED) &&
                              (snap->landing.action == REACH_WINDOW_SNAP_LANDING_DROP ||
                               snap->landing.action == REACH_WINDOW_SNAP_LANDING_CANCEL)))
    {
        reach_window_layout_release(snap->layout);
    }
    snap->drag = {};
    reach_window_snap_clear_target(snap);
    reach_feature_transition_reset(&snap->picker.transition);
    if (snap->layout != nullptr)
    {
        reach_window_snap_edges_close(snap);
        reach_window_snap_landing_close(snap);
    }
    reach_window_snap_glass_close(snap);
}

static int32_t reach_window_snap_target_equal(const reach_snap_target *a,
                                              const reach_snap_target *b)
{
    return a->monitor == b->monitor && a->fill_screen == b->fill_screen &&
           (a->fill_screen || (a->picked == b->picked && a->spot == b->spot &&
                               reach_snap_layout_equal(&a->layout, &b->layout)));
}

static void reach_window_snap_set_target(reach_window_snap *snap, const reach_snap_target *target,
                                         int32_t picked_layout, reach_feature_tick_result *out)
{
    reach_window_snap_drag *drag = &snap->drag;
    if (target == nullptr)
    {
        if (drag->has_target)
        {
            const int32_t in_picker =
                drag->picked_layout >= 0 &&
                reach_rect_contains(snap->picker.bounds, (float)drag->last.pointer.x,
                                    (float)drag->last.pointer.y);
            reach_window_snap_clear_target(snap);
            reach_window_snap_picker_select(snap, -1, 0);
            if (in_picker && drag->glass_shown)
            {
                drag->glass_deadline = reach_motion_now_seconds() + REACH_WINDOW_SNAP_PICKER_DELAY;
            }
            else
            {
                drag->glass_deadline = 0.0;
                drag->glass_shown = 0;
                reach_window_snap_glass_hide(snap);
            }
            reach_window_snap_request_redraw(out);
        }
        else if (drag->glass_deadline > 0.0 &&
                 !reach_rect_contains(snap->picker.bounds, (float)drag->last.pointer.x,
                                      (float)drag->last.pointer.y))
        {
            drag->glass_deadline = 0.0;
            drag->glass_shown = 0;
            reach_window_snap_glass_hide(snap);
            reach_window_snap_request_redraw(out);
        }
        return;
    }
    if (drag->has_target && reach_window_snap_target_equal(&drag->target, target))
    {
        return;
    }
    reach_window_layout_preview preview = {};
    if (reach_window_layout_preview_drop(snap->layout, target, &preview) != REACH_OK)
    {
        reach_window_snap_set_target(snap, nullptr, -1, out);
        return;
    }
    drag->has_target = 1;
    drag->target = *target;
    drag->preview = preview;
    drag->picked_layout = picked_layout;
    reach_window_snap_picker_select(snap, picked_layout, target->spot);
    if (picked_layout >= 0)
    {
        drag->glass_deadline = reach_motion_now_seconds() + REACH_WINDOW_SNAP_PICKER_DELAY;
    }
    else
    {
        drag->glass_deadline = 0.0;
        drag->glass_shown = 1;
        reach_window_snap_glass_show(snap, &preview);
    }
    reach_window_snap_request_redraw(out);
}

static int32_t reach_window_snap_monitor_beside(const reach_window_snap *snap,
                                                const reach_monitor_info *monitor, int32_t x,
                                                int32_t y)
{
    const reach_monitor_info *beside = reach_window_layout_monitor_at(snap->layout, x, y);
    return beside != nullptr && beside->id != monitor->id &&
           reach_rect_i32_contains(beside->bounds, x, y);
}

static int32_t reach_window_snap_edge_reached(const reach_window_snap *snap,
                                              const reach_monitor_info *monitor,
                                              reach_point_i32 pointer, reach_snap_side *out_side,
                                              int32_t *out_shared)
{
    const float scale = reach_window_snap_scale(monitor);
    const reach_window_snap_drag *drag = &snap->drag;
    const reach_rect_i32 bounds = monitor->bounds;
    const struct
    {
        reach_snap_side side;
        int32_t distance;
        float reach;
        int32_t beside_x;
        int32_t beside_y;
    } edges[] = {
        {REACH_SNAP_SIDE_LEFT, pointer.x - bounds.left, REACH_WINDOW_SNAP_EDGE_SIDE,
         bounds.left - 1, pointer.y},
        {REACH_SNAP_SIDE_RIGHT, bounds.right - 1 - pointer.x, REACH_WINDOW_SNAP_EDGE_SIDE,
         bounds.right, pointer.y},
        {REACH_SNAP_SIDE_BOTTOM, bounds.bottom - 1 - pointer.y, REACH_WINDOW_SNAP_EDGE_BOTTOM,
         pointer.x, bounds.bottom},
    };
    for (const auto &edge : edges)
    {
        float shared_reach = REACH_WINDOW_SNAP_SHARED_EDGE * scale;
        if (drag->shared_edge && drag->pending_monitor == monitor->id &&
            drag->pending_side == edge.side)
        {
            shared_reach += REACH_WINDOW_SNAP_EXIT_TOLERANCE * scale;
        }
        const int32_t shared =
            (float)edge.distance <= shared_reach &&
            reach_window_snap_monitor_beside(snap, monitor, edge.beside_x, edge.beside_y);
        if (shared || (float)edge.distance <= edge.reach * scale)
        {
            *out_side = edge.side;
            *out_shared = shared;
            return 1;
        }
    }
    return 0;
}

static int32_t reach_window_snap_border_target(reach_window_snap *snap,
                                               const reach_monitor_info *monitor,
                                               reach_snap_target *out_target)
{
    reach_window_snap_drag *drag = &snap->drag;
    const reach_window_manipulation *last = &drag->last;
    reach_snap_side side = REACH_SNAP_SIDE_LEFT;
    int32_t shared = 0;
    if (reach_window_snap_edge_reached(snap, monitor, last->pointer, &side, &shared))
    {
        if (!shared)
        {
            reach_window_snap_pending_clear(snap);
            *out_target = reach_window_layout_side_target(monitor, side);
            return 1;
        }
        const double now = reach_motion_now_seconds();
        if (!drag->shared_edge || drag->pending_monitor != monitor->id ||
            drag->pending_side != side)
        {
            drag->shared_edge = 1;
            drag->pending_monitor = monitor->id;
            drag->pending_side = side;
            drag->pending_deadline = now + REACH_WINDOW_SNAP_SHARED_STABLE;
        }
        if (now < drag->pending_deadline)
        {
            return 0;
        }
        drag->pending_deadline = 0.0;
        *out_target = reach_window_layout_side_target(monitor, side);
        return 1;
    }
    reach_window_snap_pending_clear(snap);
    if ((last->flags & REACH_WINDOW_MANIPULATION_AT_STOP) != 0)
    {
        *out_target = {};
        out_target->monitor = monitor->id;
        out_target->fill_screen = 1;
        return 1;
    }
    return 0;
}

static void reach_window_snap_follow_pointer(reach_window_snap *snap,
                                             reach_feature_tick_result *out)
{
    reach_window_snap_drag *drag = &snap->drag;
    const reach_point_i32 pointer = drag->last.pointer;
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, pointer.x, pointer.y);
    if (monitor == nullptr)
    {
        reach_window_snap_pending_clear(snap);
        reach_window_snap_set_target(snap, nullptr, -1, out);
        return;
    }
    if (snap->picker.monitor != monitor->id || !snap->picker.transition.target_open)
    {
        reach_window_snap_picker_open(snap, monitor);
        reach_window_snap_request_redraw(out);
    }
    if (reach_window_snap_picker_make_reachable(snap, drag->last.pointer_top))
    {
        reach_window_snap_request_redraw(out);
    }
    const int32_t reached = reach_window_snap_picker_reached(snap, monitor, pointer);
    if (reach_window_snap_picker_expand(snap, reached))
    {
        reach_window_snap_request_redraw(out);
    }
    reach_snap_target target = {};
    int32_t layout = -1;
    const int32_t at_stop = (drag->last.flags & REACH_WINDOW_MANIPULATION_AT_STOP) != 0;
    if (!at_stop && reach_window_snap_picker_hit(snap, pointer, &target, &layout))
    {
        reach_window_snap_pending_clear(snap);
        reach_window_snap_set_target(snap, &target, layout, out);
        return;
    }
    const int32_t at_border = reach_window_snap_border_target(snap, monitor, &target);
    reach_window_snap_set_target(snap, at_border ? &target : nullptr, -1, out);
}

static void reach_window_snap_drag_begin(reach_window_snap *snap,
                                         const reach_window_manipulation *manipulation)
{
    reach_window_snap_force_close(snap);
    snap->drag.active = 1;
    snap->drag.last = *manipulation;
    reach_window_layout_lift(snap->layout, manipulation);
}

static int32_t reach_window_snap_drag_travelled(const reach_window_snap *snap)
{
    const reach_window_snap_drag *drag = &snap->drag;
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, drag->last.press.x, drag->last.press.y);
    const float distance = hypotf((float)(drag->last.pointer.x - drag->last.press.x),
                                  (float)(drag->last.pointer.y - drag->last.press.y));
    return distance >= REACH_WINDOW_SNAP_DRAG_START * reach_window_snap_scale(monitor);
}

static void reach_window_snap_note_travel(reach_window_snap *snap)
{
    reach_window_snap_drag *drag = &snap->drag;
    drag->showing =
        drag->showing || (reach_window_snap_drag_travelled(snap) &&
                          reach_window_layout_can_snap(snap->layout, drag->last.window));
}

static void reach_window_snap_catch_up(reach_window_snap *snap, reach_feature_tick_result *out)
{
    reach_window_snap_drag *drag = &snap->drag;
    if ((drag->last.flags & REACH_WINDOW_MANIPULATION_CANCELLED) != 0)
    {
        return;
    }
    if (drag->showing)
    {
        reach_window_snap_follow_pointer(snap, out);
        return;
    }
    reach_window_snap_note_travel(snap);
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, drag->last.pointer.x, drag->last.pointer.y);
    drag->has_target =
        drag->showing && monitor != nullptr &&
        reach_window_snap_border_target(snap, monitor, &drag->target) &&
        reach_window_layout_preview_drop(snap->layout, &drag->target, &drag->preview) == REACH_OK;
}

static int32_t reach_window_snap_return_goal(const reach_window_snap *snap, reach_window_id window,
                                             reach_rect_i32 *out_goal)
{
    uint32_t spot = 0;
    const reach_window_layout_group *group =
        reach_window_layout_group_of(snap->layout, window, &spot);
    if (group != nullptr)
    {
        return reach_window_layout_member_bounds(snap->layout, group->id, spot, out_goal) ==
               REACH_OK;
    }
    if ((snap->drag.last.flags & REACH_WINDOW_MANIPULATION_FROM_MAXIMIZED) == 0)
    {
        return 0;
    }
    const reach_rect_f32 start = snap->drag.last.start_frame;
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, (int32_t)(start.x + start.width * 0.5f),
                                       (int32_t)(start.y + start.height * 0.5f));
    if (monitor == nullptr)
    {
        return 0;
    }
    *out_goal = monitor->work_area;
    return 1;
}

static void reach_window_snap_drag_finish(reach_window_snap *snap, reach_feature_tick_result *out)
{
    reach_window_snap_catch_up(snap, out);
    const reach_window_snap_drag drag = snap->drag;
    const reach_window_id window = drag.last.window;
    const int32_t cancelled =
        (drag.last.flags & REACH_WINDOW_MANIPULATION_CANCELLED) != 0 ||
        (!drag.showing && (drag.last.flags & REACH_WINDOW_MANIPULATION_FROM_SPOT) != 0);
    const reach_window_layout_preview &preview = drag.preview;
    reach_rect_i32 goal = {};
    if (cancelled)
    {
        if (!reach_window_snap_return_goal(snap, window, &goal) ||
            !reach_window_snap_landing_begin(snap, REACH_WINDOW_SNAP_LANDING_CANCEL, nullptr,
                                             window, goal, 0, {}))
        {
            reach_window_layout_cancel(snap->layout);
        }
        reach_window_snap_glass_hide(snap);
    }
    else if (drag.has_target &&
             (preview.displaced == 0 || reach_window_snap_window_visible(snap, preview.displaced)))
    {
        if (!reach_window_snap_landing_begin(snap, REACH_WINDOW_SNAP_LANDING_DROP, &drag.target,
                                             window, preview.bounds, preview.displaced,
                                             preview.displaced_bounds))
        {
            (void)reach_window_layout_drop(snap->layout, &drag.target);
            reach_window_snap_glass_hide(snap);
        }
    }
    else
    {
        reach_window_layout_release(snap->layout);
        reach_window_snap_glass_hide(snap);
    }
    reach_window_snap_picker_close(snap);
    snap->drag = {};
    reach_window_snap_clear_target(snap);
    reach_window_snap_edges_sync(snap);
    reach_window_snap_request_redraw(out);
}

void reach_window_snap_note_manipulation(reach_window_snap *snap,
                                         const reach_window_manipulation *manipulation,
                                         reach_feature_tick_result *out)
{
    if (snap == nullptr || manipulation == nullptr || out == nullptr || snap->layout == nullptr ||
        snap->windows == nullptr || snap->game_mode)
    {
        return;
    }
    reach_window_snap_drag *drag = &snap->drag;
    const int32_t same = drag->active && drag->last.session == manipulation->session;
    if (drag->active && !same)
    {
        reach_window_snap_force_close(snap);
        reach_window_snap_request_redraw(out);
    }
    if (!manipulation->active)
    {
        const int32_t missed_move =
            !same && (manipulation->flags & REACH_WINDOW_MANIPULATION_MOVE) != 0;
        if (missed_move)
        {
            reach_window_snap_drag_begin(snap, manipulation);
        }
        if (same || missed_move)
        {
            drag->last = *manipulation;
            reach_window_snap_drag_finish(snap, out);
        }
        else if ((manipulation->flags & REACH_WINDOW_MANIPULATION_RESIZE) != 0 &&
                 (manipulation->flags & REACH_WINDOW_MANIPULATION_CANCELLED) == 0)
        {
            reach_window_layout_resized(snap->layout, manipulation->window);
        }
        return;
    }
    if ((manipulation->flags & REACH_WINDOW_MANIPULATION_MOVE) == 0)
    {
        return;
    }
    if (!same)
    {
        reach_window_snap_drag_begin(snap, manipulation);
        reach_window_snap_request_redraw(out);
    }
    drag->last = *manipulation;
    reach_window_snap_note_travel(snap);
    if (drag->showing)
    {
        reach_window_snap_follow_pointer(snap, out);
    }
}

void reach_window_snap_note_layout_changed(reach_window_snap *snap, reach_feature_tick_result *out)
{
    if (snap == nullptr || out == nullptr || snap->layout == nullptr)
    {
        return;
    }
    if (snap->landing.phase == REACH_WINDOW_SNAP_LANDING_GLIDING)
    {
        reach_window_snap_landing_retarget(snap);
    }
    reach_window_snap_edges_sync(snap);
    reach_window_snap_request_redraw(out);
}

static void reach_window_snap_capsule_reset(void *capsule)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_force_close(snap);
    reach_window_snap_fill_reset(snap);
}

static void reach_window_snap_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    snap->game_mode = enabled;
    reach_window_snap_backing_sync(snap, nullptr);
    if (enabled)
    {
        reach_window_snap_force_close(snap);
        reach_window_snap_fill_reset(snap);
        reach_window_layout_fill_end(snap->layout);
    }
}

static void reach_window_snap_picker_capsule_tick(void *capsule, double delta_seconds,
                                                  reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (reach_feature_transition_tick(&snap->picker.transition, delta_seconds))
    {
        out->redraw = 1;
    }
    const double now = reach_motion_now_seconds();
    if (snap->drag.active && snap->drag.showing && snap->drag.pending_deadline > 0.0 &&
        now >= snap->drag.pending_deadline)
    {
        reach_window_snap_follow_pointer(snap, out);
    }
    if (snap->drag.active && snap->drag.showing && snap->drag.glass_deadline > 0.0 &&
        now >= snap->drag.glass_deadline)
    {
        snap->drag.glass_deadline = 0.0;
        if (snap->drag.has_target)
        {
            snap->drag.glass_shown = 1;
            reach_window_snap_glass_show(snap, &snap->drag.preview);
        }
        else
        {
            snap->drag.glass_shown = 0;
            reach_window_snap_glass_hide(snap);
        }
        reach_window_snap_request_redraw(out);
    }
}

static int32_t reach_window_snap_picker_capsule_is_open(const void *capsule)
{
    return capsule != nullptr &&
           static_cast<const reach_window_snap *>(capsule)->picker.transition.target_open;
}

static int32_t reach_window_snap_picker_capsule_visible(const void *capsule)
{
    return capsule != nullptr &&
           reach_feature_transition_visible(
               &static_cast<const reach_window_snap *>(capsule)->picker.transition);
}

static void reach_window_snap_picker_capsule_geometry(const void *capsule,
                                                      reach_feature_surface_geometry *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    const reach_window_snap *snap = static_cast<const reach_window_snap *>(capsule);
    *out = {};
    out->visible_bounds = snap->picker.bounds;
    out->envelope_bounds = snap->picker.bounds;
    reach_feature_transition_presentation(&snap->picker.transition, out);
    const double pending = snap->drag.pending_deadline;
    if (pending > 0.0 && (out->deadline_seconds <= 0.0 || pending < out->deadline_seconds))
    {
        out->deadline_seconds = pending;
    }
    const double glass = snap->drag.glass_deadline;
    if (glass > 0.0 && (out->deadline_seconds <= 0.0 || glass < out->deadline_seconds))
    {
        out->deadline_seconds = glass;
    }
}

const reach_feature_capsule_ops *reach_window_snap_picker_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_window_snap_capsule_reset;
        value.tick = reach_window_snap_picker_capsule_tick;
        value.is_open = reach_window_snap_picker_capsule_is_open;
        value.on_game_mode = reach_window_snap_capsule_on_game_mode;
        value.surface_geometry = reach_window_snap_picker_capsule_geometry;
        value.presentation_visible = reach_window_snap_picker_capsule_visible;
        return value;
    }();
    return &ops;
}
