#include "reach/features/feature_contract.h"
#include "stage_common.h"
#include "stage_internal.h"

static int32_t reach_stage_control_open(void *capsule, int32_t open, reach_feature_tick_result *out)
{
    int32_t changed = reach_stage_set_open(static_cast<reach_stage *>(capsule), open);
    if (out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_stage_notify(void *capsule, const reach_feature_notification *notification,
                               reach_feature_tick_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (stage == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_stage_set_display(stage, &notification->display);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr)
    {
        if (notification->config->stage_animation_ms > 0)
        {
            reach_stage_set_animation_seconds(
                stage, (float)notification->config->stage_animation_ms / 1000.0f);
        }
        out->redraw = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
             reach_stage_sync_windows(stage))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
}

static reach_feature_workspace_cover
reach_stage_cover_workspace(void *capsule, const reach_feature_workspace_change *change,
                            reach_feature_tick_result *out)
{
    if (!reach_stage_cover_workspace_change(static_cast<reach_stage *>(capsule), change->direction,
                                            change->edge))
    {
        return REACH_FEATURE_WORKSPACE_UNCOVERED;
    }
    out->redraw = 1;
    out->request_update = 1;
    return REACH_FEATURE_WORKSPACE_COVERED;
}

const reach_feature_control_ops *reach_stage_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_stage_control_open;
        value.notify = reach_stage_notify;
        value.cover_workspace_change = reach_stage_cover_workspace;
        return value;
    }();
    return &ops;
}

static reach_result reach_stage_surface_render(void *capsule,
                                               const reach_feature_surface_context *ctx,
                                               reach_render_command_buffer *out_commands)
{
    reach_stage_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.dpi_scale = ctx->dpi_scale;
    render.preferred_front_window = ctx->preferred_front_source;
    render.text_measure = ctx->text_measure;
    return reach_stage_append_render_commands(static_cast<const reach_stage *>(capsule), &render,
                                              out_commands);
}

static int32_t reach_stage_surface_arrange(void *capsule, const reach_feature_surface_context *ctx)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    int32_t changed = reach_stage_set_available_bounds(stage, ctx->available_bounds);
    changed |= reach_stage_set_side_reserved_bounds(stage, ctx->left_reserved_bounds,
                                                    ctx->right_reserved_bounds);
    reach_stage_prepare_surface(stage, ctx->dpi_scale, &ctx->text_measure);
    return changed;
}

const reach_feature_surface_ops *reach_stage_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_stage_surface_arrange;
        value.append_render_commands = reach_stage_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_stage_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_TRANSIENT;
    traits.behavior_flags =
        REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
    traits.window_flags = REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
    traits.bar_shown_while_open = 1;
    traits.refresh_world_on_open = 1;
    return traits;
}
