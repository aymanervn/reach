#include "reach/features/feature_contract.h"
#include "dock_internal.h"

static void reach_dock_notify(void *capsule, const reach_feature_notification *notification,
                              reach_feature_tick_result *out)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    if (dock == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        if (notification->windows.items_changed)
        {
            reach_dock_mark_items_changed(dock);
            out->relayout = 1;
            out->redraw = 1;
        }
        if (notification->windows.icon_identity_changed)
        {
            reach_dock_mark_items_changed(dock);
            reach_dock_mark_icons_dirty(dock);
            out->relayout = 1;
            out->redraw = 1;
        }
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_PINNED_APPS_CHANGED)
    {
        reach_dock_apply_pinned_apps(dock, notification->pinned_apps,
                                     notification->pinned_app_count);
        out->relayout = 1;
        out->redraw = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_dock_touch_icons(dock, notification->icon_size_px);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr)
    {
        reach_dock_apply_config(dock, notification->config->dock_height,
                                notification->config->dock_size);
        reach_dock_set_position(dock, notification->config->dock_position);
        reach_dock_set_auto_hide(dock, notification->config->dock_auto_hide);
        reach_dock_set_recycle_bin_shown(dock, notification->config->dock_recycle_bin);
        out->relayout = 1;
        out->redraw = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_POPUPS_CLOSED &&
             reach_dock_clear_context_feedback(dock))
    {
        out->redraw = 1;
    }
}

const reach_feature_control_ops *reach_dock_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_dock_notify;
        return value;
    }();
    return &ops;
}

static reach_result reach_dock_surface_render(void *capsule,
                                              const reach_feature_surface_context *ctx,
                                              reach_render_command_buffer *out_commands)
{
    reach_dock_surface_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    return reach_dock_append_surface_render_commands(static_cast<reach_dock *>(capsule), &render,
                                                     out_commands);
}

static int32_t reach_dock_surface_arrange(void *capsule, const reach_feature_surface_context *ctx)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    reach_dock_arrange_context arrange = {};
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    int32_t changed = reach_dock_arrange(dock, &arrange);
    reach_dock_prefetch_icons(dock, ctx->icon_size_px);
    return changed;
}

const reach_feature_surface_ops *reach_dock_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_dock_surface_arrange;
        value.append_render_commands = reach_dock_surface_render;
        return value;
    }();
    return &ops;
}

int32_t reach_dock_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                  uint64_t identity, reach_feature_anchor *out)
{
    if (slot != REACH_DOCK_CONTROL_ITEM || out == nullptr)
    {
        return 0;
    }
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    if (identity != 0)
    {
        if (identity > UINT32_MAX)
            return 0;
        index = reach_dock_index_for_key(dock, (uint32_t)identity);
    }
    reach_rect_f32 button = {};
    float bar_edge_x = 0.0f;
    float bar_edge_y = 0.0f;
    if (!reach_dock_item_anchor(dock, index, &button, &bar_edge_x, &bar_edge_y))
    {
        return 0;
    }
    out->button = button;
    out->bar_edge_x = bar_edge_x;
    out->bar_edge_y = bar_edge_y;
    out->direction = reach_dock_popup_direction(reach_dock_position(dock));
    return 1;
}

reach_surface_traits reach_dock_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.shadow = REACH_SURFACE_SHADOW_BAR;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_SOURCE_GATED | REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR;
    return traits;
}
