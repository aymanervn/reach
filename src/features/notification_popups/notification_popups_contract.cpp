#include "reach/features/feature_contract.h"
#include "notification_popups_internal.h"

static void reach_notification_popups_notify(void *capsule,
                                             const reach_feature_notification *notification,
                                             reach_feature_tick_result *out)
{
    reach_notification_popups *popups = static_cast<reach_notification_popups *>(capsule);
    if (popups == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_notification_popups_touch_icons(popups, notification->icon_size_px);
        return;
    }
    int32_t changed = 0;
    if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
        notification->config != nullptr)
    {
        changed =
            reach_notification_popups_set_enabled(popups, !notification->config->do_not_disturb);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        changed = reach_notification_popups_sync_windows(popups);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        changed =
            reach_notification_popups_set_monitor(popups, notification->display.primary_bounds);
    }
    if (changed)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
}

const reach_feature_control_ops *reach_notification_popups_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_notification_popups_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_notification_popups_surface_arrange(void *capsule,
                                                         const reach_feature_surface_context *ctx)
{
    reach_notification_popups *popups = static_cast<reach_notification_popups *>(capsule);
    reach_notification_popups_arrange_context arrange = {};
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.bar_edge_y = ctx->anchor_bar_edge_y;
    arrange.bar_edge_valid = ctx->anchor_valid;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    const int32_t changed = reach_notification_popups_arrange(popups, &arrange);
    reach_notification_popups_prefetch_icons(popups, ctx->icon_size_px);
    return changed;
}

static reach_result
reach_notification_popups_surface_render(void *capsule, const reach_feature_surface_context *ctx,
                                         reach_render_command_buffer *out_commands)
{
    reach_notification_popups_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    return reach_notification_popups_append_render_commands(
        static_cast<const reach_notification_popups *>(capsule), &render, out_commands);
}

const reach_feature_surface_ops *reach_notification_popups_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_notification_popups_surface_arrange;
        value.append_render_commands = reach_notification_popups_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_notification_popups_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED |
                           REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE |
                           REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR;
    return traits;
}
