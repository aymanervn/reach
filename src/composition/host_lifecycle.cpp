#include "host_internal.h"

#include "reach/services/bluetooth.h"
#include "reach/services/clipboard.h"
#include "reach/services/clock.h"
#include "reach/services/config.h"
#include "reach/services/file_open.h"
#include "reach/services/icon_service.h"
#include "reach/services/idle_watch.h"
#include "reach/services/input_language.h"
#include "reach/services/night_light.h"
#include "reach/services/screen_time.h"
#include "reach/services/notifications.h"
#include "reach/services/power.h"
#include "reach/services/profile.h"
#include "reach/services/desktop_items.h"
#include "reach/services/item_drag.h"
#include "reach/services/item_menu.h"
#include "reach/services/recycle_bin.h"
#include "reach/services/screen_capture.h"
#include "reach/services/search.h"
#include "reach/services/system_stats.h"
#include "reach/services/system_status.h"
#include "reach/services/theme.h"
#include "reach/services/tray.h"
#include "reach/services/uwp_host.h"
#include "reach/services/wallpaper.h"
#include "reach/services/wallpaper_tone.h"
#include "reach/services/wifi.h"
#include "reach/services/window_parking.h"
#include "reach/services/window_tracking.h"

#include <memory>
#include <new>
#include <vector>

static void reach_host_on_config_service_ready_any_thread(void *user,
                                                          reach_config_service_event event)
{
    reach_host *host = static_cast<reach_host *>(user);
    if (host == nullptr)
    {
        return;
    }
    if (event == REACH_CONFIG_SERVICE_PERSIST_FAILED)
    {
        reach_log_error("Could not persist Reach configuration.");
        return;
    }
    if (event != REACH_CONFIG_SERVICE_SNAPSHOT_CHANGED)
    {
        return;
    }
    reach_host_post_event_any_thread(host, REACH_UI_EVENT_CONFIG_CHANGED);
}

static void reach_host_on_foreground_changed(void *user)
{
    REACH_ASSERT_UI_THREAD();
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_FOREGROUND_CHANGED);
}

static void reach_host_on_window_attention(void *user, reach_window_id window,
                                           reach_window_id root_owner)
{
    REACH_ASSERT_UI_THREAD();
    reach_host *host = static_cast<reach_host *>(user);
    if (reach_window_tracking_note_attention(host->window_tracking, window, root_owner) &&
        !reach_host_game_mode_enabled(host))
    {
        reach_host_request_update(host);
    }
}

static void reach_host_on_system_status_ready_any_thread(void *user)
{
    reach_host_post_feature_work_ready(static_cast<reach_host *>(user));
}

static void reach_host_on_system_stats_ready_any_thread(void *user)
{
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_SYSTEM_STATS_CHANGED);
}

static void reach_host_on_search_service_ready_any_thread(void *user)
{
    reach_host_post_feature_work_ready(static_cast<reach_host *>(user));
}

static void reach_host_on_icon_service_ready_any_thread(void *user)
{
    reach_host_post_feature_work_ready(static_cast<reach_host *>(user));
}

static void reach_host_on_app_control_notify_any_thread(void *user)
{
    reach_host_post_feature_work_ready(static_cast<reach_host *>(user));
}

static void reach_host_on_tray_changed(void *user)
{
    REACH_ASSERT_UI_THREAD();
    reach_host *host = static_cast<reach_host *>(user);
    if (reach_host_game_mode_enabled(host))
    {
        reach_host_drain_registered_render_resources(host);
    }
    else
    {
        reach_host_request_update(host);
    }
}

static void reach_host_on_feature_update_requested(void *user)
{
    REACH_ASSERT_UI_THREAD();
    reach_host_request_update(static_cast<reach_host *>(user));
}

static void reach_host_on_now_playing_ready_any_thread(void *user)
{
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_NOW_PLAYING_CHANGED);
}

static void reach_host_on_file_open_requested_any_thread(void *user)
{
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_FILE_OPEN_REQUESTED);
}

static void reach_host_on_wallpaper_tone_changed_any_thread(void *user)
{
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_WALLPAPER_TONE_CHANGED);
}

static void reach_host_on_wallpaper_frame_any_thread(void *user, const reach_wallpaper_frame *frame)
{
    if (frame == nullptr)
    {
        return;
    }
    reach_wallpaper_tone_service_notify_wallpaper_frame_any_thread(
        static_cast<reach_wallpaper_tone_service *>(user), frame);
}

static void reach_host_on_input_language_changed(void *user)
{
    REACH_ASSERT_UI_THREAD();
    reach_host_post_event_any_thread(static_cast<reach_host *>(user),
                                     REACH_UI_EVENT_INPUT_LANGUAGE_CHANGED);
}

void reach_host_stop_search_service(reach_host *host)
{
    if (host != nullptr)
    {
        reach_search_service_stop(host->search_service);
    }
}

reach_result reach_host_create_registered_features(reach_host *host)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index]];
        const auto &definition = *runtime.definition;
        if (runtime.links->capsule_owner != REACH_SURFACE_ID_INVALID)
        {
            runtime.capsule = host->feature_runtimes[runtime.links->capsule_owner].capsule;
        }
        else
        {
            const reach_result result = definition.factory.create(&runtime.capsule);
            if (result != REACH_OK)
            {
                return result;
            }
        }
        REACH_ASSERT(runtime.capsule != nullptr);
        if (runtime.capsule == nullptr)
        {
            return REACH_ERROR;
        }
        if (definition.capsule_ops->reset != nullptr)
        {
            definition.capsule_ops->reset(runtime.capsule);
        }
    }
    return REACH_OK;
}

void reach_host_destroy_registered_features(reach_host *host)
{
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index - 1]];
        if (runtime.capsule != nullptr && runtime.definition->factory.destroy != nullptr)
        {
            runtime.definition->factory.destroy(runtime.capsule);
        }
        runtime.capsule = nullptr;
    }
}

