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

void reach_host_apply_layout(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_layout_plan plan = {};
    reach_layout_resolve(&host->layout_manager, &plan);
    int32_t plan_changed = !host->has_applied_layout_plan ||
                           !reach_layout_plan_equal(&plan, &host->applied_layout_plan);
    int32_t visibility_invalidated = 0;
    for (size_t index = 0; index < plan.count; ++index)
    {
        visibility_invalidated |= reach_host_layout_visibility_invalidated(
            &host->layout_targets[plan.entries[index].participant]);
    }
    if (!plan_changed && !host->dirty.z_order && !visibility_invalidated)
    {
        return;
    }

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
                reach_host_layout_apply_visibility(target, entry->visible);
                if (target_visibility_invalidated)
                {
                    target->runtime->surface->native_visibility_invalidated = 0;
                }
            }
        }
    }

    reach_surface_stack_entry stack_entries[REACH_LAYOUT_MAX_PARTICIPANTS] = {};
    size_t stack_count = 0;
    for (size_t index = 0; index < plan.count; ++index)
    {
        const reach_layout_entry *entry = &plan.entries[index];
        const reach_host_layout_target *target = &host->layout_targets[entry->participant];

        if ((entry->plane != REACH_SURFACE_PLANE_SHELL &&
             entry->plane != REACH_SURFACE_PLANE_DESKTOP) ||
            !entry->visible)
        {
            continue;
        }

        reach_window_id native = reach_host_layout_native_id(target);
        if (native == 0)
        {
            continue;
        }

        stack_entries[stack_count].window = native;
        stack_entries[stack_count].plane = entry->plane;
        ++stack_count;
    }

    if (stack_count > 0 && REACH_PORT_PRESENT(host->surface_stack) &&
        host->surface_stack.ops.commit(host->surface_stack.stack, stack_entries, stack_count) !=
            REACH_OK)
    {
        reach_log_error("Failed to commit surface z-order stack.");
    }

    host->applied_layout_plan = plan;
    host->has_applied_layout_plan = 1;
    host->dirty.z_order = 0;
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
    reach_host_apply_layout(host);
}
