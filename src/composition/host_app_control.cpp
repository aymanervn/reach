#include "host_internal.h"

#include "reach/services/clock.h"
#include "reach/services/window_parking.h"
#include "reach/services/window_tracking.h"

static const double REACH_HOST_PENDING_UNPIN_DELAY_SECONDS = 0.5;

static reach_result reach_host_schedule_app_launch_from(reach_host *host,
                                                        const reach_app_launch_request *request,
                                                        uint32_t pin_id, const uint16_t *app_name)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    uint64_t request_id = 0;
    reach_result result =
        reach_app_control_schedule_launch(host->app_control, request, &request_id);
    if (result == REACH_OK)
    {
        if (pin_id != 0 || request->run_as_admin || (app_name != nullptr && app_name[0] != 0))
        {
            reach_host_app_launch_context context = {};
            context.request_id = request_id;
            context.pin_id = pin_id;
            reach_copy_utf16(context.app_name, REACH_APPLICATION_TEXT_CAPACITY, app_name);
            host->app_launch_contexts.push_back(context);
        }
        reach_host_request_update(host);
    }
    return result;
}

reach_result reach_host_schedule_app_launch(reach_host *host,
                                            const reach_app_launch_request *request)
{
    return reach_host_schedule_app_launch_from(host, request, 0, nullptr);
}

reach_result reach_host_schedule_reveal_path(reach_host *host, const uint16_t *path)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = reach_app_control_schedule_reveal(host->app_control, path);
    if (result == REACH_OK)
    {
        reach_host_request_update(host);
    }
    return result;
}

void reach_host_stop_app_control(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_app_control_stop(host->app_control);
    reach_window_parking_forget_pending(host->window_parking);
    host->workspace_switch_request_id = 0;
    host->pending_workspace_change = {};
    host->deferred_launch = {};
    host->app_launch_contexts.clear();
    host->pending_unpins.clear();
}

void reach_host_apply_app_launch_results(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_app_launch_completion completion = {};
    while (reach_app_control_take_launch_completion(host->app_control, &completion))
    {
        reach_host_app_launch_context context = {};
        int32_t has_context = 0;
        for (auto it = host->app_launch_contexts.begin(); it != host->app_launch_contexts.end();
             ++it)
        {
            if (it->request_id == completion.request_id)
            {
                context = *it;
                host->app_launch_contexts.erase(it);
                has_context = 1;
                break;
            }
        }
        const int32_t unpins =
            context.pin_id != 0 && completion.failure == REACH_APP_LAUNCH_FAILURE_NOT_FOUND;
        if (!has_context || completion.result == REACH_OK ||
            completion.failure == REACH_APP_LAUNCH_FAILURE_CANCELLED)
        {
            continue;
        }
        reach_feature_notification notification = {};
        notification.kind = REACH_FEATURE_NOTIFICATION_APP_LAUNCH_FAILED;
        notification.app_unpinned = unpins;
        reach_copy_utf16(notification.app_name, REACH_APPLICATION_TEXT_CAPACITY, context.app_name);
        reach_host_notify_registered_features(host, &notification);
        if (!unpins)
        {
            continue;
        }
        int32_t pending = 0;
        for (const reach_host_pending_unpin &unpin : host->pending_unpins)
        {
            if (unpin.pin_id == context.pin_id)
            {
                pending = 1;
                break;
            }
        }
        if (!pending)
        {
            host->pending_unpins.push_back(
                {context.pin_id,
                 reach_motion_now_seconds() + REACH_HOST_PENDING_UNPIN_DELAY_SECONDS});
        }
    }
}

void reach_host_tick_pending_unpins(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    for (auto it = host->pending_unpins.begin(); it != host->pending_unpins.end();)
    {
        if (reach_motion_wait_ms(it->deadline_seconds) != 0)
        {
            ++it;
            continue;
        }
        (void)reach_host_unpin_id(host, it->pin_id);
        it = host->pending_unpins.erase(it);
    }
}

