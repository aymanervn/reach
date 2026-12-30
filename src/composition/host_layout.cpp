#include "host_internal.h"

static reach_window_id reach_host_layout_native_id(const reach_host_layout_target *target)
{
    if (target->runtime != nullptr && REACH_PORT_PRESENT(target->runtime->surface->window))
    {
        return target->runtime->surface->window.ops.native_id(
            target->runtime->surface->window.window);
    }
    if (target->edge_reveal != nullptr && REACH_PORT_PTR_PRESENT(target->edge_reveal))
    {
        return target->edge_reveal->ops.native_id(target->edge_reveal->hotspot);
    }
    return 0;
}

static void reach_host_layout_apply_visibility(const reach_host_layout_target *target,
                                               int32_t visible)
{
    if (target->runtime != nullptr)
    {
        reach_surface_runtime *surface = target->runtime->surface;
        int32_t activates =
            (target->runtime->definition->surface.window_flags & REACH_WINDOW_ACTIVATE) != 0;

        if (!visible)
        {
            surface->activated = 0;
            surface->clip_shrink_pending = 0;
            surface->pending_clip_fence = 0;
            if (REACH_PORT_PRESENT(surface->window))
                (void)surface->window.ops.set_input_presentation(surface->window.window, nullptr);
            if (REACH_PORT_PRESENT(surface->renderer))
                surface->renderer.ops.suspend(surface->renderer.backend);
            if (REACH_PORT_PRESENT(surface->window))
            {
                (void)surface->window.ops.hide(surface->window.window);
            }
            return;
        }

        if (activates && surface->activated)
        {
            return;
        }
        if (REACH_PORT_PRESENT(surface->window))
        {
            (void)surface->window.ops.show(surface->window.window);
            surface->activated = activates;
        }
        return;
    }

    if (target->edge_reveal == nullptr || target->edge_reveal->hotspot == nullptr)
    {
        return;
    }
    if (visible)
    {
        if (REACH_PORT_PTR_PRESENT(target->edge_reveal))
        {
            (void)target->edge_reveal->ops.show(target->edge_reveal->hotspot);
        }
    }
    else if (REACH_PORT_PTR_PRESENT(target->edge_reveal))
    {
        (void)target->edge_reveal->ops.hide(target->edge_reveal->hotspot);
    }
}

static const reach_layout_entry *
reach_host_layout_applied_entry(const reach_host *host, reach_layout_participant participant)
{
    if (!host->has_applied_layout_plan)
    {
        return nullptr;
    }
    for (size_t index = 0; index < host->applied_layout_plan.count; ++index)
    {
        const reach_layout_entry *entry = &host->applied_layout_plan.entries[index];
        if (entry->participant == participant)
        {
            return entry;
        }
    }
    return nullptr;
}

static int32_t reach_host_layout_visibility_invalidated(const reach_host_layout_target *target)
{
    return target != nullptr && target->runtime != nullptr && target->runtime->surface != nullptr &&
           target->runtime->surface->native_visibility_invalidated;
}

static int32_t reach_host_layout_requests_desktop_raise(const reach_host *host,
                                                        const reach_layout_plan *plan)
{
    if (!REACH_PORT_PRESENT(host->desktop_host))
    {
        return 0;
    }
    for (size_t index = 0; index < plan->count; ++index)
    {
        const reach_layout_entry *entry = &plan->entries[index];
        if (!entry->visible)
        {
            continue;
        }
        const reach_host_layout_target *target = &host->layout_targets[entry->participant];
        const reach_feature_runtime *runtime = target->runtime;
        if (runtime != nullptr && runtime->frame_geometry.raise_desktop &&
            reach_host_surface_presented(runtime))
        {
            return 1;
        }
    }
    return 0;
}

static size_t reach_host_layout_collect_stack_entries(const reach_host *host,
                                                      const reach_layout_plan *plan,
                                                      reach_surface_stack_entry *entries,
                                                      int32_t raise_desktop)
{
    size_t count = 0;
    for (size_t index = 0; index < plan->count; ++index)
    {
        const reach_layout_entry *entry = &plan->entries[index];
        const reach_host_layout_target *target = &host->layout_targets[entry->participant];
        if ((entry->plane != REACH_SURFACE_PLANE_SHELL &&
             entry->plane != REACH_SURFACE_PLANE_DESKTOP) ||
            (entry->plane == REACH_SURFACE_PLANE_SHELL && !entry->visible))
        {
            continue;
        }
        if (raise_desktop && entry->plane == REACH_SURFACE_PLANE_DESKTOP &&
            target->runtime != nullptr && target->runtime->definition != nullptr &&
            (target->runtime->definition->surface.behavior_flags &
             REACH_SURFACE_BEHAVIOR_STAY_BELOW_RAISED_DESKTOP) != 0)
        {
            continue;
        }
        reach_window_id native = reach_host_layout_native_id(target);
        if (native == 0)
        {
            continue;
        }
        entries[count].window = native;
        entries[count].plane = entry->plane;
        ++count;
    }
    return count;
}