static void reach_host_detach_registered_features(reach_host *host)
{
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index - 1]];
        if (runtime.attached)
        {
            runtime.attached = false;
            runtime.definition->lifecycle.detach(runtime.capsule);
        }
    }
}

static reach_result
reach_host_attach_registered_features(reach_host *host,
                                      const reach_feature_dependencies *dependencies)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index]];
        if (runtime.capsule != nullptr && runtime.definition->lifecycle.attach != nullptr)
        {
            const reach_result result =
                runtime.definition->lifecycle.attach(runtime.capsule, dependencies);
            if (result != REACH_OK)
            {
                reach_host_detach_registered_features(host);
                return result;
            }
            runtime.attached = true;
        }
    }
    return REACH_OK;
}

static reach_result reach_host_start_registered_features(reach_host *host)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index]];
        if (runtime.capsule == nullptr)
        {
            continue;
        }
        if (runtime.definition->lifecycle.start != nullptr)
        {
            const reach_result result = runtime.definition->lifecycle.start(runtime.capsule);
            if (result != REACH_OK)
            {
                return result;
            }
        }
        runtime.started = true;
    }
    return REACH_OK;
}

static void reach_host_stop_registered_features(reach_host *host)
{
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto &runtime = host->feature_runtimes[host->feature_lifecycle_order[index - 1]];
        if (!runtime.started)
        {
            continue;
        }
        runtime.started = false;
        if (runtime.definition->lifecycle.stop != nullptr)
        {
            runtime.definition->lifecycle.stop(runtime.capsule);
            runtime.surface->dirty_flags = 1;
        }
    }
}

static void reach_host_on_input_source_event(void *user, const reach_ui_event *event);

static void reach_host_stop_runtime(reach_host *host, bool stop_workers)
{
    host->running = 0;
    host->game_mode_enabled = 0;
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.set_key_callback(host->desktop_host.host, nullptr, nullptr);
    }
    const auto started = host->started_ports;
    host->started_ports = {};

    reach_host_stop_registered_features(host);
    reach_host_destroy_input_areas(host);
    reach_host_stop_edge_reveals(host);
    if (stop_workers)
    {
        reach_host_stop_config_service(host);
        reach_host_stop_search_service(host);
        reach_icon_service_stop(host->icon_service);
        reach_host_release_work_area(host);
        reach_host_stop_app_control(host);
        reach_idle_watch_stop(host->idle_watch);
        reach_screen_time_stop(host->screen_time);
        reach_power_service_stop(host->power);
        reach_system_status_stop(host->system_status);
        reach_wifi_service_stop(host->wifi_service);
        reach_bluetooth_service_stop(host->bluetooth_service);
        reach_profile_service_stop(host->profile_service);
        reach_night_light_service_stop(host->night_light_service);
        reach_recycle_bin_stop(host->recycle_bin);
        reach_system_stats_stop(host->system_stats);
    }
    reach_desktop_items_stop(host->desktop_items);
    reach_item_menu_service_stop(host->item_menu);
    reach_item_drag_service_stop(host->item_drag);
    if (started.now_playing)
    {
        reach_now_playing_service_stop(host->now_playing_service);
    }
    if (started.clipboard)
    {
        reach_clipboard_service_stop(host->clipboard_service);
    }
    if (started.uwp_host)
    {
        reach_uwp_host_service_stop(host->uwp_host_service);
    }
    if (started.file_open)
    {
        reach_file_open_service_stop(host->file_open_service);
    }
    if (started.notifications)
    {
        reach_notification_service_stop(host->notification_service);
    }
    if (started.shell_window && host->shell_window.window != nullptr &&
        REACH_PORT_PRESENT(host->shell_window))
    {
        (void)host->shell_window.ops.set_event_callback(host->shell_window.window, nullptr,
                                                        nullptr);
    }
    if (started.system_controls &&
        REACH_FLAT_PORT_PRESENT(host->system_controls, get_network_state))
    {
        host->system_controls.stop_watching(host->system_controls.userdata);
    }
    if (started.audio_volume && REACH_FLAT_PORT_PRESENT(host->audio_volume, get_state))
    {
        host->audio_volume.stop_watching(host->audio_volume.userdata);
    }
    if (started.input_language)
    {
        reach_input_language_service_stop_watching(host->input_language);
    }
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto &binding = host->feature_runtimes[index - 1].event_binding;
        if (binding.runtime != nullptr)
        {
            auto &window = binding.runtime->surface->window;
            binding = {};
            (void)window.ops.set_event_callback(window.window, nullptr, nullptr);
        }
    }
    if (started.attention_watcher && REACH_PORT_PRESENT(host->attention_watcher))
    {
        (void)host->attention_watcher.ops.stop(host->attention_watcher.watcher);
    }
    if (started.foreground_watcher && REACH_PORT_PRESENT(host->foreground_watcher))
    {
        (void)host->foreground_watcher.ops.stop(host->foreground_watcher.watcher);
    }
    if (started.window_manager && REACH_PORT_PRESENT(host->window_manager))
    {
        (void)host->window_manager.ops.stop(host->window_manager.manager);
    }
    (void)reach_host_clear_desktop_blur(host);
    reach_host_hide_all_surfaces(host);
    if (started.wallpaper && REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        (void)host->wallpaper_surface.ops.hide(host->wallpaper_surface.surface);
    }
}

