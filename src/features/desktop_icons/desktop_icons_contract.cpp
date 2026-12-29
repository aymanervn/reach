#include "reach/features/feature_contract.h"
#include "desktop_icons_internal.h"

static void reach_desktop_icons_notify(void *capsule,
                                       const reach_feature_notification *notification,
                                       reach_feature_tick_result *out)
{
    if (capsule == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    auto *icons = static_cast<reach_desktop_icons *>(capsule);
    if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_desktop_icons_retain(icons);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MENU_COMMAND)
    {
        const bool taken = reach_desktop_icons_menu_command(icons, notification->menu_command);
        const bool changes =
            taken && notification->menu_command < REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE;
        out->relayout = changes;
        out->redraw = changes;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr)
    {
        const int32_t changed =
            reach_desktop_icons_set_enabled(icons, notification->config->desktop_icons) |
            reach_desktop_icons_set_icon_size(icons, notification->config->desktop_icon_size) |
            reach_desktop_icons_set_dock_has_bin(icons, notification->config->dock_recycle_bin) |
            reach_desktop_icons_set_bundled_font(icons, notification->config->bundled_font);
        out->relayout = changed;
        out->redraw = changed;
    }
}

const reach_feature_control_ops *reach_desktop_icons_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_desktop_icons_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_desktop_icons_surface_arrange(void *capsule,
                                                   const reach_feature_surface_context *ctx)
{
    return reach_desktop_icons_arrange(static_cast<reach_desktop_icons *>(capsule),
                                       ctx->monitor_bounds, ctx->dpi_scale, &ctx->text_measure);
}

static reach_result reach_desktop_icons_surface_render(void *capsule,
                                                       const reach_feature_surface_context *ctx,
                                                       reach_render_command_buffer *out_commands)
{
    return reach_desktop_icons_render(static_cast<reach_desktop_icons *>(capsule), ctx->theme,
                                      out_commands);
}

const reach_feature_surface_ops *reach_desktop_icons_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_desktop_icons_surface_arrange;
        value.append_render_commands = reach_desktop_icons_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_desktop_icons_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
    return traits;
}
