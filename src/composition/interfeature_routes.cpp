#include "host_internal.h"

#include "reach/features/battery.h"
#include "reach/features/context_menu.h"
#include "reach/features/desktop_icons.h"
#include "reach/features/dock.h"
#include "reach/features/notification_list.h"
#include "reach/features/quick_settings.h"
#include "reach/features/stage.h"
#include "reach/features/screenshot.h"
#include "reach/features/system_hud.h"
#include "reach/features/top_bar.h"
#include "reach/features/widgets.h"
#include "reach/features/window_snap.h"
#include "reach/services/clipboard.h"
#include "reach/services/file_open.h"

#include <iterator>

static reach_feature_layout_anchor reach_host_dock_item_anchor(const reach_host *host,
                                                               const reach_menu_request *request)
{
    return {reach_host_find_surface<reach_dock>(host), REACH_DOCK_CONTROL_ITEM,
            request->target_index, request->owner_identity};
}

static void reach_host_sync_window_preview_pointer(reach_host *host)
{
    const auto *runtime =
        reach_host_surface_runtime(host, reach_host_find_surface<reach_window_preview>(host));
    if (runtime != nullptr)
    {
        reach_host_sync_surface_pointer_observation(host, runtime);
    }
}

static void reach_host_route_dock_item_context_menu(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const auto menu_id = reach_host_find_surface<reach_context_menu>(host);
    auto *dock = reach_host_feature_capsule<reach_dock>(host, dock_id);
    if (request == nullptr || dock == nullptr || menu_id == REACH_SURFACE_ID_INVALID)
    {
        return;
    }

    const reach_feature_layout_anchor owner = reach_host_dock_item_anchor(host, request);
    const int32_t opened =
        reach_host_open_menu(host, menu_id, &owner, REACH_POPUP_ACTIVATION_TOGGLE, request);
    reach_host_sync_window_preview_pointer(host);
    if (opened)
    {
        (void)reach_dock_retain_context_feedback(dock);
    }
    reach_host_notify_surface_route_change(host, dock_id, 1, 0);
}

static void reach_host_route_dock_item_hovered(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    if (host == nullptr || request == nullptr)
    {
        return;
    }
    const reach_feature_layout_anchor owner = reach_host_dock_item_anchor(host, request);
    reach_host_open_passive_menu(host, reach_host_find_surface<reach_window_preview>(host), &owner,
                                 request);
}

static void reach_host_route_dock_windows_changed(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const auto menu_id = reach_host_find_surface<reach_window_preview>(host);
    if (!reach_host_menu_holds_pointer(host, menu_id))
    {
        return;
    }
    if (request == nullptr || (request->window_count == 0 && request->label[0] == 0))
    {
        reach_host_close_registered_surface(host, menu_id, REACH_SURFACE_CLOSE_SUPERSEDED);
    }
    else
    {
        const reach_feature_layout_anchor owner = reach_host_dock_item_anchor(host, request);
        reach_host_refresh_menu(host, menu_id, &owner, request);
    }
    reach_host_sync_window_preview_pointer(host);
}

static double reach_host_route_dock_hover_takeover_seconds(void *user)
{
    auto *host = static_cast<reach_host *>(user);
    const auto *runtime =
        reach_host_surface_runtime(host, reach_host_find_surface<reach_window_preview>(host));
    return runtime != nullptr ? reach_context_menu_window_list_takeover_seconds(
                                    static_cast<const reach_context_menu *>(runtime->capsule))
                              : 0.0;
}

static void reach_host_route_window_preview_aim_expired(void *user)
{
    auto *host = static_cast<reach_host *>(user);
    reach_host_recheck_pointer_hold(host, reach_host_find_surface<reach_window_preview>(host));
}

static void reach_host_route_context_menu_open_submenu(void *user, uint32_t command)
{
    (void)reach_host_execute_menu_command(static_cast<reach_host *>(user), command);
}

