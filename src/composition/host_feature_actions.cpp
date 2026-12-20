#include "host_internal.h"

static void reach_host_close_surface(reach_host *host, const reach_feature_runtime *desc)
{
    reach_host_close_registered_surface(host, desc->definition->id, REACH_SURFACE_CLOSE_SUPERSEDED);
}

static void reach_host_arm_close_handoff(reach_host *host, reach_feature_runtime *desc,
                                         const reach_capsule_action *action, uint64_t request_id)
{
    if ((action->flags & REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF) == 0 || request_id == 0 ||
        desc->surface == nullptr)
    {
        return;
    }
    desc->surface->close_handoff_request_id = request_id;
    desc->surface->close_handoff_pending = 1;
    desc->surface->close_handoff_completed = 0;
    desc->surface->close_handoff_result = REACH_OK;
    desc->surface->close_handoff_window = 0;
    if (action->kind == REACH_FEATURE_ACTION_ACTIVATE_WINDOW && action->window != 0)
    {
        desc->surface->close_handoff_window = action->window;
        desc->preferred_front_source = action->window;
    }
    if (desc->definition != nullptr && desc->definition->capsule_ops != nullptr &&
        desc->definition->capsule_ops->set_close_handoff_pending != nullptr)
    {
        reach_feature_tick_result tick = {};
        desc->definition->capsule_ops->set_close_handoff_pending(desc->capsule, 1, &tick);
        reach_host_apply_feature_tick_result(host, desc, &tick);
    }
}

static reach_window_id reach_host_feature_workerw(reach_host *host)
{
    return host != nullptr && host->desktop_host.ops.wallpaper_window != nullptr
               ? host->desktop_host.ops.wallpaper_window(host->desktop_host.host)
               : 0;
}

static void reach_host_feature_reverse_windows(uintptr_t *windows, size_t count)
{
    for (size_t index = 0; index < count / 2; ++index)
    {
        uintptr_t temporary = windows[index];
        windows[index] = windows[count - 1 - index];
        windows[count - 1 - index] = temporary;
    }
}

static reach_result reach_host_feature_park_window(reach_host *host, uintptr_t window)
{
    if (host == nullptr || window == 0)
    {
        return REACH_OK;
    }
    reach_window_id reference = reach_host_feature_workerw(host);
    if (reference == 0)
    {
        return REACH_ERROR;
    }
    uintptr_t windows[1] = {window};
    reach_window_restack_request request = {};
    request.lower_reference = reference;
    request.lower_windows = windows;
    request.lower_count = 1;
    return reach_host_schedule_restack(host, &request, nullptr);
}

static void reach_host_feature_restack_active_workspace(reach_host *host)
{
    if (host == nullptr || host->window_tracking == nullptr)
    {
        return;
    }
    reach_workspace_id active = reach_window_tracking_active_workspace(host->window_tracking);
    uintptr_t lower[REACH_MAX_OPEN_WINDOWS] = {};
    size_t lower_count = reach_window_tracking_collect_parkable_outside(
        host->window_tracking, active, lower, REACH_MAX_OPEN_WINDOWS);
    reach_host_feature_reverse_windows(lower, lower_count);
    uintptr_t raise[REACH_MAX_OPEN_WINDOWS] = {};
    size_t raise_count = reach_window_tracking_collect_restorable_in(host->window_tracking, active,
                                                                     raise, REACH_MAX_OPEN_WINDOWS);
    reach_host_feature_reverse_windows(raise, raise_count);
    if (lower_count + raise_count == 0)
    {
        return;
    }
    reach_window_restack_request request = {};
    request.lower_reference = reach_host_feature_workerw(host);
    request.lower_windows = lower_count > 0 ? lower : nullptr;
    request.lower_count = lower_count;
    request.raise_windows = raise_count > 0 ? raise : nullptr;
    request.raise_count = raise_count;
    if (lower_count > 0 && request.lower_reference == 0)
    {
        return;
    }
    (void)reach_host_schedule_restack(host, &request, nullptr);
}

static void reach_host_feature_workspace_changed(reach_host *host)
{
    reach_host_invalidate_bar_coverage(host);
    reach_host_notify_windows_changed(host);
    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_OPEN_WINDOWS);
    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_FOREGROUND);
    reach_host_request_update(host);
}

static void reach_host_feature_clear_window_foreground(reach_host *host, uintptr_t window)
{
    if (host == nullptr || host->window_tracking == nullptr || window == 0)
    {
        return;
    }
    if (reach_window_tracking_foreground(host->window_tracking) == window)
    {
        reach_host_note_foreground_window(host, 0);
    }
    if (reach_window_tracking_current_foreground(host->window_tracking) == window)
    {
        reach_window_tracking_note_current_foreground(host->window_tracking, 0);
    }
}

static reach_feature_runtime *reach_host_open_close_handoff_surface(reach_host *host)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const reach_feature_capsule_ops *ops = runtime->definition->capsule_ops;
        if (runtime->surface != nullptr && ops != nullptr &&
            ops->set_close_handoff_pending != nullptr && ops->is_open != nullptr &&
            ops->is_open(runtime->capsule))
        {
            return runtime;
        }
    }
    return nullptr;
}

