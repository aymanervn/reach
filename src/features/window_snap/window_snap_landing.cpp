#include "window_snap_internal.h"

#include "reach/features/common/window_thumbnail.h"

#include <math.h>
#include "reach/core/motion_presets.h"

static const float REACH_WINDOW_SNAP_WINDOW_RADIUS = 8.0f;
static const float REACH_WINDOW_SNAP_LANDING_ARRIVAL = 1.0f;

enum
{
    REACH_WINDOW_SNAP_LANDING_GROUP_TILE = 64,
    REACH_WINDOW_SNAP_LANDING_GROUP_BEFORE = 72
};

static reach_rect_f32 reach_window_snap_landing_local(const reach_window_snap *snap,
                                                      reach_rect_f32 rect)
{
    rect.x -= snap->landing.bounds.x;
    rect.y -= snap->landing.bounds.y;
    return rect;
}

static int32_t reach_window_snap_landing_add(reach_window_snap *snap, reach_window_id window,
                                             reach_rect_i32 goal)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    reach_rect_f32 frame = {};
    if (window == 0 || landing->tile_count >= REACH_WINDOW_SNAP_TILE_COUNT ||
        reach_rect_i32_empty(goal) || !reach_window_snap_window_frame(snap, window, &frame))
    {
        return 0;
    }
    reach_window_snap_tile *tile = &landing->tiles[landing->tile_count++];
    *tile = {};
    tile->window = window;
    tile->goal = reach_window_snap_landing_local(snap, reach_rect_i32_to_f32(goal));
    const reach_rect_f32 start = reach_window_snap_landing_local(snap, frame);
    tile->area = reach_window_snap_rect_union(start, tile->goal);
    reach_window_snap_rect_set(&tile->rect, start);
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, (int32_t)(frame.x + frame.width * 0.5f),
                                       (int32_t)(frame.y + frame.height * 0.5f));
    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(snap->windows, window);
    const int32_t square = (snapshot != nullptr && snapshot->maximized) ||
                           reach_window_layout_group_of(snap->layout, window, nullptr) != nullptr;
    reach_motion_set(&tile->before, 1.0f);
    reach_motion_set(&tile->radius,
                     square ? 0.0f
                            : REACH_WINDOW_SNAP_WINDOW_RADIUS * reach_window_snap_scale(monitor));
    return 1;
}

static void reach_window_snap_landing_hold_presses(reach_window_snap *snap)
{
    const reach_window_snap_landing_state *landing = &snap->landing;
    reach_rect_i32 areas[REACH_WINDOW_SNAP_TILE_COUNT] = {};
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        const reach_rect_f32 area = landing->tiles[index].area;
        const float left = landing->bounds.x + area.x;
        const float top = landing->bounds.y + area.y;
        areas[index] = {(int32_t)floorf(left), (int32_t)floorf(top),
                        (int32_t)ceilf(left + area.width), (int32_t)ceilf(top + area.height)};
    }
    if (reach_app_control_hold_presses(snap->apps, areas, landing->tile_count) == REACH_OK)
    {
        snap->press_hold = REACH_WINDOW_SNAP_PRESSES_HELD;
    }
}

static void reach_window_snap_landing_release_presses(reach_window_snap *snap,
                                                      reach_feature_tick_result *out)
{
    if (snap->press_hold == REACH_WINDOW_SNAP_PRESSES_HELD)
    {
        snap->press_hold = REACH_WINDOW_SNAP_PRESSES_RELEASING;
        out->request_update = 1;
        return;
    }
    snap->press_hold = REACH_WINDOW_SNAP_PRESSES_FREE;
    (void)reach_app_control_hold_presses(snap->apps, nullptr, 0);
}

static void reach_window_snap_tile_glide(reach_window_snap_tile *tile, double now)
{
    reach_motion *const motions[] = {&tile->rect.x, &tile->rect.y, &tile->rect.width,
                                     &tile->rect.height, &tile->radius};
    const float goals[] = {tile->goal.x, tile->goal.y, tile->goal.width, tile->goal.height, 0.0f};
    reach_window_snap_animate_together(motions, goals, 5, REACH_MOTION_PRESET_SMOOTH, now);
}