static void reach_host_cleanup(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_host_stop_runtime(host, true);
    reach_host_sync_popup_mouse_hook(host);
    reach_host_release_registered_render_resources(host);
    if (REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        host->wallpaper_surface.ops.set_frame_callback(host->wallpaper_surface.surface, nullptr,
                                                       nullptr);
    }
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.set_display_callback(host->desktop_host.host, nullptr, nullptr);
    }
    reach_host_clear_interfeature_routes(host);
    reach_host_detach_registered_features(host);
    reach_wallpaper_tone_service_destroy(host->wallpaper_tone_service);
    host->wallpaper_tone_service = nullptr;
    if (REACH_PORT_PRESENT(host->monitors))
    {
        host->monitors.ops.destroy(host->monitors.list);
    }
    reach_host_destroy_registered_surface_ports(host);
    reach_host_destroy_edge_reveals(host);
    if (host->shell_window.window != nullptr && REACH_PORT_PRESENT(host->shell_window))
    {
        host->shell_window.ops.destroy(host->shell_window.window);
    }
    host->shell_window = {};
    if (REACH_PORT_PRESENT(host->surface_stack))
    {
        host->surface_stack.ops.destroy(host->surface_stack.stack);
    }
    reach_profile_service_destroy(host->profile_service);
    host->profile_service = nullptr;
    reach_night_light_service_destroy(host->night_light_service);
    host->night_light_service = nullptr;
    reach_recycle_bin_destroy(host->recycle_bin);
    host->recycle_bin = nullptr;
    reach_desktop_items_destroy(host->desktop_items);
    host->desktop_items = nullptr;
    if (REACH_PORT_PRESENT(host->desktop_items_port))
    {
        host->desktop_items_port.ops.destroy(host->desktop_items_port.source);
    }
    host->desktop_items_port = {};
    reach_item_menu_service_destroy(host->item_menu);
    host->item_menu = nullptr;
    if (REACH_PORT_PRESENT(host->item_menu_port))
    {
        host->item_menu_port.ops.destroy(host->item_menu_port.menu);
    }
    host->item_menu_port = {};
    reach_item_drag_service_destroy(host->item_drag);
    host->item_drag = nullptr;
    if (REACH_PORT_PRESENT(host->item_drag_port))
    {
        host->item_drag_port.ops.destroy(host->item_drag_port.drag);
    }
    host->item_drag_port = {};
    if (REACH_PORT_PRESENT(host->image_loader))
    {
        host->image_loader.ops.destroy(host->image_loader.loader);
    }
    if (REACH_PORT_PRESENT(host->input_source))
    {
        host->input_source.ops.destroy(host->input_source.source);
    }
    reach_window_parking_destroy(host->window_parking);
    host->window_parking = nullptr;
    reach_window_layout_destroy(host->window_layout);
    host->window_layout = nullptr;
    reach_window_tracking_destroy(host->window_tracking);
    host->window_tracking = nullptr;
    if (REACH_PORT_PRESENT(host->attention_watcher))
    {
        host->attention_watcher.ops.destroy(host->attention_watcher.watcher);
    }
    if (REACH_PORT_PRESENT(host->foreground_watcher))
    {
        host->foreground_watcher.ops.destroy(host->foreground_watcher.watcher);
    }
    if (REACH_PORT_PRESENT(host->window_manager))
    {
        host->window_manager.ops.destroy(host->window_manager.manager);
    }
    if (REACH_PORT_PRESENT(host->application_resolver))
    {
        host->application_resolver.ops.destroy(host->application_resolver.resolver);
    }
    reach_config_service_destroy(host->config_service);
    host->config_service = nullptr;
    if (REACH_PORT_PRESENT(host->config_store))
    {
        host->config_store.ops.destroy(host->config_store.store);
    }
    reach_tray_service_destroy(host->tray_service);
    host->tray_service = nullptr;
    reach_search_service_destroy(host->search_service);
    host->search_service = nullptr;
    reach_system_status_destroy(host->system_status);
    host->system_status = nullptr;
    reach_wifi_service_destroy(host->wifi_service);
    host->wifi_service = nullptr;
    reach_bluetooth_service_destroy(host->bluetooth_service);
    host->bluetooth_service = nullptr;
    reach_notification_service_destroy(host->notification_service);
    host->notification_service = nullptr;
    if (REACH_FLAT_PORT_PRESENT(host->notification_listener, start))
    {
        host->notification_listener.destroy(host->notification_listener.userdata);
    }
    if (REACH_FLAT_PORT_PRESENT(host->system_sound, play))
    {
        host->system_sound.destroy(host->system_sound.userdata);
    }
    host->notification_listener = {};
    host->system_sound = {};
    reach_system_stats_destroy(host->system_stats);
    host->system_stats = nullptr;
    reach_screen_time_destroy(host->screen_time);
    host->screen_time = nullptr;
    if (REACH_PORT_PRESENT(host->screen_time_store))
    {
        host->screen_time_store.ops.destroy(host->screen_time_store.store);
    }
    host->screen_time_store = {};
    reach_clock_destroy(host->clock);
    host->clock = nullptr;
    reach_input_language_service_destroy(host->input_language);
    host->input_language = nullptr;
    reach_now_playing_service_destroy(host->now_playing_service);
    host->now_playing_service = nullptr;
    reach_uwp_host_service_destroy(host->uwp_host_service);
    host->uwp_host_service = nullptr;
    if (REACH_PORT_PRESENT(host->uwp_host))
    {
        host->uwp_host.ops.destroy(host->uwp_host.host);
    }
    host->uwp_host = {};
    reach_file_open_service_destroy(host->file_open_service);
    host->file_open_service = nullptr;
    if (REACH_PORT_PRESENT(host->search_provider))
    {
        host->search_provider.ops.destroy(host->search_provider.provider);
    }
    reach_app_control_destroy(host->app_control);
    host->app_control = nullptr;
    if (REACH_PORT_PRESENT(host->app_launcher))
    {
        host->app_launcher.ops.destroy(host->app_launcher.launcher);
    }
    if (REACH_PORT_PRESENT(host->terminal_launcher))
    {
        host->terminal_launcher.ops.destroy(host->terminal_launcher.launcher);
    }
    if (REACH_PORT_PRESENT(host->file_browser))
    {
        host->file_browser.ops.destroy(host->file_browser.browser);
    }
    if (REACH_PORT_PRESENT(host->settings_launcher))
    {
        host->settings_launcher.ops.destroy(host->settings_launcher.launcher);
    }
    reach_icon_service_destroy(host->icon_service);
    host->icon_service = nullptr;
    reach_wallpaper_destroy(host->wallpaper);
    host->wallpaper = nullptr;
    reach_host_destroy_registered_features(host);
    if (REACH_PORT_PRESENT(host->wallpaper_service))
    {
        host->wallpaper_service.ops.destroy(host->wallpaper_service.service);
    }
    if (REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        host->wallpaper_surface.ops.destroy(host->wallpaper_surface.surface);
    }
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.destroy(host->desktop_host.host);
    }
    if (REACH_FLAT_PORT_PRESENT(host->popup_capture, sync_mouse_hook))
    {
        host->popup_capture.destroy(host->popup_capture.userdata);
    }
    reach_idle_watch_destroy(host->idle_watch);
    host->idle_watch = nullptr;
    reach_power_service_destroy(host->power);
    host->power = nullptr;
    reach_theme_service_destroy(host->theme);
    host->theme = nullptr;
    if (REACH_PORT_PRESENT(host->power_session))
    {
        host->power_session.ops.destroy(host->power_session.session);
    }
    if (REACH_FLAT_PORT_PRESENT(host->audio_volume, get_state))
    {
        host->audio_volume.destroy(host->audio_volume.userdata);
    }
    if (REACH_FLAT_PORT_PRESENT(host->system_controls, get_network_state))
    {
        host->system_controls.destroy(host->system_controls.userdata);
    }
    if (REACH_FLAT_PORT_PRESENT(host->media_controls, get_state))
    {
        host->media_controls.destroy(host->media_controls.userdata);
    }
    reach_clipboard_service_destroy(host->clipboard_service);
    host->clipboard_service = nullptr;
    if (REACH_PORT_PRESENT(host->clipboard))
    {
        host->clipboard.ops.destroy(host->clipboard.provider);
    }
    if (REACH_PORT_PRESENT(host->file_handlers))
    {
        host->file_handlers.ops.destroy(host->file_handlers.provider);
    }
    reach_screen_capture_service_destroy(host->screen_capture_service);
    host->screen_capture_service = nullptr;
    if (REACH_PORT_PRESENT(host->screen_capture))
    {
        host->screen_capture.ops.destroy(host->screen_capture.capture);
    }

    host->monitors = {};
    host->popup_capture = {};
    host->screen_hotspots = {};
    host->surface_stack = {};
    host->desktop_host = {};
    host->image_loader = {};
    host->pointer_move_initialized = 0;
    host->input_source = {};
    host->window_manager = {};
    host->application_resolver = {};
    host->foreground_watcher = {};
    host->attention_watcher = {};
    host->config_store = {};
    host->tray_service = nullptr;
    host->search_provider = {};
    host->app_launcher = {};
    host->terminal_launcher = {};
    host->file_browser = {};
    host->settings_launcher = {};
    host->icon_service = nullptr;
    host->wallpaper_service = {};
    host->wallpaper_surface = {};
    host->wallpaper = nullptr;
    host->power_session = {};
    host->screen_time_store = {};
    host->audio_volume = {};
    host->system_controls = {};
    host->media_controls = {};
    host->now_playing_service = nullptr;
    host->clipboard = {};
    host->file_handlers = {};
    host->screen_capture = {};
    host->system_change_flags.store(0);
    host->audio_volume_changed.store(0);
}

