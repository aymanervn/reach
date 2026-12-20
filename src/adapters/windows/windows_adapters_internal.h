#ifndef REACH_WINDOWS_ADAPTERS_INTERNAL_H
#define REACH_WINDOWS_ADAPTERS_INTERNAL_H

#include "reach/ports/app_launcher.h"
#include "reach/ports/application_resolver.h"
#include "reach/ports/app_update.h"
#include "reach/ports/audio_volume.h"
#include "reach/ports/bluetooth.h"
#include "reach/ports/clock.h"
#include "reach/ports/config_store.h"
#include "reach/ports/display_tint.h"
#include "reach/ports/image_loader.h"
#include "reach/ports/screen_capture.h"
#include "reach/ports/uwp_host.h"
#include "reach/ports/wallpaper_luminance.h"
#include "reach/ports/screen_hotspot.h"
#include "reach/ports/surface_stack.h"
#include "reach/ports/desktop_host.h"
#include "reach/ports/attention_watcher.h"
#include "reach/ports/foreground_watcher.h"
#include "reach/ports/explorer_service.h"
#include "reach/ports/icon_provider.h"
#include "reach/ports/input_language.h"
#include "reach/ports/installed_apps.h"
#include "reach/ports/input_source.h"
#include "reach/ports/media_controls.h"
#include "reach/ports/monitor.h"
#include "reach/ports/platform_window.h"
#include "reach/ports/popup_capture.h"
#include "reach/ports/power_session.h"
#include "reach/ports/render_backend.h"
#include "reach/ports/render_device.h"
#include "reach/ports/recycle_bin.h"
#include "reach/ports/search_provider.h"
#include "reach/ports/settings_launcher.h"
#include "reach/ports/startup_apps.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/system_stats.h"
#include "reach/ports/terminal_launcher.h"
#include "reach/ports/tray_provider.h"
#include "reach/ports/user_account.h"
#include "reach/ports/wallpaper_service.h"
#include "reach/ports/wallpaper_surface.h"
#include "reach/ports/wifi.h"
#include "reach/ports/window_manager.h"
#include "reach/ports/windows_update.h"
#include "reach/core/pinned_app.h"
#include "reach/support/util.h"

