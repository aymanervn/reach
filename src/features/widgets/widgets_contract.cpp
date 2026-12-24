#include "reach/features/feature_contract.h"
#include "widgets_internal.h"

static void reach_widgets_notify(void *capsule, const reach_feature_notification *notification,
                                 reach_feature_tick_result *out)
{
    if (capsule == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    auto *widgets = static_cast<reach_widgets *>(capsule);
    switch (notification->kind)
    {
    case REACH_FEATURE_NOTIFICATION_ICONS_RETAIN:
        reach_widgets_touch_icons(widgets, notification->dpi_scale);
        break;
    case REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED:
        out->redraw = reach_widgets_set_stats(widgets, &notification->system_stats);
        break;
    case REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED:
        out->redraw = reach_widgets_refresh_media(widgets);
        break;
    case REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED:
        if (notification->config != nullptr)
        {
            int32_t changed =
                reach_widgets_set_enabled(widgets, notification->config->desktop_widgets) |
                reach_widgets_set_glass(widgets, notification->config->glass_widgets) |
                reach_widgets_set_free_size(widgets, notification->config->widgets_free_size) |
                reach_widgets_set_top_bar_style(widgets, notification->config->top_bar_style);
            for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
            {
                changed |= reach_widgets_set_placement(
                    widgets, index, notification->config->widget_placements[index]);
            }
            out->relayout = changed;
            out->redraw = changed;
        }
        break;
    default:
        break;
    }
}

const reach_feature_control_ops *reach_widgets_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_widgets_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_widgets_desktop_surface_arrange(void *capsule,
                                                     const reach_feature_surface_context *ctx)
{
    return reach_widgets_arrange_desktop(static_cast<reach_widgets *>(capsule), ctx->monitor_bounds,
                                         ctx->available_bounds, ctx->dpi_scale);
}

static reach_result reach_widgets_desktop_surface_render(void *capsule,
                                                         const reach_feature_surface_context *ctx,
                                                         reach_render_command_buffer *out_commands)
{
    return reach_widgets_render_desktop(static_cast<reach_widgets *>(capsule), ctx->theme,
                                        ctx->dpi_scale, &ctx->text_measure, out_commands);
}

const reach_feature_surface_ops *reach_widgets_desktop_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_widgets_desktop_surface_arrange;
        value.append_render_commands = reach_widgets_desktop_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_widgets_desktop_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED |
                           REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE |
                           REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
    traits.redraw_on = REACH_SURFACE_REDRAW_CLOCK;
    return traits;
}