static void reach_window_snap_landing_show_windows(reach_window_snap *snap)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        reach_window_snap_tile *tile = &landing->tiles[index];
        if (tile->hidden)
        {
            (void)reach_app_control_set_window_hidden(snap->apps, tile->window, 0);
            tile->hidden = 0;
        }
    }
    if (landing->covered_hidden)
    {
        (void)reach_app_control_set_window_hidden(snap->apps, landing->covered, 0);
        landing->covered_hidden = 0;
    }
}

static int32_t reach_window_snap_landing_hide_windows(reach_window_snap *snap)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    if (landing->covered != 0 && !landing->covered_hidden)
    {
        landing->covered_hidden =
            reach_app_control_set_window_hidden(snap->apps, landing->covered, 1) == REACH_OK;
        if (!landing->covered_hidden)
        {
            return 0;
        }
    }
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        reach_window_snap_tile *tile = &landing->tiles[index];
        tile->hidden = tile->hidden ||
                       reach_app_control_set_window_hidden(snap->apps, tile->window, 1) == REACH_OK;
        if (!tile->hidden)
        {
            reach_window_snap_landing_show_windows(snap);
            return 0;
        }
    }
    return 1;
}

int32_t reach_window_snap_landing_begin(reach_window_snap *snap,
                                        reach_window_snap_landing_action action,
                                        const reach_snap_target *target, reach_window_id window,
                                        reach_rect_i32 goal, reach_window_id other,
                                        reach_rect_i32 other_goal)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    reach_window_snap_landing_show_windows(snap);
    *landing = {};
    landing->bounds = reach_window_snap_all_monitors(snap);
    if (!reach_window_snap_landing_add(snap, window, goal))
    {
        *landing = {};
        reach_window_snap_backing_sync(snap, nullptr);
        return 0;
    }
    if (other != 0 && reach_rect_i32_empty(other_goal))
    {
        landing->covered = other;
    }
    else
    {
        (void)reach_window_snap_landing_add(snap, other, other_goal);
    }
    landing->phase = REACH_WINDOW_SNAP_LANDING_COVERING;
    landing->action = action;
    landing->target = target != nullptr ? *target : reach_snap_target{};
    reach_window_snap_landing_hold_presses(snap);
    reach_window_snap_backing_sync(snap, nullptr);
    return 1;
}

int32_t reach_window_snap_landing_begin_fill(reach_window_snap *snap, reach_window_id window,
                                             reach_rect_f32 from, float radius, reach_rect_i32 goal)
{
    if (snap->landing.phase != REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        reach_window_snap_landing_show_windows(snap);
        reach_window_snap_glass_close(snap);
    }
    if (!reach_window_snap_landing_begin(snap, REACH_WINDOW_SNAP_LANDING_FILL, nullptr, window,
                                         goal, 0, {}))
    {
        return 0;
    }
    if (!reach_window_snap_landing_hide_windows(snap))
    {
        snap->landing = {};
        reach_window_snap_backing_sync(snap, nullptr);
        return 0;
    }
    reach_window_snap_tile *tile = &snap->landing.tiles[0];
    const reach_rect_f32 start = reach_window_snap_landing_local(snap, from);
    tile->area = reach_window_snap_rect_union(start, tile->goal);
    reach_window_snap_rect_set(&tile->rect, start);
    reach_motion_set(&tile->radius, radius);
    reach_window_snap_landing_hold_presses(snap);
    return 1;
}

