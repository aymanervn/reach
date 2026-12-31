#include "host_internal.h"
#include "reach/services/file_open.h"
#include "reach/services/icon_service.h"
#include "reach/services/night_light.h"
#include "reach/services/screen_time.h"
#include "reach/services/system_stats.h"
#include "reach/services/system_status.h"
#include "reach/services/wallpaper_tone.h"

static int32_t reach_host_game_mode_allows_event(reach_ui_event_type type)
{
    return type == REACH_UI_EVENT_CONFIG_CHANGED || type == REACH_UI_EVENT_DISPLAY_CHANGED ||
           type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT ||
           type == REACH_UI_EVENT_WINDOW_STATE_CHANGED ||
           type == REACH_UI_EVENT_WALLPAPER_CHANGED || type == REACH_UI_EVENT_POINTER_CANCEL ||
           type == REACH_UI_EVENT_MEDIA_PREVIOUS || type == REACH_UI_EVENT_MEDIA_PLAY_PAUSE ||
           type == REACH_UI_EVENT_MEDIA_NEXT || type == REACH_UI_EVENT_VOLUME_UP ||
           type == REACH_UI_EVENT_VOLUME_DOWN || type == REACH_UI_EVENT_VOLUME_MUTE ||
           type == REACH_UI_EVENT_NOW_PLAYING_CHANGED ||
           type == REACH_UI_EVENT_WALLPAPER_TONE_CHANGED || type == REACH_UI_EVENT_SESSION_LOCKED ||
           type == REACH_UI_EVENT_SESSION_UNLOCKED || type == REACH_UI_EVENT_FEATURE_WORK_READY ||
           type == REACH_UI_EVENT_WINDOW_MANIPULATION_CHANGED ||
           type == REACH_UI_EVENT_APP_SWITCH_BEGIN || type == REACH_UI_EVENT_APP_SWITCH_NEXT ||
           type == REACH_UI_EVENT_APP_SWITCH_PREVIOUS || type == REACH_UI_EVENT_APP_SWITCH_COMMIT ||
           type == REACH_UI_EVENT_APP_SWITCH_CANCEL || type == REACH_UI_EVENT_WORKSPACE_NEXT ||
           type == REACH_UI_EVENT_WORKSPACE_PREVIOUS || type == REACH_UI_EVENT_FILE_OPEN_REQUESTED;
}

reach_result reach_host_dispatch_capsule_event(reach_host *host, reach_feature_runtime *runtime,
                                               const reach_ui_event *event, int32_t *out_handled)
{
    if (out_handled != nullptr)
    {
        *out_handled = 0;
    }
    if (host == nullptr || runtime == nullptr || event == nullptr || runtime->capsule == nullptr ||
        runtime->definition->capsule_ops == nullptr ||
        runtime->definition->capsule_ops->handle_event == nullptr)
    {
        return REACH_OK;
    }

    int32_t was_open = reach_host_surface_is_open(runtime);
    reach_capsule_event_result result = {};
    runtime->definition->capsule_ops->handle_event(runtime->capsule, event, &result);

    int32_t open = reach_host_surface_is_open(runtime);
    if (open != was_open)
    {
        if (open)
        {
            reach_host_surface_opening(host, runtime->definition->id,
                                       runtime->links->opening_origin);
        }
        else
        {
            reach_host_arm_focus_restore(host, runtime->definition->id);
        }
        reach_host_apply_surface_open_change(host, runtime, open);
    }

    reach_feature_tick_result tick = {};
    tick.redraw = result.redraw;
    tick.relayout = result.relayout;
    tick.request_update = result.request_update;
    reach_host_apply_feature_tick_result(host, runtime, &tick);

    if (out_handled != nullptr)
    {
        *out_handled = result.handled;
    }
    if (result.action.kind != REACH_FEATURE_ACTION_NONE)
    {
        return reach_host_apply_feature_action(host, runtime, &result.action);
    }
    return REACH_OK;
}

static bool reach_host_event_matches(reach_ui_event_type type, const reach_ui_event_type *events,
                                     size_t count)
{
    for (size_t index = 0; index < count; ++index)
    {
        if (events[index] == type)
        {
            return true;
        }
    }
    return false;
}