static void reach_host_route_dock_trigger_activated(void *user, size_t trigger)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr && trigger == REACH_DOCK_TRIGGER_PRIMARY)
    {
        reach_host_toggle_registered_surface(host, reach_host_find_surface<reach_stage>(host));
    }
}

static void reach_host_route_top_bar_power_menu(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const auto menu_id = reach_host_find_surface<reach_context_menu>(host);
    if (menu_id == REACH_SURFACE_ID_INVALID || !host->has_layout)
    {
        return;
    }
    const reach_feature_layout_anchor owner = {reach_host_find_surface<reach_top_bar>(host),
                                               REACH_TOP_BAR_CONTROL_POWER, 0, 0};
    (void)reach_host_open_menu(host, menu_id, &owner, REACH_POPUP_ACTIVATION_TOGGLE, request);
    reach_host_sync_window_preview_pointer(host);
}

static void reach_host_route_top_bar_quick_settings_activated(void *user)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr)
    {
        reach_host_toggle_registered_popup(host,
                                           reach_host_find_surface<reach_quick_settings>(host));
    }
}

static void reach_host_route_top_bar_battery_activated(void *user)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr)
    {
        reach_host_toggle_registered_popup(host, reach_host_find_surface<reach_battery>(host));
    }
}

static void reach_host_route_top_bar_notifications_activated(void *user)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr)
    {
        reach_host_toggle_registered_popup(
            host, reach_host_find_surface<reach_notification_list_panel>(host));
    }
}

static void reach_host_route_top_bar_tray_overflow_activated(void *user)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr)
    {
        reach_host_toggle_registered_popup(host,
                                           reach_host_find_surface<reach_top_bar_tray_popup>(host));
    }
}

static void reach_host_route_battery_saver_pending_changed(void *user, int32_t pending,
                                                           int32_t pending_enabled)
{
    reach_host *host = static_cast<reach_host *>(user);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    auto *top_bar = reach_host_feature_capsule<reach_top_bar>(host, top_bar_id);
    if (top_bar == nullptr)
    {
        return;
    }
    reach_top_bar_set_battery_saver_pending(top_bar, pending, pending_enabled);
    reach_host_notify_surface_route_change(host, top_bar_id, 1, 0);
}

static void reach_host_route_quick_settings_light_theme(void *user, int32_t light_theme)
{
    reach_host_set_light_theme(static_cast<reach_host *>(user), light_theme);
}

static void reach_host_route_quick_settings_night_light(void *user, int32_t enabled, int32_t kelvin)
{
    reach_host_set_night_light(static_cast<reach_host *>(user), enabled, kelvin);
}

static void reach_host_route_quick_settings_do_not_disturb(void *user, int32_t enabled)
{
    reach_host_set_do_not_disturb(static_cast<reach_host *>(user), enabled);
}

static void reach_host_route_window_snap_edge_menu(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const reach_feature_layout_anchor owner = {
        reach_host_find_surface<reach_window_snap_glass>(host), 0, 0, 0};
    (void)reach_host_open_menu(host, reach_host_find_surface<reach_context_menu>(host), &owner,
                               REACH_POPUP_ACTIVATION_TOGGLE, request);
}

static void reach_host_show_hud_message(reach_host *host, const uint16_t *message)
{
    const auto hud_id = reach_host_find_surface<reach_system_hud>(host);
    auto *runtime = reach_host_surface_runtime(host, hud_id);
    if (runtime == nullptr)
    {
        return;
    }
    const int32_t was_open = reach_host_surface_is_open(runtime);
    reach_system_hud_show_message(static_cast<reach_system_hud *>(runtime->capsule), message);
    reach_host_notify_surface_route_change(host, hud_id, was_open, 1);
}

static void reach_host_route_screenshot_copied(void *user)
{
    static const uint16_t message[] = {'S', 'c', 'r', 'e', 'e', 'n', 's', 'h', 'o',
                                       't', ' ', 'c', 'o', 'p', 'i', 'e', 'd', 0};
    reach_host_show_hud_message(static_cast<reach_host *>(user), message);
}