int32_t reach_window_snap_landing_begin_swap(reach_window_snap *snap, uint32_t group,
                                             reach_snap_edge edge)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    if (landing->phase != REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        return 0;
    }
    const reach_window_layout_group *found = reach_window_layout_group_by_id(snap->layout, group);
    const reach_monitor_info *monitor =
        found != nullptr ? reach_window_layout_monitor(snap->layout, found->monitor) : nullptr;
    if (monitor == nullptr)
    {
        return 0;
    }
    reach_snap_layout swapped = found->layout;
    uint32_t order[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    if (reach_snap_layout_swap_edge(&swapped, edge, order) != REACH_OK)
    {
        return 0;
    }
    *landing = {};
    landing->bounds = reach_window_snap_all_monitors(snap);
    const size_t spot_count = reach_snap_layout_spot_count(&swapped);
    for (uint32_t spot = 0; spot < spot_count; ++spot)
    {
        const uint32_t from_spot = order[spot];
        const reach_window_id window = found->members[from_spot];
        reach_rect_i32 goal = {};
        if (from_spot == spot || window == 0 || !reach_window_snap_window_visible(snap, window) ||
            reach_snap_layout_spot_rect(&swapped, monitor->work_area, spot, &goal) != REACH_OK)
        {
            continue;
        }
        if (reach_window_snap_landing_add(snap, window, goal))
        {
            reach_motion_set(&landing->tiles[landing->tile_count - 1].radius, 0.0f);
        }
    }
    if (landing->tile_count == 0)
    {
        *landing = {};
        return 0;
    }
    landing->phase = REACH_WINDOW_SNAP_LANDING_COVERING;
    landing->action = REACH_WINDOW_SNAP_LANDING_SWAP;
    landing->group = group;
    landing->edge = edge;
    reach_window_snap_landing_hold_presses(snap);
    reach_window_snap_edges_sync(snap);
    reach_window_snap_backing_sync(snap, nullptr);
    return 1;
}

void reach_window_snap_landing_close(reach_window_snap *snap)
{
    reach_window_snap_landing_show_windows(snap);
    snap->landing = {};
    reach_window_snap_fill_release(snap);
    reach_window_snap_backing_sync(snap, nullptr);
}

void reach_window_snap_landing_retarget(reach_window_snap *snap)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    const double now = reach_motion_now_seconds();
    int32_t moved = 0;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        reach_window_snap_tile *tile = &landing->tiles[index];
        uint32_t spot = 0;
        const reach_window_layout_group *group =
            reach_window_layout_group_of(snap->layout, tile->window, &spot);
        reach_rect_i32 bounds = {};
        if (group == nullptr ||
            reach_window_layout_member_bounds(snap->layout, group->id, spot, &bounds) != REACH_OK)
        {
            continue;
        }
        const reach_rect_f32 goal =
            reach_window_snap_landing_local(snap, reach_rect_i32_to_f32(bounds));
        if (!reach_rect_equal(goal, tile->goal))
        {
            tile->goal = goal;
            tile->area = reach_window_snap_rect_union(tile->area, goal);
            reach_window_snap_tile_glide(tile, now);
            moved = 1;
        }
    }
    if (moved)
    {
        reach_window_snap_landing_hold_presses(snap);
    }
}

static int32_t reach_window_snap_landing_side_from_event(reach_ui_event_type type,
                                                         reach_snap_side *out_side)
{
    switch (type)
    {
    case REACH_UI_EVENT_SNAP_LEFT:
        *out_side = REACH_SNAP_SIDE_LEFT;
        return 1;
    case REACH_UI_EVENT_SNAP_RIGHT:
        *out_side = REACH_SNAP_SIDE_RIGHT;
        return 1;
    case REACH_UI_EVENT_SNAP_TOP:
        *out_side = REACH_SNAP_SIDE_TOP;
        return 1;
    case REACH_UI_EVENT_SNAP_BOTTOM:
        *out_side = REACH_SNAP_SIDE_BOTTOM;
        return 1;
    default:
        return 0;
    }
}

static int32_t reach_window_snap_landing_targets_equal(const reach_snap_target *a,
                                                       const reach_snap_target *b)
{
    return a->monitor == b->monitor && a->fill_screen == b->fill_screen &&
           (a->fill_screen ||
            (a->spot == b->spot && reach_snap_layout_equal(&a->layout, &b->layout)));
}

static void reach_window_snap_landing_update_tile(reach_window_snap *snap,
                                                  reach_window_snap_tile *tile, reach_rect_i32 goal)
{
    const reach_rect_f32 local = reach_window_snap_landing_local(snap, reach_rect_i32_to_f32(goal));
    const int32_t resized = fabsf(local.width - tile->goal.width) > 0.5f ||
                            fabsf(local.height - tile->goal.height) > 0.5f;
    tile->goal = local;
    tile->area = reach_window_snap_rect_union(tile->area, local);
    if (resized)
    {
        reach_motion_set(&tile->before, 1.0f);
    }
}

