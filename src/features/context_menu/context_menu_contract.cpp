#include "reach/features/feature_contract.h"
#include "reach/features/context_menu.h"

static int32_t reach_context_menu_control_open(void *capsule, int32_t open,
                                               reach_feature_tick_result *out)
{
    int32_t changed = reach_context_menu_set_open(static_cast<reach_context_menu *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_context_menu_notify(void *capsule, const reach_feature_notification *notification,
                                      reach_feature_tick_result *out)
{
    if (notification != nullptr &&
        notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
        notification->windows.changed)
    {
        reach_context_menu_notify_windows_changed(static_cast<reach_context_menu *>(capsule), out);
    }
    else if (notification != nullptr &&
             notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_context_menu_touch_icons(static_cast<reach_context_menu *>(capsule),
                                       notification->icon_size_px);
    }
}

const reach_feature_control_ops *reach_context_menu_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_context_menu_control_open;
        value.notify = reach_context_menu_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_context_menu_surface_arrange(void *capsule,
                                                  const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    reach_context_menu_open_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.anchor_button = ctx->anchor_button;
    arrange.bar_edge_y = ctx->anchor_bar_edge_y;
    arrange.drop_direction = ctx->anchor_direction;
    arrange.anchored = 1;
    arrange.text_measure = ctx->text_measure;
    return reach_context_menu_reanchor(menu, &arrange);
}

static reach_result reach_context_menu_surface_render(void *capsule,
                                                      const reach_feature_surface_context *ctx,
                                                      reach_render_command_buffer *out_commands)
{
    reach_context_menu_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    render.text_measure = ctx->text_measure;
    return reach_context_menu_append_render_commands(static_cast<reach_context_menu *>(capsule),
                                                     &render, out_commands);
}

static int32_t reach_context_menu_pointer_observation(const void *capsule, reach_rect_union *out)
{
    return reach_context_menu_window_list_hold_shape(
        static_cast<const reach_context_menu *>(capsule), out);
}

const reach_feature_surface_ops *reach_context_menu_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_context_menu_surface_arrange;
        value.append_render_commands = reach_context_menu_surface_render;
        value.monitor = reach_context_menu_monitor;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_window_preview_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_context_menu_surface_arrange;
        value.append_render_commands = reach_context_menu_surface_render;
        value.pointer_observation = reach_context_menu_pointer_observation;
        return value;
    }();
    return &ops;
}
