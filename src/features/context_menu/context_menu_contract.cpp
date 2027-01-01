#include "reach/features/feature_contract.h"
#include "context_menu_internal.h"

static int32_t reach_context_menu_control_open(void *capsule, int32_t open,
                                               reach_feature_tick_result *out)
{
    int32_t changed = reach_context_menu_set_open(static_cast<reach_context_menu *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_context_menu_notify(void *capsule, const reach_feature_notification *notification,
                                      reach_feature_tick_result *out)
{
    if (notification != nullptr &&
        notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
        notification->windows.changed)
    {
        reach_context_menu_notify_windows_changed(static_cast<reach_context_menu *>(capsule), out);
    }
    else if (notification != nullptr &&
             notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_context_menu_touch_icons(static_cast<reach_context_menu *>(capsule),
                                       notification->icon_size_px);
    }
}

static reach_context_menu_open_context
reach_context_menu_request_context(const reach_menu_request *request,
                                   const reach_feature_menu_context *ctx)
{
    reach_context_menu_open_context open = {};
    open.dpi_scale = ctx->dpi_scale;
    open.monitor = ctx->monitor;
    open.anchor_button = request->anchor_button;
    open.bar_edge_y = request->bar_edge_y;
    open.bar_edge_x = request->bar_edge_x;
    open.drop_direction = request->drop_direction;
    open.anchored = request->anchored;
    open.pointer_x = request->pointer_x;
    open.pointer_y = request->pointer_y;
    open.item_commands = request->commands;
    open.item_count = request->command_count;
    open.request = request;
    open.text_measure = ctx->text_measure;
    return open;
}

static void reach_context_menu_open_menu(void *capsule, const reach_menu_request *request,
                                         const reach_feature_menu_context *ctx)
{
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    const reach_context_menu_open_context open = reach_context_menu_request_context(request, ctx);
    if (request->kind == REACH_MENU_KIND_POWER)
    {
        reach_context_menu_open_power(menu, &open);
        return;
    }
    if (request->kind == REACH_MENU_KIND_SUBMENU)
    {
        reach_context_menu_open_submenu(menu, &open);
        return;
    }
    reach_context_menu_open_for_item(menu, request->target_index, &open);
}

static void reach_window_preview_open_menu(void *capsule, const reach_menu_request *request,
                                           const reach_feature_menu_context *ctx)
{
    const reach_context_menu_open_context open = reach_context_menu_request_context(request, ctx);
    reach_context_menu_open_window_list(static_cast<reach_context_menu *>(capsule),
                                        request->target_index, &open);
}

static void reach_window_preview_refresh_menu(void *capsule, const reach_menu_request *request)
{
    reach_context_menu_refresh_window_list(static_cast<reach_context_menu *>(capsule), request);
}

static reach_feature_pointer_hold reach_window_preview_pointer_hold(void *capsule,
                                                                    const reach_point_i32 *point,
                                                                    int32_t owner_sequence_active)
{
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    if (reach_context_menu_window_list_target(menu) == REACH_CONTEXT_MENU_NO_TARGET)
    {
        return REACH_FEATURE_POINTER_HOLD_IDLE;
    }
    if (point == nullptr)
    {
        return REACH_FEATURE_POINTER_HOLD_KEEP;
    }
    const int32_t keeps =
        owner_sequence_active
            ? reach_context_menu_window_list_holds_pointer(menu, (float)point->x, (float)point->y)
            : reach_context_menu_window_list_track_pointer(menu, (float)point->x, (float)point->y);
    return keeps ? REACH_FEATURE_POINTER_HOLD_KEEP : REACH_FEATURE_POINTER_HOLD_RELEASE;
}

const reach_feature_control_ops *reach_context_menu_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_context_menu_control_open;
        value.notify = reach_context_menu_notify;
        value.open_menu = reach_context_menu_open_menu;
        return value;
    }();
    return &ops;
}

const reach_feature_control_ops *reach_window_preview_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_context_menu_control_open;
        value.notify = reach_context_menu_notify;
        value.open_menu = reach_window_preview_open_menu;
        value.refresh_menu = reach_window_preview_refresh_menu;
        value.pointer_hold = reach_window_preview_pointer_hold;
        return value;
    }();
    return &ops;
}

static int32_t reach_context_menu_surface_arrange(void *capsule,
                                                  const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    reach_context_menu_open_context arrange = {};
    arrange.monitor = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.anchor_button = ctx->anchor_button;
    arrange.bar_edge_y = ctx->anchor_bar_edge_y;
    arrange.bar_edge_x = ctx->anchor_bar_edge_x;
    arrange.drop_direction = ctx->anchor_direction;
    arrange.anchored = 1;
    arrange.text_measure = ctx->text_measure;
    return reach_context_menu_reanchor(menu, &arrange);
}

static reach_result reach_context_menu_surface_render(void *capsule,
                                                      const reach_feature_surface_context *ctx,
                                                      reach_render_command_buffer *out_commands)
{
    reach_context_menu_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    render.text_measure = ctx->text_measure;
    return reach_context_menu_append_render_commands(static_cast<reach_context_menu *>(capsule),
                                                     &render, out_commands);
}

static int32_t reach_context_menu_pointer_observation(const void *capsule, reach_rect_union *out)
{
    return reach_context_menu_window_list_hold_shape(
        static_cast<const reach_context_menu *>(capsule), out);
}

const reach_feature_surface_ops *reach_context_menu_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_context_menu_surface_arrange;
        value.append_render_commands = reach_context_menu_surface_render;
        value.monitor = reach_context_menu_monitor;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_window_preview_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_context_menu_surface_arrange;
        value.append_render_commands = reach_context_menu_surface_render;
        value.pointer_observation = reach_context_menu_pointer_observation;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_window_preview_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags = REACH_SURFACE_POINTER_EXCLUSIVE_WHILE_OPEN;
    traits.window_flags = REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
    traits.opens_without_control = 1;
    traits.retarget_in_place = 1;
    return traits;
}

reach_surface_traits reach_context_menu_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags = REACH_SURFACE_POINTER_EXCLUSIVE_WHILE_OPEN;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
    traits.opens_without_control = 1;
    return traits;
}