static int32_t reach_window_snap_landing_begin_side(reach_window_snap *snap, reach_snap_side side)
{
    if (snap == nullptr || snap->layout == nullptr || snap->windows == nullptr || snap->game_mode ||
        snap->drag.active)
    {
        return 0;
    }
    const reach_window_id window = reach_window_tracking_foreground(snap->windows);
    if (window == 0 || !reach_window_snap_window_visible(snap, window) ||
        !reach_window_layout_can_snap(snap->layout, window))
    {
        return 0;
    }
    reach_window_snap_landing_state *landing = &snap->landing;
    const int32_t same_window = landing->phase != REACH_WINDOW_SNAP_LANDING_CLOSED &&
                                landing->phase != REACH_WINDOW_SNAP_LANDING_CLEARING &&
                                landing->tile_count > 0 && landing->tiles[0].window == window;
    const int32_t already_maximized = same_window &&
                                      landing->action == REACH_WINDOW_SNAP_LANDING_SIDE &&
                                      landing->target.fill_screen != 0;
    reach_snap_target target = {};
    reach_window_layout_preview preview = {};
    if (reach_window_layout_preview_side(snap->layout, window, side, already_maximized, &target,
                                         &preview) != REACH_OK)
    {
        return 0;
    }
    if (same_window && landing->phase == REACH_WINDOW_SNAP_LANDING_COVERING &&
        landing->action == REACH_WINDOW_SNAP_LANDING_SIDE && !landing->target.fill_screen &&
        reach_window_snap_landing_targets_equal(&landing->target, &target))
    {
        const reach_monitor_info *monitor =
            reach_window_layout_monitor(snap->layout, target.monitor);
        if (monitor != nullptr)
        {
            target = {};
            target.monitor = monitor->id;
            target.fill_screen = 1;
            preview = {};
            preview.bounds = monitor->work_area;
        }
    }
    reach_window_layout_fill_end(snap->layout);
    if (!same_window)
    {
        if (!reach_window_snap_landing_begin(snap, REACH_WINDOW_SNAP_LANDING_SIDE, &target, window,
                                             preview.bounds, preview.displaced,
                                             preview.displaced_bounds))
        {
            if (reach_window_layout_snap_target(snap->layout, window, &target) == REACH_OK &&
                snap->routes.snap_started != nullptr)
            {
                snap->routes.snap_started(snap->routes.user, window);
            }
        }
        return 1;
    }
    landing->action = REACH_WINDOW_SNAP_LANDING_SIDE;
    landing->target = target;
    landing->press_waiting = 0;
    reach_window_snap_landing_update_tile(snap, &landing->tiles[0], preview.bounds);
    int32_t needs_cover = !landing->tiles[0].hidden;
    if (preview.displaced != 0 && !reach_rect_i32_empty(preview.displaced_bounds))
    {
        reach_window_snap_tile *partner = nullptr;
        for (size_t index = 1; index < landing->tile_count; ++index)
        {
            if (landing->tiles[index].window == preview.displaced)
            {
                partner = &landing->tiles[index];
                break;
            }
        }
        if (partner != nullptr)
        {
            reach_window_snap_landing_update_tile(snap, partner, preview.displaced_bounds);
            needs_cover |= !partner->hidden;
        }
        else if (reach_window_snap_landing_add(snap, preview.displaced, preview.displaced_bounds))
        {
            needs_cover = 1;
        }
    }
    landing->phase =
        needs_cover ? REACH_WINDOW_SNAP_LANDING_COVERING : REACH_WINDOW_SNAP_LANDING_COVERED;
    reach_window_snap_landing_hold_presses(snap);
    reach_window_snap_backing_sync(snap, nullptr);
    return 1;
}

static reach_result reach_window_snap_landing_perform(reach_window_snap *snap)
{
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_CANCEL)
    {
        reach_window_layout_cancel(snap->layout);
        return REACH_OK;
    }
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_FILL)
    {
        return reach_window_layout_fill_pick(snap->layout, snap->landing.tiles[0].window);
    }
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_SWAP)
    {
        return reach_window_layout_swap_sides(snap->layout, snap->landing.group,
                                              snap->landing.edge);
    }
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_SIDE)
    {
        const reach_window_id window = snap->landing.tiles[0].window;
        const reach_result result =
            reach_window_layout_snap_target(snap->layout, window, &snap->landing.target);
        if (result == REACH_OK && snap->routes.snap_started != nullptr)
        {
            snap->routes.snap_started(snap->routes.user, window);
        }
        return result;
    }
    return reach_window_layout_drop(snap->layout, &snap->landing.target);
}