static reach_result reach_host_dispatch_registered_events(reach_host *host,
                                                          const reach_ui_event *event,
                                                          reach_surface_id source,
                                                          int32_t game_mode, int32_t *out_consumed)
{
    *out_consumed = 0;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto *runtime = &host->feature_runtimes[index];
        const auto &definition = *runtime->definition;
        if (game_mode &&
            (definition.surface.behavior_flags & REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) == 0)
        {
            continue;
        }
        const bool routed = reach_host_event_matches(event->type, definition.routed_events,
                                                     definition.routed_event_count);
        const bool local = source == definition.id &&
                           reach_host_event_matches(event->type, definition.window_events,
                                                    definition.window_event_count);
        if (!routed && !local)
        {
            continue;
        }
        if (definition.refresh_world_before_event == event->type)
        {
            reach_host_close_transient_surfaces(host, 0);
            reach_host_refresh_window_world(host);
            reach_host_apply_foreground_change(host);
        }
        int32_t handled = 0;
        const reach_result result =
            reach_host_dispatch_capsule_event(host, runtime, event, &handled);
        if (result != REACH_OK)
        {
            return result;
        }
        *out_consumed = *out_consumed || handled;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const auto &definition = *host->feature_runtimes[index].definition;
        if (game_mode &&
            (definition.surface.behavior_flags & REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) == 0)
        {
            continue;
        }
        for (size_t entry = 0; entry < definition.toggle_event_count; ++entry)
        {
            if (definition.toggle_events[entry] == event->type)
            {
                reach_host_toggle_registered_surface(host, definition.id);
                *out_consumed = 1;
                break;
            }
        }
        const int32_t open = reach_host_surface_is_open(&host->feature_runtimes[index]);
        if (!open && reach_host_event_matches(event->type, definition.open_events,
                                              definition.open_event_count))
        {
            reach_host_set_registered_surface_open(host, definition.id, 1);
            *out_consumed = 1;
        }
        if (open && reach_host_event_matches(event->type, definition.close_events,
                                             definition.close_event_count))
        {
            reach_host_close_registered_surface(host, definition.id, REACH_SURFACE_CLOSE_DISMISS);
            *out_consumed = 1;
        }
    }
    return REACH_OK;
}

static reach_result reach_host_handle_surface_event(reach_host *host, const reach_ui_event *event,
                                                    reach_surface_id source);

static bool reach_host_dismiss_surfaces(reach_host *host, uint32_t class_mask)
{
    bool dismissed = false;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime &runtime = host->feature_runtimes[index];
        if ((runtime.definition->surface.behavior_flags &
             REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE) != 0 &&
            (class_mask & reach_surface_class_bit(runtime.definition->surface.cls)) != 0 &&
            reach_host_surface_is_open(&runtime))
        {
            reach_host_close_registered_surface(host, runtime.definition->id,
                                                REACH_SURFACE_CLOSE_DISMISS);
            dismissed = true;
        }
    }
    return dismissed;
}

void reach_host_on_registered_surface_event(void *user, const reach_ui_event *event)
{
    REACH_ASSERT_UI_THREAD();
    reach_host_surface_event_binding *binding =
        static_cast<reach_host_surface_event_binding *>(user);
    if (binding != nullptr && binding->host != nullptr && binding->runtime != nullptr &&
        binding->runtime->definition != nullptr && event != nullptr)
    {
        (void)reach_host_handle_surface_event(binding->host, event,
                                              binding->runtime->definition->id);
    }
}

