#include "host_internal.h"

#include "reach/services/wallpaper.h"
#include "reach/services/window_tracking.h"

#include <math.h>
#include "reach/core/motion_presets.h"

static int32_t reach_host_bar_forced_shown(const reach_host *host)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (desc->definition->surface.bar_shown_while_open &&
            desc->definition->capsule_ops != nullptr && reach_host_surface_presented(desc))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_host_popup_open(const reach_host *host)
{
    return reach_host_any_surface_open(const_cast<reach_host *>(host),
                                       reach_surface_class_bit(REACH_SURFACE_CLASS_POPUP));
}

void reach_host_sync_popup_owners(reach_host *host)
{
    for (size_t index = 0; host != nullptr && index < host->surface_count; ++index)
    {
        reach_feature_runtime *owner = &host->feature_runtimes[index];
        const reach_feature_control_ops *control = owner->definition->control_ops;
        if (owner->capsule == nullptr || control == nullptr || control->set_open_popups == nullptr)
        {
            continue;
        }
        uint32_t slots = 0;
        for (size_t popup_index = 0; popup_index < host->surface_count; ++popup_index)
        {
            const reach_feature_runtime *popup = &host->feature_runtimes[popup_index];
            reach_feature_layout_anchor anchor = {};
            if (popup->definition->surface.cls == REACH_SURFACE_CLASS_POPUP &&
                reach_host_surface_is_open(popup) &&
                reach_host_resolve_popup_owner(popup, &anchor) &&
                anchor.surface == owner->definition->id && anchor.slot < 32u)
            {
                slots |= 1u << anchor.slot;
            }
        }
        if (control->set_open_popups(owner->capsule, slots))
        {
            reach_host_mark_surface_dirty(host, owner->definition->id);
        }
    }
}

void reach_host_sync_bar_layout_conditions(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    const int32_t forced = reach_host_bar_forced_shown(host);
    const int32_t held = reach_host_popup_open(host);
    if (forced != host->bars_forced_shown || held != host->bars_held_open)
    {
        host->bars_forced_shown = forced;
        host->bars_held_open = held;
        reach_host_request_bar_visibility_update(host);
    }
}

void reach_host_invalidate_bar_coverage(reach_host *host)
{
    if (host != nullptr)
    {
        host->dirty.bar_visibility = 1;
        for (size_t index = 0; index < host->surface_count; ++index)
        {
            const reach_feature_runtime *desc = &host->feature_runtimes[index];
            if (desc->definition->surface.bar_reveal.ops != nullptr &&
                desc->definition->surface.bar_reveal.ops->invalidate_coverage != nullptr)
            {
                desc->definition->surface.bar_reveal.ops->invalidate_coverage(desc->capsule);
            }
        }
    }
}

void reach_host_request_bar_visibility_update(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    host->dirty.bar_visibility = 1;
    reach_host_request_update(host);
}

int32_t reach_host_bar_reveal_enabled(const reach_feature_runtime *runtime)
{
    if (runtime == nullptr || runtime->definition == nullptr ||
        runtime->definition->surface.bar_reveal.ops == nullptr)
    {
        return 0;
    }
    if (runtime->definition->capsule_ops == nullptr ||
        runtime->definition->capsule_ops->surface_geometry == nullptr)
    {
        return 1;
    }

    reach_feature_surface_geometry geometry = {};
    runtime->definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
    return geometry.bar_reveal_policy != REACH_FEATURE_BAR_REVEAL_DISABLED;
}

static int32_t reach_host_bar_retained(const reach_feature_runtime *runtime)
{
    if (runtime->definition->capsule_ops == nullptr ||
        runtime->definition->capsule_ops->surface_geometry == nullptr)
    {
        return 0;
    }
    reach_feature_surface_geometry geometry = {};
    runtime->definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
    return geometry.presentation.retained;
}