static void reach_window_snap_landing_skip(reach_window_snap *snap)
{
    (void)reach_window_snap_landing_perform(snap);
    reach_window_snap_landing_close(snap);
    reach_window_snap_glass_hide(snap);
    reach_window_snap_edges_sync(snap);
}

static double reach_window_snap_landing_arrival(const reach_motion *motion)
{
    const float away = motion->from - motion->to;
    if (fabsf(away) <= REACH_WINDOW_SNAP_LANDING_ARRIVAL)
    {
        return motion->started_seconds;
    }
    return motion->started_seconds +
           reach_motion_time_to_value_at(
               motion, motion->to + copysignf(REACH_WINDOW_SNAP_LANDING_ARRIVAL, away),
               motion->started_seconds);
}

static double reach_window_snap_landing_deadline(const reach_window_snap_landing_state *landing)
{
    double deadline = 0.0;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        const reach_rect_motion *rect = &landing->tiles[index].rect;
        const reach_motion *const motions[] = {&rect->x, &rect->y, &rect->width, &rect->height};
        for (const reach_motion *motion : motions)
        {
            deadline = fmax(deadline, reach_window_snap_landing_arrival(motion));
        }
        deadline = fmax(deadline, reach_motion_deadline(&landing->tiles[index].before));
    }
    return deadline;
}

static int32_t reach_window_snap_landing_placed(const reach_window_snap *snap)
{
    const reach_window_snap_landing_state *landing = &snap->landing;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        if (reach_window_layout_placing(snap->layout, landing->tiles[index].window))
        {
            return 0;
        }
    }
    return 1;
}

static int32_t reach_window_snap_landing_settled(const reach_window_snap *snap)
{
    return reach_window_snap_landing_placed(snap) &&
           (snap->landing.press_waiting ||
            reach_motion_wait_ms(reach_window_snap_landing_deadline(&snap->landing)) == 0);
}

static void reach_window_snap_landing_fade_placed(reach_window_snap *snap,
                                                  reach_feature_tick_result *out)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        reach_window_snap_tile *tile = &landing->tiles[index];
        if (tile->before.to > 0.0f && !reach_window_layout_placing(snap->layout, tile->window))
        {
            reach_motion_animate_spec_to_at(
                &tile->before, 0.0f, reach_motion_preset_spec(REACH_MOTION_PRESET_CARD_FADE_OUT),
                reach_motion_now_seconds());
            reach_window_snap_request_redraw(out);
        }
    }
}

static void reach_window_snap_landing_clear(reach_window_snap *snap)
{
    snap->landing.phase = REACH_WINDOW_SNAP_LANDING_CLEARING;
    reach_window_snap_landing_show_windows(snap);
    reach_window_snap_backing_sync(snap, nullptr);
    if (!snap->drag.active)
    {
        reach_window_snap_glass_close(snap);
    }
}

static void reach_window_snap_landing_capsule_pointer(void *capsule,
                                                      const reach_pointer_event *event,
                                                      reach_capsule_pointer_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    *out = {};
    out->handled = 1;
    if (event->kind == REACH_POINTER_EVENT_DOWN &&
        snap->landing.phase == REACH_WINDOW_SNAP_LANDING_GLIDING)
    {
        if (reach_window_snap_landing_placed(snap))
        {
            reach_window_snap_landing_clear(snap);
        }
        else
        {
            snap->landing.press_waiting = 1;
        }
        out->redraw = 1;
    }
}