int32_t reach_host_pending_unpin_due(const reach_host *host)
{
    if (host == nullptr)
    {
        return 0;
    }
    for (const reach_host_pending_unpin &unpin : host->pending_unpins)
    {
        if (reach_motion_wait_ms(unpin.deadline_seconds) == 0)
        {
            return 1;
        }
    }
    return 0;
}

uint32_t reach_host_pending_unpin_wait_ms(const reach_host *host)
{
    uint32_t wait = REACH_CLOCK_WAIT_FOREVER;
    if (host == nullptr)
    {
        return wait;
    }
    for (const reach_host_pending_unpin &unpin : host->pending_unpins)
    {
        uint32_t item_wait = reach_motion_wait_ms(unpin.deadline_seconds);
        if (item_wait < wait)
        {
            wait = item_wait;
        }
    }
    return wait;
}

reach_result reach_host_schedule_window_control(reach_host *host,
                                                reach_window_control_action action,
                                                uintptr_t window_id, uint64_t *out_request_id)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result =
        reach_app_control_schedule_window(host->app_control, action, window_id, out_request_id);
    if (result == REACH_OK)
    {
        reach_host_request_update(host);
    }
    return result;
}

reach_result reach_host_schedule_window_controls(reach_host *host,
                                                 reach_window_control_action action,
                                                 const uintptr_t *window_ids, size_t window_count,
                                                 uint64_t *out_request_id)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = reach_app_control_schedule_windows(host->app_control, action, window_ids,
                                                             window_count, out_request_id);
    if (result == REACH_OK)
    {
        reach_host_request_update(host);
    }
    return result;
}

static void reach_host_note_restack(reach_host *host, uint64_t request_id, uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = request_id;
    }
    if (request_id != 0)
    {
        reach_host_request_update(host);
    }
}

reach_result reach_host_schedule_show_desktop(reach_host *host, uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = 0;
    }
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_host_refresh_window_world(host);
    uint64_t request_id = 0;
    reach_result result = reach_window_parking_show_desktop(host->window_parking, &request_id);
    reach_host_note_restack(host, request_id, out_request_id);
    return result;
}

reach_result reach_host_schedule_toggle_desktop(reach_host *host, uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = 0;
    }
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_host_refresh_window_world(host);
    uint64_t request_id = 0;
    reach_result result = reach_window_parking_toggle_desktop(host->window_parking, &request_id);
    reach_host_note_restack(host, request_id, out_request_id);
    return result;
}

void reach_host_park_window(reach_host *host, uintptr_t window)
{
    if (host == nullptr)
    {
        return;
    }
    uint64_t request_id = 0;
    (void)reach_window_parking_park_window(host->window_parking, window, &request_id);
    reach_host_note_restack(host, request_id, nullptr);
}

void reach_host_restack_active_workspace(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    uint64_t request_id = 0;
    (void)reach_window_parking_restack_active_workspace(host->window_parking, &request_id);
    reach_host_note_restack(host, request_id, nullptr);
}

void reach_host_workspace_changed(reach_host *host)
{
    reach_host_invalidate_bar_coverage(host);
    reach_host_notify_windows_changed(host);
    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_OPEN_WINDOWS);
    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_FOREGROUND);
    reach_host_request_update(host);
}

static reach_workspace_id reach_host_workspace_destination(const reach_host *host)
{
    return host->pending_workspace_change.active
               ? host->pending_workspace_change.target
               : reach_window_tracking_active_workspace(host->window_tracking);
}

