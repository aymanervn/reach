#include "window_snap_internal.h"

#include "reach/features/common/ui_controls.h"
#include "reach/features/common/window_thumbnail.h"

#include <math.h>

static const float REACH_WINDOW_SNAP_WINDOW_RADIUS = 8.0f;

enum
{
    REACH_WINDOW_SNAP_LANDING_GROUP_TILE = 64,
    REACH_WINDOW_SNAP_LANDING_GROUP_COVER = 80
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
    if (window == 0 || reach_rect_i32_empty(goal) ||
        !reach_window_snap_window_frame(snap, window, &frame))
    {
        return 0;
    }
    reach_window_snap_tile *tile = &landing->tiles[landing->tile_count++];
    *tile = {};
    tile->window = window;
    tile->goal = reach_window_snap_landing_local(snap, reach_window_snap_rect(goal));
    reach_window_snap_rect_set(&tile->rect, reach_window_snap_landing_local(snap, frame));
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, (int32_t)(frame.x + frame.width * 0.5f),
                                       (int32_t)(frame.y + frame.height * 0.5f));
    reach_motion_set(&tile->radius,
                     REACH_WINDOW_SNAP_WINDOW_RADIUS * reach_window_snap_scale(monitor));
    return 1;
}

static void reach_window_snap_tile_glide(reach_window_snap_tile *tile, double now)
{
    reach_motion *const motions[] = {&tile->rect.x, &tile->rect.y, &tile->rect.width,
                                     &tile->rect.height, &tile->radius};
    const float goals[] = {tile->goal.x, tile->goal.y, tile->goal.width, tile->goal.height, 0.0f};
    reach_window_snap_animate_together(motions, goals, 5, REACH_MOTION_PRESET_SMOOTH, now);
}

int32_t reach_window_snap_landing_begin(reach_window_snap *snap,
                                        reach_window_snap_landing_action action,
                                        const reach_snap_target *target, reach_window_id window,
                                        reach_rect_i32 goal, reach_window_id other,
                                        reach_rect_i32 other_goal)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    *landing = {};
    landing->bounds = reach_window_snap_all_monitors(snap);
    if (!reach_window_snap_landing_add(snap, window, goal))
    {
        *landing = {};
        return 0;
    }
    (void)reach_window_snap_landing_add(snap, other, other_goal);
    landing->phase = REACH_WINDOW_SNAP_LANDING_COVERING;
    landing->action = action;
    landing->target = target != nullptr ? *target : reach_snap_target{};
    if (action != REACH_WINDOW_SNAP_LANDING_FILL)
    {
        reach_window_snap_glass_cover_landing(snap);
    }
    return 1;
}

int32_t reach_window_snap_landing_begin_fill(reach_window_snap *snap, reach_window_id window,
                                             reach_rect_f32 from, float radius, reach_rect_i32 goal)
{
    if (snap->landing.phase != REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        reach_window_snap_glass_close(snap);
    }
    if (!reach_window_snap_landing_begin(snap, REACH_WINDOW_SNAP_LANDING_FILL, nullptr, window,
                                         goal, 0, {}))
    {
        return 0;
    }
    reach_window_snap_tile *tile = &snap->landing.tiles[0];
    reach_window_snap_rect_set(&tile->rect, reach_window_snap_landing_local(snap, from));
    reach_motion_set(&tile->radius, radius);
    return 1;
}

void reach_window_snap_landing_close(reach_window_snap *snap)
{
    snap->landing = {};
    reach_window_snap_fill_release(snap);
}

void reach_window_snap_landing_retarget(reach_window_snap *snap)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    const double now = reach_motion_now_seconds();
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
            reach_window_snap_landing_local(snap, reach_window_snap_rect(bounds));
        if (!reach_rect_equal(goal, tile->goal))
        {
            tile->goal = goal;
            reach_window_snap_tile_glide(tile, now);
        }
    }
}

static void reach_window_snap_landing_perform(reach_window_snap *snap)
{
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_CANCEL)
    {
        reach_window_layout_cancel(snap->layout);
        return;
    }
    if (snap->landing.action == REACH_WINDOW_SNAP_LANDING_FILL)
    {
        return;
    }
    (void)reach_window_layout_drop(snap->layout, &snap->landing.target);
}

