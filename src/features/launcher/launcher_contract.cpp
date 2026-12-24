#include "reach/features/feature_contract.h"
#include "reach/features/launcher.h"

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
    reach_launcher_arrange_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    return reach_launcher_arrange(static_cast<reach_launcher *>(capsule), &arrange);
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