#define REACH_WM_WALLPAPER_CHANGED 0x8014
#define REACH_WM_FEATURE_WORK_READY 0x8015
#define REACH_WM_CONFIG_CHANGED 0x8016
#define REACH_WM_CLIPBOARD_CHANGED 0x8017
#define REACH_WM_NOW_PLAYING_CHANGED 0x8018
#define REACH_WM_SYSTEM_STATS_CHANGED 0x8019
#define REACH_WM_INPUT_LANGUAGE_CHANGED 0x801A
#define REACH_WM_WALLPAPER_TONE_CHANGED 0x801B
#define REACH_WM_FOREGROUND_CHANGED 0x801C
#define REACH_WM_FILE_OPEN_REQUESTED 0x801D

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_shell_registration_status
    {
        uint16_t current_shell[260];
        uint16_t previous_shell[260];
        int32_t reach_is_shell;
    } reach_shell_registration_status;

    reach_result reach_windows_create_platform_window(uint32_t window_flags, reach_window_id parent,
                                                      reach_platform_window_port *out_port);
    reach_result reach_windows_create_settings_window(uint32_t window_flags,
                                                      reach_platform_window_port *out_port);
    void *reach_windows_platform_window_native_handle(reach_platform_window *window);

    typedef struct reach_render_device reach_render_device;

    reach_result reach_windows_create_render_device(reach_render_device **out_device);
    void reach_windows_destroy_render_device(reach_render_device *device);
    void reach_windows_render_device_port(reach_render_device *device,
                                          reach_render_device_port *out_port);
    void *reach_windows_render_device_d3d_device(reach_render_device *device);
    void *reach_windows_render_device_dxgi_device(reach_render_device *device);
    reach_result reach_windows_render_device_check_hresult(reach_render_device *device, int32_t hr,
                                                           const wchar_t *operation);
    reach_result reach_windows_create_dcomp_render_backend(reach_render_device *device,
                                                           reach_platform_window *window,
                                                           uint32_t window_flags,
                                                           reach_render_backend_port *out_port);
    reach_result reach_windows_create_recycle_bin(reach_recycle_bin_port *out_port);
    reach_result reach_windows_create_search_provider(reach_search_provider_port *out_port);
    reach_result reach_windows_create_wifi(reach_wifi_port *out_port);
    reach_result reach_windows_create_bluetooth(reach_bluetooth_port *out_port);

    reach_result reach_windows_list_search_names(reach_search_name_visit visit, void *user);
    reach_result reach_windows_create_app_launcher(reach_app_launcher_port *out_port);
    reach_result
    reach_windows_create_application_resolver(reach_application_resolver_port *out_port);
    reach_result reach_windows_enrich_application(reach_application *application);
    reach_result reach_windows_create_terminal_launcher(reach_terminal_launcher_port *out_port);
    reach_result reach_windows_create_settings_launcher(reach_settings_launcher_port *out_port);
    reach_result reach_windows_create_tray_provider(reach_tray_provider_port *out_port);
    reach_result reach_windows_create_icon_provider(reach_icon_provider_port *out_port);
    reach_result reach_windows_create_input_source(reach_input_source_port *out_port);
    reach_result reach_windows_create_media_controls(reach_media_controls_port *out_port);
    reach_result reach_windows_create_windows_update(reach_windows_update_port *out_port);
    reach_result reach_windows_create_app_update(reach_app_update_port *out_port);
    reach_result reach_windows_create_config_store(const uint16_t *path,
                                                   reach_config_store_port *out_port);
    reach_result reach_windows_notify_config_changed(void);
    typedef struct reach_windows_config_watch reach_windows_config_watch;
    reach_result reach_windows_config_watch_create(const uint16_t *config_path,
                                                   void (*changed)(void *user), void *user,
                                                   reach_windows_config_watch **out_watch);
    void reach_windows_config_watch_destroy(reach_windows_config_watch *watch);
    reach_result reach_windows_create_window_manager(reach_window_manager_port *out_port);
    reach_result reach_windows_create_explorer_service(reach_explorer_service_port *out_port);
    reach_result reach_windows_create_wallpaper_service(reach_wallpaper_service_port *out_port);
    reach_result reach_windows_create_wallpaper_surface(reach_render_device *device,
                                                        const reach_desktop_host_port *desktop_host,
                                                        reach_wallpaper_surface_port *out_port);
    reach_result reach_windows_create_popup_capture(reach_popup_capture_port *out_port);
    reach_result reach_windows_create_power_session(reach_power_session_port *out_port);
    reach_result reach_windows_create_audio_volume(reach_audio_volume_port *out_port);
    reach_result reach_windows_create_system_controls(reach_system_controls_port *out_port);
    reach_result
    reach_windows_create_screen_hotspot_factory(reach_screen_hotspot_factory_port *out_port);
    reach_result reach_windows_create_surface_stack(reach_surface_stack_port *out_port);
    reach_result reach_windows_create_image_loader(reach_image_loader_port *out_port);
    reach_result reach_windows_create_screen_capture(reach_screen_capture_port *out_port);
    reach_result
    reach_windows_create_wallpaper_luminance(const reach_desktop_host_port *desktop_host,
                                             reach_wallpaper_luminance_port *out_port);
    reach_result reach_windows_create_input_language(reach_input_language_port *out_port);
    reach_result reach_windows_create_system_stats(reach_system_stats_port *out_port);
    reach_result reach_windows_create_clock(reach_clock_port *out_port);
    reach_result reach_windows_create_foreground_watcher(reach_foreground_watcher_port *out_port);
    reach_result reach_windows_create_attention_watcher(reach_attention_watcher_port *out_port);
    reach_result reach_windows_create_uwp_host(reach_uwp_host_port *out_port);
    reach_result reach_windows_create_desktop_host(reach_desktop_host_port *out_port);

    typedef enum reach_render_device_hint
    {
        REACH_RENDER_DEVICE_HINT_NONE = 0,
        REACH_RENDER_DEVICE_HINT_DISPLAY = 1,
        REACH_RENDER_DEVICE_HINT_RESUME = 2,
        REACH_RENDER_DEVICE_HINT_UNLOCK = 3
    } reach_render_device_hint;

    void reach_windows_render_device_hint(reach_render_device_hint hint);
    reach_result reach_windows_create_monitor_list(reach_monitor_port *out_port);
    reach_result reach_windows_create_user_account(reach_user_account_port *out_port);
    reach_result reach_windows_create_display_tint(reach_display_tint_port *out_port);
    reach_result reach_windows_default_config_path(uint16_t *path, uint32_t path_count);
    reach_result reach_windows_create_startup_apps(reach_startup_apps_port *out_port);
    reach_result reach_windows_create_installed_apps(reach_installed_apps_port *out_port);
    reach_result reach_windows_collect_installed_apps(reach_installed_app_list *out_list,
                                                      int32_t include_management);
    size_t reach_windows_collect_startup_apps(reach_app_launch_request *out_requests,
                                              size_t capacity);
    reach_result reach_windows_collect_taskbar_pins(reach_pinned_app_model *out_pins,
                                                    size_t capacity, size_t *out_count);
    extern "C" uintptr_t reach_windows_get_current_foreground(void);
    reach_result reach_windows_shell_install_current_user(const uint16_t *exe_path);
    reach_result reach_windows_shell_install_command_current_user(const uint16_t *identity_exe_path,
                                                                  const uint16_t *shell_command);
    reach_result reach_windows_shell_restore_current_user(void);
    reach_result reach_windows_snap_turn_off(void);
    reach_result reach_windows_window_animation_turn_off(void);
    reach_result
    reach_windows_shell_query_current_user(const uint16_t *exe_path,
                                           reach_shell_registration_status *out_status);
    int32_t reach_windows_shell_value_is_reach(const uint16_t *shell, const uint16_t *exe_path);
    reach_result reach_windows_shell_launch_explorer(void);
    reach_result reach_windows_shell_start_reset(void);
    reach_result reach_windows_shell_remove_service_elevated(void);
    int32_t reach_windows_other_shell_running(void);
    int32_t reach_windows_process_elevated(void);

    int32_t reach_windows_restored_bounds(uintptr_t window, reach_rect_f32 *out_window,
                                          reach_rect_f32 *out_frame);

#ifdef __cplusplus
}
#endif

#endif