reach_result reach_host_apply_feature_action(reach_host *host, reach_feature_runtime *desc,
                                             const reach_capsule_action *action)
{
    if (host == nullptr || desc == nullptr || action == nullptr)
    {
        return REACH_OK;
    }

    if ((action->flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) != 0)
    {
        reach_host_close_surface(host, desc);
    }

    switch (action->kind)
    {
    case REACH_FEATURE_ACTION_CLOSE_SELF:
        reach_host_close_surface(host, desc);
        return REACH_OK;

    case REACH_FEATURE_ACTION_TAKE_KEYBOARD_FOCUS:
        reach_host_take_keyboard_focus(host, desc);
        return REACH_OK;

    case REACH_FEATURE_ACTION_COMMIT_CONFIG:
        return desc->definition->commit_config != nullptr
                   ? desc->definition->commit_config(desc->capsule)
                   : REACH_NOT_IMPLEMENTED;

    case REACH_FEATURE_ACTION_MOVE_PIN:
        return reach_host_move_pin(host, (uint32_t)action->id, action->index);

    case REACH_FEATURE_ACTION_FOCUS_WINDOW:
        reach_host_close_surface(host, desc);
        return reach_host_focus_window(host, action->window, 0);

    case REACH_FEATURE_ACTION_TOGGLE_WINDOW_FOCUS:
    {
        reach_feature_runtime *handoff = reach_host_open_close_handoff_surface(host);
        if (handoff != nullptr && action->window != 0 &&
            !reach_host_window_toggle_minimizes(host, action->window))
        {
            reach_capsule_action activate = {};
            activate.kind = REACH_FEATURE_ACTION_ACTIVATE_WINDOW;
            activate.flags = REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF;
            activate.window = action->window;
            reach_result activate_result =
                reach_host_apply_feature_action(host, handoff, &activate);
            if (activate_result == REACH_OK)
                reach_host_close_transient_surfaces(host, 0);
            reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED);
            return activate_result;
        }
        reach_result focus_result = reach_host_focus_window(host, action->window, 1);
        if (focus_result == REACH_OK)
            reach_host_close_transient_surfaces(host, 0);
        return focus_result;
    }

    case REACH_FEATURE_ACTION_ACTIVATE_WINDOW:
    {
        uint64_t request_id = 0;
        reach_result activate_result = REACH_OK;
        if (action->window != 0)
        {
            activate_result = reach_host_activate_window(host, action->window, &request_id);
        }
        if (activate_result == REACH_OK)
        {
            reach_host_arm_close_handoff(host, desc, action, request_id);
        }
        if ((action->flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) == 0)
        {
            reach_host_close_surface(host, desc);
        }
        return activate_result;
    }

    case REACH_FEATURE_ACTION_CLOSE_WINDOW:
        return action->window != 0 ? reach_host_close_window(host, action->window) : REACH_OK;

    case REACH_FEATURE_ACTION_CLOSE_WINDOWS:
        return action->windows != nullptr && action->window_count > 0
                   ? reach_host_schedule_window_controls(host, REACH_WINDOW_CONTROL_CLOSE,
                                                         action->windows, action->window_count,
                                                         nullptr)
                   : REACH_OK;

    case REACH_FEATURE_ACTION_PIN_APP:
        return reach_host_pin_feature_target(
            host, &action->target, action->window,
            (action->flags & REACH_FEATURE_ACTION_FLAG_PIN_AT_INDEX) != 0 ? action->index
                                                                          : SIZE_MAX);

    case REACH_FEATURE_ACTION_UNPIN_APP:
        return action->id != 0 ? reach_host_unpin_id(host, (uint32_t)action->id) : REACH_ERROR;

    case REACH_FEATURE_ACTION_MINIMIZE_ALL_WINDOWS:
    {
        uint64_t request_id = 0;
        reach_result show_result = reach_host_schedule_show_desktop(host, &request_id);
        if (show_result == REACH_OK)
        {
            reach_host_arm_close_handoff(host, desc, action, request_id);
        }
        if ((action->flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) == 0)
        {
            reach_host_close_surface(host, desc);
        }
        return show_result;
    }

    case REACH_FEATURE_ACTION_SWITCH_WORKSPACE:
    {
        reach_workspace_id target = static_cast<reach_workspace_id>(action->id);
        if (host->window_tracking == nullptr ||
            reach_window_tracking_workspace_index(host->window_tracking, target) == SIZE_MAX ||
            reach_window_tracking_active_workspace(host->window_tracking) == target)
        {
            return REACH_OK;
        }
        return reach_host_switch_workspace(host, target, 0, 0, nullptr);
    }

    case REACH_FEATURE_ACTION_CREATE_WORKSPACE:
    {
        if (host->window_tracking == nullptr)
        {
            return REACH_OK;
        }
        reach_workspace_id created = REACH_WORKSPACE_INVALID;
        if (reach_window_tracking_create_workspace(host->window_tracking, &created) != REACH_OK)
        {
            return REACH_OK;
        }
        if (action->window != 0)
        {
            reach_workspace_id active =
                reach_window_tracking_active_workspace(host->window_tracking);
            reach_workspace_id previous =
                reach_window_tracking_window_workspace(host->window_tracking, action->window);
            if (reach_window_tracking_move_window_to_workspace(
                    host->window_tracking, action->window, created) == REACH_OK &&
                previous == active)
            {
                reach_host_feature_clear_window_foreground(host, action->window);
                (void)reach_host_feature_park_window(host, action->window);
            }
        }
        reach_host_feature_workspace_changed(host);
        return REACH_OK;
    }

    case REACH_FEATURE_ACTION_REMOVE_WORKSPACE:
    {
        if (host->window_tracking == nullptr)
        {
            return REACH_OK;
        }
        reach_workspace_id target = static_cast<reach_workspace_id>(action->id);
        if (reach_window_tracking_workspace_count(host->window_tracking) <= 1 ||
            reach_window_tracking_workspace_index(host->window_tracking, target) == SIZE_MAX)
        {
            return REACH_OK;
        }
        int32_t was_active =
            reach_window_tracking_active_workspace(host->window_tracking) == target;
        reach_workspace_id fallback = REACH_WORKSPACE_INVALID;
        if (reach_window_tracking_close_workspace(host->window_tracking, target, &fallback) !=
            REACH_OK)
        {
            return REACH_OK;
        }
        if (was_active || fallback == reach_window_tracking_active_workspace(host->window_tracking))
        {
            reach_host_feature_restack_active_workspace(host);
        }
        reach_host_feature_workspace_changed(host);
        return REACH_OK;
    }

    case REACH_FEATURE_ACTION_MOVE_WORKSPACE:
    {
        reach_workspace_id target = static_cast<reach_workspace_id>(action->id);
        if (host->window_tracking != nullptr &&
            reach_window_tracking_workspace_index(host->window_tracking, target) != action->index &&
            reach_window_tracking_move_workspace(host->window_tracking, target, action->index) ==
                REACH_OK)
        {
            reach_host_feature_workspace_changed(host);
        }
        return REACH_OK;
    }

    case REACH_FEATURE_ACTION_MOVE_WINDOW_TO_WORKSPACE:
    {
        if (host->window_tracking == nullptr || action->window == 0)
        {
            return REACH_OK;
        }
        reach_workspace_id target = static_cast<reach_workspace_id>(action->id);
        if (reach_window_tracking_workspace_index(host->window_tracking, target) == SIZE_MAX)
        {
            return REACH_OK;
        }
        reach_workspace_id previous =
            reach_window_tracking_window_workspace(host->window_tracking, action->window);
        if (previous == target)
        {
            return REACH_OK;
        }
        if (reach_window_tracking_move_window_to_workspace(host->window_tracking, action->window,
                                                           target) != REACH_OK)
        {
            return REACH_OK;
        }
        if (previous == reach_window_tracking_active_workspace(host->window_tracking))
        {
            reach_host_feature_clear_window_foreground(host, action->window);
            (void)reach_host_feature_park_window(host, action->window);
        }
        reach_host_feature_workspace_changed(host);
        return REACH_OK;
    }

    case REACH_FEATURE_ACTION_MEDIA_CONTROL:
        return reach_host_execute_media_action(host, (reach_now_playing_action)action->id);

    case REACH_FEATURE_ACTION_CYCLE_INPUT_LANGUAGE:
        return reach_host_cycle_input_language(host);

    case REACH_FEATURE_ACTION_OPEN_SETTINGS_APP:
        return reach_host_launch_settings_app(host, action->target.arguments);

    case REACH_FEATURE_ACTION_EXECUTE_MENU_COMMAND:
        return reach_host_execute_menu_command(host, (uint32_t)action->id);

    case REACH_FEATURE_ACTION_OPEN_TARGET:
    {
        reach_result open_result = reach_host_open_feature_target(
            host, desc->definition->id, &action->target, action->flags, (uint32_t)action->id);
        if (open_result == REACH_OK)
        {
            reach_host_close_transient_surfaces(host, 0);
        }
        return open_result;
    }

    case REACH_FEATURE_ACTION_REVEAL_TARGET:
    {
        if ((action->target.kind != REACH_FEATURE_TARGET_APP &&
             action->target.kind != REACH_FEATURE_TARGET_PATH) ||
            action->target.path == nullptr || action->target.path[0] == 0 ||
            !reach_app_control_reveal_available(host->app_control))
        {
            return REACH_OK;
        }
        reach_result reveal_result = reach_host_schedule_reveal_path(host, action->target.path);
        if (reveal_result == REACH_OK)
        {
            reach_host_close_surface(host, desc);
        }
        return reveal_result;
    }

    case REACH_FEATURE_ACTION_NONE:
    default:
        return REACH_OK;
    }
}
