#ifndef REACH_SERVICES_CONFIG_H
#define REACH_SERVICES_CONFIG_H

#include <stdint.h>

#include "reach/ports/config_store.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_config_service reach_config_service;

    typedef enum reach_config_service_event
    {
        REACH_CONFIG_SERVICE_SNAPSHOT_CHANGED = 1,
        REACH_CONFIG_SERVICE_PERSISTED = 2,
        REACH_CONFIG_SERVICE_PERSIST_FAILED = 3
    } reach_config_service_event;

    typedef struct reach_config_power_settings
    {
        int32_t screen_off_minutes;
        int32_t sleep_minutes;
        int32_t lock_minutes;
        int32_t shutdown_minutes;
        int32_t restart_minutes;
        int32_t sleep_wait_apps;
        int32_t shutdown_wait_apps;
        int32_t restart_wait_apps;
    } reach_config_power_settings;

    typedef struct reach_config_display_settings
    {
        int32_t high_refresh_rate;
        int32_t bundled_font;
        int32_t light_theme;
        int32_t accent_preset;
        reach_config_theme_preference windows_system_theme;
        reach_config_theme_preference windows_app_theme;
    } reach_config_display_settings;

    typedef struct reach_config_top_bar_settings
    {
        reach_config_top_bar_style style;
        reach_config_top_bar_mode mode;
        int32_t overlay;
        reach_config_top_bar_transparent_text transparent_text;
        uint16_t now_playing_target[260];
    } reach_config_top_bar_settings;

    typedef struct reach_config_notification_settings
    {
        reach_config_notification_sound sound;
        uint16_t sound_path[260];
    } reach_config_notification_settings;

    typedef void (*reach_config_service_notify_any_thread)(void *user,
                                                           reach_config_service_event event);

    reach_result
    reach_config_service_create(reach_config_store_port store,
                                reach_config_service_notify_any_thread notify_any_thread,
                                void *notify_user, reach_config_service **out_service);
    void reach_config_service_destroy(reach_config_service *service);
    void reach_config_service_stop(reach_config_service *service);
    reach_result reach_config_service_flush(reach_config_service *service);

    reach_result reach_config_service_snapshot(const reach_config_service *service,
                                               reach_config_snapshot *out_snapshot);
    int32_t reach_config_service_take_snapshot_update(reach_config_service *service,
                                                      reach_config_snapshot *out_snapshot);

    reach_result reach_config_service_reload(reach_config_service *service);
    reach_result reach_config_service_ensure_defaults(reach_config_service *service);
    reach_result reach_config_service_set_version(reach_config_service *service,
                                                  const uint16_t *version);
    reach_result reach_config_service_pin_path(reach_config_service *service, const uint16_t *path);
    reach_result reach_config_service_pin_app_at(reach_config_service *service,
                                                 const reach_pinned_app_model *app,
                                                 size_t insert_index);
    reach_result reach_config_service_unpin_id(reach_config_service *service, uint32_t pin_id);
    reach_result reach_config_service_move_pin(reach_config_service *service, uint32_t pin_id,
                                               size_t target_index);
    reach_result reach_config_service_set_power(reach_config_service *service,
                                                const reach_config_power_settings *settings);
    reach_result reach_config_service_set_display(reach_config_service *service,
                                                  const reach_config_display_settings *settings);
    reach_result reach_config_service_toggle_glass(reach_config_service *service);
    reach_result reach_config_service_set_night_light(reach_config_service *service,
                                                      int32_t enabled, int32_t kelvin);
    reach_result reach_config_service_set_night_light_schedule(
        reach_config_service *service, const reach_config_night_light_schedule *schedule);
    reach_result reach_config_service_follow_night_light_schedule(reach_config_service *service,
                                                                  int32_t enabled,
                                                                  int32_t next_change);
    reach_result reach_config_service_set_top_bar(reach_config_service *service,
                                                  const reach_config_top_bar_settings *settings);
    reach_result
    reach_config_service_set_notifications(reach_config_service *service,
                                           const reach_config_notification_settings *settings);
    reach_result reach_config_service_set_do_not_disturb(reach_config_service *service,
                                                         int32_t enabled);
    reach_result reach_config_service_reset_widget_positions(reach_config_service *service);
    reach_result reach_config_service_set_widget_placement(reach_config_service *service,
                                                           size_t index,
                                                           reach_config_widget_placement placement);
    reach_result reach_config_service_set_desktop_widget(reach_config_service *service,
                                                         size_t index, int32_t enabled);
    reach_result reach_config_service_set_widget_glass(reach_config_service *service, size_t index,
                                                       int32_t enabled);
    reach_result reach_config_service_set_widgets_free_size(reach_config_service *service,
                                                            int32_t free_size);

    reach_result reach_config_service_set_dock_size(reach_config_service *service, int32_t size);
    reach_result reach_config_service_set_dock_auto_hide(reach_config_service *service,
                                                         int32_t auto_hide);
    reach_result reach_config_service_set_desktop_icons(reach_config_service *service,
                                                        int32_t shown);
    reach_result reach_config_service_set_desktop_icon_size(reach_config_service *service,
                                                            int32_t size);
    reach_result reach_config_service_set_desktop_icons_side(reach_config_service *service,
                                                             reach_config_desktop_icons_side side);
    reach_result reach_config_service_set_dock_recycle_bin(reach_config_service *service,
                                                           int32_t shown);
    reach_result reach_config_service_set_dock_position(reach_config_service *service,
                                                        reach_config_dock_position position);
    reach_result reach_config_service_set_wallpapers(reach_config_service *service,
                                                     const uint16_t *wallpaper_path,
                                                     const uint16_t monitor_wallpaper_paths[][260],
                                                     const reach_wallpaper_look *wallpaper_look,
                                                     const reach_wallpaper_look *monitor_looks,
                                                     size_t monitor_count);
    reach_result reach_config_service_set_monitor_wallpaper(reach_config_service *service,
                                                            size_t monitor_index,
                                                            const uint16_t *path);

#ifdef __cplusplus
}
#endif

#endif