static reach_feature_workspace_cover
reach_host_cover_workspace_change(reach_host *host, const reach_feature_workspace_change *change,
                                  reach_feature_runtime **ready)
{
    if (reach_host_game_mode_enabled(host))
    {
        return REACH_FEATURE_WORKSPACE_UNCOVERED;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const reach_feature_control_ops *control =
            runtime->definition != nullptr ? runtime->definition->control_ops : nullptr;
        if (control == nullptr || control->cover_workspace_change == nullptr ||
            runtime->capsule == nullptr)
        {
            continue;
        }
        reach_feature_tick_result tick = {};
        reach_feature_workspace_cover cover =
            control->cover_workspace_change(runtime->capsule, change, &tick);
        reach_host_apply_feature_tick_result(host, runtime, &tick);
        if (cover == REACH_FEATURE_WORKSPACE_COVER_PENDING)
        {
            host->pending_workspace_change = {
                1, 0, change->target, runtime, change->focus_window, change->restore_focus_window};
            if (host->workspace_switch_request_id != 0)
                reach_host_arm_close_handoff_request(host, runtime,
                                                     host->workspace_switch_request_id, 0);
        }
        else if (ready != nullptr && tick.workspace_change_ready)
        {
            *ready = runtime;
        }
        if (cover != REACH_FEATURE_WORKSPACE_UNCOVERED)
        {
            return cover;
        }
    }
    return REACH_FEATURE_WORKSPACE_UNCOVERED;
}

static reach_result
reach_host_apply_workspace_switch(reach_host *host, reach_workspace_id target_workspace,
                                  uintptr_t focus_window, int32_t restore_focus_window,
                                  reach_feature_runtime *cover, uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = 0;
    }
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (reach_window_tracking_workspace_index(host->window_tracking, target_workspace) == SIZE_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (cover != nullptr && focus_window == 0 &&
        target_workspace == reach_window_tracking_active_workspace(host->window_tracking))
    {
        reach_host_apply_foreground_change(host);
        return REACH_OK;
    }

    reach_host_refresh_window_world(host);

    uint64_t request_id = 0;
    reach_result result = reach_window_parking_switch_workspace(
        host->window_parking, target_workspace, focus_window, restore_focus_window, &request_id);
    if (result == REACH_OK && request_id != 0)
        host->workspace_switch_request_id = request_id;
    reach_host_note_restack(host, request_id, out_request_id);
    reach_host_workspace_changed(host);
    if (result == REACH_OK && cover != nullptr && reach_host_surface_presented(cover))
    {
        reach_host_arm_close_handoff_request(host, cover, request_id, 0);
    }
    return result;
}

reach_result reach_host_switch_workspace(reach_host *host, reach_workspace_id target_workspace,
                                         uintptr_t focus_window, int32_t restore_focus_window,
                                         uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = 0;
    }
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_feature_runtime *cover = nullptr;
    const size_t active = reach_window_tracking_workspace_index(
        host->window_tracking, reach_host_workspace_destination(host));
    const size_t target =
        reach_window_tracking_workspace_index(host->window_tracking, target_workspace);
    if (host->pending_workspace_change.active &&
        target_workspace == host->pending_workspace_change.target)
    {
        host->pending_workspace_change.focus_window = focus_window;
        host->pending_workspace_change.restore_focus_window = restore_focus_window;
        return REACH_OK;
    }
    if (active != SIZE_MAX && target != SIZE_MAX && active != target)
    {
        reach_feature_workspace_change change = {};
        change.target = target_workspace;
        change.direction = target > active ? 1 : -1;
        change.focus_window = focus_window;
        change.restore_focus_window = restore_focus_window;
        if (reach_host_cover_workspace_change(host, &change, &cover) ==
            REACH_FEATURE_WORKSPACE_COVER_PENDING)
        {
            reach_host_request_update(host);
            return REACH_OK;
        }
    }
    if (host->workspace_switch_request_id != 0)
    {
        host->pending_workspace_change = {
            1, 1, target_workspace, cover, focus_window, restore_focus_window};
        reach_host_request_update(host);
        return REACH_OK;
    }
    host->pending_workspace_change = {};
    return reach_host_apply_workspace_switch(host, target_workspace, focus_window,
                                             restore_focus_window, cover, out_request_id);
}

