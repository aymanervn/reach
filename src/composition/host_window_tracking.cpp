#include "host_internal.h"

#include "reach/services/input_language.h"
#include "reach/services/screen_time.h"
#include "reach/services/window_parking.h"
#include "reach/services/window_tracking.h"

static int32_t reach_host_window_center_on_primary_monitor(reach_host *host, reach_window_id window)
{
    if (host == nullptr || window == 0)
    {
        return 0;
    }

    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(host->window_tracking, window);
    if (snapshot == nullptr || !snapshot->visible || snapshot->minimized)
    {
        return 0;
    }

    reach_rect_f32 monitor = {};
    reach_rect_f32 bounds = {};
    if (!reach_host_primary_monitor_bounds(host, &monitor) ||
        reach_app_control_window_bounds(host->app_control, window, &bounds) != REACH_OK)
    {
        return 0;
    }

    float center_x = bounds.x + bounds.width * 0.5f;
    float center_y = bounds.y + bounds.height * 0.5f;
    return center_x >= monitor.x && center_x < monitor.x + monitor.width && center_y >= monitor.y &&
           center_y < monitor.y + monitor.height;
}

static int32_t reach_host_pointer_primary_membership(reach_host *host, int32_t *out_inside)
{
    if (out_inside == nullptr)
    {
        return 0;
    }
    *out_inside = 0;

    reach_rect_f32 monitor = {};
    reach_point_i32 pointer = {};
    if (!reach_host_primary_monitor_bounds(host, &monitor) ||
        !reach_host_get_pointer_position(host, &pointer))
    {
        return 0;
    }

    *out_inside = (float)pointer.x >= monitor.x && (float)pointer.x < monitor.x + monitor.width &&
                  (float)pointer.y >= monitor.y && (float)pointer.y < monitor.y + monitor.height;
    return 1;
}

static void reach_host_update_window_manipulation(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_window_id active_window = 0;
    if (host->window_manipulation.programmatic.active &&
        host->window_manipulation.programmatic_relevant)
    {
        active_window = host->window_manipulation.programmatic.window;
    }
    else if (host->window_manipulation.manual.active && host->window_manipulation.manual_relevant)
    {
        active_window = host->window_manipulation.manual.window;
    }
    int32_t relevant = active_window != 0;
    int32_t began = relevant && !host->window_manipulation.relevant;
    int32_t changed = relevant != host->window_manipulation.relevant ||
                      active_window != host->window_manipulation.active_window;

    host->window_manipulation.active_window = active_window;
    host->window_manipulation.relevant = relevant;
    if (!changed)
    {
        return;
    }

    if (began)
    {
        reach_host_close_surface_classes(host, reach_surface_class_bit(REACH_SURFACE_CLASS_POPUP),
                                         0);
    }
    reach_host_invalidate_bar_coverage(host);
    reach_host_request_bar_visibility_update(host);
}

void reach_host_sync_window_manipulation(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_window_manipulation manipulation = {};
    if (REACH_PORT_PRESENT(host->input_source))
    {
        (void)host->input_source.ops.get_window_manipulation(host->input_source.source,
                                                             &manipulation);
    }
    const reach_window_manipulation previous = host->window_manipulation.manual;
    int32_t started =
        manipulation.active && (!host->window_manipulation.manual.active ||
                                host->window_manipulation.manual.window != manipulation.window);
    int32_t pointer_inside = 0;
    int32_t pointer_valid =
        manipulation.active && reach_host_pointer_primary_membership(host, &pointer_inside);
    host->window_manipulation.manual = manipulation;
    if (started)
    {
        host->window_manipulation.manual_relevant =
            pointer_valid ? pointer_inside
                          : reach_host_window_center_on_primary_monitor(host, manipulation.window);
    }
    else if (!manipulation.active)
    {
        host->window_manipulation.manual_relevant = 0;
    }
    else if (pointer_valid)
    {
        host->window_manipulation.manual_relevant = pointer_inside;
    }
    reach_host_update_window_manipulation(host);
    if (manipulation.active || manipulation.session != previous.session || previous.active)
    {
        reach_feature_notification notification = {};
        notification.kind = REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION;
        notification.manipulation = manipulation;
        reach_host_notify_registered_features(host, &notification);
        reach_host_request_update(host);
    }
}