static double reach_window_snap_landing_deadline(const reach_window_snap_landing_state *landing)
{
    double deadline = 0.0;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        deadline = fmax(deadline, reach_window_snap_rect_deadline(&landing->tiles[index].rect));
    }
    return deadline;
}

static int32_t reach_window_snap_landing_settled(const reach_window_snap *snap)
{
    const reach_window_snap_landing_state *landing = &snap->landing;
    for (size_t index = 0; index < landing->tile_count; ++index)
    {
        if (reach_window_layout_placing(snap->layout, landing->tiles[index].window))
        {
            return 0;
        }
    }
    return reach_motion_wait_ms(reach_window_snap_landing_deadline(landing)) == 0;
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
    if (landing->phase == REACH_WINDOW_SNAP_LANDING_COVERED)
    {
        const double now = reach_motion_now_seconds();
        landing->phase = REACH_WINDOW_SNAP_LANDING_GLIDING;
        reach_window_snap_landing_perform(snap);
        for (size_t index = 0; index < landing->tile_count; ++index)
        {
            reach_window_snap_tile_glide(&landing->tiles[index], now);
        }
        reach_window_snap_fill_release(snap);
        reach_window_snap_request_redraw(out);
    }
    else if (landing->phase == REACH_WINDOW_SNAP_LANDING_GLIDING &&
             reach_window_snap_landing_settled(snap))
    {
        landing->phase = REACH_WINDOW_SNAP_LANDING_CLEARING;
        if (!snap->drag.active)
        {
            reach_window_snap_glass_close(snap);
        }
        reach_window_snap_request_redraw(out);
    }
    else if (landing->phase == REACH_WINDOW_SNAP_LANDING_CLEARING)
    {
        reach_window_snap_landing_close(snap);
        reach_window_snap_edges_sync(snap);
        reach_window_snap_request_redraw(out);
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
    const reach_window_snap_landing_phase phase =
        static_cast<const reach_window_snap *>(capsule)->landing.phase;
    return phase == REACH_WINDOW_SNAP_LANDING_COVERING ||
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
    out->synchronize_presentation = landing->phase == REACH_WINDOW_SNAP_LANDING_COVERING;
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
    if (snap->landing.phase != REACH_WINDOW_SNAP_LANDING_COVERING)
    {
        return;
    }
    if (result != REACH_OK)
    {
        reach_window_snap_landing_perform(snap);
        reach_window_snap_landing_close(snap);
        reach_window_snap_glass_hide(snap);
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
        value.presentation_visible = reach_window_snap_landing_capsule_is_open;
        value.presentation_committed = reach_window_snap_landing_capsule_committed;
        return value;
    }();
    return &ops;
}

reach_result
reach_window_snap_landing_append_render_commands(reach_window_snap *snap,
                                                 const reach_window_snap_render_context *ctx,
                                                 reach_render_command_buffer *out)
{
    reach_window_snap_landing_state *landing = &snap->landing;
    reach_render_command_buffer_clear(out);
    reach_result result = REACH_OK;
    if (landing->action == REACH_WINDOW_SNAP_LANDING_FILL && landing->tile_count > 0)
    {
        reach_rect_motion cover = {};
        reach_window_snap_rect_set(&cover, landing->tiles[0].goal);
        result = reach_ui_motion_background_render(
            out, &cover, 0.0f, 0.0f, ctx->theme->surface.base, ctx->theme->border, nullptr, 1.0f,
            REACH_WINDOW_SNAP_LANDING_GROUP_COVER, 0, ctx->theme->glass);
    }
    else if (snap->glass.open)
    {
        result = reach_window_snap_panes_render(snap, ctx, out);
    }
    for (size_t index = landing->tile_count; index > 0 && result == REACH_OK; --index)
    {
        const reach_window_snap_tile *tile = &landing->tiles[index - 1];
        reach_rect_f32 source = {};
        if (!reach_window_snap_window_frame(snap, tile->window, &source))
        {
            continue;
        }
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
        thumbnail.source_screen = source;
        if (result == REACH_OK)
        {
            result = reach_window_thumbnail_push(out, &group, &thumbnail);
        }
    }
    return result;
}