void reach_host_apply_pending_workspace_change(reach_host *host)
{
    if (host == nullptr || !host->pending_workspace_change.active ||
        host->workspace_switch_request_id != 0 ||
        (!host->pending_workspace_change.ready && !reach_host_game_mode_enabled(host) &&
         reach_host_surface_presented(host->pending_workspace_change.cover)))
    {
        return;
    }
    const reach_host_pending_workspace_change change = host->pending_workspace_change;
    host->pending_workspace_change = {};
    (void)reach_host_apply_workspace_switch(host, change.target, change.focus_window,
                                            change.restore_focus_window,
                                            change.ready ? change.cover : nullptr, nullptr);
}

reach_result reach_host_step_workspace(reach_host *host, int32_t delta)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    size_t count = reach_window_tracking_workspace_count(host->window_tracking);
    reach_workspace_id active = reach_host_workspace_destination(host);
    size_t index = reach_window_tracking_workspace_index(host->window_tracking, active);
    if (index == SIZE_MAX)
    {
        return REACH_ERROR;
    }
    long long target = (long long)index + (long long)delta;
    if (target < 0)
    {
        target = 0;
    }
    if (target > (long long)count - 1)
    {
        target = (long long)count - 1;
    }
    if ((size_t)target == index)
    {
        reach_feature_workspace_change change = {};
        change.target = reach_window_tracking_workspace_at(host->window_tracking, index);
        change.direction = delta > 0 ? 1 : -1;
        change.edge = 1;
        (void)reach_host_cover_workspace_change(host, &change, nullptr);
        reach_host_request_update(host);
        return REACH_OK;
    }
    return reach_host_switch_workspace(
        host, reach_window_tracking_workspace_at(host->window_tracking, (size_t)target), 0, 0,
        nullptr);
}

reach_result reach_host_activate_window(reach_host *host, uintptr_t window_id,
                                        uint64_t *out_request_id)
{
    if (out_request_id != nullptr)
    {
        *out_request_id = 0;
    }
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (window_id == 0)
    {
        return REACH_OK;
    }

    reach_host_refresh_window_world(host);
    const reach_window_snapshot *target_snapshot =
        reach_window_tracking_window_by_id(host->window_tracking, window_id);
    reach_workspace_id active = reach_window_tracking_active_workspace(host->window_tracking);
    reach_workspace_id target =
        reach_window_tracking_window_workspace(host->window_tracking, window_id);
    if (target != active && !(target_snapshot != nullptr && target_snapshot->topmost &&
                              !target_snapshot->fullscreen_game))
    {
        return reach_host_switch_workspace(host, target, window_id, 1, out_request_id);
    }

    uintptr_t foreground_id = reach_window_tracking_foreground(host->window_tracking);
    const reach_window_snapshot *foreground =
        foreground_id != 0
            ? reach_window_tracking_window_by_id(host->window_tracking, foreground_id)
            : nullptr;
    if (foreground != nullptr && foreground->id != window_id &&
        reach_window_tracking_window_workspace(host->window_tracking, foreground->id) == active &&
        foreground->visible && !foreground->minimized && !foreground->behind_desktop &&
        foreground->fullscreen_game != 0)
    {
        uint64_t request_id = 0;
        reach_result result = reach_window_parking_replace_window(
            host->window_parking, foreground->id, window_id, &request_id);
        reach_host_note_restack(host, request_id, out_request_id);
        return result;
    }

    return reach_host_schedule_window_control(host, REACH_WINDOW_CONTROL_ACTIVATE, window_id,
                                              out_request_id);
}

static void reach_host_complete_close_handoff(reach_host *host, uint64_t request_id,
                                              reach_result result)
{
    if (request_id == 0)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_surface_runtime *surface = host->feature_runtimes[index].surface;
        if (surface == nullptr || !surface->close_handoff_pending ||
            surface->close_handoff_request_id != request_id)
        {
            continue;
        }
        surface->close_handoff_completed = 1;
        surface->close_handoff_result = result;
    }
}