void reach_host_sync_window_layout(reach_host *host)
{
    if (host == nullptr || host->monitors.list == nullptr || !REACH_PORT_PRESENT(host->monitors))
    {
        return;
    }
    reach_monitor_info monitors[REACH_DISPLAY_MAX_MONITORS] = {};
    size_t count = 0;
    for (size_t index = 0; index < host->monitors.ops.count(host->monitors.list) &&
                           count < REACH_DISPLAY_MAX_MONITORS;
         ++index)
    {
        reach_monitor_info monitor = {};
        if (host->monitors.ops.get(host->monitors.list, index, &monitor))
        {
            monitors[count++] = monitor;
        }
    }
    reach_window_layout_set_monitors(host->window_layout, monitors, count);
    uint32_t generation = reach_window_layout_generation(host->window_layout);
    if (generation == host->window_layout_generation)
    {
        return;
    }
    host->window_layout_generation = generation;
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED;
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_begin_programmatic_window_manipulation(reach_host *host, reach_window_id window)
{
    if (host == nullptr || window == 0)
    {
        return;
    }
    host->window_manipulation.programmatic.window = window;
    host->window_manipulation.programmatic.active = 1;
    host->window_manipulation.programmatic_relevant =
        reach_host_window_center_on_primary_monitor(host, window);
    reach_host_update_window_manipulation(host);
}

void reach_host_end_programmatic_window_manipulation(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    host->window_manipulation.programmatic = {};
    host->window_manipulation.programmatic_relevant = 0;
    reach_host_update_window_manipulation(host);
}

void reach_host_refresh_window_world(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_host_invalidate_bar_coverage(host);
    if (REACH_PORT_PRESENT(host->window_manager))
    {
        (void)host->window_manager.ops.refresh(host->window_manager.manager);
    }

    int32_t open_windows_changed = 0;
    (void)reach_host_refresh_open_windows(host, &open_windows_changed);
    reach_window_layout_refresh(host->window_layout);
    if (open_windows_changed)
    {
        reach_host_notify_windows_changed(host);
        reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_OPEN_WINDOWS);
    }
    reach_host_settle_close_handoffs(host);
    reach_host_request_update(host);
}

