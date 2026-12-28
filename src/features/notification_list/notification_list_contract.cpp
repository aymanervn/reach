#include "reach/features/feature_contract.h"
#include "notification_list_internal.h"

static int32_t reach_notification_list_control_open(void *capsule, int32_t open,
                                                    reach_feature_tick_result *out)
{
    const int32_t changed = reach_notification_list_panel_set_open(
        static_cast<reach_notification_list_panel *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_notification_list_notify(void *capsule,
                                           const reach_feature_notification *notification,
                                           reach_feature_tick_result *out)
{
    (void)out;
    if (notification != nullptr && notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_notification_list_panel_touch_icons(
            static_cast<reach_notification_list_panel *>(capsule), notification->icon_size_px);
    }
}

const reach_feature_control_ops *reach_notification_list_panel_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_notification_list_control_open;
        value.notify = reach_notification_list_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_notification_list_surface_arrange(void *capsule,
                                                       const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_notification_list_panel *panel = static_cast<reach_notification_list_panel *>(capsule);
    reach_notification_list_arrange_context arrange = {};
    arrange.monitor = ctx->monitor_bounds;
    arrange.anchor_button = ctx->anchor_button;
    arrange.bar_edge_y = ctx->anchor_bar_edge_y;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.drop_direction = ctx->anchor_direction;
    const int32_t changed = reach_notification_list_panel_arrange(panel, &arrange);
    reach_notification_list_panel_prefetch_icons(panel, ctx->icon_size_px);
    return changed;
}

static reach_result
reach_notification_list_surface_render(void *capsule, const reach_feature_surface_context *ctx,
                                       reach_render_command_buffer *out_commands)
{
    reach_notification_list_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.text_measure = ctx->text_measure;
    return reach_notification_list_panel_append_render_commands(
        static_cast<const reach_notification_list_panel *>(capsule), &render, out_commands);
}

const reach_feature_surface_ops *reach_notification_list_panel_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_notification_list_surface_arrange;
        value.append_render_commands = reach_notification_list_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_notification_list_panel_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE | REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
    traits.popup_chrome = 1;
    return traits;
}
