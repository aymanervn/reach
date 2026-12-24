#include "reach/features/feature_contract.h"
#include "reach/features/window_snap.h"

static void reach_window_snap_notify(void *capsule, const reach_feature_notification *notification,
                                     reach_feature_tick_result *out)
{
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION)
    {
        reach_window_snap_note_manipulation(snap, &notification->manipulation, out);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED)
    {
        reach_window_snap_note_layout_changed(snap, out);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MENU_COMMAND)
    {
        (void)reach_window_snap_menu_command(snap, notification->menu_command);
    }
}

static void reach_window_snap_fill_notify(void *capsule,
                                          const reach_feature_notification *notification,
                                          reach_feature_tick_result *out)
{
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION ||
        notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED)
    {
        reach_window_snap_fill_sync(static_cast<reach_window_snap *>(capsule), out);
    }
}

static int32_t reach_window_snap_fill_control_open(void *capsule, int32_t open,
                                                   reach_feature_tick_result *out)
{
    return reach_window_snap_fill_set_open(static_cast<reach_window_snap *>(capsule), open, out);
}

const reach_feature_control_ops *reach_window_snap_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_window_snap_notify;
        return value;
    }();
    return &ops;
}

const reach_feature_control_ops *reach_window_snap_fill_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_window_snap_fill_control_open;
        value.notify = reach_window_snap_fill_notify;
        return value;
    }();
    return &ops;
}

static reach_window_snap_render_context
reach_window_snap_context(const reach_feature_surface_context *ctx)
{
    reach_window_snap_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    render.icon_size_px = ctx->icon_size_px;
    return render;
}

static int32_t reach_window_snap_picker_surface_arrange(void *capsule,
                                                        const reach_feature_surface_context *ctx)
{
    return reach_window_snap_picker_arrange(static_cast<reach_window_snap *>(capsule), ctx->theme,
                                            ctx->dpi_scale);
}

static int32_t reach_window_snap_fill_surface_arrange(void *capsule,
                                                      const reach_feature_surface_context *ctx)
{
    return reach_window_snap_fill_arrange(static_cast<reach_window_snap *>(capsule), ctx->theme,
                                          ctx->dpi_scale);
}

static int32_t reach_window_snap_surface_arrange(void *capsule,
                                                 const reach_feature_surface_context *ctx)
{
    (void)capsule;
    (void)ctx;
    return 0;
}

template <reach_result (*Append)(reach_window_snap *, const reach_window_snap_render_context *,
                                 reach_render_command_buffer *)>
static reach_result reach_window_snap_surface_render(void *capsule,
                                                     const reach_feature_surface_context *ctx,
                                                     reach_render_command_buffer *out_commands)
{
    const reach_window_snap_render_context render = reach_window_snap_context(ctx);
    return Append(static_cast<reach_window_snap *>(capsule), &render, out_commands);
}

const reach_feature_surface_ops *reach_window_snap_picker_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_window_snap_picker_surface_arrange;
        value.append_render_commands =
            reach_window_snap_surface_render<reach_window_snap_picker_append_render_commands>;
        value.monitor = reach_window_snap_picker_monitor;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_window_snap_glass_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_window_snap_surface_arrange;
        value.append_render_commands =
            reach_window_snap_surface_render<reach_window_snap_glass_append_render_commands>;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_window_snap_fill_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_window_snap_fill_surface_arrange;
        value.append_render_commands =
            reach_window_snap_surface_render<reach_window_snap_fill_append_render_commands>;
        value.monitor = reach_window_snap_fill_monitor;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_window_snap_landing_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_window_snap_surface_arrange;
        value.append_render_commands =
            reach_window_snap_surface_render<reach_window_snap_landing_append_render_commands>;
        return value;
    }();
    return &ops;
}