static void reach_host_clear_close_handoff(reach_host *host, reach_feature_runtime *runtime)
{
    runtime->surface->close_handoff_pending = 0;
    runtime->surface->close_handoff_request_id = 0;
    runtime->surface->close_handoff_completed = 0;
    runtime->surface->close_handoff_window = 0;
    if (runtime->definition != nullptr && runtime->definition->capsule_ops != nullptr &&
        runtime->definition->capsule_ops->set_close_handoff_pending != nullptr)
    {
        reach_feature_tick_result tick = {};
        runtime->definition->capsule_ops->set_close_handoff_pending(runtime->capsule, 0, &tick);
        reach_host_apply_feature_tick_result(host, runtime, &tick);
    }
}

void reach_host_arm_close_handoff_request(reach_host *host, reach_feature_runtime *runtime,
                                          uint64_t request_id, reach_window_id window)
{
    if (host == nullptr || runtime == nullptr || runtime->surface == nullptr || request_id == 0)
    {
        return;
    }
    runtime->surface->close_handoff_request_id = request_id;
    runtime->surface->close_handoff_pending = 1;
    runtime->surface->close_handoff_completed = 0;
    runtime->surface->close_handoff_result = REACH_OK;
    runtime->surface->close_handoff_window = window;
    if (runtime->definition != nullptr && runtime->definition->capsule_ops != nullptr &&
        runtime->definition->capsule_ops->set_close_handoff_pending != nullptr)
    {
        reach_feature_tick_result tick = {};
        runtime->definition->capsule_ops->set_close_handoff_pending(runtime->capsule, 1, &tick);
        reach_host_apply_feature_tick_result(host, runtime, &tick);
    }
}

void reach_host_settle_close_handoffs(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        if (runtime->surface == nullptr || !runtime->surface->close_handoff_pending)
        {
            continue;
        }
        const reach_surface_runtime *surface = runtime->surface;
        int32_t target_offscreen = surface->close_handoff_window != 0 &&
                                   reach_window_tracking_window_is_offscreen(
                                       host->window_tracking, surface->close_handoff_window);
        if (!reach_close_handoff_ready(surface->close_handoff_completed,
                                       surface->close_handoff_result, target_offscreen))
        {
            continue;
        }
        reach_host_clear_close_handoff(host, runtime);
    }
}

void reach_host_cancel_close_handoff(reach_host *host, reach_feature_runtime *runtime)
{
    if (host == nullptr || runtime == nullptr || runtime->surface == nullptr ||
        !runtime->surface->close_handoff_pending)
    {
        return;
    }
    runtime->preferred_front_source = 0;
    reach_host_clear_close_handoff(host, runtime);
}

void reach_host_apply_window_control_result(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_window_control_completion completion = {};
    while (reach_app_control_take_window_completion(host->app_control, &completion))
    {
        int32_t layout_request = reach_window_layout_complete(host->window_layout, &completion);
        if (completion.action == REACH_WINDOW_CONTROL_MEASURE)
        {
            reach_host_request_update(host);
            continue;
        }
        host->dirty.z_order = 1;
        if (!layout_request && completion.action == REACH_WINDOW_CONTROL_RESTACK)
        {
            reach_window_parking_complete_one(host->window_parking);
        }
        if (host->window_manipulation.programmatic.active &&
            !reach_window_layout_placing(host->window_layout,
                                         host->window_manipulation.programmatic.window))
        {
            reach_host_end_programmatic_window_manipulation(host);
        }
        reach_host_complete_close_handoff(host, completion.request_id, completion.result);
        reach_host_refresh_window_world(host);
        if (completion.action == REACH_WINDOW_CONTROL_RESTACK &&
            host->workspace_switch_request_id != 0 &&
            host->workspace_switch_request_id == completion.request_id)
        {
            host->workspace_switch_request_id = 0;
        }
        if (!host->pending_workspace_change.active && host->workspace_switch_request_id == 0)
            reach_host_apply_foreground_change(host);

        if (completion.result == REACH_OK)
        {
            reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_ACTIVATION_COMPLETED);
        }
    }
}

