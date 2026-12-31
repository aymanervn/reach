#ifndef REACH_HOST_H
#define REACH_HOST_H

#include <stdint.h>

#include "reach/ports/app_launcher.h"
#include "reach/ports/application_resolver.h"
#include "reach/core/ui_events.h"
#include "reach/ports/config_store.h"
#include "reach/ports/file_browser.h"
#include "reach/ports/icon_provider.h"
#include "reach/ports/clock.h"
#include "reach/ports/display_tint.h"
#include "reach/ports/input_language.h"
#include "reach/ports/system_stats.h"
#include "reach/ports/terminal_launcher.h"
#include "reach/ports/input_source.h"
#include "reach/ports/media_controls.h"
#include "reach/ports/monitor.h"
#include "reach/ports/platform_window.h"
#include "reach/ports/popup_capture.h"
#include "reach/ports/power_session.h"
#include "reach/ports/screen_time_store.h"
#include "reach/ports/render_backend.h"
#include "reach/ports/recycle_bin.h"
#include "reach/ports/search_provider.h"
#include "reach/ports/settings_launcher.h"
#include "reach/ports/bluetooth.h"
#include "reach/ports/notification_listener.h"
#include "reach/ports/system_sound.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/tray_provider.h"
#include "reach/ports/user_account.h"
#include "reach/ports/wallpaper_service.h"
#include "reach/ports/wifi.h"
#include "reach/ports/wallpaper_surface.h"
#include "reach/ports/window_manager.h"
#include "reach/ports/audio_volume.h"
#include "reach/ports/image_loader.h"
#include "reach/ports/screen_hotspot.h"
#include "reach/ports/surface_stack.h"
#include "reach/ports/desktop_host.h"
#include "reach/ports/desktop_items.h"
#include "reach/ports/item_drag.h"
#include "reach/ports/item_menu.h"
#include "reach/ports/attention_watcher.h"
#include "reach/ports/foreground_watcher.h"
#include "reach/ports/clipboard.h"
#include "reach/ports/file_handlers.h"
#include "reach/ports/screen_capture.h"
#include "reach/ports/uwp_host.h"
#include "reach/ports/wallpaper_luminance.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_host reach_host;

    typedef struct reach_host_desc
    {
        const uint16_t *config_path;
        int32_t owns_shell;
    } reach_host_desc;

    typedef struct reach_host_dependencies
    {
        void *surface_factory_user;
        reach_result (*create_surface_ports)(void *user, uint32_t window_flags,
                                             reach_window_id owner,
                                             reach_platform_window_port *out_host_owned_window,
                                             reach_render_backend_port *out_host_owned_renderer);
        reach_result (*create_input_window)(void *user, uint32_t window_flags,
                                            reach_platform_window_port *window);
        reach_screen_hotspot_factory_port screen_hotspots;
        reach_surface_stack_port surface_stack;
        reach_desktop_host_port desktop_host;
        reach_image_loader_port image_loader;
        reach_input_source_port input_source;
        reach_clock_port clock;
        reach_input_language_port input_language;
        reach_system_stats_port system_stats;
        reach_monitor_port monitors;
        reach_window_manager_port window_manager;
        reach_foreground_watcher_port foreground_watcher;
        reach_attention_watcher_port attention_watcher;
        reach_config_store_port config_store;
        reach_tray_provider_port tray_provider;
        reach_recycle_bin_port recycle_bin;
        reach_desktop_items_port desktop_items;
        reach_item_menu_port item_menu;
        reach_item_drag_port item_drag;
        reach_search_provider_port search_provider;
        reach_app_launcher_port app_launcher;
        reach_application_resolver_port application_resolver;
        reach_terminal_launcher_port terminal_launcher;
        reach_settings_launcher_port settings_launcher;
        reach_icon_provider_port icon_provider;
        reach_file_browser_port file_browser;
        reach_wallpaper_service_port wallpaper_service;
        reach_wallpaper_surface_port wallpaper_surface;
        reach_popup_capture_port popup_capture;
        reach_power_session_port power_session;
        reach_screen_time_store_port screen_time_store;
        reach_audio_volume_port audio_volume;
        reach_system_controls_port system_controls;
        reach_wifi_port wifi;
        reach_bluetooth_port bluetooth;
        reach_notification_listener_port notification_listener;
        reach_system_sound_port system_sound;
        reach_user_account_port user_account;
        reach_display_tint_port display_tint;
        reach_media_controls_port media_controls;
        reach_clipboard_port clipboard;
        reach_file_handlers_port file_handlers;
        reach_uwp_host_port uwp_host;
        reach_screen_capture_port screen_capture;
        reach_wallpaper_luminance_port wallpaper_luminance;
    } reach_host_dependencies;

    reach_result reach_host_create_with_dependencies(const reach_host_desc *desc,
                                                     reach_host_dependencies *taken_on_success,
                                                     reach_host **out_shell);
    void reach_host_set_initial_foreground(reach_host *host, uintptr_t window);
    void reach_host_destroy(reach_host *host);
    int32_t reach_host_is_running(const reach_host *host);
    reach_result reach_host_start(reach_host *host);
    reach_result reach_host_stop(reach_host *host);
    reach_result reach_host_handle_event(reach_host *host, const reach_ui_event *event);
    reach_result reach_host_schedule_app_launch(reach_host *host,
                                                const reach_app_launch_request *request);
    void reach_host_render_device_recovered(reach_host *host);
    const uint16_t *reach_host_config_version_at_start(const reach_host *host);
    reach_result reach_host_set_config_version(reach_host *host, const uint16_t *version);
    int32_t reach_host_has_pending_events(const reach_host *host);
    reach_result reach_host_dispatch_events(reach_host *host);
    reach_result reach_host_update(reach_host *host, double delta_seconds);
    int32_t reach_host_needs_frame(const reach_host *host);
    int32_t reach_host_frame_rate_hz(const reach_host *host);
    uint32_t reach_host_idle_wait_ms(const reach_host *host);

#ifdef __cplusplus
}
#endif

#endif