static void reach_window_snap_landing_capsule_event(void *capsule, const reach_ui_event *event,
                                                    reach_capsule_event_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    *out = {};
    reach_snap_side side = REACH_SNAP_SIDE_LEFT;
    if (reach_window_snap_landing_side_from_event(event->type, &side))
    {
        if (reach_window_snap_landing_begin_side(snap, side))
        {
            out->handled = 1;
            out->redraw = 1;
            out->request_update = 1;
        }
        return;
    }
    if (event->type != REACH_UI_EVENT_PRESS_HELD ||
        snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        return;
    }
    snap->landing.press_waiting = 1;
    out->handled = 1;
    out->request_update = 1;
}

static size_t reach_window_snap_landing_capsule_regions(const void *capsule, reach_rect_f32 *out,
                                                        size_t max_regions)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap_landing_state *landing =
        &static_cast<const reach_window_snap *>(capsule)->landing;
    size_t count = 0;
    while (count < landing->tile_count && count < max_regions)
    {
        out[count] = landing->tiles[count].area;
        ++count;
    }
    return count;
}

static void reach_window_snap_landing_capsule_tick(void *capsule, double delta_seconds,
                                                   reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    (void)delta_seconds;
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_landing_state *landing = &snap->landing;
    if (landing->phase == REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        if (snap->press_hold != REACH_WINDOW_SNAP_PRESSES_FREE)
        {
            reach_window_snap_landing_release_presses(snap, out);
        }
    }
    else if (landing->phase == REACH_WINDOW_SNAP_LANDING_COVERED)
    {
        reach_window_snap_request_redraw(out);
        if (!reach_window_snap_landing_hide_windows(snap))
        {
            reach_window_snap_landing_skip(snap);
            return;
        }
        const double now = reach_motion_now_seconds();
        landing->phase = REACH_WINDOW_SNAP_LANDING_GLIDING;
        if (reach_window_snap_landing_perform(snap) != REACH_OK)
        {
            reach_window_snap_landing_close(snap);
            reach_window_snap_glass_hide(snap);
            reach_window_snap_edges_sync(snap);
            return;
        }
        for (size_t index = 0; index < landing->tile_count; ++index)
        {
            reach_window_snap_tile_glide(&landing->tiles[index], now);
        }
        reach_window_snap_fill_release(snap);
    }
    else if (landing->phase == REACH_WINDOW_SNAP_LANDING_GLIDING)
    {
        reach_window_snap_landing_fade_placed(snap, out);
        if (reach_window_snap_landing_settled(snap))
        {
            reach_window_snap_landing_clear(snap);
            reach_window_snap_request_redraw(out);
        }
    }
}

static int32_t reach_window_snap_landing_capsule_is_open(const void *capsule)
{
    return capsule != nullptr && static_cast<const reach_window_snap *>(capsule)->landing.phase !=
                                     REACH_WINDOW_SNAP_LANDING_CLOSED;
}

static int32_t reach_window_snap_landing_capsule_needs_frame(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap *snap = static_cast<const reach_window_snap *>(capsule);
    const reach_window_snap_landing_phase phase = snap->landing.phase;
    return (phase == REACH_WINDOW_SNAP_LANDING_CLOSED &&
            snap->press_hold != REACH_WINDOW_SNAP_PRESSES_FREE) ||
           (phase == REACH_WINDOW_SNAP_LANDING_GLIDING && snap->landing.press_waiting &&
            reach_window_snap_landing_placed(snap)) ||
           phase == REACH_WINDOW_SNAP_LANDING_COVERING ||
           phase == REACH_WINDOW_SNAP_LANDING_COVERED ||
           phase == REACH_WINDOW_SNAP_LANDING_CLEARING;
}

static void reach_window_snap_landing_capsule_geometry(const void *capsule,
                                                       reach_feature_surface_geometry *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    const reach_window_snap *snap = static_cast<const reach_window_snap *>(capsule);
    const reach_window_snap_landing_state *landing = &snap->landing;
    *out = {};
    if (landing->phase == REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        return;
    }
    out->visible_bounds = landing->bounds;
    if (landing->phase == REACH_WINDOW_SNAP_LANDING_COVERING ||
        landing->phase == REACH_WINDOW_SNAP_LANDING_CLEARING)
    {
        out->presentation_sync = REACH_FEATURE_PRESENTATION_SYNC_AFTER_LAYOUT;
    }
    if (landing->phase == REACH_WINDOW_SNAP_LANDING_GLIDING)
    {
        const double deadline = reach_window_snap_landing_deadline(landing);
        out->deadline_seconds =
            reach_motion_wait_ms(deadline) == 0 && !reach_window_snap_landing_settled(snap)
                ? 0.0
                : deadline;
    }
}

