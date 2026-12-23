#include "window_snap_internal.h"

#include "reach/features/common/ui_controls.h"

#include <math.h>

static const float REACH_WINDOW_SNAP_GLASS_ICON = 32.0f;

enum
{
    REACH_WINDOW_SNAP_GLASS_GROUP_PANE = 1,
    REACH_WINDOW_SNAP_GLASS_GROUP_STRIDE = 16
};

static reach_rect_f32 reach_window_snap_glass_local(const reach_window_snap *snap,
                                                    reach_rect_f32 rect)
{
    rect.x -= snap->glass.bounds.x;
    rect.y -= snap->glass.bounds.y;
    return rect;
}

static void reach_window_snap_pane_show(reach_window_snap *snap, reach_window_snap_pane *pane,
                                        reach_window_id from, reach_rect_i32 target, double now)
{
    reach_rect_f32 frame = {};
    if (!pane->shown && reach_motion_value_at(&pane->opacity, now) < 0.02f &&
        reach_window_snap_window_frame(snap, from, &frame))
    {
        reach_window_snap_rect_set(&pane->rect, reach_window_snap_glass_local(snap, frame));
        reach_motion_set(&pane->opacity, 0.0f);
    }
    pane->shown = 1;
    pane->square = 0;
    pane->window = from;
    reach_window_snap_rect_animate(
        &pane->rect, reach_window_snap_glass_local(snap, reach_window_snap_rect(target)),
        REACH_MOTION_PRESET_SMOOTH, now);
    if (pane->opacity.to != 1.0f)
    {
        reach_motion_animate_spec_to_at(&pane->opacity, 1.0f,
                                        reach_window_snap_spring(REACH_MOTION_PRESET_SMOOTH), now);
    }
}

static void reach_window_snap_pane_hide(reach_window_snap *snap, reach_window_snap_pane *pane,
                                        double now)
{
    if (!pane->shown)
    {
        return;
    }
    pane->shown = 0;
    reach_rect_f32 frame = {};
    if (reach_window_snap_window_frame(snap, pane->window, &frame))
    {
        reach_window_snap_rect_animate(&pane->rect, reach_window_snap_glass_local(snap, frame),
                                       REACH_MOTION_PRESET_SNAPPY, now);
    }
    reach_motion_animate_spec_to_at(&pane->opacity, 0.0f,
                                    reach_window_snap_spring(REACH_MOTION_PRESET_SNAPPY), now);
}

void reach_window_snap_glass_show(reach_window_snap *snap,
                                  const reach_window_layout_preview *preview)
{
    const double now = reach_motion_now_seconds();
    reach_window_snap_glass_state *glass = &snap->glass;
    if (!glass->open)
    {
        *glass = {};
        glass->open = 1;
        glass->bounds = reach_window_snap_all_monitors(snap);
    }
    glass->window = snap->drag.last.window;
    glass->in_front = 0;
    const reach_monitor_info *monitor = reach_window_layout_monitor_at(
        snap->layout, (preview->bounds.left + preview->bounds.right) / 2,
        (preview->bounds.top + preview->bounds.bottom) / 2);
    glass->scale = reach_window_snap_scale(monitor);
    reach_window_snap_pane_show(snap, &glass->panes[0], glass->window, preview->bounds, now);
    reach_window_snap_pane *other = &glass->panes[1];
    if (preview->displaced != 0 && !reach_rect_i32_empty(preview->displaced_bounds))
    {
        reach_window_snap_pane_show(snap, other, preview->displaced, preview->displaced_bounds,
                                    now);
    }
    else
    {
        reach_window_snap_pane_hide(snap, other, now);
    }
}

void reach_window_snap_glass_hide(reach_window_snap *snap)
{
    const double now = reach_motion_now_seconds();
    for (reach_window_snap_pane &pane : snap->glass.panes)
    {
        reach_window_snap_pane_hide(snap, &pane, now);
    }
}

void reach_window_snap_glass_close(reach_window_snap *snap)
{
    snap->glass = {};
}

void reach_window_snap_glass_cover_landing(reach_window_snap *snap)
{
    const reach_window_snap_landing_state *landing = &snap->landing;
    reach_window_snap_glass_state *glass = &snap->glass;
    if (!glass->open)
    {
        *glass = {};
        glass->open = 1;
    }
    glass->bounds = landing->bounds;
    glass->window = landing->tiles[0].window;
    const reach_rect_f32 goal = landing->tiles[0].goal;
    glass->scale = reach_window_snap_scale(reach_window_layout_monitor_at(
        snap->layout, (int32_t)(landing->bounds.x + goal.x + goal.width * 0.5f),
        (int32_t)(landing->bounds.y + goal.y + goal.height * 0.5f)));
    for (size_t index = 0; index < REACH_WINDOW_SNAP_PANE_COUNT; ++index)
    {
        reach_window_snap_pane *pane = &glass->panes[index];
        *pane = {};
        if (index < landing->tile_count)
        {
            pane->shown = 1;
            pane->square = 1;
            pane->window = landing->tiles[index].window;
            reach_window_snap_rect_set(&pane->rect, landing->tiles[index].goal);
            reach_motion_set(&pane->opacity, 1.0f);
        }
    }
}

static int32_t reach_window_snap_glass_on_own_surface(const reach_window_snap *snap)
{
    return snap->glass.open && (snap->landing.action == REACH_WINDOW_SNAP_LANDING_FILL ||
                                snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLOSED ||
                                snap->landing.phase == REACH_WINDOW_SNAP_LANDING_COVERING);
}