reach_point_f32 reach_host_bar_parking_offset(const reach_feature_runtime *runtime,
                                              reach_rect_f32 shown_bounds)
{
    if (runtime == nullptr || !reach_host_bar_reveal_enabled(runtime) ||
        runtime->definition->surface.bar_reveal.ops->animation == nullptr)
    {
        return {0.0f, 0.0f};
    }
    reach_bar_reveal_animation animation =
        runtime->definition->surface.bar_reveal.ops->animation(runtime->capsule);
    if (animation.position_animating)
    {
        return {0.0f, 0.0f};
    }
    if (reach_bar_edge_is_vertical(animation.edge))
    {
        return {animation.animated_x - shown_bounds.x, 0.0f};
    }
    return {0.0f, animation.animated_y - shown_bounds.y};
}

float reach_host_bar_protected_clearance(const reach_host *host,
                                         const reach_feature_runtime *runtime)
{
    if (host == nullptr || runtime == nullptr || runtime->definition == nullptr)
    {
        return 0.0f;
    }
    float scale = reach_host_layout_dpi_scale(host);
    return reach_theme_shadow_visible_extent(
        reach_host_surface_shadow(host, runtime->definition->id), scale);
}

static void reach_host_sync_pointer_move_enabled(reach_platform_window_port *window,
                                                 int32_t desired, int32_t *current, int32_t force)
{
    if (window == nullptr || current == nullptr)
    {
        return;
    }
    desired = desired ? 1 : 0;
    if (!force && *current == desired)
    {
        return;
    }
    if (REACH_PORT_PTR_PRESENT(window) &&
        window->ops.set_pointer_move_enabled(window->window, desired) == REACH_OK)
    {
        *current = desired;
    }
}

static void reach_host_apply_pointer_move_subscriptions(reach_host *host, int32_t enabled)
{
    if (host == nullptr)
    {
        return;
    }

    int32_t force = !host->pointer_move_initialized;

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (desc->surface == nullptr)
        {
            continue;
        }
        int32_t wants = desc->definition->capsule_ops != nullptr &&
                                desc->definition->capsule_ops->wants_pointer_move != nullptr
                            ? desc->definition->capsule_ops->wants_pointer_move(desc->capsule)
                            : 0;
        if (reach_host_bar_reveal_enabled(desc))
        {
            wants = 1;
        }
        int32_t game_mode_visible =
            reach_host_game_mode_enabled(host) && (desc->definition->surface.behavior_flags &
                                                   REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) != 0;
        reach_host_sync_pointer_move_enabled(&desc->surface->window,
                                             (enabled || game_mode_visible) && wants,
                                             &desc->pointer_move_enabled, force);
    }
    if (force)
    {
        host->pointer_move_initialized = 1;
    }
}

void reach_host_sync_pointer_move_subscriptions(reach_host *host)
{
    reach_host_apply_pointer_move_subscriptions(host, 1);
}

void reach_host_suspend_pointer_move_subscriptions(reach_host *host)
{
    reach_host_apply_pointer_move_subscriptions(host, 0);
}

static void reach_host_apply_edge_reveal(reach_host *host, reach_host_edge_reveal_runtime *runtime,
                                         int32_t shown, reach_rect_f32 edge_bounds)
{
    if (runtime == nullptr || runtime->port.hotspot == nullptr)
    {
        return;
    }

    if (shown)
    {
        reach_host_set_edge_reveal_bounds(runtime, edge_bounds);
    }
    reach_host_set_edge_reveal_visible(host, runtime, shown);
}

void reach_host_set_pointer_observation(reach_host *host, reach_surface_id id,
                                        const reach_rect_union *shape)
{
    if (host == nullptr || !REACH_PORT_PRESENT(host->input_source))
    {
        return;
    }
    (void)host->input_source.ops.set_pointer_region(host->input_source.source,
                                                    static_cast<uint32_t>(id), shape);
}