reach_result reach_host_defer_launch_until_surface_closed(reach_host *host, reach_surface_id source,
                                                          const reach_app_launch_request *request,
                                                          uint32_t pin_id, const uint16_t *app_name)
{
    if (host == nullptr || request == nullptr ||
        (request->path[0] == 0 && request->app_user_model_id[0] == 0) ||
        source >= host->surface_count)
    {
        return REACH_INVALID_ARGUMENT;
    }

    host->deferred_launch.request = *request;
    host->deferred_launch.surface = source;
    host->deferred_launch.pin_id = pin_id;
    reach_copy_utf16(host->deferred_launch.app_name, REACH_APPLICATION_TEXT_CAPACITY, app_name);
    host->deferred_launch.active = 1;
    if (REACH_PORT_PRESENT(host->app_launcher))
    {
        (void)host->app_launcher.ops.allow_foreground(host->app_launcher.launcher);
    }
    reach_host_close_registered_surface(host, source, REACH_SURFACE_CLOSE_SUPERSEDED);
    reach_host_request_update(host);
    return REACH_OK;
}

void reach_host_process_deferred_launch(reach_host *host)
{
    if (host == nullptr || !host->deferred_launch.active)
    {
        return;
    }
    const reach_feature_runtime *source = &host->feature_runtimes[host->deferred_launch.surface];
    if (reach_host_surface_is_open(source) || source->presentation_visible)
    {
        return;
    }

    if (REACH_PORT_PRESENT(host->app_launcher))
    {
        (void)host->app_launcher.ops.allow_foreground(host->app_launcher.launcher);
    }
    reach_host_deferred_launch deferred = host->deferred_launch;
    host->deferred_launch = {};
    (void)reach_host_schedule_app_launch_from(host, &deferred.request, deferred.pin_id,
                                              deferred.app_name);
}