static void reach_host_route_window_layout_saved(void *user)
{
    static const uint16_t message[] = {'S', 'a', 'v', 'e', 'd', ' ', 't', 'o', ' ',    'L',
                                       'a', 'u', 'n', 'c', 'h', 'e', 'r', ' ', 0x2192, ' ',
                                       'L', 'a', 'y', 'o', 'u', 't', 's', 0};
    reach_host_show_hud_message(static_cast<reach_host *>(user), message);
}

static void reach_host_route_desktop_menu_failed(void *user, reach_item_menu_action action)
{
    static const char16_t *const messages[] = {u"Could not open the menu",
                                               u"Could not copy",
                                               u"Could not cut",
                                               u"Could not paste",
                                               u"Could not delete",
                                               u"Could not delete",
                                               u"Could not undo",
                                               u"Could not rename",
                                               u"Could not open",
                                               u"Could not move",
                                               u"Could not copy",
                                               u"Could not create the folder",
                                               u"Could not open the properties",
                                               u"Could not create the file",
                                               u"Could not open",
                                               u"Could not open the file location",
                                               u"Could not print",
                                               u"Could not create the ZIP file",
                                               u"Could not create the shortcut",
                                               u"Could not copy the path"};
    static_assert(std::size(messages) == REACH_ITEM_MENU_ACTION_COUNT,
                  "every action has a message");
    reach_host_show_hud_message(static_cast<reach_host *>(user),
                                reinterpret_cast<const uint16_t *>(messages[action]));
}

static void reach_host_route_stage_desktop_hidden(void *user, int32_t hidden)
{
    reach_host *host = static_cast<reach_host *>(user);
    const auto widgets_id = reach_host_find_surface<reach_widgets>(host);
    auto *widgets = reach_host_feature_capsule<reach_widgets>(host, widgets_id);
    if (widgets != nullptr && reach_widgets_set_desktop_hidden(widgets, hidden))
    {
        reach_host_notify_surface_route_change(host, widgets_id, 1, 0);
    }
    const auto icons_id = reach_host_find_surface<reach_desktop_icons>(host);
    auto *icons = reach_host_feature_capsule<reach_desktop_icons>(host, icons_id);
    if (icons != nullptr && reach_desktop_icons_set_hidden(icons, hidden))
    {
        reach_host_notify_surface_route_change(host, icons_id, 1, 0);
    }
}

static void reach_host_route_widget_cards_changed(void *user, const reach_rect_f32 *cards,
                                                  size_t count)
{
    reach_host *host = static_cast<reach_host *>(user);
    const auto icons_id = reach_host_find_surface<reach_desktop_icons>(host);
    auto *icons = reach_host_feature_capsule<reach_desktop_icons>(host, icons_id);
    if (icons != nullptr && reach_desktop_icons_set_obstacles(icons, cards, count))
    {
        reach_host_notify_surface_route_change(host, icons_id, 1, 1);
    }
}

void reach_host_on_desktop_key_any_thread(void *user, reach_ui_event event)
{
    auto *host = static_cast<reach_host *>(user);
    const auto id = reach_host_find_surface<reach_desktop_icons>(host);
    const reach_surface_runtime *surface =
        id < host->surface_count ? host->feature_runtimes[id].surface : nullptr;
    if (surface == nullptr || !REACH_PORT_PRESENT(surface->window) ||
        surface->window.ops.post_desktop_key_any_thread(surface->window.window, &event) != REACH_OK)
    {
        reach_log_error("desktop icons: a key press could not be delivered");
    }
}

