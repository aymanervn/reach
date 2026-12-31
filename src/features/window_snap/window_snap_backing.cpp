#include "window_snap_internal.h"

#include <algorithm>

static int32_t reach_window_snap_backing_window_landing(const reach_window_snap *snap,
                                                        reach_window_id window)
{
    if (snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLOSED ||
        snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLEARING)
    {
        return 0;
    }
    if (snap->landing.covered == window)
    {
        return 1;
    }
    for (size_t index = 0; index < snap->landing.tile_count; ++index)
    {
        if (snap->landing.tiles[index].window == window)
        {
            return 1;
        }
    }
    return 0;
}

void reach_window_snap_backing_sync(reach_window_snap *snap, reach_feature_tick_result *out)
{
    auto &backing = snap->backing;
    auto &next = backing.pending;
    next.clear();
    reach_rect_f32 surface = {};
    if (!snap->game_mode && snap->layout != nullptr && snap->windows != nullptr &&
        !snap->edges.dragged)
    {
        const reach_window_snapshot *windows = reach_window_tracking_windows(snap->windows);
        const size_t count = reach_window_tracking_window_count(snap->windows);
        for (size_t index = 0; index < count; ++index)
        {
            const auto &window = windows[index];
            if (window.id == backing.moving || !window.visible || window.minimized ||
                window.maximized || window.behind_desktop ||
                reach_window_snap_backing_window_landing(snap, window.id) ||
                !reach_window_tracking_window_in_active_workspace(snap->windows, &window))
            {
                continue;
            }
            uint32_t spot = 0;
            const auto *group = reach_window_layout_group_of(snap->layout, window.id, &spot);
            reach_rect_i32 bounds = {};
            if (group != nullptr &&
                reach_window_layout_member_bounds(snap->layout, group->id, spot, &bounds) ==
                    REACH_OK &&
                !reach_rect_i32_empty(bounds))
            {
                const auto rect = reach_rect_i32_to_f32(bounds);
                surface = next.empty() ? rect : reach_window_snap_rect_union(surface, rect);
                next.push_back(rect);
            }
        }
    }
    if (reach_rect_equal(backing.surface_bounds, surface) && next.size() == backing.bounds.size() &&
        std::equal(next.begin(), next.end(), backing.bounds.begin(), reach_rect_equal))
    {
        return;
    }
    backing.bounds.swap(next);
    backing.surface_bounds = surface;
    if (out != nullptr)
    {
        reach_window_snap_request_redraw(out);
    }
}

static void reach_window_snap_backing_capsule_notify(void *capsule,
                                                     const reach_feature_notification *notification,
                                                     reach_feature_tick_result *out)
{
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION)
    {
        const auto &move = notification->manipulation;
        const reach_window_id moving = move.active ? move.window : 0;
        if (moving == snap->backing.moving)
        {
            return;
        }
        snap->backing.moving = moving;
    }
    else if (notification->kind != REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED &&
             !(notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
               notification->windows.changed))
    {
        return;
    }
    reach_window_snap_backing_sync(snap, out);
}

static void reach_window_snap_backing_capsule_tick(void *capsule, double delta_seconds,
                                                   reach_feature_tick_result *out)
{
    (void)delta_seconds;
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap_backing_sync(static_cast<reach_window_snap *>(capsule), out);
}

const reach_feature_control_ops *reach_window_snap_backing_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_window_snap_backing_capsule_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_window_snap_backing_is_open(const void *capsule)
{
    return capsule != nullptr &&
           !static_cast<const reach_window_snap *>(capsule)->backing.bounds.empty();
}

static void reach_window_snap_backing_geometry(const void *capsule,
                                               reach_feature_surface_geometry *out)
{
    if (capsule == nullptr || out == nullptr)
    {
        return;
    }
    const reach_window_snap_backing_state &backing =
        static_cast<const reach_window_snap *>(capsule)->backing;
    *out = {};
    out->visible_bounds = backing.surface_bounds;
}

const reach_feature_capsule_ops *reach_window_snap_backing_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.tick = reach_window_snap_backing_capsule_tick;
        value.is_open = reach_window_snap_backing_is_open;
        value.presentation_visible = reach_window_snap_backing_is_open;
        value.surface_geometry = reach_window_snap_backing_geometry;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_window_snap_backing_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.behavior_flags =
        REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH | REACH_SURFACE_BEHAVIOR_STAY_BELOW_RAISED_DESKTOP;
    traits.window_flags = REACH_WINDOW_CLICK_THROUGH;
    return traits;
}

reach_result
reach_window_snap_backing_append_render_commands(reach_window_snap *snap,
                                                 const reach_window_snap_render_context *ctx,
                                                 reach_render_command_buffer *out)
{
    reach_render_command_buffer_clear(out);
    if (snap == nullptr || ctx == nullptr || ctx->theme == nullptr)
    {
        return REACH_OK;
    }
    const reach_window_snap_backing_state &backing = snap->backing;
    for (size_t index = 0; index < backing.bounds.size(); ++index)
    {
        const reach_rect_f32 bounds = backing.bounds[index];
        const float inset_x = std::min(8.0f, std::max(0.0f, (bounds.width - 2.0f) * 0.5f));
        const float inset_y = std::min(8.0f, std::max(0.0f, (bounds.height - 2.0f) * 0.5f));
        const float source_width = inset_x * 2.0f + 2.0f;
        const float source_height = inset_y * 2.0f + 2.0f;
        if (source_width <= 2.0f || source_height <= 2.0f)
        {
            continue;
        }
        reach_render_group frame = {};
        frame.id = static_cast<uint32_t>(index + 1);
        frame.bounds = {0.0f, 0.0f, source_width, source_height};
        reach_motion_set(&frame.x, bounds.x - backing.surface_bounds.x);
        reach_motion_set(&frame.y, bounds.y - backing.surface_bounds.y);
        frame.has_nine_grid = 1;
        frame.nine_grid_left = inset_x;
        frame.nine_grid_top = inset_y;
        frame.nine_grid_right = inset_x;
        frame.nine_grid_bottom = inset_y;
        frame.nine_grid_hollow = 1;
        reach_motion_set(&frame.nine_grid_width, bounds.width);
        reach_motion_set(&frame.nine_grid_height, bounds.height);
        reach_result result = reach_render_command_buffer_begin_group(out, &frame);
        if (result != REACH_OK)
        {
            return result;
        }
        reach_render_command rect = {};
        rect.type = REACH_RENDER_COMMAND_RECT;
        rect.rect = {0.0f, 0.0f, source_width, source_height};
        rect.color = ctx->theme->surface.base;
        rect.color.a = 1.0f;
        result = reach_render_command_buffer_push(out, &rect);
        reach_render_command_buffer_end_group(out);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return REACH_OK;
}