reach_result reach_host_pin_feature_target(reach_host *host, const reach_feature_target *target,
                                           uintptr_t window_id, size_t insert_index)
{
    if (host == nullptr || target == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_pinned_app_model app = {};
    const reach_window_snapshot *window =
        window_id != 0 ? reach_window_tracking_window_by_id(host->window_tracking, window_id)
                       : nullptr;
    if (window != nullptr && window->pinning_prevented)
        return REACH_ERROR;
    if (window != nullptr && REACH_PORT_PRESENT(host->application_resolver))
    {
        reach_application_observation observation = {};
        observation.process_id = window->process_id;
        observation.relaunch = window->relaunch;
        const uint16_t *runtime_path =
            reach_application_identity_primary_runtime_path(&window->identity);
        (void)reach_copy_utf16(observation.runtime_path, REACH_APPLICATION_TEXT_CAPACITY,
                               runtime_path);
        (void)reach_copy_utf16(observation.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                               window->identity.app_user_model_id);
        (void)reach_copy_utf16(observation.icon_ref, REACH_APPLICATION_TEXT_CAPACITY,
                               window->icon_ref);
        if (host->application_resolver.ops.resolve(host->application_resolver.resolver,
                                                   &observation, &app.application) == REACH_OK)
        {
            return reach_host_pin_app(host, &app, insert_index);
        }
    }
    app = {};
    if (target->path != nullptr)
    {
        app.application.launch.kind = target->launch_kind != REACH_APPLICATION_LAUNCH_NONE
                                          ? target->launch_kind
                                          : REACH_APPLICATION_LAUNCH_EXECUTABLE;
        (void)reach_copy_utf16(app.application.launch.path, 260, target->path);
        (void)reach_application_identity_add_runtime_path(&app.application.identity, target->path);
    }
    if (target->icon_ref != nullptr)
    {
        (void)reach_copy_utf16(app.application.icon_ref, 260, target->icon_ref);
    }
    if (target->app_user_model_id != nullptr)
    {
        (void)reach_copy_utf16(app.application.identity.app_user_model_id, 260,
                               target->app_user_model_id);
    }
    return app.application.launch.path[0] != 0 ? reach_host_pin_app(host, &app, insert_index)
                                               : REACH_ERROR;
}

reach_result reach_host_open_feature_target(reach_host *host, reach_surface_id source,
                                            const reach_feature_target *target, uint32_t flags,
                                            uint32_t pin_id)
{
    if (host == nullptr || target == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const int32_t defer = (flags & REACH_FEATURE_ACTION_FLAG_DEFER_UNTIL_CLOSED) != 0;
    const int32_t new_instance = (flags & REACH_FEATURE_ACTION_FLAG_NEW_INSTANCE) != 0;
    const int32_t run_as_admin = (flags & REACH_FEATURE_ACTION_FLAG_RUN_AS_ADMIN) != 0;

    switch (target->kind)
    {
    case REACH_FEATURE_TARGET_APP:
        return (target->path != nullptr && target->path[0] != 0) ||
                       (target->app_user_model_id != nullptr && target->app_user_model_id[0] != 0)
                   ? reach_host_open_app(host, target->path, target->arguments,
                                         target->app_user_model_id, target->launch_kind,
                                         new_instance, run_as_admin, source, defer, pin_id,
                                         target->display_name)
                   : REACH_OK;

    case REACH_FEATURE_TARGET_PATH:
        return target->path != nullptr && target->path[0] != 0
                   ? reach_host_launch_app(host, target->path, target->arguments, nullptr,
                                           REACH_APPLICATION_LAUNCH_NONE, new_instance,
                                           run_as_admin, source, defer, pin_id,
                                           target->display_name)
                   : REACH_OK;

    case REACH_FEATURE_TARGET_TERMINAL_COMMAND:
        return reach_host_schedule_terminal_command(host, target->path);

    case REACH_FEATURE_TARGET_LOCATION:
        return reach_app_control_schedule_open_location(
            host->app_control, REACH_APP_CONTROL_LOCATION_PATH, target->path);

    case REACH_FEATURE_TARGET_SHELL_LOCATION:
        return reach_app_control_schedule_open_location(
            host->app_control, REACH_APP_CONTROL_LOCATION_SHELL, target->path);

    case REACH_FEATURE_TARGET_RECYCLE_BIN:
        return reach_app_control_schedule_open_location(
            host->app_control, REACH_APP_CONTROL_LOCATION_RECYCLE_BIN, nullptr);

    case REACH_FEATURE_TARGET_DEFAULT_LOCATION:
        return reach_app_control_schedule_open_location(
            host->app_control, REACH_APP_CONTROL_LOCATION_DEFAULT, nullptr);

    case REACH_FEATURE_TARGET_NONE:
    default:
        return REACH_OK;
    }
}

static uintptr_t reach_host_find_open_app_window(reach_host *host, const uint16_t *path,
                                                 const uint16_t *arguments,
                                                 const uint16_t *app_user_model_id,
                                                 reach_application_launch_kind kind,
                                                 uint32_t pin_id)
{
    reach_application app = {};
    if (pin_id)
    {
        for (size_t index = 0; index < host->pinned_app_count; ++index)
        {
            if (host->pinned_apps[index].id == pin_id)
            {
                app = host->pinned_apps[index].application;
                break;
            }
        }
    }
    if (!app.launch.path[0] && path)
    {
        app.launch.kind = kind;
        reach_copy_utf16(app.launch.path, REACH_APPLICATION_TEXT_CAPACITY, path);
        if (arguments)
            reach_copy_utf16(app.launch.arguments, REACH_APPLICATION_TEXT_CAPACITY, arguments);
    }
    if (path &&
        (kind == REACH_APPLICATION_LAUNCH_EXECUTABLE || kind == REACH_APPLICATION_LAUNCH_NONE))
        reach_application_identity_add_runtime_path(&app.identity, path);
    if (app_user_model_id && app_user_model_id[0])
        reach_copy_utf16(app.identity.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                         app_user_model_id);
    if (REACH_PORT_PRESENT(host->window_manager))
        reach_host_refresh_window_world(host);
    return reach_window_tracking_find_app_window(host->window_tracking, &app);
}

static void reach_host_refresh_window_manager(reach_host *host)
{
    reach_host_refresh_window_world(host);
}

int32_t reach_host_window_toggle_minimizes(reach_host *host, uintptr_t window_id)
{
    reach_host_refresh_window_manager(host);
    return reach_window_tracking_window_is_foreground(host->window_tracking, window_id) &&
           !reach_window_tracking_window_is_offscreen(host->window_tracking, window_id);
}

reach_result reach_host_focus_window(reach_host *host, uintptr_t window_id,
                                     int32_t minimize_if_foreground)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (window_id == 0)
    {
        return REACH_OK;
    }

    int32_t minimize = 0;
    if (minimize_if_foreground)
    {
        minimize = reach_host_window_toggle_minimizes(host, window_id);
    }
    else
    {
        reach_host_refresh_window_manager(host);
    }

    reach_result result = REACH_OK;
    if (minimize)
    {
        result = reach_host_schedule_window_control(host, REACH_WINDOW_CONTROL_MINIMIZE, window_id,
                                                    nullptr);
    }
    else
    {
        result = reach_host_activate_window(host, window_id, nullptr);
    }

    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED);
    return result;
}

