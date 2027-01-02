#include "reach/features/feature_contract.h"
#include "top_bar_common.h"
#include "top_bar_metrics.h"

#include <math.h>

static void reach_top_bar_notify(void *capsule, const reach_feature_notification *notification,
                                 reach_feature_tick_result *out)
{
    if (capsule == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }

    if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_top_bar_touch_icons(static_cast<reach_top_bar *>(capsule), notification->icon_size_px,
                                  notification->dpi_scale);
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED)
    {
        int32_t layout_changed = 0;
        if (reach_top_bar_apply_stats(static_cast<reach_top_bar *>(capsule),
                                      &notification->system_stats, &notification->text_measure,
                                      notification->dpi_scale, &layout_changed))
        {
            out->redraw = 1;
            out->relayout = layout_changed;
        }
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        int32_t relayout = 0;
        int32_t synced = reach_top_bar_sync_windows(
            static_cast<reach_top_bar *>(capsule), notification->window_restack_pending, &relayout);
        if (synced || notification->windows.icon_identity_changed)
        {
            out->redraw = 1;
            out->relayout = relayout;
            out->request_update = 1;
        }
        return;
    }

    if (notification->kind != REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED ||
        notification->config == nullptr)
    {
        return;
    }

    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    int32_t config_changed = reach_top_bar_apply_config(
        top_bar, notification->config->top_bar_style, notification->config->top_bar_mode);
    int32_t overlay_changed =
        reach_top_bar_set_overlay(top_bar, notification->config->top_bar_overlay);
    if (config_changed || overlay_changed)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    if (reach_top_bar_apply_transparent_text(top_bar,
                                             notification->config->top_bar_transparent_text))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    if (reach_top_bar_apply_do_not_disturb(top_bar, notification->config->do_not_disturb))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    (void)reach_top_bar_apply_now_playing_target(top_bar,
                                                 notification->config->top_bar_now_playing_target);
}

static int32_t reach_top_bar_tray_control_open(void *capsule, int32_t open,
                                               reach_feature_tick_result *out)
{
    int32_t changed =
        reach_top_bar_set_tray_popup_open(static_cast<reach_top_bar *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static size_t reach_top_bar_tray_resources_take_retired(void *capsule,
                                                        reach_feature_render_resource *out,
                                                        size_t cap)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    size_t count = 0;
    while (count < cap && reach_top_bar_take_retired_tray_icon(top_bar, &out[count].render_icon_id))
    {
        out[count].source_id = out[count].render_icon_id;
        out[count].release_source = 1;
        ++count;
    }
    return count;
}

static size_t reach_top_bar_tray_resources_active_count(const void *capsule)
{
    return reach_top_bar_tray_item_count(static_cast<const reach_top_bar *>(capsule));
}

static int32_t reach_top_bar_tray_resources_active_at(const void *capsule, size_t index,
                                                      reach_feature_render_resource *out)
{
    if (out == nullptr ||
        index >= reach_top_bar_tray_item_count(static_cast<const reach_top_bar *>(capsule)))
    {
        return 0;
    }
    out->render_icon_id =
        reach_top_bar_tray_item_icon_id(static_cast<const reach_top_bar *>(capsule), index);
    return 1;
}

static void
reach_top_bar_tray_resources_release_source(void *capsule,
                                            const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_top_bar_release_retired_tray_icon(static_cast<reach_top_bar *>(capsule),
                                                resource->source_id);
    }
}

static const reach_feature_render_resource_ops reach_top_bar_tray_resource_ops = []
{
    reach_feature_render_resource_ops value = {};
    value.take_retired = reach_top_bar_tray_resources_take_retired;
    value.active_count = reach_top_bar_tray_resources_active_count;
    value.active_at = reach_top_bar_tray_resources_active_at;
    value.release_source = reach_top_bar_tray_resources_release_source;
    return value;
}();

static int32_t reach_top_bar_open_popups_changed(void *capsule, uint32_t slots)
{
    return reach_top_bar_set_open_menus(static_cast<reach_top_bar *>(capsule), slots);
}