static void reach_host_apply_bar_pointer_observation(reach_host *host, reach_surface_id id,
                                                     const reach_bar_visibility_result *result)
{
    if (result == nullptr)
    {
        return;
    }
    reach_rect_union shape = {};
    if (result->pointer_observation_active)
    {
        shape.rects[0] = result->pointer_observation_bounds;
        shape.count = 1;
    }
    reach_host_set_pointer_observation(host, id, &shape);
}

reach_rect_f32 reach_host_reconcile_bar_visibility(reach_host *host, reach_surface_id id,
                                                   reach_rect_f32 shown_bounds,
                                                   reach_rect_f32 monitor_bounds,
                                                   const reach_feature_surface_geometry *geometry)
{
    REACH_ASSERT(host != nullptr);

    const reach_feature_runtime *desc = &host->feature_runtimes[id];
    if (desc->definition->surface.bar_reveal.ops == nullptr ||
        desc->definition->surface.bar_reveal.ops->update_visibility == nullptr)
    {
        return shown_bounds;
    }
    reach_host_edge_reveal_runtime *edge_reveal = reach_host_edge_reveal_for_surface(host, id);
    int32_t enter_suppressed = edge_reveal != nullptr && edge_reveal->enter_suppressed;
    if (edge_reveal != nullptr)
    {
        edge_reveal->enter_suppressed = 0;
    }
    if (!reach_host_bar_reveal_enabled(desc))
    {
        reach_host_set_pointer_observation(host, id, nullptr);
        reach_host_apply_edge_reveal(host, edge_reveal, 0, {});
        return shown_bounds;
    }

    if (enter_suppressed && !host->window_manipulation.relevant && desc->bar_auto_hide_active &&
        desc->definition->surface.bar_reveal.ops->begin_session != nullptr)
    {
        desc->definition->surface.bar_reveal.ops->begin_session(desc->capsule);
    }

    reach_bar_visibility_request request = {};
    request.shown_bounds = shown_bounds;
    request.monitor_bounds = monitor_bounds;
    request.pointer_valid = reach_host_get_pointer_position(host, &request.pointer);
    request.auto_hide_active = desc->bar_auto_hide_active;
    request.force_shown = reach_host_bar_forced_shown(host) || !request.auto_hide_active;
    request.force_hidden = host->window_manipulation.relevant;
    request.hold_open = reach_host_popup_open(host);
    request.hold_shown =
        geometry->bar_hold_shown &&
        !reach_window_tracking_front_non_game_fullscreen(host->window_tracking, monitor_bounds);
    request.excluded_window = host->window_manipulation.active_window;
    request.reveal = reach_motion_preset_spec(REACH_MOTION_PRESET_BAR_REVEAL);
    request.reveal_span_inset = desc->definition->surface.bar_reveal.span_start_inset_dp *
                                reach_host_layout_dpi_scale(host);
    request.protected_clearance = reach_host_bar_protected_clearance(host, desc);
    request.hidden_clearance =
        fmaxf(request.protected_clearance,
              reach_theme_shadow_extent(reach_host_surface_shadow(host, desc->definition->id),
                                        reach_host_layout_dpi_scale(host)));

    reach_bar_visibility_result result =
        desc->definition->surface.bar_reveal.ops->update_visibility(desc->capsule, &request);

    reach_host_apply_bar_pointer_observation(host, id, &result);

    if (result.redraw)
    {
        for (size_t index = 0; index < host->surface_count; ++index)
        {
            reach_feature_runtime *sibling = &host->feature_runtimes[index];
            if (sibling->surface != nullptr && sibling->capsule == desc->capsule)
            {
                sibling->surface->dirty_flags = 1;
            }
        }
    }

    reach_host_apply_edge_reveal(host, edge_reveal, result.reveal_edge_shown, result.reveal_bounds);

    return result.animated_bounds;
}

