#include "reach/features/feature_contract.h"
#include "open_with_internal.h"

static int32_t reach_open_with_control_open(void *capsule, int32_t open,
                                            reach_feature_tick_result *out)
{
    int32_t changed = reach_open_with_set_open(static_cast<reach_open_with *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

const reach_feature_control_ops *reach_open_with_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_open_with_control_open;
        return value;
    }();
    return &ops;
}

static int32_t reach_open_with_surface_arrange(void *capsule,
                                               const reach_feature_surface_context *ctx)
{
    return reach_open_with_arrange(static_cast<reach_open_with *>(capsule), ctx->monitor_bounds,
                                   ctx->dpi_scale);
}

static reach_result reach_open_with_surface_render(void *capsule,
                                                   const reach_feature_surface_context *ctx,
                                                   reach_render_command_buffer *out_commands)
{
    return reach_open_with_append_render_commands(static_cast<reach_open_with *>(capsule),
                                                  ctx->theme, ctx->dpi_scale, out_commands);
}

const reach_feature_surface_ops *reach_open_with_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_open_with_surface_arrange;
        value.append_render_commands = reach_open_with_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_open_with_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_TRANSIENT;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_RELAYOUT_REDRAWS | REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED;
    traits.behavior_flags =
        REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
    traits.window_flags = REACH_WINDOW_ACTIVATE | REACH_WINDOW_FOCUS_LOST_EVENT;
    traits.restores_focus_on_close = 1;
    traits.close_on_persistent_press = 1;
    traits.opens_without_control = 1;
    return traits;
}
