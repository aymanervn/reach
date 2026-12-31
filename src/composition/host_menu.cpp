#include "host_internal.h"

static reach_feature_menu_context reach_host_menu_context(reach_host *host,
                                                          const reach_feature_runtime *menu,
                                                          const reach_menu_request *request)
{
    reach_feature_menu_context ctx = {};
    ctx.dpi_scale = reach_host_layout_dpi_scale(host);
    if (!reach_host_primary_monitor_bounds(host, &ctx.monitor))
    {
        ctx.monitor = request->anchor_button;
    }
    const auto &renderer = menu->surface->renderer;
    ctx.text_measure.context = renderer.backend;
    ctx.text_measure.measure = renderer.ops.measure_text;
    const reach_monitor_info *monitor =
        request->monitor != 0 ? reach_window_layout_monitor(host->window_layout, request->monitor)
                              : nullptr;
    if (monitor != nullptr)
    {
        ctx.monitor = reach_rect_i32_to_f32(monitor->bounds);
        ctx.dpi_scale = reach_host_monitor_dpi_scale(monitor);
    }
    return ctx;
}

int32_t reach_host_open_menu(reach_host *host, reach_surface_id id,
                             const reach_feature_layout_anchor *owner,
                             reach_popup_activation_mode mode, const reach_menu_request *request)
{
    reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr || request == nullptr ||
        reach_host_prepare_registered_popup(host, id, owner, mode) !=
            REACH_POPUP_ACTIVATION_PRESENT)
    {
        return 0;
    }
    const reach_feature_menu_context ctx = reach_host_menu_context(host, runtime, request);
    runtime->definition->control_ops->open_menu(runtime->capsule, request, &ctx);
    runtime->popup_owner = request->anchored ? *owner : reach_feature_layout_anchor{};
    reach_host_present_registered_popup(host, id, owner->surface);
    return 1;
}

void reach_host_open_passive_menu(reach_host *host, reach_surface_id id,
                                  const reach_feature_layout_anchor *owner,
                                  const reach_menu_request *request)
{
    const reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr || owner == nullptr || request == nullptr)
    {
        return;
    }

    const int32_t open = reach_host_menu_holds_pointer(host, id);
    reach_feature_layout_anchor current = {};
    if (open && reach_host_resolve_popup_owner(runtime, &current) &&
        reach_host_layout_anchor_equal(&current, owner))
    {
        reach_host_refresh_menu(host, id, owner, request);
        reach_host_sync_surface_pointer_observation(host, runtime);
        return;
    }
    if (!open &&
        reach_host_any_surface_open(host, reach_surface_class_bit(REACH_SURFACE_CLASS_TRANSIENT) |
                                              reach_surface_class_bit(REACH_SURFACE_CLASS_POPUP) |
                                              reach_surface_class_bit(REACH_SURFACE_CLASS_OVERLAY)))
    {
        return;
    }
    if (reach_host_open_menu(host, id, owner, REACH_POPUP_ACTIVATION_PASSIVE, request))
    {
        reach_host_sync_surface_pointer_observation(host, runtime);
    }
}

void reach_host_open_submenu(reach_host *host, reach_surface_id id,
                             const reach_menu_request *request)
{
    reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr || request == nullptr || runtime->surface == nullptr ||
        runtime->definition->control_ops == nullptr ||
        runtime->definition->control_ops->open_menu == nullptr)
    {
        return;
    }
    const reach_feature_menu_context ctx = reach_host_menu_context(host, runtime, request);
    runtime->definition->control_ops->open_menu(runtime->capsule, request, &ctx);
    runtime->surface->dirty_flags = 1;
    reach_host_request_update(host);
}

void reach_host_refresh_menu(reach_host *host, reach_surface_id id,
                             const reach_feature_layout_anchor *owner,
                             const reach_menu_request *request)
{
    reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr)
    {
        return;
    }
    runtime->definition->control_ops->refresh_menu(runtime->capsule, request);
    runtime->popup_owner = request->anchored ? *owner : reach_feature_layout_anchor{};
    runtime->surface->dirty_flags = 1;
    reach_host_request_update(host);
}

static reach_feature_pointer_hold reach_host_pointer_hold(reach_host *host,
                                                          const reach_feature_runtime *runtime,
                                                          const reach_point_i32 *point)
{
    const reach_feature_control_ops *control = runtime->definition->control_ops;
    if (control == nullptr || control->pointer_hold == nullptr || runtime->capsule == nullptr)
    {
        return REACH_FEATURE_POINTER_HOLD_IDLE;
    }
    const reach_feature_runtime *owner =
        reach_host_surface_runtime(host, runtime->popup_owner.surface);
    return control->pointer_hold(
        runtime->capsule, point,
        owner != nullptr && owner->definition->capsule_ops->pointer_sequence_active != nullptr &&
            owner->definition->capsule_ops->pointer_sequence_active(owner->capsule));
}

int32_t reach_host_menu_holds_pointer(reach_host *host, reach_surface_id id)
{
    const reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    return runtime != nullptr &&
           reach_host_pointer_hold(host, runtime, nullptr) != REACH_FEATURE_POINTER_HOLD_IDLE;
}

static void reach_host_release_pointer_hold(reach_host *host, const reach_feature_runtime *runtime)
{
    reach_host_close_registered_surface(host, runtime->definition->id,
                                        REACH_SURFACE_CLOSE_SUPERSEDED);
    reach_host_sync_surface_pointer_observation(host, runtime);
}

void reach_host_pointer_hold_moved(reach_host *host, reach_point_i32 point)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *runtime = &host->feature_runtimes[index];
        if (reach_host_pointer_hold(host, runtime, &point) == REACH_FEATURE_POINTER_HOLD_RELEASE)
        {
            reach_host_release_pointer_hold(host, runtime);
        }
    }
}

void reach_host_pointer_hold_region_changed(reach_host *host, reach_surface_id id,
                                            const reach_point_i32 *observed)
{
    const reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr || runtime->definition->control_ops == nullptr ||
        runtime->definition->control_ops->pointer_hold == nullptr)
    {
        return;
    }
    reach_point_i32 pointer = {};
    if (observed == nullptr && reach_host_get_pointer_position(host, &pointer))
    {
        observed = &pointer;
    }
    const reach_feature_pointer_hold hold = reach_host_pointer_hold(host, runtime, observed);
    if (hold == REACH_FEATURE_POINTER_HOLD_IDLE)
    {
        reach_host_sync_surface_pointer_observation(host, runtime);
    }
    else if (hold == REACH_FEATURE_POINTER_HOLD_RELEASE)
    {
        reach_host_release_pointer_hold(host, runtime);
    }
}

void reach_host_recheck_pointer_hold(reach_host *host, reach_surface_id id)
{
    const reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr)
    {
        return;
    }
    reach_point_i32 pointer = {};
    if (reach_host_get_pointer_position(host, &pointer) &&
        runtime->definition->control_ops->pointer_hold(runtime->capsule, &pointer, 1) ==
            REACH_FEATURE_POINTER_HOLD_KEEP)
    {
        return;
    }
    reach_host_release_pointer_hold(host, runtime);
}