void reach_host_start_item_drag(reach_host *host)
{
    // WORKAROUND: other apps only find the topmost window under the pointer, which is the widgets
    // window even where it is empty, so files dropped on the icons arrive there.
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const reach_surface_id surfaces[] = {reach_host_find_surface<reach_desktop_icons>(host),
                                         reach_host_find_surface<reach_widgets>(host), dock_id};
    reach_window_id windows[4] = {};
    size_t count = 0;
    for (const auto id : surfaces)
    {
        const reach_surface_runtime *surface =
            id < host->surface_count ? host->feature_runtimes[id].surface : nullptr;
        if (surface != nullptr && REACH_PORT_PRESENT(surface->window))
        {
            windows[count++] = surface->window.ops.native_id(surface->window.window);
        }
    }
    const reach_host_edge_reveal_runtime *edge = reach_host_edge_reveal_for_surface(host, dock_id);
    if (edge != nullptr && REACH_PORT_PRESENT(edge->port))
    {
        windows[count++] = edge->port.ops.native_id(edge->port.hotspot);
    }
    reach_item_drag_service_start(host->item_drag, windows, count);
}

static reach_result reach_host_route_desktop_read_text(void *user, uint16_t *out_text,
                                                       size_t capacity)
{
    return reach_clipboard_service_read_text(static_cast<reach_host *>(user)->clipboard_service,
                                             out_text, capacity);
}

static int32_t reach_host_route_desktop_clipboard_has_files(void *user)
{
    return reach_clipboard_service_has_files(static_cast<reach_host *>(user)->clipboard_service);
}

static void reach_host_route_desktop_open_menu(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const auto menu_id = reach_host_find_surface<reach_context_menu>(host);
    if (request->kind == REACH_MENU_KIND_SUBMENU)
    {
        reach_host_open_submenu(host, menu_id, request);
        return;
    }
    const reach_feature_layout_anchor owner = {reach_host_find_surface<reach_desktop_icons>(host),
                                               0, 0, 0};
    (void)reach_host_open_menu(host, menu_id, &owner, REACH_POPUP_ACTIVATION_TOGGLE, request);
}

static void reach_host_route_desktop_open_target(void *user, const reach_feature_target *target)
{
    auto *host = static_cast<reach_host *>(user);
    (void)reach_host_open_feature_target(host, reach_host_find_surface<reach_desktop_icons>(host),
                                         target, 0, 0);
}

static void reach_host_route_desktop_open_with(void *user, const uint16_t *path)
{
    reach_file_open_service_request(static_cast<reach_host *>(user)->file_open_service, path);
}

static reach_desktop_dock_spot reach_host_route_desktop_drag_over_dock(void *user,
                                                                       const reach_point_i32 *point,
                                                                       reach_rect_f32 dragged)
{
    auto *host = static_cast<reach_host *>(user);
    const auto id = reach_host_find_surface<reach_dock>(host);
    int32_t redraw = 0;
    const reach_dock_drop_spot spot = reach_dock_aim_drop(
        reach_host_feature_capsule<reach_dock>(host, id), point, dragged, &redraw);
    if (redraw)
    {
        reach_host_notify_surface_route_change(host, id, 1, 0);
    }
    if (point != nullptr)
    {
        reach_host_drag_over_edge_reveal(host, id, *point);
    }
    else
    {
        reach_host_request_bar_visibility_update(host);
    }
    return spot == REACH_DOCK_DROP_RECYCLE_BIN ? REACH_DESKTOP_DOCK_RECYCLE_BIN
           : spot == REACH_DOCK_DROP_REFUSED   ? REACH_DESKTOP_DOCK_REFUSED
                                               : REACH_DESKTOP_DOCK_NONE;
}

static void reach_host_route_dock_render_dragged(void *user, const reach_theme *theme,
                                                 reach_rect_f32 area, uint64_t parent_id,
                                                 uint64_t first_id,
                                                 reach_render_command_buffer *commands)
{
    auto *host = static_cast<reach_host *>(user);
    reach_desktop_icons_render_dragged(
        reach_host_feature_capsule<reach_desktop_icons>(
            host, reach_host_find_surface<reach_desktop_icons>(host)),
        theme, area, parent_id, first_id, commands);
}

