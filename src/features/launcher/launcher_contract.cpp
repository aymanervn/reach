#include "reach/features/feature_contract.h"
#include "launcher_common.h"
#include "launcher_internal.h"

static int32_t reach_launcher_control_open(void *capsule, int32_t open,
                                           reach_feature_tick_result *out)
{
    int32_t changed = reach_launcher_set_open(static_cast<reach_launcher *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_launcher_control_hidden(void *capsule, reach_feature_tick_result *out)
{
    reach_launcher_surface_hidden(static_cast<reach_launcher *>(capsule));
    if (out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }
}

const reach_feature_control_ops *reach_launcher_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_launcher_control_open;
        value.surface_hidden = reach_launcher_control_hidden;
        return value;
    }();
    return &ops;
}

static int32_t reach_launcher_surface_arrange(void *capsule,
                                              const reach_feature_surface_context *ctx)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    reach_launcher_set_retained_supported(launcher, ctx->retained_supported);
    reach_launcher_arrange_context arrange = {};
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    int32_t changed = reach_launcher_arrange(launcher, &arrange);
    reach_launcher_prefetch_icons(launcher);
    return changed;
}

static reach_result reach_launcher_surface_render(void *capsule,
                                                  const reach_feature_surface_context *ctx,
                                                  reach_render_command_buffer *out_commands)
{
    return reach_launcher_append_surface_render_commands(
        static_cast<reach_launcher *>(capsule), ctx->theme, ctx->dpi_scale, ctx->retained_supported,
        &ctx->text_measure, out_commands);
}

const reach_feature_surface_ops *reach_launcher_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_launcher_surface_arrange;
        value.append_render_commands = reach_launcher_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_launcher_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_TRANSIENT;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_RELAYOUT_REDRAWS | REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_EXCLUSIVE;
    traits.window_flags =
        REACH_WINDOW_ACTIVATE | REACH_WINDOW_TEXT_INPUT | REACH_WINDOW_FOCUS_LOST_EVENT;
    traits.restores_focus_on_close = 1;
    traits.close_on_persistent_press = 1;
    return traits;
}