static void reach_host_defer_monitor_refresh(reach_host *host)
{
    if (!reach_monitor_refresh_retry_defer(&host->monitor_refresh_retry))
    {
        host->dirty.monitors = 0;
        reach_monitor_topology_cancel(&host->monitor_topology);
    }
}

reach_result reach_host_refresh_monitor_layout(reach_host *host)
{
    if (host == nullptr || !host->dirty.monitors || host->monitors.list == nullptr)
    {
        return REACH_OK;
    }

    if (host->monitors.list == nullptr || !REACH_PORT_PRESENT(host->monitors))
    {
        return REACH_OK;
    }

    if (host->monitor_refresh_retry.scheduled &&
        !reach_monitor_refresh_retry_due(&host->monitor_refresh_retry))
    {
        return REACH_OK;
    }
    if (host->monitor_topology.confirmation_scheduled &&
        !reach_monitor_topology_confirmation_due(&host->monitor_topology))
    {
        return REACH_OK;
    }
    host->monitor_refresh_retry.scheduled = 0;
    host->monitor_topology.confirmation_scheduled = 0;

    reach_monitor_topology_result topology_result = reach_monitor_topology_refresh(&host->monitors);
    if (topology_result == REACH_MONITOR_TOPOLOGY_FAILED)
    {
        reach_host_defer_monitor_refresh(host);
        return REACH_OK;
    }
    size_t monitor_count = host->monitors.ops.count(host->monitors.list);
    if (monitor_count == 0)
    {
        reach_host_defer_monitor_refresh(host);
        return REACH_OK;
    }

    if (host->monitor_topology.hint_active)
    {
        if (topology_result == REACH_MONITOR_TOPOLOGY_UNCHANGED)
        {
            reach_monitor_refresh_retry_reset(&host->monitor_refresh_retry);
            if (!host->monitor_topology.confirmation_attempted)
            {
                reach_monitor_topology_confirm_later(&host->monitor_topology);
            }
            else
            {
                host->dirty.monitors = 0;
                reach_monitor_topology_cancel(&host->monitor_topology);
            }
            return REACH_OK;
        }
        reach_host_invalidate_display_geometry(host);
    }
    else if (host->monitor_refresh_retry.failures > 0)
    {
        reach_host_invalidate_display_geometry(host);
    }

    reach_host_clear_unclaimed_work_areas(host);

    reach_host_notify_display_changed(host);

    reach_monitor_info monitor = {};
    if (!host->monitors.ops.get(host->monitors.list, 0, &monitor))
    {
        return REACH_OK;
    }

    reach_rect_i32 desktop_monitors[REACH_DISPLAY_MAX_MONITORS] = {};
    size_t desktop_monitor_count = 0;
    size_t primary_desktop_index = 0;

    int32_t left = monitor.bounds.left;
    int32_t top = monitor.bounds.top;
    int32_t right = monitor.bounds.right;
    int32_t bottom = monitor.bounds.bottom;
    for (size_t index = 0; index < monitor_count; ++index)
    {
        if (!host->monitors.ops.get(host->monitors.list, index, &monitor))
        {
            continue;
        }
        if (desktop_monitor_count < REACH_DISPLAY_MAX_MONITORS)
        {
            if (monitor.primary)
            {
                primary_desktop_index = desktop_monitor_count;
            }
            desktop_monitors[desktop_monitor_count++] = monitor.bounds;
        }
        if (monitor.bounds.left < left)
            left = monitor.bounds.left;
        if (monitor.bounds.top < top)
            top = monitor.bounds.top;
        if (monitor.bounds.right > right)
            right = monitor.bounds.right;
        if (monitor.bounds.bottom > bottom)
            bottom = monitor.bounds.bottom;
    }

    if (REACH_PORT_PRESENT(host->desktop_host) && desktop_monitor_count > 0)
    {
        (void)host->desktop_host.ops.sync_monitors(host->desktop_host.host, desktop_monitors,
                                                   desktop_monitor_count, primary_desktop_index);
    }
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.request_sync(host->desktop_host.host);
    }

    reach_rect_f32 wallpaper_bounds = {};
    wallpaper_bounds.x = (float)left;
    wallpaper_bounds.y = (float)top;
    wallpaper_bounds.width = (float)(right - left);
    wallpaper_bounds.height = (float)(bottom - top);
    if (REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        reach_result wallpaper_bounds_result =
            reach_wallpaper_set_bounds(host->wallpaper, wallpaper_bounds);
        if (wallpaper_bounds_result != REACH_OK)
        {
            return wallpaper_bounds_result;
        }
    }

    host->dirty.monitors = 0;
    reach_monitor_refresh_retry_reset(&host->monitor_refresh_retry);
    return REACH_OK;
}