const reach_feature_control_ops *reach_top_bar_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.notify = reach_top_bar_notify;
        value.set_open_popups = reach_top_bar_open_popups_changed;
        value.render_resources = &reach_top_bar_tray_resource_ops;
        return value;
    }();
    return &ops;
}

const reach_feature_control_ops *reach_top_bar_tray_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_top_bar_tray_control_open;
        return value;
    }();
    return &ops;
}

static int32_t reach_top_bar_surface_arrange(void *capsule,
                                             const reach_feature_surface_context *ctx)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_rect_f32 before = reach_top_bar_state_ptr(top_bar)->layout.bounds;
    reach_top_bar_build_context build = {};
    build.theme = ctx->theme;
    build.monitor_bounds = ctx->monitor_bounds;
    build.dpi_scale = ctx->dpi_scale;
    build.text_measure = ctx->text_measure;
    reach_top_bar_build_layout(top_bar, &build);
    reach_top_bar_prefetch_icons(top_bar, ctx->icon_size_px, ctx->dpi_scale);
    return !reach_rect_equal(before, reach_top_bar_state_ptr(top_bar)->layout.bounds);
}

static reach_result reach_top_bar_surface_render(void *capsule,
                                                 const reach_feature_surface_context *ctx,
                                                 reach_render_command_buffer *out_commands)
{
    reach_top_bar_render_context render = {};
    render.retained_supported = ctx->retained_supported;
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    render.icon_size_px = ctx->icon_size_px;
    return reach_top_bar_append_render_commands(static_cast<reach_top_bar *>(capsule), &render,
                                                out_commands);
}

const reach_feature_surface_ops *reach_top_bar_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_top_bar_surface_arrange;
        value.append_render_commands = reach_top_bar_surface_render;
        return value;
    }();
    return &ops;
}

int32_t reach_top_bar_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                     uint64_t identity, reach_feature_anchor *out)
{
    (void)index;
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    const reach_top_bar_state *state = reach_top_bar_state_ptr(top_bar);
    if (state == nullptr || out == nullptr || identity != 0)
    {
        return 0;
    }

    reach_rect_f32 button = {};
    if (slot == REACH_TOP_BAR_CONTROL_TRAY)
    {
        button = state->layout.tray_overflow_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_QUICK_SETTINGS)
    {
        button = state->layout.quick_settings_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_BATTERY)
    {
        button = state->layout.battery_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_NOTIFICATIONS)
    {
        button = state->layout.notifications_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_POWER)
    {
        button = state->layout.power_button;
    }
    else
    {
        return 0;
    }

    out->button = reach_top_bar_rect_to_screen(&state->layout, button);
    out->bar_edge_y = state->layout.bounds.y + state->layout.bounds.height;
    out->bar_height = state->layout.bounds.height;
    out->direction = REACH_POPUP_DROP_DOWN;
    return 1;
}

static int32_t reach_top_bar_tray_surface_arrange(void *capsule,
                                                  const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_feature_surface_geometry before = {};
    reach_top_bar_tray_capsule_ops()->surface_geometry(top_bar, &before);
    reach_popup_anchor anchor = {};
    anchor.button = ctx->anchor_button;
    anchor.monitor = ctx->monitor_bounds;
    anchor.bar_edge_y = ctx->anchor_bar_edge_y;
    anchor.bar_height = ctx->anchor_bar_height;
    anchor.direction = ctx->anchor_direction;
    reach_rect_f32 bounds = {};
    reach_top_bar_layout_tray_popup(top_bar, ctx->theme, &anchor, ctx->dpi_scale, &bounds);
    return !reach_rect_equal(before.visible_bounds, bounds);
}

static reach_result reach_top_bar_tray_surface_render(void *capsule,
                                                      const reach_feature_surface_context *ctx,
                                                      reach_render_command_buffer *out_commands)
{
    reach_top_bar_tray_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.dpi_scale = ctx->dpi_scale;
    return reach_top_bar_append_tray_render_commands(static_cast<reach_top_bar *>(capsule), &render,
                                                     out_commands);
}