static reach_result reach_host_handle_surface_event(reach_host *host, const reach_ui_event *event,
                                                    reach_surface_id source)
{
    REACH_ASSERT(host != nullptr);
    REACH_ASSERT(event != nullptr);
    if (host == nullptr || event == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (event->type == REACH_UI_EVENT_NOW_PLAYING_CHANGED ||
        event->type == REACH_UI_EVENT_SYSTEM_STATS_CHANGED)
    {
        reach_feature_notification notification = {};
        notification.kind = event->type == REACH_UI_EVENT_NOW_PLAYING_CHANGED
                                ? REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED
                                : REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED;
        if (event->type == REACH_UI_EVENT_SYSTEM_STATS_CHANGED)
        {
            reach_system_stats_snapshot_take(host->system_stats, &notification.system_stats);
        }
        reach_host_notify_registered_features(host, &notification);
        reach_host_request_update(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_INPUT_LANGUAGE_CHANGED)
    {
        reach_host_refresh_input_language(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_WALLPAPER_TONE_CHANGED)
    {
        reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_WALLPAPER_TONE);
        host->dirty.render = 1;
        reach_host_request_update(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_SESSION_LOCKED)
    {
        reach_screen_time_set_locked(host->screen_time, 1);
        reach_wallpaper_tone_service_set_suspended(host->wallpaper_tone_service,
                                                   REACH_WALLPAPER_TONE_SUSPEND_SESSION_LOCKED, 1);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_SESSION_ENDING)
    {
        reach_screen_time_save_and_wait(host->screen_time);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_SESSION_UNLOCKED)
    {
        reach_screen_time_set_locked(host->screen_time, 0);
        reach_wallpaper_tone_service_set_suspended(host->wallpaper_tone_service,
                                                   REACH_WALLPAPER_TONE_SUSPEND_SESSION_LOCKED, 0);
        reach_wallpaper_tone_service_request_measure(host->wallpaper_tone_service);
        reach_night_light_service_reapply(host->night_light_service);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_FOREGROUND_CHANGED)
    {
        reach_host_note_screen_time_foreground(host);
    }

    const int32_t game_mode = reach_host_game_mode_enabled(host);
    if (game_mode && !reach_host_game_mode_allows_event(event->type))
    {
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_POINTER_DOWN)
    {
        const reach_feature_runtime *source_desc = reach_host_event_source(host, source);
        if (source_desc != nullptr)
        {
            reach_host_invalidate_surface_z_order(host, source_desc->definition->id);
        }
    }

    if (event->type == REACH_UI_EVENT_POINTER_UP)
    {
        return reach_host_handle_pointer_up(host, event, source);
    }

    if (event->type == REACH_UI_EVENT_POINTER_DOWN)
    {
        return reach_host_handle_pointer_down(host, event, source);
    }

    if (event->type == REACH_UI_EVENT_POINTER_MOVE)
    {
        return reach_host_handle_pointer_move(host, event, source);
    }

    if (event->type == REACH_UI_EVENT_POINTER_WHEEL)
    {
        return reach_host_handle_pointer_wheel(host, event);
    }

    if (event->type == REACH_UI_EVENT_POINTER_LEAVE)
    {
        return reach_host_handle_pointer_leave(host, source);
    }

    if (event->type == REACH_UI_EVENT_POINTER_CANCEL)
    {
        return reach_host_handle_pointer_cancel(host);
    }

    if (event->type == REACH_UI_EVENT_WALLPAPER_CHANGED)
    {
        reach_host_reload_wallpaper(host, 1);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_CONFIG_CHANGED)
    {
        if (reach_host_apply_config_update(host))
        {
            return REACH_OK;
        }
        return reach_host_request_config_reload(host);
    }

    if (event->type == REACH_UI_EVENT_FEATURE_WORK_READY)
    {
        if (reach_icon_service_take_loads_completed(host->icon_service))
        {
            reach_host_mark_all_surfaces_dirty(host);
        }
        reach_host_request_update(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_DISPLAY_CHANGED)
    {
        if (REACH_PORT_PRESENT(host->desktop_host))
        {
            host->desktop_host.ops.request_sync(host->desktop_host.host);
        }
        reach_host_invalidate_display_geometry(host);
        reach_wallpaper_tone_service_request_measure(host->wallpaper_tone_service);
        reach_night_light_service_reapply(host->night_light_service);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT)
    {
        if (REACH_PORT_PRESENT(host->desktop_host))
        {
            host->desktop_host.ops.request_sync(host->desktop_host.host);
        }
        if (!host->dirty.monitors || host->monitor_topology.hint_active)
        {
            reach_monitor_topology_request(&host->monitor_topology);
            reach_monitor_refresh_retry_reset(&host->monitor_refresh_retry);
            host->dirty.monitors = 1;
            reach_host_request_update(host);
        }
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_WINDOW_STATE_CHANGED)
    {
        reach_host_refresh_window_world(host);
        reach_host_sync_window_manipulation(host);
        reach_host_apply_foreground_change(host);
        (void)reach_host_update_game_mode(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_WINDOW_MANIPULATION_CHANGED)
    {
        reach_host_sync_window_manipulation(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_POINTER_REGION_CHANGED)
    {
        const reach_point_i32 pointer = {event->x, event->y};
        reach_host_pointer_hold_region_changed(host, static_cast<reach_surface_id>(event->id),
                                               &pointer);
        reach_host_request_bar_visibility_update(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_FOREGROUND_CHANGED)
    {
        reach_host_apply_foreground_change(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_WINDOW_FOCUS_LOST)
    {
        reach_host_close_activating_surfaces_on_focus_loss(host);
        reach_host_request_update(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_MINIMIZE_ALL)
    {
        (void)reach_host_schedule_toggle_desktop(host, nullptr);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_WORKSPACE_NEXT)
    {
        return reach_host_step_workspace(host, 1);
    }

    if (event->type == REACH_UI_EVENT_WORKSPACE_PREVIOUS)
    {
        return reach_host_step_workspace(host, -1);
    }

    if (event->type == REACH_UI_EVENT_SNAP_LEFT)
    {
        return reach_host_snap_foreground_window(host, REACH_SNAP_SIDE_LEFT);
    }

    if (event->type == REACH_UI_EVENT_SNAP_RIGHT)
    {
        return reach_host_snap_foreground_window(host, REACH_SNAP_SIDE_RIGHT);
    }

    if (event->type == REACH_UI_EVENT_SNAP_TOP)
    {
        return reach_host_snap_foreground_window(host, REACH_SNAP_SIDE_TOP);
    }

    if (event->type == REACH_UI_EVENT_SNAP_BOTTOM)
    {
        return reach_host_snap_foreground_window(host, REACH_SNAP_SIDE_BOTTOM);
    }

    if (event->type == REACH_UI_EVENT_OPEN_TERMINAL)
    {
        (void)reach_host_schedule_open_terminal(host);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_MEDIA_PREVIOUS)
    {
        return reach_host_execute_media_action(host, REACH_NOW_PLAYING_ACTION_PREVIOUS);
    }

    if (event->type == REACH_UI_EVENT_MEDIA_PLAY_PAUSE)
    {
        return reach_host_execute_media_action(host, REACH_NOW_PLAYING_ACTION_PLAY_PAUSE);
    }

    if (event->type == REACH_UI_EVENT_MEDIA_NEXT)
    {
        return reach_host_execute_media_action(host, REACH_NOW_PLAYING_ACTION_NEXT);
    }

    if (event->type == REACH_UI_EVENT_VOLUME_UP)
    {
        (void)reach_system_status_step_main_volume(host->system_status, 0.02f);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_VOLUME_DOWN)
    {
        (void)reach_system_status_step_main_volume(host->system_status, -0.02f);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_VOLUME_MUTE)
    {
        (void)reach_system_status_toggle_main_muted(host->system_status);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_DESKTOP_KEY)
    {
        const bool escape = event->id == REACH_DESKTOP_KEY_ESCAPE;
        const uint32_t classes =
            escape ? UINT32_MAX : reach_surface_class_bit(REACH_SURFACE_CLASS_POPUP);
        if (reach_host_dismiss_surfaces(host, classes) && escape)
        {
            return REACH_OK;
        }
    }

    int32_t consumed = 0;
    const reach_result result =
        reach_host_dispatch_registered_events(host, event, source, game_mode, &consumed);
    if (result != REACH_OK)
    {
        return result;
    }

    if (event->type == REACH_UI_EVENT_FILE_OPEN_REQUESTED && !consumed)
    {
        reach_file_open_service_decline(host->file_open_service);
        return REACH_OK;
    }

    if (event->type == REACH_UI_EVENT_SWIPE_DOWN && !consumed)
    {
        reach_ui_event minimize_all = *event;
        minimize_all.type = REACH_UI_EVENT_MINIMIZE_ALL;
        return reach_host_handle_surface_event(host, &minimize_all, source);
    }

    if (event->type == REACH_UI_EVENT_ESCAPE)
    {
        (void)reach_host_dismiss_surfaces(host, UINT32_MAX);
    }

    return REACH_OK;
}

reach_result reach_host_handle_event(reach_host *host, const reach_ui_event *event)
{
    REACH_ASSERT_UI_THREAD();
    return reach_host_handle_surface_event(host, event, REACH_SURFACE_ID_INVALID);
}