void reach_host_clear_desktop_selection(reach_host *host)
{
    const auto id = reach_host_find_surface<reach_desktop_icons>(host);
    auto *icons = reach_host_feature_capsule<reach_desktop_icons>(host, id);
    if (icons != nullptr && reach_desktop_icons_leave(icons))
    {
        reach_host_notify_surface_route_change(host, id, 1, 1);
    }
}

void reach_host_bind_interfeature_routes(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_dock_routes dock = {};
    dock.user = host;
    dock.item_context_menu = reach_host_route_dock_item_context_menu;
    dock.item_hovered = reach_host_route_dock_item_hovered;
    dock.hover_takeover_seconds = reach_host_route_dock_hover_takeover_seconds;
    dock.item_windows_changed = reach_host_route_dock_windows_changed;
    dock.trigger_activated = reach_host_route_dock_trigger_activated;
    dock.render_dragged = reach_host_route_dock_render_dragged;
    reach_dock_set_routes(
        reach_host_feature_capsule<reach_dock>(host, reach_host_find_surface<reach_dock>(host)),
        &dock);

    reach_context_menu_routes window_preview = {};
    window_preview.user = host;
    window_preview.aim_expired = reach_host_route_window_preview_aim_expired;
    auto *preview_runtime =
        reach_host_surface_runtime(host, reach_host_find_surface<reach_window_preview>(host));
    if (preview_runtime != nullptr)
    {
        reach_context_menu_set_routes(static_cast<reach_context_menu *>(preview_runtime->capsule),
                                      &window_preview);
    }

    reach_context_menu_routes context_menu = {};
    context_menu.user = host;
    context_menu.open_submenu = reach_host_route_context_menu_open_submenu;
    reach_context_menu_set_routes(reach_host_feature_capsule<reach_context_menu>(
                                      host, reach_host_find_surface<reach_context_menu>(host)),
                                  &context_menu);

    reach_top_bar_routes top_bar = {};
    top_bar.user = host;
    top_bar.power_menu = reach_host_route_top_bar_power_menu;
    top_bar.quick_settings_activated = reach_host_route_top_bar_quick_settings_activated;
    top_bar.battery_activated = reach_host_route_top_bar_battery_activated;
    top_bar.notifications_activated = reach_host_route_top_bar_notifications_activated;
    top_bar.tray_overflow_activated = reach_host_route_top_bar_tray_overflow_activated;
    reach_top_bar_set_routes(reach_host_feature_capsule<reach_top_bar>(
                                 host, reach_host_find_surface<reach_top_bar>(host)),
                             &top_bar);

    reach_battery_routes battery = {};
    battery.user = host;
    battery.saver_pending_changed = reach_host_route_battery_saver_pending_changed;
    reach_battery_set_routes(reach_host_feature_capsule<reach_battery>(
                                 host, reach_host_find_surface<reach_battery>(host)),
                             &battery);

    reach_quick_settings_routes quick_settings = {};
    quick_settings.user = host;
    quick_settings.set_light_theme = reach_host_route_quick_settings_light_theme;
    quick_settings.set_night_light = reach_host_route_quick_settings_night_light;
    quick_settings.set_do_not_disturb = reach_host_route_quick_settings_do_not_disturb;
    reach_quick_settings_set_routes(reach_host_feature_capsule<reach_quick_settings>(
                                        host, reach_host_find_surface<reach_quick_settings>(host)),
                                    &quick_settings);

    reach_screenshot_routes screenshot = {};
    screenshot.user = host;
    screenshot.copied = reach_host_route_screenshot_copied;
    reach_screenshot_set_routes(reach_host_feature_capsule<reach_screenshot>(
                                    host, reach_host_find_surface<reach_screenshot>(host)),
                                &screenshot);

    reach_desktop_icons_routes desktop_icons = {};
    desktop_icons.user = host;
    desktop_icons.menu_failed = reach_host_route_desktop_menu_failed;
    desktop_icons.read_text = reach_host_route_desktop_read_text;
    desktop_icons.clipboard_has_files = reach_host_route_desktop_clipboard_has_files;
    desktop_icons.open_menu = reach_host_route_desktop_open_menu;
    desktop_icons.open_target = reach_host_route_desktop_open_target;
    desktop_icons.open_with = reach_host_route_desktop_open_with;
    desktop_icons.drag_over_dock = reach_host_route_desktop_drag_over_dock;
    reach_desktop_icons_set_routes(reach_host_feature_capsule<reach_desktop_icons>(
                                       host, reach_host_find_surface<reach_desktop_icons>(host)),
                                   &desktop_icons);

    reach_widgets_routes widgets = {};
    widgets.user = host;
    widgets.cards_changed = reach_host_route_widget_cards_changed;
    reach_widgets_set_routes(reach_host_feature_capsule<reach_widgets>(
                                 host, reach_host_find_surface<reach_widgets>(host)),
                             &widgets);

    reach_window_snap_routes window_snap = {};
    window_snap.user = host;
    window_snap.edge_menu = reach_host_route_window_snap_edge_menu;
    window_snap.layout_saved = reach_host_route_window_layout_saved;
    reach_window_snap_set_routes(reach_host_feature_capsule<reach_window_snap>(
                                     host, reach_host_find_surface<reach_window_snap>(host)),
                                 &window_snap);

    reach_stage_routes stage = {};
    stage.user = host;
    stage.desktop_hidden = reach_host_route_stage_desktop_hidden;
    reach_stage_set_routes(
        reach_host_feature_capsule<reach_stage>(host, reach_host_find_surface<reach_stage>(host)),
        &stage);
}