static void reach_window_snap_landing_capsule_committed(void *capsule, reach_result result,
                                                        reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLEARING)
    {
        reach_window_snap_landing_close(snap);
        reach_window_snap_edges_sync(snap);
        reach_window_snap_request_redraw(out);
        return;
    }
    if (snap->landing.phase != REACH_WINDOW_SNAP_LANDING_COVERING)
    {
        return;
    }
    if (result != REACH_OK)
    {
        reach_window_snap_landing_skip(snap);
    }
    else
    {
        snap->landing.phase = REACH_WINDOW_SNAP_LANDING_COVERED;
    }
    reach_window_snap_request_redraw(out);
}

const reach_feature_capsule_ops *reach_window_snap_landing_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.tick = reach_window_snap_landing_capsule_tick;
        value.is_open = reach_window_snap_landing_capsule_is_open;
        value.needs_frame = reach_window_snap_landing_capsule_needs_frame;
        value.surface_geometry = reach_window_snap_landing_capsule_geometry;
        value.handle_pointer = reach_window_snap_landing_capsule_pointer;
        value.handle_event = reach_window_snap_landing_capsule_event;
        value.input_regions = reach_window_snap_landing_capsule_regions;
        value.presentation_visible = reach_window_snap_landing_capsule_is_open;
        value.presentation_committed = reach_window_snap_landing_capsule_committed;
        return value;
    }();
    return &ops;
}

const reach_ui_event_type *reach_window_snap_landing_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {
        REACH_UI_EVENT_PRESS_HELD, REACH_UI_EVENT_SNAP_LEFT, REACH_UI_EVENT_SNAP_RIGHT,
        REACH_UI_EVENT_SNAP_TOP, REACH_UI_EVENT_SNAP_BOTTOM};
    *out_count = sizeof(events) / sizeof(events[0]);
    return events;
}

reach_result
reach_window_snap_landing_append_render_commands(reach_window_snap *snap,
                                                 const reach_window_snap_render_context *ctx,
                                                 reach_render_command_buffer *out)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    reach_render_command_buffer_clear(out);
    reach_result result = REACH_OK;
    for (size_t index = landing->tile_count; index > 0 && result == REACH_OK; --index)
    {
        const reach_window_snap_tile *tile = &landing->tiles[index - 1];
        const reach_rect_f32 frame = tile->goal;
        reach_render_group group = {};
        group.id = REACH_WINDOW_SNAP_LANDING_GROUP_TILE + index;
        group.bounds = {0.0f, 0.0f, ceilf(frame.width), ceilf(frame.height)};
        group.x = tile->rect.x;
        group.y = tile->rect.y;
        group.scale = reach_motion_affine(&tile->rect.width, 1.0f / frame.width, 0.0f);
        group.scale_y = reach_motion_affine(&tile->rect.height, 1.0f / frame.height, 0.0f);
        result = reach_render_group_round_clip(
            &group, {0.0f, 0.0f, landing->bounds.width, landing->bounds.height}, frame.width,
            frame.height, REACH_WINDOW_SNAP_WINDOW_RADIUS);
        group.clip_radius_motion = tile->radius;
        reach_window_thumbnail thumbnail = {};
        thumbnail.window = tile->window;
        thumbnail.icon_id = reach_window_snap_window_icon(snap, tile->window, ctx->icon_size_px);
        thumbnail.placeholder = ctx->theme->surface.item;
        thumbnail.content = {0.0f, 0.0f, frame.width, frame.height};
        thumbnail.source_whole = 1;
        if (result == REACH_OK)
        {
            result = reach_window_thumbnail_push(out, &group, &thumbnail);
        }
        if (result == REACH_OK)
        {
            group.id = REACH_WINDOW_SNAP_LANDING_GROUP_BEFORE + index;
            group.opacity = tile->before;
            thumbnail.frozen = 1;
            result = reach_window_thumbnail_push(out, &group, &thumbnail);
        }
    }
    return result;
}
