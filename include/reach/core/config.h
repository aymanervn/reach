#ifndef REACH_CORE_CONFIG_H
#define REACH_CORE_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/pinned_app.h"
#include "reach/core/saved_layout.h"
#include "reach/core/wallpaper_look.h"
#include "reach/core/widget_definition.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_WALLPAPER_MONITORS 8
#define REACH_CONFIG_DOCK_SIZE_MIN 50
#define REACH_CONFIG_DOCK_SIZE_MAX 100
#define REACH_CONFIG_DOCK_SIZE_DEFAULT 75
#define REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL 48
#define REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM 64
#define REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE 96
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN 3400
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX 6500
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_DEFAULT 3800
#define REACH_CONFIG_MINUTES_PER_DAY 1440
#define REACH_CONFIG_NIGHT_LIGHT_FROM_DEFAULT 1320
#define REACH_CONFIG_NIGHT_LIGHT_TO_DEFAULT 420

#define REACH_DESKTOP_WIDGET_MASK ((1u << REACH_MAX_DESKTOP_WIDGETS) - 1u)
#define REACH_DESKTOP_WIDGET_DEFAULT_MASK                                                          \
    ((1u << REACH_WIDGET_SYSTEM) | (1u << REACH_WIDGET_NOW_PLAYING) |                              \
     (1u << REACH_WIDGET_CALENDAR) | (1u << REACH_WIDGET_STOPWATCH) |                              \
     (1u << REACH_WIDGET_SQUARE_TIME))
#define REACH_DESKTOP_WIDGET_DEFAULT_INI_MASK 590u

    typedef struct reach_config_widget_placement
    {
        int32_t x;
        int32_t y;
        int32_t width;
        int32_t height;
    } reach_config_widget_placement;

    typedef enum reach_config_theme_preference
    {
        REACH_CONFIG_THEME_FOLLOW_REACH = 0,
        REACH_CONFIG_THEME_LIGHT = 1,
        REACH_CONFIG_THEME_DARK = 2
    } reach_config_theme_preference;

    typedef enum reach_config_top_bar_style
    {
        REACH_CONFIG_TOP_BAR_STYLE_SPLIT = 0,
        REACH_CONFIG_TOP_BAR_STYLE_UNIFIED = 1,
        REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT = 2
    } reach_config_top_bar_style;

    typedef enum reach_config_top_bar_mode
    {
        REACH_CONFIG_TOP_BAR_MODE_DYNAMIC = 0,
        REACH_CONFIG_TOP_BAR_MODE_STATIC = 1
    } reach_config_top_bar_mode;

    typedef enum reach_config_dock_position
    {
        REACH_CONFIG_DOCK_POSITION_BOTTOM = 0,
        REACH_CONFIG_DOCK_POSITION_LEFT = 1,
        REACH_CONFIG_DOCK_POSITION_RIGHT = 2
    } reach_config_dock_position;

    typedef enum reach_config_desktop_icons_side
    {
        REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT = 0,
        REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT = 1
    } reach_config_desktop_icons_side;

    typedef enum reach_config_top_bar_transparent_text
    {
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO = 0,
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT = 1,
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK = 2
    } reach_config_top_bar_transparent_text;

    typedef enum reach_config_notification_sound
    {
        REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS = 0,
        REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM = 1,
        REACH_CONFIG_NOTIFICATION_SOUND_NONE = 2
    } reach_config_notification_sound;

    typedef struct reach_config_glass_settings
    {
        int32_t enabled;
        int32_t intensity;
    } reach_config_glass_settings;

    typedef struct reach_config_night_light_schedule
    {
        int32_t enabled;
        int32_t from_minute;
        int32_t to_minute;
    } reach_config_night_light_schedule;

    typedef struct reach_config_snapshot
    {
        uint16_t version[32];
        reach_pinned_app_model pinned_apps[REACH_MAX_PINNED_APPS];
        size_t pinned_app_count;
        uint16_t wallpaper_path[260];
        uint16_t monitor_wallpaper_paths[REACH_MAX_WALLPAPER_MONITORS][260];
        reach_wallpaper_look wallpaper_look;
        reach_wallpaper_look monitor_wallpaper_looks[REACH_MAX_WALLPAPER_MONITORS];
        float dock_height;
        uint32_t desktop_widgets;
        uint32_t glass_widgets;
        int32_t widgets_free_size;
        reach_config_widget_placement widget_placements[REACH_MAX_DESKTOP_WIDGETS];
        int32_t dock_size;
        int32_t dock_auto_hide;
        int32_t dock_recycle_bin;
        reach_config_dock_position dock_position;
        int32_t desktop_icons;
        int32_t desktop_icon_size;
        reach_config_desktop_icons_side desktop_icons_side;
        reach_config_top_bar_style top_bar_style;
        reach_config_top_bar_mode top_bar_mode;
        int32_t top_bar_overlay;
        reach_config_top_bar_transparent_text top_bar_transparent_text;
        uint16_t top_bar_now_playing_target[260];
        int32_t do_not_disturb;
        reach_config_notification_sound notification_sound;
        uint16_t notification_sound_path[260];
        int32_t power_screen_off_minutes;
        int32_t power_sleep_minutes;
        int32_t power_lock_minutes;
        int32_t power_shutdown_minutes;
        int32_t power_restart_minutes;
        int32_t power_sleep_wait_apps;
        int32_t power_shutdown_wait_apps;
        int32_t power_restart_wait_apps;
        int32_t high_refresh_rate;
        int32_t bundled_font;
        int32_t light_theme;
        int32_t accent_preset;
        reach_config_glass_settings glass;
        int32_t night_light;
        int32_t night_light_kelvin;
        reach_config_night_light_schedule night_light_schedule;
        int32_t night_light_next_change;
        reach_config_theme_preference windows_system_theme;
        reach_config_theme_preference windows_app_theme;
        int32_t stage_animation_ms;
        reach_saved_layout saved_layouts[REACH_MAX_SAVED_LAYOUTS];
        size_t saved_layout_count;
        reach_window_place window_places[REACH_MAX_WINDOW_PLACES];
        size_t window_place_count;
    } reach_config_snapshot;

#ifdef __cplusplus
}
#endif

#endif
