#include "reach/features/feature_contract.h"
#include "system_hud_internal.h"

static void reach_system_hud_notify(void *capsule, const reach_feature_notification *notification,
                                    reach_feature_tick_result *out)
{
    reach_system_hud *hud = static_cast<reach_system_hud *>(capsule);
    if (hud == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_MEDIA_ACTION)
    {
        reach_system_hud_show_media(hud, notification->media_action);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MAIN_VOLUME)
    {
        reach_system_hud_show_volume(hud, &notification->volume);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_BRIGHTNESS)
    {
        reach_system_hud_show_brightness(hud, &notification->brightness);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED)
    {
        reach_system_hud_refresh_media(hud);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_APP_LAUNCH_FAILED)
    {
        if (notification->app_unpinned)
        {
            reach_system_hud_show_app_removed(hud, notification->app_name);
        }
        else
        {
            reach_system_hud_show_app_launch_failed(hud, notification->app_name);
        }
    }
    else
    {
        return;
    }
    out->redraw = 1;
    out->relayout = 1;
    out->request_update = 1;
}

const reach_feature_control_ops *reach_system_hud_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_system_hud_notify;
        return value;
    }();
    return &ops;
}

static int32_t reach_system_hud_surface_arrange(void *capsule,
                                                const reach_feature_surface_context *ctx)
{
    reach_system_hud_arrange_context arrange = {};
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dock_shown_bounds = ctx->anchor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    return reach_system_hud_arrange(static_cast<reach_system_hud *>(capsule), &arrange);
}

static reach_result reach_system_hud_surface_render(void *capsule,
                                                    const reach_feature_surface_context *ctx,
                                                    reach_render_command_buffer *out_commands)
{
    reach_system_hud_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    return reach_system_hud_append_render_commands(static_cast<const reach_system_hud *>(capsule),
                                                   &render, out_commands);
}

const reach_feature_surface_ops *reach_system_hud_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_system_hud_surface_arrange;
        value.append_render_commands = reach_system_hud_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_system_hud_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
    traits.behavior_flags =
        REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE | REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
    return traits;
}