static reach_result reach_host_layout_commit_stack(reach_host *host,
                                                   const reach_surface_stack_entry *entries,
                                                   size_t count, int32_t raise_desktop)
{
    if (!REACH_PORT_PRESENT(host->surface_stack))
    {
        return REACH_OK;
    }
    const int32_t old_raise = host->desktop_stack_raise_valid && host->desktop_stack_raised;
    const int32_t state_changed = !host->desktop_stack_raise_valid || old_raise != raise_desktop;
    reach_window_id wallpaper = 0;
    reach_window_id primary_surface = 0;
    reach_window_id parking_reference = 0;
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        wallpaper = host->desktop_host.ops.wallpaper_window(host->desktop_host.host);
        primary_surface = host->desktop_host.ops.primary_surface(host->desktop_host.host);
        parking_reference = host->desktop_host.ops.parking_reference(host->desktop_host.host);
        if (state_changed && raise_desktop &&
            host->desktop_host.ops.set_raised(host->desktop_host.host, 1) != REACH_OK)
        {
            return REACH_ERROR;
        }
    }

    reach_result result =
        host->surface_stack.ops.commit(host->surface_stack.stack, entries, count, wallpaper,
                                       primary_surface, parking_reference, raise_desktop);
    if (result != REACH_OK)
    {
        if (state_changed && REACH_PORT_PRESENT(host->desktop_host))
        {
            (void)host->desktop_host.ops.set_raised(host->desktop_host.host, old_raise);
        }
        return result;
    }
    if (state_changed && !raise_desktop && REACH_PORT_PRESENT(host->desktop_host) &&
        host->desktop_host.ops.set_raised(host->desktop_host.host, 0) != REACH_OK)
    {
        return REACH_ERROR;
    }

    host->desktop_stack_raise_valid = 1;
    host->desktop_stack_raised = raise_desktop;
    return REACH_OK;
}

reach_result reach_host_apply_layout(reach_host *host, int32_t allow_desktop_raise)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_layout_plan plan = {};
    reach_layout_resolve(&host->layout_manager, &plan);
    const int32_t requested_desktop_raise = reach_host_layout_requests_desktop_raise(host, &plan);
    const int32_t applied_desktop_raise = allow_desktop_raise && requested_desktop_raise;
    const int32_t desktop_raise_changed =
        !host->desktop_stack_raise_valid || applied_desktop_raise != host->desktop_stack_raised;
    int32_t plan_changed = !host->has_applied_layout_plan ||
                           !reach_layout_plan_equal(&plan, &host->applied_layout_plan);
    int32_t visibility_invalidated = 0;
    for (size_t index = 0; index < plan.count; ++index)
    {
        visibility_invalidated |= reach_host_layout_visibility_invalidated(
            &host->layout_targets[plan.entries[index].participant]);
    }
    if (!plan_changed && !host->dirty.z_order && !visibility_invalidated && !desktop_raise_changed)
    {
        return REACH_OK;
    }

    const reach_host_layout_target *deferred_shows[REACH_LAYOUT_MAX_PARTICIPANTS];
    size_t deferred_count = 0;
    if (plan_changed || visibility_invalidated)
    {
        for (size_t index = 0; index < plan.count; ++index)
        {
            const reach_layout_entry *entry = &plan.entries[index];
            const reach_layout_entry *applied =
                reach_host_layout_applied_entry(host, entry->participant);
            reach_host_layout_target *target = &host->layout_targets[entry->participant];
            int32_t target_visibility_invalidated =
                reach_host_layout_visibility_invalidated(target);
            if (applied == nullptr || applied->visible != entry->visible ||
                target_visibility_invalidated)
            {
                if (desktop_raise_changed && applied_desktop_raise && entry->visible &&
                    entry->plane == REACH_SURFACE_PLANE_SHELL && target->runtime != nullptr &&
                    target->runtime->frame_geometry.raise_desktop &&
                    !(target->runtime->definition->surface.window_flags & REACH_WINDOW_ACTIVATE))
                {
                    deferred_shows[deferred_count++] = target;
                }
                else
                {
                    reach_host_layout_apply_visibility(target, entry->visible);
                }
                if (target_visibility_invalidated)
                {
                    target->runtime->surface->native_visibility_invalidated = 0;
                }
            }
        }
    }

    reach_surface_stack_entry stack_entries[REACH_LAYOUT_MAX_PARTICIPANTS] = {};
    size_t stack_count =
        reach_host_layout_collect_stack_entries(host, &plan, stack_entries, applied_desktop_raise);
    reach_result stack_result = REACH_OK;
    if (stack_count > 0 || desktop_raise_changed)
    {
        stack_result =
            reach_host_layout_commit_stack(host, stack_entries, stack_count, applied_desktop_raise);
    }
    if (stack_result != REACH_OK)
    {
        host->has_applied_layout_plan = 0;
        reach_log_error("Failed to commit surface z-order stack.");
        return stack_result;
    }
    for (size_t index = 0; index < deferred_count; ++index)
    {
        reach_host_layout_apply_visibility(deferred_shows[index], 1);
    }

    host->applied_layout_plan = plan;
    host->has_applied_layout_plan = 1;
    host->dirty.z_order = 0;
    return REACH_OK;
}

