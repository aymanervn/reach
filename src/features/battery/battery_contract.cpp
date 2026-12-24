#include "reach/features/feature_contract.h"
#include "battery_internal.h"

static int32_t reach_battery_control_open(void *capsule, int32_t open,
                                          reach_feature_tick_result *out)
{
    int32_t changed = reach_battery_set_open(static_cast<reach_battery *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

const reach_feature_control_ops *reach_battery_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_battery_control_open;
        return value;
    }();
    return &ops;
}

static int32_t reach_battery_surface_arrange(void *capsule,
                                             const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_battery *battery = static_cast<reach_battery *>(capsule);
    reach_rect_f32 before = reach_battery_state_ptr(battery)->bounds;
    reach_battery_open_context layout = {};
    layout.monitor = ctx->monitor_bounds;
    layout.anchor_button = ctx->anchor_button;
    layout.bar_edge_y = ctx->anchor_bar_edge_y;
    layout.dpi_scale = ctx->dpi_scale;
    layout.drop_direction = ctx->anchor_direction;
    reach_battery_relayout(battery, &layout);
    return !reach_rect_equal(before, reach_battery_state_ptr(battery)->bounds);
}

static reach_result reach_battery_surface_render(void *capsule,
                                                 const reach_feature_surface_context *ctx,
                                                 reach_render_command_buffer *out_commands)
{
    reach_battery_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    return reach_battery_append_render_commands(static_cast<const reach_battery *>(capsule),
                                                &render, out_commands);
}

const reach_feature_surface_ops *reach_battery_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_battery_surface_arrange;
        value.append_render_commands = reach_battery_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_battery_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.popup_chrome = 1;
    return traits;
}
