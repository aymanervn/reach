#include "host_internal.h"

#include "reach/features/battery.h"
#include "reach/features/context_menu.h"
#include "reach/features/dock.h"
#include "reach/features/quick_settings.h"
#include "reach/features/stage.h"
#include "reach/features/screenshot.h"
#include "reach/features/system_hud.h"
#include "reach/features/top_bar.h"
#include "reach/features/widgets.h"
#include "reach/features/window_snap.h"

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
    (void)reach_host_redraw_registered_surface(host, dock_id);
    const int32_t opened =
        reach_host_open_menu(host, menu_id, &owner, REACH_POPUP_ACTIVATION_TOGGLE, request);
    reach_host_sync_window_preview_pointer(host);
    if (opened && reach_dock_retain_context_feedback(dock))
    {
        reach_host_mark_surface_dirty(host, dock_id);
    }
    (void)reach_host_redraw_registered_surface(host, dock_id);
}

static void reach_host_route_dock_item_hovered(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const auto menu_id = reach_host_find_surface<reach_window_preview>(host);
    const auto *runtime = reach_host_surface_runtime(host, menu_id);
    if (runtime == nullptr || request == nullptr)
    {
        return;
    }

    const int32_t open = reach_host_menu_holds_pointer(host, menu_id);
    const reach_feature_layout_anchor owner = reach_host_dock_item_anchor(host, request);
    reach_feature_layout_anchor current = {};
    if (open && reach_host_resolve_popup_owner(runtime, &current) &&
        reach_host_layout_anchor_equal(&current, &owner))
    {
        reach_host_refresh_menu(host, menu_id, &owner, request);
        reach_host_sync_window_preview_pointer(host);
        return;
    }
    if (!open &&
        reach_host_any_surface_open(host, reach_surface_class_bit(REACH_SURFACE_CLASS_TRANSIENT) |
                                              reach_surface_class_bit(REACH_SURFACE_CLASS_POPUP) |
                                              reach_surface_class_bit(REACH_SURFACE_CLASS_OVERLAY)))
    {
        return;
    }
    if (reach_host_open_menu(host, menu_id, &owner, REACH_POPUP_ACTIVATION_PASSIVE, request))
    {
        reach_host_sync_window_preview_pointer(host);
    }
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
    auto *runtime = reach_host_surface_runtime(host, reach_host_find_surface<reach_top_bar>(host));
    if (runtime == nullptr)
    {
        return;
    }
    reach_top_bar_set_battery_saver_pending(static_cast<reach_top_bar *>(runtime->capsule), pending,
                                            pending_enabled);
    reach_host_mark_surface_dirty(host, runtime->definition->id);
    host->dirty.render = 1;
}

static void reach_host_route_quick_settings_light_theme(void *user, int32_t light_theme)
{
    reach_host_set_light_theme(static_cast<reach_host *>(user), light_theme);
}

static void reach_host_route_quick_settings_night_light(void *user, int32_t enabled)
{
    reach_host_set_night_light(static_cast<reach_host *>(user), enabled);
}

static void reach_host_route_window_snap_edge_menu(void *user, const reach_menu_request *request)
{
    auto *host = static_cast<reach_host *>(user);
    const reach_feature_layout_anchor owner = {
        reach_host_find_surface<reach_window_snap_glass>(host), 0, 0, 0};
    (void)reach_host_open_menu(host, reach_host_find_surface<reach_context_menu>(host), &owner,
                               REACH_POPUP_ACTIVATION_TOGGLE, request);
}

static void reach_host_show_hud_message(reach_host *host, void (*show)(reach_system_hud *hud))
{
    auto *runtime =
        reach_host_surface_runtime(host, reach_host_find_surface<reach_system_hud>(host));
    if (runtime == nullptr)
    {
        return;
    }
    int32_t was_open = reach_host_surface_is_open(runtime);
    show(static_cast<reach_system_hud *>(runtime->capsule));
    if (!was_open && reach_host_surface_is_open(runtime))
    {
        reach_host_apply_surface_open_change(host, runtime, 1);
    }
    reach_feature_tick_result result = {};
    result.redraw = 1;
    result.relayout = 1;
    result.request_update = 1;
    reach_host_apply_feature_tick_result(host, runtime, &result);
}

static void reach_host_route_screenshot_copied(void *user)
{
    reach_host_show_hud_message(static_cast<reach_host *>(user),
                                reach_system_hud_show_screenshot_copied);
}

static void reach_host_route_window_layout_saved(void *user)
{
    reach_host_show_hud_message(static_cast<reach_host *>(user),
                                reach_system_hud_show_layout_saved);
}

static void reach_host_route_stage_desktop_hidden(void *user, int32_t hidden)
{
    reach_host *host = static_cast<reach_host *>(user);
    auto *runtime = reach_host_surface_runtime(host, reach_host_find_surface<reach_widgets>(host));
    if (runtime == nullptr ||
        !reach_widgets_set_desktop_hidden(static_cast<reach_widgets *>(runtime->capsule), hidden,
                                          host->theme))
    {
        return;
    }
    reach_feature_tick_result result = {};
    result.redraw = 1;
    result.request_update = 1;
    reach_host_apply_feature_tick_result(host, runtime, &result);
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

    reach_top_bar_routes top_bar = {};
    top_bar.user = host;
    top_bar.power_menu = reach_host_route_top_bar_power_menu;
    top_bar.quick_settings_activated = reach_host_route_top_bar_quick_settings_activated;
    top_bar.battery_activated = reach_host_route_top_bar_battery_activated;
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
    reach_quick_settings_set_routes(reach_host_feature_capsule<reach_quick_settings>(
                                        host, reach_host_find_surface<reach_quick_settings>(host)),
                                    &quick_settings);

    reach_screenshot_routes screenshot = {};
    screenshot.user = host;
    screenshot.copied = reach_host_route_screenshot_copied;
    reach_screenshot_set_routes(reach_host_feature_capsule<reach_screenshot>(
                                    host, reach_host_find_surface<reach_screenshot>(host)),
                                &screenshot);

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
        reach_stage_set_routes(reach_host_feature_capsule<reach_stage>(
                                   host, reach_host_find_surface<reach_stage>(host)),
                               nullptr);
        reach_window_snap_set_routes(reach_host_feature_capsule<reach_window_snap>(
                                         host, reach_host_find_surface<reach_window_snap>(host)),
                                     nullptr);
    }
}