reach_result reach_host_create_with_dependencies(const reach_host_desc *desc,
                                                 reach_host_dependencies *taken_on_success,
                                                 reach_host **out_shell)
{
    reach_ui_thread_bind();
    REACH_ASSERT(taken_on_success != nullptr);
    if (out_shell == nullptr || taken_on_success == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_shell = nullptr;
    reach_host *host = new (std::nothrow) reach_host();
    if (host == nullptr)
    {
        return REACH_ERROR;
    }

    reach_result result = reach_host_init_feature_registry(host);
    if (result == REACH_OK)
    {
        result = reach_host_create_registered_features(host);
    }

    if (result == REACH_OK)
    {
        result = reach_host_create_registered_surface_ports(host, taken_on_success);
    }
    host->screen_hotspots = taken_on_success->screen_hotspots;
    host->input_window_factory = {taken_on_success->surface_factory_user,
                                  taken_on_success->create_input_window};
    if (result == REACH_OK && host->input_window_factory.create != nullptr)
    {
        (void)host->input_window_factory.create(host->input_window_factory.user,
                                                REACH_WINDOW_SESSION_EVENTS |
                                                    REACH_WINDOW_DESKTOP_MINIMIZE_SUPPORT,
                                                &host->shell_window);
    }
    if (result == REACH_OK)
    {
        result = reach_host_create_edge_reveals(host);
    }
    if (result == REACH_OK)
    {
        result = reach_host_init_layout(host);
    }
    if (result != REACH_OK)
    {
        reach_host_destroy_edge_reveals(host);
        if (host->shell_window.window != nullptr && REACH_PORT_PRESENT(host->shell_window))
        {
            host->shell_window.ops.destroy(host->shell_window.window);
        }
        host->shell_window = {};
        reach_host_destroy_registered_surface_ports(host);
        reach_host_destroy_registered_features(host);
        delete host;
        return result;
    }

    const reach_host_dependencies moved_dependencies = *taken_on_success;
    *taken_on_success = {};
    const auto *dependencies = &moved_dependencies;

    host->surface_stack = dependencies->surface_stack;
    host->desktop_host = dependencies->desktop_host;
    host->image_loader = dependencies->image_loader;
    host->input_source = dependencies->input_source;
    host->monitors = dependencies->monitors;
    host->owns_shell = desc != nullptr && desc->owns_shell;
    host->window_manager = dependencies->window_manager;
    host->application_resolver = dependencies->application_resolver;
    host->foreground_watcher = dependencies->foreground_watcher;
    host->attention_watcher = dependencies->attention_watcher;
    host->config_store = dependencies->config_store;
    host->search_provider = dependencies->search_provider;
    host->app_launcher = dependencies->app_launcher;
    host->terminal_launcher = dependencies->terminal_launcher;
    host->file_browser = dependencies->file_browser;
    host->settings_launcher = dependencies->settings_launcher;
    host->wallpaper_service = dependencies->wallpaper_service;
    host->wallpaper_surface = dependencies->wallpaper_surface;
    host->popup_capture = dependencies->popup_capture;
    host->power_session = dependencies->power_session;
    host->screen_time_store = dependencies->screen_time_store;
    host->audio_volume = dependencies->audio_volume;
    host->system_controls = dependencies->system_controls;
    host->media_controls = dependencies->media_controls;
    host->notification_listener = dependencies->notification_listener;
    host->system_sound = dependencies->system_sound;
    host->clipboard = dependencies->clipboard;
    host->desktop_items_port = dependencies->desktop_items;
    host->item_menu_port = dependencies->item_menu;
    host->item_drag_port = dependencies->item_drag;
    host->file_handlers = dependencies->file_handlers;
    host->screen_capture = dependencies->screen_capture;
    host->uwp_host = dependencies->uwp_host;

    host->window_tracking = nullptr;
    if (result == REACH_OK &&
        reach_window_tracking_create(host->window_manager, &host->window_tracking) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->config_service = nullptr;
    if (result == REACH_OK)
    {
        if (reach_config_service_create(host->config_store,
                                        reach_host_on_config_service_ready_any_thread, host,
                                        &host->config_service) != REACH_OK)
        {
            result = REACH_ERROR;
        }
        else
        {
            std::unique_ptr<reach_config_snapshot> loaded(new (std::nothrow)
                                                              reach_config_snapshot{});
            if (loaded != nullptr &&
                reach_config_service_snapshot(host->config_service, loaded.get()) == REACH_OK)
            {
                (void)reach_copy_utf16(host->config_version_at_start, 32, loaded->version);
            }
            (void)reach_config_service_ensure_defaults(host->config_service);
        }
    }
    host->tray_service = nullptr;
    if (result != REACH_OK ||
        reach_tray_service_create(dependencies->tray_provider, &host->tray_service) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->tray_provider))
        {
            dependencies->tray_provider.ops.destroy(dependencies->tray_provider.provider);
        }
        result = REACH_ERROR;
    }
    else
    {
        reach_tray_service_set_changed_callback(host->tray_service, reach_host_on_tray_changed,
                                                host);
    }
    host->search_service = nullptr;
    if (result == REACH_OK &&
        reach_search_service_create(host->search_provider,
                                    reach_host_on_search_service_ready_any_thread, host,
                                    &host->search_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->app_control = nullptr;
    if (result == REACH_OK &&
        reach_app_control_create(host->app_launcher, host->terminal_launcher, host->file_browser,
                                 host->window_manager, reach_host_on_app_control_notify_any_thread,
                                 host, &host->app_control) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->window_layout = nullptr;
    if (result == REACH_OK &&
        reach_window_layout_create(host->app_control, host->window_tracking, host->config_service,
                                   host->application_resolver, &host->window_layout) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->window_parking = nullptr;
    if (result == REACH_OK &&
        reach_window_parking_create(host->window_tracking, host->app_control, host->desktop_host,
                                    &host->window_parking) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->icon_service = nullptr;
    if (result != REACH_OK ||
        reach_icon_service_create(dependencies->icon_provider, &host->icon_service) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->icon_provider))
        {
            dependencies->icon_provider.ops.destroy(dependencies->icon_provider.provider);
        }
        result = REACH_ERROR;
    }
    else
    {
        reach_icon_service_set_notify(host->icon_service,
                                      reach_host_on_icon_service_ready_any_thread, host);
    }

    host->wallpaper = nullptr;
    if (result == REACH_OK &&
        reach_wallpaper_create(host->wallpaper_service, host->wallpaper_surface,
                               &host->wallpaper) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->theme = nullptr;
    if (result == REACH_OK && reach_theme_service_create(&host->theme) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->power = nullptr;
    if (result == REACH_OK &&
        reach_power_service_create(host->power_session, &host->power) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->idle_watch = nullptr;
    if (result == REACH_OK &&
        reach_idle_watch_create(host->power_session, &host->idle_watch) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->system_status = nullptr;
    if (result == REACH_OK &&
        reach_system_status_create(host->audio_volume, host->system_controls,
                                   reach_host_on_system_status_ready_any_thread, host,
                                   &host->system_status) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->wifi_service = nullptr;
    if (result != REACH_OK ||
        reach_wifi_service_create(dependencies->wifi, reach_host_on_system_status_ready_any_thread,
                                  host, &host->wifi_service) != REACH_OK)
    {
        if (REACH_FLAT_PORT_PRESENT(dependencies->wifi, thread_attach_on_worker))
        {
            dependencies->wifi.destroy(dependencies->wifi.userdata);
        }
        result = REACH_ERROR;
    }
    host->bluetooth_service = nullptr;
    if (result != REACH_OK ||
        reach_bluetooth_service_create(dependencies->bluetooth,
                                       reach_host_on_system_status_ready_any_thread, host,
                                       &host->bluetooth_service) != REACH_OK)
    {
        if (REACH_FLAT_PORT_PRESENT(dependencies->bluetooth, thread_attach_on_worker))
        {
            dependencies->bluetooth.destroy(dependencies->bluetooth.userdata);
        }
        result = REACH_ERROR;
    }
    host->notification_service = nullptr;
    if (result != REACH_OK ||
        reach_notification_service_create(host->notification_listener, host->system_sound,
                                          &host->application_resolver,
                                          reach_host_on_system_status_ready_any_thread, host,
                                          &host->notification_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->recycle_bin = nullptr;
    if (result != REACH_OK || reach_recycle_bin_create(dependencies->recycle_bin,
                                                       reach_host_on_system_status_ready_any_thread,
                                                       host, &host->recycle_bin) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->recycle_bin))
        {
            dependencies->recycle_bin.ops.destroy(dependencies->recycle_bin.source);
        }
        result = REACH_ERROR;
    }
    host->desktop_items = nullptr;
    if (result != REACH_OK ||
        reach_desktop_items_create(dependencies->desktop_items,
                                   reach_host_on_system_status_ready_any_thread, host,
                                   &host->desktop_items) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->item_menu = nullptr;
    if (result != REACH_OK ||
        reach_item_menu_service_create(dependencies->item_menu,
                                       reach_host_on_system_status_ready_any_thread, host,
                                       &host->item_menu) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->item_drag = nullptr;
    if (result != REACH_OK ||
        reach_item_drag_service_create(dependencies->item_drag,
                                       reach_host_on_system_status_ready_any_thread, host,
                                       &host->item_drag) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->profile_service = nullptr;
    if (result != REACH_OK ||
        reach_profile_service_create(dependencies->user_account,
                                     reach_host_on_system_status_ready_any_thread, host,
                                     &host->profile_service) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->user_account))
        {
            dependencies->user_account.ops.destroy(dependencies->user_account.account);
        }
        result = REACH_ERROR;
    }
    host->night_light_service = nullptr;
    if (result == REACH_OK &&
        reach_night_light_service_create(dependencies->display_tint,
                                         reach_host_on_system_status_ready_any_thread, host,
                                         &host->night_light_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->system_stats = nullptr;
    if (result != REACH_OK || reach_system_stats_create(dependencies->system_stats,
                                                        reach_host_on_system_stats_ready_any_thread,
                                                        host, &host->system_stats) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->system_stats))
        {
            dependencies->system_stats.ops.destroy(dependencies->system_stats.source);
        }
        result = REACH_ERROR;
    }
    else
    {
        reach_system_stats_set_enabled(host->system_stats, 1);
    }
    host->clock = nullptr;
    if (result != REACH_OK || reach_clock_create(dependencies->clock, &host->clock) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->clock))
        {
            dependencies->clock.ops.destroy(dependencies->clock.source);
        }
        result = REACH_ERROR;
    }
    host->screen_time = nullptr;
    if (result == REACH_OK &&
        reach_screen_time_create(host->screen_time_store, host->power_session, dependencies->clock,
                                 &host->screen_time) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->input_language = nullptr;
    if (result != REACH_OK || reach_input_language_service_create(
                                  dependencies->input_language, &host->input_language) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->input_language))
        {
            dependencies->input_language.ops.destroy(dependencies->input_language.language);
        }
        result = REACH_ERROR;
    }
    host->clipboard_service = nullptr;
    if (result == REACH_OK)
    {
        (void)reach_clipboard_service_create(host->clipboard,
                                             reach_host_on_feature_update_requested, host,
                                             &host->clipboard_service);
    }
    host->screen_capture_service = nullptr;
    if (result == REACH_OK && reach_screen_capture_service_create(
                                  host->screen_capture, &host->screen_capture_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->now_playing_service = nullptr;
    if (result == REACH_OK && reach_now_playing_service_create(
                                  host->media_controls, reach_host_on_now_playing_ready_any_thread,
                                  host, &host->now_playing_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->uwp_host_service = nullptr;
    if (result == REACH_OK &&
        reach_uwp_host_service_create(host->uwp_host, &host->uwp_host_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->file_open_service = nullptr;
    if (result == REACH_OK && reach_file_open_service_create(
                                  host->file_handlers, reach_host_on_file_open_requested_any_thread,
                                  host, &host->file_open_service) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    host->wallpaper_tone_service = nullptr;
    if (result != REACH_OK ||
        reach_wallpaper_tone_service_create(dependencies->wallpaper_luminance,
                                            reach_host_on_wallpaper_tone_changed_any_thread, host,
                                            &host->wallpaper_tone_service) != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies->wallpaper_luminance))
        {
            dependencies->wallpaper_luminance.ops.destroy(dependencies->wallpaper_luminance.impl);
        }
        result = REACH_ERROR;
    }
    else if (REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        host->wallpaper_surface.ops.set_frame_callback(host->wallpaper_surface.surface,
                                                       reach_host_on_wallpaper_frame_any_thread,
                                                       host->wallpaper_tone_service);
    }
    uint16_t terminal_icon_ref[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
    if (result == REACH_OK && REACH_PORT_PRESENT(host->terminal_launcher))
    {
        (void)host->terminal_launcher.ops.icon_ref(
            host->terminal_launcher.launcher, terminal_icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY);
    }
    reach_feature_dependencies feature_dependencies = {};
    feature_dependencies.search = host->search_service;
    feature_dependencies.icons = host->icon_service;
    feature_dependencies.windows = host->window_tracking;
    feature_dependencies.now_playing = host->now_playing_service;
    feature_dependencies.system_stats = host->system_stats;
    feature_dependencies.clock = host->clock;
    feature_dependencies.input_language = host->input_language;
    feature_dependencies.tray = host->tray_service;
    feature_dependencies.app_control = host->app_control;
    feature_dependencies.system_status = host->system_status;
    feature_dependencies.wifi = host->wifi_service;
    feature_dependencies.bluetooth = host->bluetooth_service;
    feature_dependencies.profile = host->profile_service;
    feature_dependencies.night_light = host->night_light_service;
    feature_dependencies.power = host->power;
    feature_dependencies.clipboard = host->clipboard_service;
    feature_dependencies.terminal_icon_ref = terminal_icon_ref;
    feature_dependencies.screen_capture = host->screen_capture_service;
    feature_dependencies.config = host->config_service;
    feature_dependencies.recycle_bin = host->recycle_bin;
    feature_dependencies.desktop_items = host->desktop_items;
    feature_dependencies.item_menu = host->item_menu;
    feature_dependencies.item_drag = host->item_drag;
    feature_dependencies.wallpaper_tone = host->wallpaper_tone_service;
    feature_dependencies.file_open = host->file_open_service;
    feature_dependencies.window_layout = host->window_layout;
    feature_dependencies.notifications = host->notification_service;
    if (result == REACH_OK)
    {
        result = reach_host_attach_registered_features(host, &feature_dependencies);
    }
    if (result == REACH_OK)
    {
        reach_host_bind_interfeature_routes(host);
        reach_system_status_refresh_system(host->system_status, 0);
        if (host->theme != nullptr)
        {
            reach_window_layout_set_edge_color(
                host->window_layout, reach_theme_service_theme(host->theme)->surface.base);
        }
    }

    if (result == REACH_OK && host->monitors.list == nullptr)
    {
        result = REACH_INVALID_ARGUMENT;
    }

    if (result == REACH_OK)
    {
        std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
        if (snapshot == nullptr)
        {
            result = REACH_ERROR;
        }
        else if (reach_config_service_snapshot(host->config_service, snapshot.get()) == REACH_OK)
        {
            reach_host_notify_config_changed(host, snapshot.get());
            (void)reach_host_set_pinned_apps(host, snapshot->pinned_apps,
                                             snapshot->pinned_app_count);
            reach_host_notify_pinned_apps_changed(host);
            reach_host_seed_or_apply_wallpaper(host, snapshot.get());
            if (snapshot->power_shutdown_minutes != 0 || snapshot->power_restart_minutes != 0)
            {
                snapshot->power_shutdown_minutes = 0;
                snapshot->power_restart_minutes = 0;
                reach_config_power_settings power = {};
                power.screen_off_minutes = snapshot->power_screen_off_minutes;
                power.sleep_minutes = snapshot->power_sleep_minutes;
                power.lock_minutes = snapshot->power_lock_minutes;
                power.shutdown_minutes = snapshot->power_shutdown_minutes;
                power.restart_minutes = snapshot->power_restart_minutes;
                power.sleep_wait_apps = snapshot->power_sleep_wait_apps;
                power.shutdown_wait_apps = snapshot->power_shutdown_wait_apps;
                power.restart_wait_apps = snapshot->power_restart_wait_apps;
                (void)reach_config_service_set_power(host->config_service, &power);
            }
            reach_host_apply_power_config(host, snapshot.get());
            reach_host_apply_display_config(host, snapshot.get());
            reach_host_apply_notification_config(host, snapshot.get());
            reach_screen_time_set_enabled(host->screen_time, snapshot->screen_time);
        }
    }
    if (result != REACH_OK)
    {
        reach_host_cleanup(host);
        delete host;
        *out_shell = nullptr;
        return result;
    }
    host->dirty.layout = 1;
    host->dirty.render = 1;
    host->dirty.monitors = 1;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        host->feature_runtimes[index].surface->dirty_flags = 1;
    }
    *out_shell = host;
    return REACH_OK;
}

void reach_host_destroy(reach_host *host)
{
    REACH_ASSERT_UI_THREAD();
    if (host == nullptr)
    {
        return;
    }

    reach_host_cleanup(host);
    delete host;
}

void reach_host_set_initial_foreground(reach_host *host, uintptr_t window)
{
    if (host == nullptr)
    {
        return;
    }

    reach_window_tracking_note_foreground(host->window_tracking, window);
}

static void reach_host_clear_unclaimed_work_areas(reach_host *host)
{
    if (!host->owns_shell || !REACH_PORT_PRESENT(host->monitors))
    {
        return;
    }

    size_t count = host->monitors.ops.count(host->monitors.list);
    for (size_t index = 0; index < count; ++index)
    {
        reach_monitor_info monitor = {};
        if (!host->monitors.ops.get(host->monitors.list, index, &monitor) || monitor.primary)
        {
            continue;
        }
        const reach_rect_i32 bounds = monitor.bounds;
        const reach_rect_i32 work_area = monitor.work_area;
        if (work_area.left != bounds.left || work_area.top != bounds.top ||
            work_area.right != bounds.right || work_area.bottom != bounds.bottom)
        {
            (void)host->monitors.ops.set_work_area(host->monitors.list, bounds, bounds);
        }
    }
}

static void reach_host_on_desktop_key_any_thread(void *user, reach_ui_event event)
{
    const auto *target = static_cast<const reach_platform_window_port *>(user);
    if (target == nullptr || !REACH_PORT_PRESENT(*target) ||
        target->ops.post_ui_event_any_thread(target->window, &event) != REACH_OK)
    {
        reach_log_error("a key press could not be delivered");
    }
}

static void reach_host_bind_desktop_input(reach_host *host)
{
    std::vector<reach_window_id> windows;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_surface_id id = host->feature_lifecycle_order[index];
        const auto &runtime = host->feature_runtimes[id];
        const auto *surface = runtime.surface;
        if (surface == nullptr || !REACH_PORT_PRESENT(surface->window))
        {
            continue;
        }
        if (runtime.definition->surface.forwards_desktop_keys)
        {
            host->desktop_key_target = surface->window;
        }
        if (!runtime.definition->surface.accepts_item_drop)
        {
            continue;
        }
        windows.push_back(surface->window.ops.native_id(surface->window.window));
        const auto *edge = reach_host_edge_reveal_for_surface(host, id);
        if (edge != nullptr && REACH_PORT_PRESENT(edge->port))
        {
            windows.push_back(edge->port.ops.native_id(edge->port.hotspot));
        }
    }
    reach_item_drag_service_start(host->item_drag, windows.data(), windows.size());
}

static reach_result reach_host_start_runtime(reach_host *host)
{
    reach_host_clear_unclaimed_work_areas(host);

    reach_result result = REACH_OK;
    if (REACH_PORT_PRESENT(host->window_manager))
    {
        result = host->window_manager.ops.start(host->window_manager.manager);
        if (result != REACH_OK)
        {
            return result;
        }
        host->started_ports.window_manager = true;
    }

    if (REACH_PORT_PRESENT(host->foreground_watcher))
    {
        host->started_ports.foreground_watcher =
            host->foreground_watcher.ops.start(host->foreground_watcher.watcher,
                                               reach_host_on_foreground_changed, host) == REACH_OK;
    }
    if (REACH_PORT_PRESENT(host->attention_watcher))
    {
        host->started_ports.attention_watcher =
            host->attention_watcher.ops.start(host->attention_watcher.watcher,
                                              reach_host_on_window_attention, host) == REACH_OK;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        reach_surface_runtime *surface = runtime->surface;
        if (surface == nullptr || !REACH_PORT_PRESENT(surface->window))
        {
            continue;
        }
        runtime->event_binding = {host, runtime};
        result = surface->window.ops.set_event_callback(surface->window.window,
                                                        reach_host_on_registered_surface_event,
                                                        &runtime->event_binding);
        if (result != REACH_OK)
        {
            runtime->event_binding = {};
            return result;
        }
    }
    result = reach_host_start_registered_features(host);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_host_sync_pointer_move_subscriptions(host);
    result = reach_host_start_edge_reveals(host);
    if (result != REACH_OK)
    {
        return result;
    }
    (void)reach_idle_watch_start(host->idle_watch);
    reach_screen_time_start(host->screen_time);
    (void)reach_wifi_service_start(host->wifi_service);
    (void)reach_bluetooth_service_start(host->bluetooth_service);
    host->started_ports.notifications =
        reach_notification_service_start(host->notification_service) == REACH_OK;
    reach_item_menu_service_start(host->item_menu);
    reach_desktop_items_start(host->desktop_items);
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.set_key_callback(host->desktop_host.host, nullptr, nullptr);
    }
    host->desktop_key_target = {};
    reach_host_bind_desktop_input(host);
    if (REACH_PORT_PRESENT(host->desktop_host))
    {
        host->desktop_host.ops.set_key_callback(host->desktop_host.host,
                                                reach_host_on_desktop_key_any_thread,
                                                &host->desktop_key_target);
    }
    (void)reach_system_stats_start(host->system_stats);
    reach_night_light_service_reapply(host->night_light_service);
    if (REACH_FLAT_PORT_PRESENT(host->system_controls, get_network_state))
    {
        host->started_ports.system_controls =
            host->system_controls.start_watching(host->system_controls.userdata,
                                                 reach_host_on_system_controls_changed_any_thread,
                                                 host) == REACH_OK;
    }
    if (REACH_FLAT_PORT_PRESENT(host->audio_volume, get_state))
    {
        host->started_ports.audio_volume =
            host->audio_volume.start_watching(host->audio_volume.userdata,
                                              reach_host_on_audio_volume_changed_any_thread,
                                              host) == REACH_OK;
    }
    reach_system_status_refresh_audio(host->system_status);
    host->started_ports.input_language =
        reach_input_language_service_start_watching(
            host->input_language, reach_host_on_input_language_changed, host) == REACH_OK;
    (void)reach_input_language_service_refresh(host->input_language,
                                               reach_host_foreground_window(host));
    if (host->shell_window.window != nullptr && REACH_PORT_PRESENT(host->shell_window))
    {
        host->started_ports.shell_window =
            host->shell_window.ops.set_event_callback(
                host->shell_window.window, reach_host_on_input_source_event, host) == REACH_OK;
    }
    result = reach_now_playing_service_start(host->now_playing_service);
    if (result != REACH_OK)
    {
        return result;
    }
    host->started_ports.now_playing = true;
    host->started_ports.clipboard =
        reach_clipboard_service_start(host->clipboard_service) == REACH_OK;
    host->started_ports.file_open =
        reach_file_open_service_start(host->file_open_service) == REACH_OK;
    host->started_ports.uwp_host = reach_uwp_host_service_start(host->uwp_host_service) == REACH_OK;

    if (REACH_PORT_PRESENT(host->wallpaper_surface))
    {
        result = host->wallpaper_surface.ops.show(host->wallpaper_surface.surface);
        if (result != REACH_OK)
        {
            return result;
        }
        host->started_ports.wallpaper = true;
    }

    uintptr_t startup_foreground = reach_host_foreground_window(host);
    if (startup_foreground != 0 &&
        !reach_window_tracking_window_is_offscreen(host->window_tracking, startup_foreground))
    {
        if (REACH_PORT_PRESENT(host->window_manager))
        {
            (void)host->window_manager.ops.activate(host->window_manager.manager,
                                                    startup_foreground);
        }
    }

    host->running = 1;
    reach_wallpaper_tone_service_request_measure(host->wallpaper_tone_service);
    host->game_mode_enabled = 0;
    host->dirty.layout = 1;
    host->dirty.render = 1;
    host->dirty.monitors = 1;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        host->feature_runtimes[index].surface->dirty_flags = 1;
    }
    return REACH_OK;
}

static void reach_host_on_input_source_event(void *user, const reach_ui_event *event)
{
    REACH_ASSERT_UI_THREAD();
    reach_host *host = static_cast<reach_host *>(user);
    if (host != nullptr)
    {
        (void)reach_host_handle_event(host, event);
    }
}

int32_t reach_host_is_running(const reach_host *host)
{
    return host != nullptr && host->running ? 1 : 0;
}

const uint16_t *reach_host_config_version_at_start(const reach_host *host)
{
    return host != nullptr ? host->config_version_at_start : nullptr;
}

reach_result reach_host_set_config_version(reach_host *host, const uint16_t *version)
{
    if (host == nullptr || host->config_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_config_service_set_version(host->config_service, version);
}

reach_result reach_host_start(reach_host *host)
{
    REACH_ASSERT_UI_THREAD();
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (host->running)
    {
        return REACH_OK;
    }
    reach_result result = reach_host_start_runtime(host);
    if (result == REACH_OK && REACH_PORT_PRESENT(host->input_source))
    {
        result = host->input_source.ops.start(host->input_source.source,
                                              reach_host_on_input_source_event, host);
        if (result != REACH_OK && REACH_PORT_PRESENT(host->input_source))
        {
            (void)host->input_source.ops.stop(host->input_source.source);
        }
    }
    if (result != REACH_OK)
    {
        reach_host_stop_runtime(host, false);
    }
    return result;
}

reach_result reach_host_stop(reach_host *host)
{
    REACH_ASSERT_UI_THREAD();
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (!host->running)
    {
        return REACH_OK;
    }
    if (REACH_PORT_PRESENT(host->input_source))
    {
        (void)host->input_source.ops.stop(host->input_source.source);
    }
    reach_host_stop_runtime(host, true);
    return REACH_OK;
}