void reach_host_sync_desktop_stack_before_frame(reach_host *host)
{
    if (host == nullptr || !host->desktop_stack_raise_valid || !host->desktop_stack_raised)
    {
        return;
    }
    int32_t request_remains = 0;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const reach_layout_entry *entry =
            reach_host_layout_applied_entry(host, runtime->layout_participant);
        if (!runtime->frame_geometry.raise_desktop || !reach_host_surface_presented(runtime) ||
            entry == nullptr || !entry->visible || runtime->definition == nullptr ||
            runtime->definition->capsule_ops == nullptr ||
            runtime->definition->capsule_ops->surface_geometry == nullptr)
        {
            continue;
        }
        reach_feature_surface_geometry geometry = {};
        runtime->definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
        request_remains |= geometry.raise_desktop != 0;
    }
    if (request_remains)
    {
        return;
    }
    reach_surface_stack_entry stack_entries[REACH_LAYOUT_MAX_PARTICIPANTS] = {};
    const size_t stack_count = host->has_applied_layout_plan
                                   ? reach_host_layout_collect_stack_entries(
                                         host, &host->applied_layout_plan, stack_entries, 0)
                                   : 0;
    if (reach_host_layout_commit_stack(host, stack_entries, stack_count, 0) != REACH_OK)
    {
        reach_log_error("Failed to restore desktop z-order before presentation.");
        reach_host_request_update(host);
    }
}

void reach_host_stack_surfaces_among_apps(reach_host *host, int32_t restack)
{
    std::vector<reach_window_placement> placements;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        if (runtime->definition->surface.plane != REACH_SURFACE_PLANE_APPS)
        {
            continue;
        }
        const reach_layout_entry *entry =
            reach_host_layout_applied_entry(host, runtime->layout_participant);
        reach_feature_surface_geometry geometry = {};
        if (entry != nullptr && entry->visible)
        {
            runtime->definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
        }
        if (geometry.stack_window == 0 ||
            (!restack && geometry.stack_window == runtime->stack_window &&
             geometry.stack_in_front == runtime->stack_in_front))
        {
            runtime->stack_window = geometry.stack_window;
            continue;
        }
        runtime->stack_window = geometry.stack_window;
        runtime->stack_in_front = geometry.stack_in_front;
        reach_window_placement placement = {};
        placement.window = runtime->surface->window.ops.native_id(runtime->surface->window.window);
        placement.reference = geometry.stack_window;
        placement.flags = geometry.stack_in_front ? REACH_WINDOW_PLACE_STACK_FRONT
                                                  : REACH_WINDOW_PLACE_STACK_BEHIND;
        placements.push_back(placement);
    }
    reach_host_stack_input_areas(host, restack, &placements);
    if (!placements.empty())
    {
        (void)reach_app_control_stream_windows(host->app_control, placements.data(),
                                               placements.size());
    }
}

void reach_host_invalidate_surface_z_order(reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count || !host->has_applied_layout_plan)
    {
        return;
    }

    reach_layout_participant participant = host->feature_runtimes[id].layout_participant;
    const reach_layout_entry *entry = reach_host_layout_applied_entry(host, participant);
    if (entry == nullptr || !entry->visible)
    {
        return;
    }
    if (entry->plane != REACH_SURFACE_PLANE_SHELL)
    {
        return;
    }

    host->dirty.z_order = 1;
    reach_host_request_update(host);
}

void reach_host_hide_all_surfaces(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    for (reach_layout_participant participant = 0;
         participant < (reach_layout_participant)host->layout_manager.participant_count;
         ++participant)
    {
        reach_layout_set_visible(&host->layout_manager, participant, 0);
    }
    reach_host_apply_layout(host, 0);
}