const reach_feature_surface_ops *reach_top_bar_tray_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_top_bar_tray_surface_arrange;
        value.append_render_commands = reach_top_bar_tray_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_top_bar_tray_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags = REACH_SURFACE_POINTER_DOWN_APPLIES_UNHANDLED;
    return traits;
}

reach_surface_traits reach_top_bar_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.shadow = REACH_SURFACE_SHADOW_BAR;
    traits.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR;
    traits.redraw_on = REACH_SURFACE_REDRAW_OPEN_WINDOWS | REACH_SURFACE_REDRAW_FOREGROUND |
                       REACH_SURFACE_REDRAW_CLOCK | REACH_SURFACE_REDRAW_INPUT_LANGUAGE |
                       REACH_SURFACE_REDRAW_WALLPAPER_TONE;
    return traits;
}

static int32_t reach_top_bar_shade_active(const reach_top_bar *top_bar)
{
    if (top_bar == nullptr)
    {
        return 0;
    }
    const reach_top_bar_style_profile profile =
        reach_top_bar_style_profile_for(top_bar->state.style);
    if (profile.scrim_height <= 0.0f)
    {
        return 0;
    }
    return top_bar->state.visibility.target_hidden == 0 ||
           reach_motion_active_at(&top_bar->shade_opacity, top_bar->sampled_seconds);
}

static int32_t reach_top_bar_shade_is_open(const void *capsule)
{
    return reach_top_bar_shade_active(static_cast<const reach_top_bar *>(capsule));
}

static void reach_top_bar_shade_surface_geometry(const void *capsule,
                                                 reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    if (!reach_top_bar_shade_active(top_bar))
    {
        return;
    }
    out->visible_bounds = top_bar->state.layout.shade_bounds;
    if (reach_motion_active_at(&top_bar->shade_opacity, top_bar->sampled_seconds))
    {
        out->deadline_seconds = reach_motion_deadline(&top_bar->shade_opacity);
    }
}

static int32_t reach_top_bar_shade_surface_arrange(void *capsule,
                                                   const reach_feature_surface_context *ctx)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr || ctx == nullptr)
    {
        return 0;
    }
    const reach_top_bar_style_profile profile =
        reach_top_bar_style_profile_for(top_bar->state.style);
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    reach_rect_f32 next = {};
    if (profile.scrim_height > 0.0f && ctx->monitor_bounds.width > 0.0f)
    {
        next = {ctx->monitor_bounds.x, ctx->monitor_bounds.y, ctx->monitor_bounds.width,
                roundf(profile.scrim_height * scale)};
    }
    reach_rect_f32 before = top_bar->state.layout.shade_bounds;
    top_bar->state.layout.shade_bounds = next;
    return !reach_rect_equal(before, next);
}

static reach_result reach_top_bar_shade_surface_render(void *capsule,
                                                       const reach_feature_surface_context *ctx,
                                                       reach_render_command_buffer *out_commands)
{
    return reach_top_bar_append_shade_render_commands(static_cast<reach_top_bar *>(capsule),
                                                      ctx->theme, ctx->visible_bounds,
                                                      ctx->dpi_scale, out_commands);
}

const reach_feature_capsule_ops *reach_top_bar_shade_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.is_open = reach_top_bar_shade_is_open;
        value.surface_geometry = reach_top_bar_shade_surface_geometry;
        return value;
    }();
    return &ops;
}

const reach_feature_surface_ops *reach_top_bar_shade_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_top_bar_shade_surface_arrange;
        value.append_render_commands = reach_top_bar_shade_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_top_bar_shade_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
    traits.window_flags = REACH_WINDOW_CLICK_THROUGH;
    traits.redraw_on = REACH_SURFACE_REDRAW_WALLPAPER_TONE;
    return traits;
}