reach_result reach_host_launch_app(reach_host *host, const uint16_t *path,
                                   const uint16_t *arguments, const uint16_t *app_user_model_id,
                                   reach_application_launch_kind launch_kind,
                                   int32_t force_new_instance, int32_t run_as_admin,
                                   reach_surface_id source, int32_t defer_until_closed,
                                   uint32_t pin_id, const uint16_t *app_name)
{
    if (host == nullptr || ((path == nullptr || path[0] == 0) &&
                            (app_user_model_id == nullptr || app_user_model_id[0] == 0)))
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_app_launch_request request = {};
    if (path != nullptr)
    {
        reach_copy_utf16(request.path, 260, path);
    }

    if (arguments != nullptr)
    {
        reach_copy_utf16(request.arguments, 260, arguments);
    }

    if (app_user_model_id != nullptr)
    {
        reach_copy_utf16(request.app_user_model_id, 260, app_user_model_id);
    }

    request.launch_kind = launch_kind;
    request.force_new_instance = force_new_instance ? 1 : 0;
    request.run_as_admin = run_as_admin ? 1 : 0;

    return defer_until_closed
               ? reach_host_defer_launch_until_surface_closed(host, source, &request, pin_id,
                                                              app_name)
               : reach_host_schedule_app_launch_from(host, &request, pin_id, app_name);
}

reach_result reach_host_open_app(reach_host *host, const uint16_t *path, const uint16_t *arguments,
                                 const uint16_t *app_user_model_id,
                                 reach_application_launch_kind launch_kind,
                                 int32_t force_new_instance, int32_t run_as_admin,
                                 reach_surface_id source, int32_t defer_until_closed,
                                 uint32_t pin_id, const uint16_t *app_name)
{
    if (host == nullptr || ((path == nullptr || path[0] == 0) &&
                            (app_user_model_id == nullptr || app_user_model_id[0] == 0)))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (!force_new_instance)
    {
        uintptr_t window = reach_host_find_open_app_window(host, path, arguments, app_user_model_id,
                                                           launch_kind, pin_id);
        if (window != 0)
        {
            return reach_host_focus_window(host, window, 0);
        }
    }

    return reach_host_launch_app(host, path, arguments, app_user_model_id, launch_kind,
                                 force_new_instance, run_as_admin, source, defer_until_closed,
                                 pin_id, app_name);
}

reach_result reach_host_schedule_open_terminal(reach_host *host)
{
    return reach_host_schedule_terminal_command(host, (const uint16_t *)u"");
}

reach_result reach_host_schedule_terminal_command(reach_host *host, const uint16_t *command)
{
    if (host == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_terminal_launch_request request = {};
    reach_copy_utf16(request.command, REACH_TERMINAL_COMMAND_CAPACITY, command);
    reach_result result = reach_app_control_schedule_terminal_launch(host->app_control, &request);
    if (result == REACH_OK)
    {
        reach_host_request_update(host);
    }
    return result;
}