void reach_host_clear_interfeature_routes(reach_host *host)
{
    if (host != nullptr)
    {
        reach_dock_set_routes(
            reach_host_feature_capsule<reach_dock>(host, reach_host_find_surface<reach_dock>(host)),
            nullptr);
        auto *preview_runtime =
            reach_host_surface_runtime(host, reach_host_find_surface<reach_window_preview>(host));
        if (preview_runtime != nullptr)
        {
            reach_context_menu_set_routes(
                static_cast<reach_context_menu *>(preview_runtime->capsule), nullptr);
        }
        reach_context_menu_set_routes(reach_host_feature_capsule<reach_context_menu>(
                                          host, reach_host_find_surface<reach_context_menu>(host)),
                                      nullptr);
        reach_top_bar_set_routes(reach_host_feature_capsule<reach_top_bar>(
                                     host, reach_host_find_surface<reach_top_bar>(host)),
                                 nullptr);
        reach_quick_settings_set_routes(
            reach_host_feature_capsule<reach_quick_settings>(
                host, reach_host_find_surface<reach_quick_settings>(host)),
            nullptr);
        reach_battery_set_routes(reach_host_feature_capsule<reach_battery>(
                                     host, reach_host_find_surface<reach_battery>(host)),
                                 nullptr);
        reach_screenshot_set_routes(reach_host_feature_capsule<reach_screenshot>(
                                        host, reach_host_find_surface<reach_screenshot>(host)),
                                    nullptr);
        reach_widgets_set_routes(reach_host_feature_capsule<reach_widgets>(
                                     host, reach_host_find_surface<reach_widgets>(host)),
                                 nullptr);
        reach_desktop_icons_set_routes(
            reach_host_feature_capsule<reach_desktop_icons>(
                host, reach_host_find_surface<reach_desktop_icons>(host)),
            nullptr);
        reach_stage_set_routes(reach_host_feature_capsule<reach_stage>(
                                   host, reach_host_find_surface<reach_stage>(host)),
                               nullptr);
        reach_window_snap_set_routes(reach_host_feature_capsule<reach_window_snap>(
                                         host, reach_host_find_surface<reach_window_snap>(host)),
                                     nullptr);
    }
}