int32_t reach_host_can_move_bars_without_redraw(const reach_host *host)
{
    if (host == nullptr)
    {
        return 0;
    }
    int32_t position_animating = 0;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (!reach_host_bar_reveal_enabled(desc) ||
            desc->definition->surface.bar_reveal.ops->animation == nullptr ||
            reach_host_bar_retained(desc))
        {
            continue;
        }
        reach_bar_reveal_animation animation =
            desc->definition->surface.bar_reveal.ops->animation(desc->capsule);
        if (animation.content_animating)
        {
            return 0;
        }
        float animated_axis = reach_bar_edge_is_vertical(animation.edge) ? animation.animated_x
                                                                         : animation.animated_y;
        position_animating = position_animating || animation.position_animating ||
                             (desc->surface != nullptr && desc->surface->bounds_valid &&
                              (reach_bar_edge_is_vertical(animation.edge)
                                   ? desc->surface->last_bounds.x != animated_axis
                                   : desc->surface->last_bounds.y != animated_axis));
    }

    return position_animating && host->has_layout && !host->dirty.update_requested &&
           !host->dirty.layout && !host->dirty.render && !reach_host_any_surface_dirty(host);
}

reach_result reach_host_move_bar_animation_frame(reach_host *host)
{
    if (host == nullptr || !host->has_layout)
    {
        return REACH_INVALID_ARGUMENT;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (!reach_host_bar_reveal_enabled(desc) ||
            desc->definition->surface.bar_reveal.ops->animation == nullptr ||
            desc->surface == nullptr || reach_host_bar_retained(desc))
        {
            continue;
        }
        reach_bar_reveal_animation animation =
            desc->definition->surface.bar_reveal.ops->animation(desc->capsule);
        float animated_axis = reach_bar_edge_is_vertical(animation.edge) ? animation.animated_x
                                                                         : animation.animated_y;
        float last_axis = reach_bar_edge_is_vertical(animation.edge) ? desc->surface->last_bounds.x
                                                                     : desc->surface->last_bounds.y;
        if (!animation.position_animating &&
            (!desc->surface->bounds_valid || last_axis == animated_axis))
        {
            continue;
        }

        reach_rect_f32 bounds = desc->surface->last_bounds;
        if (reach_bar_edge_is_vertical(animation.edge))
            bounds.x = animated_axis;
        else
            bounds.y = animated_axis;
        int32_t window_changed = 0;
        reach_result result = reach_host_apply_window_state(
            &desc->surface->window, bounds,
            reach_host_surface_shadow_pad(host, desc->definition->id), &desc->surface->last_bounds,
            &desc->surface->bounds_valid, &window_changed);
        if (result != REACH_OK)
        {
            return result;
        }
        if (desc->definition->surface.bar_reveal.ops->position_frame != nullptr)
        {
            desc->definition->surface.bar_reveal.ops->position_frame(desc->capsule);
        }
        if (desc->frame_context_valid)
        {
            desc->layout_context.last_bounds = desc->surface->last_bounds;
            desc->layout_context.bounds_valid = desc->surface->bounds_valid;
        }
    }

    host->dirty.update_requested = 0;
    return REACH_OK;
}