static double reach_window_snap_glass_deadline(const reach_window_snap_glass_state *glass)
{
    double deadline = 0.0;
    for (const reach_window_snap_pane &pane : glass->panes)
    {
        if (pane.shown)
        {
            return 0.0;
        }
        deadline = fmax(deadline, reach_motion_deadline(&pane.opacity));
    }
    return glass->edge.shown ? 0.0
                             : fmax(deadline, reach_window_snap_edge_view_deadline(&glass->edge));
}

static void reach_window_snap_glass_capsule_tick(void *capsule, double delta_seconds,
                                                 reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    (void)delta_seconds;
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (!snap->glass.open)
    {
        return;
    }
    for (const reach_window_snap_pane &pane : snap->glass.panes)
    {
        if (pane.shown || reach_motion_active(&pane.opacity))
        {
            return;
        }
    }
    if (reach_window_snap_edge_view_visible(&snap->glass.edge))
    {
        return;
    }
    reach_window_snap_glass_close(snap);
    reach_window_snap_request_redraw(out);
}

static int32_t reach_window_snap_glass_capsule_is_open(const void *capsule)
{
    return capsule != nullptr &&
           reach_window_snap_glass_on_own_surface(static_cast<const reach_window_snap *>(capsule));
}

static void reach_window_snap_glass_capsule_geometry(const void *capsule,
                                                     reach_feature_surface_geometry *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    const reach_window_snap *snap = static_cast<const reach_window_snap *>(capsule);
    const reach_window_snap_glass_state *glass = &snap->glass;
    *out = {};
    if (!reach_window_snap_glass_on_own_surface(snap))
    {
        return;
    }
    out->visible_bounds = glass->bounds;
    out->stack_window = glass->window;
    out->stack_in_front = glass->in_front;
    out->deadline_seconds = reach_window_snap_glass_deadline(glass);
}

const reach_feature_capsule_ops *reach_window_snap_glass_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.tick = reach_window_snap_glass_capsule_tick;
        value.is_open = reach_window_snap_glass_capsule_is_open;
        value.surface_geometry = reach_window_snap_glass_capsule_geometry;
        value.presentation_visible = reach_window_snap_glass_capsule_is_open;
        return value;
    }();
    return &ops;
}

static reach_result reach_window_snap_pane_render(reach_window_snap *snap,
                                                  const reach_window_snap_render_context *ctx,
                                                  size_t index, reach_render_command_buffer *out)
{
    const reach_window_snap_glass_state *glass = &snap->glass;
    const reach_window_snap_pane *pane = &glass->panes[index];
    const reach_theme *theme = ctx->theme;
    const float scale = glass->scale;
    reach_render_group group = {};
    group.id = REACH_WINDOW_SNAP_GLASS_GROUP_PANE + index * REACH_WINDOW_SNAP_GLASS_GROUP_STRIDE;
    group.bounds = {0.0f, 0.0f, ceilf(glass->bounds.width), ceilf(glass->bounds.height)};
    group.opacity = pane->opacity;
    reach_result result = reach_render_command_buffer_begin_group(out, &group);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_ui_motion_background_render(
            out, &pane->rect, pane->square ? 0.0f : REACH_WINDOW_SNAP_PREVIEW_RADIUS * scale,
            pane->square ? 0.0f : reach_theme_border_thickness(theme, scale), theme->surface.base,
            theme->border, nullptr, scale, group.id + 1, group.id, theme->glass);
    }
    const uint64_t icon_id =
        index > 0 ? reach_window_snap_window_icon(snap, pane->window, ctx->icon_size_px) : 0;
    if (result != REACH_OK || icon_id == 0)
    {
        return result;
    }
    const float size = roundf(REACH_WINDOW_SNAP_GLASS_ICON * scale);
    reach_render_group corner = {};
    corner.id = group.id + 9;
    corner.parent_id = group.id;
    corner.bounds = {0.0f, 0.0f, size, size};
    corner.x = pane->rect.x;
    corner.y = pane->rect.y;
    result = reach_render_command_buffer_begin_group(out, &corner);
    reach_render_command_buffer_end_group(out);
    reach_render_group badge = {};
    badge.id = group.id + 10;
    badge.parent_id = corner.id;
    badge.bounds = {0.0f, 0.0f, size, size};
    badge.x = reach_motion_affine(&pane->rect.width, 0.5f, -size * 0.5f);
    badge.y = reach_motion_affine(&pane->rect.height, 0.5f, -size * 0.5f);
    result = result == REACH_OK ? reach_render_command_buffer_begin_group(out, &badge) : result;
    if (result == REACH_OK)
    {
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.rect = badge.bounds;
        icon.icon_id = icon_id;
        icon.color = {1.0f, 1.0f, 1.0f, 1.0f};
        result = reach_render_command_buffer_push(out, &icon);
    }
    reach_render_command_buffer_end_group(out);
    return result;
}

reach_result reach_window_snap_panes_render(reach_window_snap *snap,
                                            const reach_window_snap_render_context *ctx,
                                            reach_render_command_buffer *out)
{
    reach_result result = REACH_OK;
    for (size_t index = REACH_WINDOW_SNAP_PANE_COUNT; index > 0 && result == REACH_OK; --index)
    {
        const reach_window_snap_pane *pane = &snap->glass.panes[index - 1];
        if (pane->shown || reach_motion_active(&pane->opacity))
        {
            result = reach_window_snap_pane_render(snap, ctx, index - 1, out);
        }
    }
    return result;
}

reach_result
reach_window_snap_glass_append_render_commands(reach_window_snap *snap,
                                               const reach_window_snap_render_context *ctx,
                                               reach_render_command_buffer *out)
{
    reach_render_command_buffer_clear(out);
    reach_result result = reach_window_snap_panes_render(snap, ctx, out);
    if (result == REACH_OK && reach_window_snap_edge_view_visible(&snap->glass.edge))
    {
        result = reach_window_snap_edge_view_render(snap, ctx->theme, out);
    }
    return result;
}