void reach_host_notify_windows_changed(reach_host *host)
{
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED;
    notification.windows.changed = 1;
    notification.window_restack_pending = reach_window_parking_pending(host->window_parking);
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_notify_windows_refreshed(reach_host *host,
                                         const reach_window_tracking_refresh_report *report)
{
    if (report == nullptr)
    {
        return;
    }
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED;
    notification.windows = *report;
    notification.windows.changed = 0;
    notification.window_restack_pending = reach_window_parking_pending(host->window_parking);
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_notify_display_changed(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED;
    reach_monitor_info primary_info = {};
    const int32_t has_primary = host->monitors.list != nullptr &&
                                REACH_PORT_PRESENT(host->monitors) &&
                                host->monitors.ops.primary(host->monitors.list, &primary_info);
    notification.display.dpi_scale =
        reach_host_monitor_dpi_scale(has_primary ? &primary_info : nullptr);
    notification.display.icon_size_px =
        reach_host_icon_size_px_for_scale(notification.display.dpi_scale);
    notification.display.desktop_window =
        REACH_PORT_PRESENT(host->wallpaper_surface)
            ? host->wallpaper_surface.ops.desktop_window(host->wallpaper_surface.surface)
            : 0;
    (void)reach_host_primary_monitor_bounds(host, &notification.display.primary_bounds);

    if (host->monitors.list != nullptr && REACH_PORT_PRESENT(host->monitors))
    {
        size_t count = host->monitors.ops.count(host->monitors.list);
        for (size_t index = 0; index < count && index < REACH_DISPLAY_MAX_MONITORS; ++index)
        {
            reach_monitor_info monitor = {};
            if (!host->monitors.ops.get(host->monitors.list, index, &monitor))
            {
                continue;
            }
            reach_rect_f32 *bounds =
                &notification.display.monitors[notification.display.monitor_count++];
            *bounds = reach_rect_i32_to_f32(monitor.bounds);
        }
    }

    reach_host_notify_registered_features(host, &notification);
}

void reach_host_notify_config_changed(reach_host *host, const reach_config_snapshot *snapshot)
{
    if (host == nullptr || snapshot == nullptr)
    {
        return;
    }
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED;
    notification.config = snapshot;
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_notify_popups_closed(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_POPUPS_CLOSED;
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_notify_pinned_apps_changed(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_PINNED_APPS_CHANGED;
    notification.pinned_apps = host->pinned_apps.data();
    notification.pinned_app_count = host->pinned_app_count;
    reach_host_notify_registered_features(host, &notification);
}

void reach_host_note_foreground_window(reach_host *host, uintptr_t foreground_window)
{
    if (host != nullptr)
    {
        reach_window_tracking_note_foreground(host->window_tracking, foreground_window);
    }
}

reach_result reach_host_refresh_open_windows(reach_host *host, int32_t *out_changed)
{
    if (host == nullptr)
    {
        if (out_changed != nullptr)
        {
            *out_changed = 0;
        }
        return REACH_OK;
    }

    reach_window_tracking_refresh_report report = {};
    reach_result result = reach_window_tracking_refresh(host->window_tracking, &report);

    if (report.items_changed || report.icon_identity_changed)
    {
        reach_host_notify_windows_refreshed(host, &report);
    }

    if (out_changed != nullptr)
    {
        *out_changed = report.changed;
    }
    return result;
}

static int32_t reach_host_foreground_fell_back(const reach_host *host)
{
    const uintptr_t previous = reach_window_tracking_current_foreground(host->window_tracking);
    const reach_window_snapshot *window =
        previous != 0 ? reach_window_tracking_window_by_id(host->window_tracking, previous)
                      : nullptr;
    return host->foreground_was_app_window &&
           (window == nullptr || !window->visible || window->minimized);
}

void reach_host_focus_desktop(reach_host *host)
{
    const uintptr_t desktop = REACH_PORT_PRESENT(host->desktop_host)
                                  ? host->desktop_host.ops.shell_window(host->desktop_host.host)
                                  : 0;
    const uintptr_t previous = reach_window_tracking_current_foreground(host->window_tracking);
    host->desktop_focus_from = previous != 0 ? previous : host->desktop_focus_from;
    reach_window_tracking_note_current_foreground(host->window_tracking, 0);
    host->foreground_was_app_window = 0;
    if (desktop != 0)
    {
        (void)reach_host_schedule_window_controls(host, REACH_WINDOW_CONTROL_ACTIVATE, &desktop, 1,
                                                  nullptr);
    }
}

void reach_host_note_screen_time_foreground(reach_host *host)
{
    const uintptr_t foreground =
        REACH_PORT_PRESENT(host->foreground_watcher)
            ? host->foreground_watcher.ops.foreground(host->foreground_watcher.watcher)
            : 0;
    if (foreground == 0)
    {
        return;
    }
    const reach_foreground_watcher_port *watcher = &host->foreground_watcher;
    const reach_window_snapshot *window =
        reach_window_tracking_window_by_id(host->window_tracking, foreground);
    if (window == nullptr)
    {
        window = reach_window_tracking_window_by_id(
            host->window_tracking, watcher->ops.root_owner(watcher->watcher, foreground));
    }
    reach_application_identity untracked = {};
    const reach_application_identity *identity = nullptr;
    if (window != nullptr)
    {
        identity = &window->identity;
    }
    else if (watcher->ops.window_application(watcher->watcher, foreground, &untracked))
    {
        identity = &untracked;
    }
    uint16_t stem[260] = {};
    reach_copy_path_stem_utf16(stem, 260,
                               reach_application_identity_primary_runtime_path(identity));
    const int32_t settings = reach_utf16_equal_ascii_case_insensitive(
        stem, reinterpret_cast<const uint16_t *>(u"reachSetting"));
    reach_screen_time_note_foreground(host->screen_time, identity,
                                      window != nullptr ? window->icon_ref : nullptr, settings);
}

void reach_host_apply_foreground_change(reach_host *host)
{
    if (host == nullptr || !REACH_PORT_PRESENT(host->foreground_watcher))
    {
        return;
    }

    uintptr_t foreground =
        host->foreground_watcher.ops.foreground(host->foreground_watcher.watcher);

    if (foreground == 0)
    {
        return;
    }
    reach_host_note_screen_time_foreground(host);
    const reach_window_snapshot *tracked =
        reach_window_tracking_window_by_id(host->window_tracking, foreground);
    if (tracked != nullptr && (!tracked->topmost || tracked->fullscreen_game))
    {
        reach_workspace_id active = reach_window_tracking_active_workspace(host->window_tracking);
        reach_workspace_id workspace =
            reach_window_tracking_window_workspace(host->window_tracking, foreground);
        if (workspace != active)
        {
            if (reach_window_parking_pending(host->window_parking))
            {
                return;
            }
            if (reach_host_foreground_fell_back(host))
            {
                reach_host_focus_desktop(host);
                return;
            }
            (void)reach_host_switch_workspace(host, workspace, foreground, 0, nullptr);
            return;
        }
    }
    if (foreground != reach_window_tracking_current_foreground(host->window_tracking))
    {
        reach_window_tracking_note_current_foreground(host->window_tracking, foreground);
        host->foreground_was_app_window =
            reach_window_tracking_window_by_id(host->window_tracking, foreground) != nullptr;
        const uintptr_t previous_from = host->desktop_focus_from;
        host->desktop_focus_from = 0;
        if (foreground != previous_from && host->foreground_was_app_window)
        {
            for (size_t index = 0; index < host->surface_count; ++index)
            {
                auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index]];
                if (runtime.capsule == nullptr || runtime.definition->on_app_foreground == nullptr)
                {
                    continue;
                }
                int32_t redraw = 0;
                runtime.definition->on_app_foreground(runtime.capsule, &redraw);
                if (redraw != 0)
                {
                    reach_host_notify_surface_route_change(host, runtime.definition->id, 1, 1);
                }
            }
        }
        reach_host_request_update(host);
    }
    if (reach_window_tracking_window_by_id(host->window_tracking, foreground) == nullptr)
    {
        return;
    }
    reach_window_layout_note_foreground(host->window_layout, foreground);
    if (foreground == reach_host_foreground_window(host))
    {
        return;
    }

    reach_host_note_foreground_window(host, foreground);
    reach_host_invalidate_bar_coverage(host);
    reach_host_notify_windows_changed(host);
    if (reach_input_language_service_refresh(host->input_language, foreground))
    {
        reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_INPUT_LANGUAGE);
        host->dirty.layout = 1;
    }
    reach_host_invalidate_surface_content(host, REACH_SURFACE_REDRAW_FOREGROUND);

    reach_host_close_activating_surfaces_on_focus_loss(host);
    reach_host_request_update(host);
}
