#include "reach/features/feature_contract.h"
#include "switcher_common.h"

static int32_t reach_switcher_control_open(void *capsule, int32_t open,
                                           reach_feature_tick_result *out)
{
    int32_t changed = reach_switcher_set_open(static_cast<reach_switcher *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_switcher_notify(void *capsule, const reach_feature_notification *notification,
                                  reach_feature_tick_result *out)
{
    if (notification == nullptr || notification->kind != REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        return;
    }
    if (notification->windows.changed)
    {
        reach_switcher_notify_windows_changed(static_cast<reach_switcher *>(capsule), out);
    }
    if (notification->windows.icon_identity_changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }
}

const reach_feature_control_ops *reach_switcher_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_switcher_control_open;
        value.notify = reach_switcher_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_switcher_surface_arrange(void *capsule,
                                              const reach_feature_surface_context *ctx)
{
    reach_switcher_arrange_context arrange = {};
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.transition_visible = ctx->transition_visible;
    arrange.bounds_valid = ctx->bounds_valid;
    auto *switcher = static_cast<reach_switcher *>(capsule);
    int32_t changed = reach_switcher_arrange(switcher, &arrange);
    const auto *layout = reach_switcher_card_layout(switcher);
    for (size_t i = 0; layout && i < layout->count; ++i)
    {
        auto *window = reach_window_tracking_window_by_id(reach_switcher_windows(switcher),
                                                          layout->cards[i].window);
        if (!window)
            continue;
        auto *icons = reach_switcher_icons(switcher);
        reach_icon_service_prefetch(icons, window->window_icon_ref, ctx->icon_size_px);
        reach_icon_service_prefetch(
            icons,
            window->icon_ref[0]
                ? window->icon_ref
                : reach_application_identity_primary_runtime_path(&window->identity),
            ctx->icon_size_px);
    }
    return changed;
}

static reach_result reach_switcher_surface_render(void *capsule,
                                                  const reach_feature_surface_context *ctx,
                                                  reach_render_command_buffer *out_commands)
{
    reach_switcher_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.text_measure = ctx->text_measure;
    return reach_switcher_append_render_commands(static_cast<reach_switcher *>(capsule), &render,
                                                 out_commands);
}

const reach_feature_surface_ops *reach_switcher_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_switcher_surface_arrange;
        value.append_render_commands = reach_switcher_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_switcher_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_OVERLAY;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.behavior_flags =
        REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE;
    traits.redraw_on = REACH_SURFACE_REDRAW_FOREGROUND | REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED;
    traits.window_flags = REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
    return traits;
}
