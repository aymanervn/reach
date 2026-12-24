#include "reach/features/feature_contract.h"
#include "workspace_slide_internal.h"

static void reach_workspace_slide_notify(void *capsule,
                                         const reach_feature_notification *notification,
                                         reach_feature_tick_result *out)
{
    (void)out;
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr || notification == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_workspace_slide_set_display(slide, &notification->display);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr && notification->config->stage_animation_ms > 0)
    {
        reach_workspace_slide_set_animation_seconds(
            slide, (float)notification->config->stage_animation_ms / 1000.0f);
    }
}

static void reach_workspace_slide_control_hidden(void *capsule, reach_feature_tick_result *out)
{
    if (reach_workspace_slide_surface_hidden(static_cast<reach_workspace_slide *>(capsule)))
    {
        out->workspace_change_ready = 1;
    }
}

static reach_feature_workspace_cover
reach_workspace_slide_cover_workspace(void *capsule, const reach_feature_workspace_change *change,
                                      reach_feature_tick_result *out)
{
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    reach_workspace_slide_set_desktop_layers(slide, change->desktop_layers,
                                             change->desktop_layer_count);
    reach_workspace_slide_cover cover =
        change->edge ? reach_workspace_slide_cover_edge(slide, change->direction)
                     : reach_workspace_slide_cover_switch(slide, change->target, change->direction);
    if (cover == REACH_WORKSPACE_SLIDE_DECLINED)
    {
        return REACH_FEATURE_WORKSPACE_UNCOVERED;
    }
    out->redraw = 1;
    out->request_update = 1;
    return cover == REACH_WORKSPACE_SLIDE_PENDING ? REACH_FEATURE_WORKSPACE_COVER_PENDING
                                                  : REACH_FEATURE_WORKSPACE_COVERED;
}

const reach_feature_control_ops *reach_workspace_slide_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.surface_hidden = reach_workspace_slide_control_hidden;
        value.notify = reach_workspace_slide_notify;
        value.cover_workspace_change = reach_workspace_slide_cover_workspace;
        return value;
    }();
    return &ops;
}

static reach_result reach_workspace_slide_surface_render(void *capsule,
                                                         const reach_feature_surface_context *ctx,
                                                         reach_render_command_buffer *out_commands)
{
    return reach_workspace_slide_append_render_commands(
        static_cast<reach_workspace_slide *>(capsule), ctx->visible_bounds, out_commands);
}

static int32_t reach_workspace_slide_surface_arrange(void *capsule,
                                                     const reach_feature_surface_context *ctx)
{
    (void)capsule;
    (void)ctx;
    return 0;
}

const reach_feature_surface_ops *reach_workspace_slide_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_workspace_slide_surface_arrange;
        value.append_render_commands = reach_workspace_slide_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_workspace_slide_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
    traits.window_flags = REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
    return traits;
}
