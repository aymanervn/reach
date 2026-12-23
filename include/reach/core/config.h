#ifndef REACH_CORE_CONFIG_H
#define REACH_CORE_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/pinned_app.h"
#include "reach/core/saved_layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_WALLPAPER_MONITORS 8
#define REACH_CONFIG_DOCK_SIZE_MIN 50
#define REACH_CONFIG_DOCK_SIZE_MAX 100
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN 3400
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX 6500
#define REACH_CONFIG_NIGHT_LIGHT_KELVIN_DEFAULT 3800

    typedef enum reach_desktop_widget
    {
        REACH_WIDGET_CLOCK,
        REACH_WIDGET_SYSTEM,
        REACH_WIDGET_NOW_PLAYING,
        REACH_WIDGET_CALENDAR,
        REACH_WIDGET_STOPWATCH,
        REACH_WIDGET_POMODORO,
        REACH_WIDGET_ANALOG_TIME,
        REACH_WIDGET_SQUARE_TIME,
        REACH_MAX_DESKTOP_WIDGETS
    } reach_desktop_widget;

#define REACH_DESKTOP_WIDGET_MASK ((1u << REACH_MAX_DESKTOP_WIDGETS) - 1u)

    typedef struct reach_config_widget_placement
    {
        int32_t x;
        int32_t y;
        int32_t width;
        int32_t height;
    } reach_config_widget_placement;

    typedef enum reach_widget_size
    {
        REACH_WIDGET_SIZE_SMALL,
        REACH_WIDGET_SIZE_MEDIUM,
        REACH_WIDGET_SIZE_LARGE,
        REACH_WIDGET_SIZE_COUNT
    } reach_widget_size;

    typedef struct reach_widget_dimensions
    {
        int32_t width;
        int32_t height;
    } reach_widget_dimensions;

    typedef struct reach_widget_free_sizing
    {
        reach_widget_dimensions initial;
        reach_widget_dimensions minimum;
        reach_widget_dimensions maximum;
        int32_t square;
    } reach_widget_free_sizing;

    typedef struct reach_widget_definition
    {
        const uint16_t *label;
        size_t ini_slot;
        uint32_t sizes;
        reach_widget_size default_size;
        reach_widget_free_sizing free;
    } reach_widget_definition;

    const reach_widget_definition *reach_widget_definition_at(size_t index);
    reach_widget_dimensions reach_widget_size_dimensions(reach_widget_size size);
    int32_t reach_widget_offers_size(const reach_widget_definition *definition,
                                     reach_widget_size size);
    reach_widget_size reach_widget_size_from_saved(const reach_widget_definition *definition,
                                                   int32_t width, int32_t height);
    reach_widget_dimensions
    reach_widget_free_dimensions_from_saved(const reach_widget_definition *definition,
                                            int32_t width, int32_t height);
    int32_t reach_widget_accepts_dimensions(const reach_widget_definition *definition,
                                            int32_t width, int32_t height);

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

    typedef enum reach_config_top_bar_transparent_text
    {
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO = 0,
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT = 1,
        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK = 2
    } reach_config_top_bar_transparent_text;

    typedef struct reach_config_glass_settings
    {
        int32_t enabled;
        int32_t intensity;
    } reach_config_glass_settings;

    typedef struct reach_config_snapshot
    {
        uint16_t version[32];
        reach_pinned_app_model pinned_apps[REACH_MAX_PINNED_APPS];
        size_t pinned_app_count;
        uint16_t wallpaper_path[260];
        uint16_t monitor_wallpaper_paths[REACH_MAX_WALLPAPER_MONITORS][260];
        float dock_height;
        uint32_t desktop_widgets;
        uint32_t glass_widgets;
        int32_t widgets_free_size;
        reach_config_widget_placement widget_placements[REACH_MAX_DESKTOP_WIDGETS];
        int32_t dock_size;
        int32_t dock_auto_hide;
        int32_t dock_recycle_bin;
        reach_config_top_bar_style top_bar_style;
        reach_config_top_bar_mode top_bar_mode;
        int32_t top_bar_overlay;
        reach_config_top_bar_transparent_text top_bar_transparent_text;
        uint16_t top_bar_now_playing_target[260];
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
