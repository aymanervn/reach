#ifndef REACH_FEATURES_SETTINGS_H
#define REACH_FEATURES_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/app_update.h"
#include "reach/core/bluetooth.h"
#include "reach/features/common/blink.h"
#include "reach/core/config.h"
#include "reach/features/common/loader.h"
#include "reach/core/installed_apps.h"
#include "reach/core/render_commands.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/common/pressable.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/wallpaper_library.h"
#include "reach/core/startup_apps.h"
#include "reach/core/theme.h"
#include "reach/core/wifi.h"
#include "reach/core/windows_update.h"
#include "reach/features/common/bluetooth_session.h"
#include "reach/features/common/text_edit.h"
#include "reach/features/common/wifi_session.h"
#include "reach/support/motion.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SETTINGS_NAV_ITEM_COUNT 12
#define REACH_SETTINGS_POWER_TIMER_COUNT 5
#define REACH_SETTINGS_WIDGET_SECTION_COUNT 3
#define REACH_SETTINGS_POWER_OPTION_COUNT 6
#define REACH_SETTINGS_POWER_PRESET_COUNT (REACH_SETTINGS_POWER_OPTION_COUNT - 1)
#define REACH_SETTINGS_POWER_CUSTOM_OPTION REACH_SETTINGS_POWER_PRESET_COUNT
#define REACH_SETTINGS_POWER_CUSTOM_DIGITS 2
#define REACH_SETTINGS_POWER_FIELD_HOURS 0
#define REACH_SETTINGS_POWER_FIELD_MINUTES 1
#define REACH_SETTINGS_POWER_FIELD_COUNT 2
#define REACH_SETTINGS_SLIDER_THUMB_SIZE 14.0f
#define REACH_SETTINGS_ACCENT_SWATCH_SIZE 24.0f
#define REACH_SETTINGS_ACCENT_SWATCH_PITCH 34.0f
#define REACH_SETTINGS_ACCENT_RING_INSET 4.0f
#define REACH_SETTINGS_ACCENT_RING_WIDTH 2.0f
#define REACH_SETTINGS_ACCOUNT_NAME_CAPACITY 128
#define REACH_SETTINGS_ACCOUNT_PASSWORD_CAPACITY 64
#define REACH_SETTINGS_ACCOUNT_FIELD_CURRENT 0
#define REACH_SETTINGS_ACCOUNT_FIELD_NEW 1
#define REACH_SETTINGS_ACCOUNT_FIELD_CONFIRM 2
#define REACH_SETTINGS_ACCOUNT_FIELD_COUNT 3
#define REACH_SETTINGS_SELECTOR_ITEM_COUNT 3
#define REACH_SETTINGS_WIFI_SECURITY_OPTION_COUNT 3
#define REACH_SETTINGS_WIFI_FIELD_NONE (-1)
#define REACH_SETTINGS_WIFI_FIELD_KEY 0
#define REACH_SETTINGS_WIFI_FIELD_ADD_NAME 1
#define REACH_SETTINGS_WIFI_FIELD_ADD_KEY 2
#define REACH_SETTINGS_WIFI_ROW_ADD (-2)
#define REACH_SETTINGS_WALLPAPER_PREVIEW_WIDTH 264.0f
#define REACH_SETTINGS_WALLPAPER_PREVIEW_HEIGHT 176.0f
#define REACH_SETTINGS_WALLPAPER_THUMBNAIL_WIDTH 160.0f
#define REACH_SETTINGS_WALLPAPER_FIT_COUNT 3
#define REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY                                                  \
    (REACH_WALLPAPER_LIBRARY_CAPACITY + REACH_MAX_WALLPAPER_MONITORS)

    typedef enum reach_settings_page
    {
        REACH_SETTINGS_PAGE_WIFI = 0,
        REACH_SETTINGS_PAGE_BLUETOOTH = 1,
        REACH_SETTINGS_PAGE_ACCOUNT = 2,
        REACH_SETTINGS_PAGE_STARTUP_APPS = 3,
        REACH_SETTINGS_PAGE_POWER_SLEEP = 4,
        REACH_SETTINGS_PAGE_THEME = 5,
        REACH_SETTINGS_PAGE_UPDATE = 6,
        REACH_SETTINGS_PAGE_APPLICATIONS = 7,
        REACH_SETTINGS_PAGE_DISPLAY = 8,
        REACH_SETTINGS_PAGE_WIDGETS = 9,
        REACH_SETTINGS_PAGE_DESKTOP = 10,
        REACH_SETTINGS_PAGE_WALLPAPER = 11
    } reach_settings_page;

    typedef enum reach_settings_hit_type
    {
        REACH_SETTINGS_HIT_NONE = 0,
        REACH_SETTINGS_HIT_NAV_ITEM,
        REACH_SETTINGS_HIT_CLOSE,
        REACH_SETTINGS_HIT_MINIMIZE,
        REACH_SETTINGS_HIT_UPDATE_REFRESH,
        REACH_SETTINGS_HIT_UPDATE_INSTALL,
        REACH_SETTINGS_HIT_UPDATE_RESTART,
        REACH_SETTINGS_HIT_REACH_UPDATE,
        REACH_SETTINGS_HIT_UPDATE_CHECKBOX,
        REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_POWER_OPTION,
        REACH_SETTINGS_HIT_POWER_APPLY,
        REACH_SETTINGS_HIT_POWER_WAIT_TOGGLE,
        REACH_SETTINGS_HIT_ADAPTIVE_ANIMATIONS_TOGGLE,
        REACH_SETTINGS_HIT_THEME_FONT_TOGGLE,
        REACH_SETTINGS_HIT_THEME_REACH,
        REACH_SETTINGS_HIT_THEME_ACCENT,
        REACH_SETTINGS_HIT_THEME_GLASS_TOGGLE,
        REACH_SETTINGS_HIT_NIGHT_LIGHT_SCHEDULE_TOGGLE,
        REACH_SETTINGS_HIT_NIGHT_LIGHT_PART,
        REACH_SETTINGS_HIT_NIGHT_LIGHT_STEP,
        REACH_SETTINGS_HIT_THEME_WINDOWS_SYSTEM_THEME,
        REACH_SETTINGS_HIT_THEME_WINDOWS_APP_THEME,
        REACH_SETTINGS_HIT_PAGE_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_PAGE_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_TOP_BAR_STYLE,
        REACH_SETTINGS_HIT_TOP_BAR_TRANSPARENT_TEXT,
        REACH_SETTINGS_HIT_TOP_BAR_AUTO_HIDE_TOGGLE,
        REACH_SETTINGS_HIT_TOP_BAR_PUSH_TOGGLE,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_TARGET,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_OPEN,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_BACK,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SEARCH,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_WIDGET_CHECKBOX,
        REACH_SETTINGS_HIT_WIDGET_GLASS_TOGGLE,
        REACH_SETTINGS_HIT_WIDGET_RESET,
        REACH_SETTINGS_HIT_WIDGET_FREE_SIZE_TOGGLE,
        REACH_SETTINGS_HIT_DOCK_SIZE,
        REACH_SETTINGS_HIT_DOCK_AUTO_HIDE_TOGGLE,
        REACH_SETTINGS_HIT_DOCK_RECYCLE_BIN_TOGGLE,
        REACH_SETTINGS_HIT_NOTIFICATION_SOUND,
        REACH_SETTINGS_HIT_NOTIFICATION_SOUND_PLAY,
        REACH_SETTINGS_HIT_NOTIFICATION_SOUND_BROWSE,
        REACH_SETTINGS_HIT_WALLPAPER_BROWSE,
        REACH_SETTINGS_HIT_WALLPAPER_DISMISS,
        REACH_SETTINGS_HIT_WALLPAPER_MONITOR,
        REACH_SETTINGS_HIT_WALLPAPER_SAME_TOGGLE,
        REACH_SETTINGS_HIT_WALLPAPER_FIT,
        REACH_SETTINGS_HIT_WALLPAPER_COLOR,
        REACH_SETTINGS_HIT_WALLPAPER_PICTURE,
        REACH_SETTINGS_HIT_WALLPAPER_REMOVE,
        REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_DESKTOP_ICONS_TOGGLE,
        REACH_SETTINGS_HIT_DESKTOP_ICONS_SIDE,
        REACH_SETTINGS_HIT_DOCK_POSITION,
        REACH_SETTINGS_HIT_ACCOUNT_PASSWORD,
        REACH_SETTINGS_HIT_ACCOUNT_PASSWORD_FIELD,
        REACH_SETTINGS_HIT_STARTUP_TOGGLE,
        REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_APPLICATION_UNINSTALL,
        REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_WIFI_RADIO_TOGGLE,
        REACH_SETTINGS_HIT_WIFI_SCAN,
        REACH_SETTINGS_HIT_WIFI_ADD,
        REACH_SETTINGS_HIT_WIFI_KNOWN,
        REACH_SETTINGS_HIT_WIFI_BACK,
        REACH_SETTINGS_HIT_WIFI_ROW,
        REACH_SETTINGS_HIT_WIFI_KEY_FIELD,
        REACH_SETTINGS_HIT_WIFI_SHOW_KEY,
        REACH_SETTINGS_HIT_WIFI_AUTO_TOGGLE,
        REACH_SETTINGS_HIT_WIFI_CONNECT,
        REACH_SETTINGS_HIT_WIFI_DISCONNECT,
        REACH_SETTINGS_HIT_WIFI_FORGET,
        REACH_SETTINGS_HIT_WIFI_ADD_NAME_FIELD,
        REACH_SETTINGS_HIT_WIFI_ADD_KEY_FIELD,
        REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY,
        REACH_SETTINGS_HIT_WIFI_ADD_SECURITY,
        REACH_SETTINGS_HIT_WIFI_ADD_AUTO_TOGGLE,
        REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT,
        REACH_SETTINGS_HIT_WIFI_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_WIFI_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_BLUETOOTH_RADIO_TOGGLE,
        REACH_SETTINGS_HIT_BLUETOOTH_SCAN,
        REACH_SETTINGS_HIT_BLUETOOTH_ROW,
        REACH_SETTINGS_HIT_BLUETOOTH_ACTION,
        REACH_SETTINGS_HIT_BLUETOOTH_PIN_ACCEPT,
        REACH_SETTINGS_HIT_BLUETOOTH_PIN_REJECT,
        REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_TRACK,
        REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_THUMB,
        REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN,
        REACH_SETTINGS_HIT_DIAGNOSTICS_CLEAR,
        REACH_SETTINGS_HIT_RETRIEVER_TOGGLE,
        REACH_SETTINGS_HIT_RETRIEVER_RESCAN,
        REACH_SETTINGS_HIT_INSTALL_UNINSTALL,
        REACH_SETTINGS_HIT_INSTALL_ROLLBACK
    } reach_settings_hit_type;

    typedef enum reach_settings_startup_status
    {
        REACH_SETTINGS_STARTUP_STATUS_NONE = 0,
        REACH_SETTINGS_STARTUP_STATUS_LOADING,
        REACH_SETTINGS_STARTUP_STATUS_FAILED
    } reach_settings_startup_status;

    typedef enum reach_settings_applications_status
    {
        REACH_SETTINGS_APPLICATIONS_STATUS_NONE = 0,
        REACH_SETTINGS_APPLICATIONS_STATUS_LOADING,
        REACH_SETTINGS_APPLICATIONS_STATUS_FAILED,
        REACH_SETTINGS_APPLICATIONS_STATUS_ACTION_FAILED
    } reach_settings_applications_status;

    typedef enum reach_settings_account_status
    {
        REACH_SETTINGS_ACCOUNT_STATUS_NONE = 0,
        REACH_SETTINGS_ACCOUNT_STATUS_EMPTY,
        REACH_SETTINGS_ACCOUNT_STATUS_MISMATCH,
        REACH_SETTINGS_ACCOUNT_STATUS_WRONG_CURRENT,
        REACH_SETTINGS_ACCOUNT_STATUS_POLICY,
        REACH_SETTINGS_ACCOUNT_STATUS_ERROR,
        REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS
    } reach_settings_account_status;

    typedef enum reach_settings_power_timer
    {
        REACH_SETTINGS_POWER_TIMER_SCREEN_OFF = 0,
        REACH_SETTINGS_POWER_TIMER_SLEEP = 1,
        REACH_SETTINGS_POWER_TIMER_LOCK = 2,
        REACH_SETTINGS_POWER_TIMER_SHUTDOWN = 3,
        REACH_SETTINGS_POWER_TIMER_RESTART = 4
    } reach_settings_power_timer;

    typedef enum reach_settings_update_page_state
    {
        REACH_SETTINGS_UPDATE_NOT_SCANNED = 0,
        REACH_SETTINGS_UPDATE_SCANNING,
        REACH_SETTINGS_UPDATE_AVAILABLE,
        REACH_SETTINGS_UPDATE_PREPARING,
        REACH_SETTINGS_UPDATE_DOWNLOADING,
        REACH_SETTINGS_UPDATE_INSTALLING,
        REACH_SETTINGS_UPDATE_VERIFYING,
        REACH_SETTINGS_UPDATE_COMPLETE,
        REACH_SETTINGS_UPDATE_ERROR
    } reach_settings_update_page_state;

#define REACH_SETTINGS_DIAGNOSTICS_TEXT_CAPACITY 160

    typedef enum reach_settings_reach_update_state
    {
        REACH_SETTINGS_REACH_UPDATE_IDLE = 0,
        REACH_SETTINGS_REACH_UPDATE_CHECKING,
        REACH_SETTINGS_REACH_UPDATE_UP_TO_DATE,
        REACH_SETTINGS_REACH_UPDATE_AVAILABLE,
        REACH_SETTINGS_REACH_UPDATE_DOWNLOADING,
        REACH_SETTINGS_REACH_UPDATE_ERROR,
        REACH_SETTINGS_REACH_UPDATE_FAILED,
        REACH_SETTINGS_REACH_UPDATE_STAGING,
        REACH_SETTINGS_REACH_UPDATE_LAUNCHED,
        REACH_SETTINGS_REACH_UPDATE_CANCELLED
    } reach_settings_reach_update_state;

    typedef enum reach_settings_wifi_view
    {
        REACH_SETTINGS_WIFI_VIEW_AVAILABLE = 0,
        REACH_SETTINGS_WIFI_VIEW_KNOWN
    } reach_settings_wifi_view;

    typedef enum reach_settings_night_light_time
    {
        REACH_SETTINGS_NIGHT_LIGHT_FROM = 0,
        REACH_SETTINGS_NIGHT_LIGHT_TO,
        REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT
    } reach_settings_night_light_time;

    typedef enum reach_settings_time_part
    {
        REACH_SETTINGS_TIME_HOUR = 0,
        REACH_SETTINGS_TIME_MINUTE,
        REACH_SETTINGS_TIME_PERIOD,
        REACH_SETTINGS_TIME_PART_COUNT
    } reach_settings_time_part;

    typedef struct reach_settings_wallpaper_picture
    {
        uint16_t path[260];
        uint64_t thumbnail;
        int32_t unkept;
    } reach_settings_wallpaper_picture;

    typedef struct reach_settings_wallpaper_monitor
    {
        reach_rect_i32 bounds;
        uint64_t preview;
    } reach_settings_wallpaper_monitor;

    typedef struct reach_settings_model
    {
        reach_settings_page selected_page;
        reach_motion nav_selection;
        reach_settings_update_page_state update_page_state;
        int32_t update_scan_completed;
        reach_windows_update_list update_list;
        reach_scroll_view update_scroll;
        reach_loader_model update_loader;
        reach_settings_reach_update_state reach_update_state;
        reach_app_update_info reach_update_info;
        uint16_t reach_current_version[REACH_APP_UPDATE_VERSION_CAPACITY];
        uint64_t reach_download_received;
        uint64_t reach_download_total;
        int32_t retriever_installed;
        int32_t retriever_running;
        int32_t retriever_busy;
        int32_t retriever_rescanning;
        uint64_t retriever_icon_id;
        uint16_t retriever_version[REACH_APP_UPDATE_VERSION_CAPACITY];
        uint16_t retriever_notice[128];
        int32_t install_uninstall_available;
        int32_t install_rollback_available;
        int32_t install_rollback_busy;
        uint16_t install_manage_status[128];
        uint16_t diagnostics_summary[REACH_SETTINGS_DIAGNOSTICS_TEXT_CAPACITY];
        uint16_t diagnostics_notice[REACH_SETTINGS_DIAGNOSTICS_TEXT_CAPACITY];
        int32_t power_minutes[REACH_SETTINGS_POWER_TIMER_COUNT];
        int32_t power_applied_minutes[REACH_SETTINGS_POWER_TIMER_COUNT];
        int32_t power_wait_apps[REACH_SETTINGS_POWER_TIMER_COUNT];
        int32_t power_applied_wait_apps[REACH_SETTINGS_POWER_TIMER_COUNT];
        size_t power_selected[REACH_SETTINGS_POWER_TIMER_COUNT];
        size_t power_previous[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_text_edit power_custom_edits[REACH_SETTINGS_POWER_TIMER_COUNT]
                                          [REACH_SETTINGS_POWER_FIELD_COUNT];
        int32_t power_focused_timer;
        int32_t power_focused_field;
        reach_blink power_caret;
        reach_motion power_selection[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_motion power_wait_toggles[REACH_SETTINGS_POWER_TIMER_COUNT];
        uint16_t account_display_name[REACH_SETTINGS_ACCOUNT_NAME_CAPACITY];
        uint16_t account_user_name[REACH_SETTINGS_ACCOUNT_NAME_CAPACITY];
        int32_t account_is_admin;
        uint64_t account_picture;
        reach_text_edit account_password_edits[REACH_SETTINGS_ACCOUNT_FIELD_COUNT];
        int32_t account_focused_field;
        reach_blink account_caret;
        int32_t account_status;
        reach_startup_app_list startup_apps;
        uint64_t startup_icons[REACH_STARTUP_APP_MAX_ENTRIES];
        reach_scroll_view startup_scroll;
        reach_motion startup_toggles[REACH_STARTUP_APP_MAX_ENTRIES];
        int32_t startup_loaded;
        int32_t startup_busy;
        int32_t startup_status;
        reach_installed_app_list installed_apps;
        uint64_t installed_app_icons[REACH_INSTALLED_APP_MAX_ENTRIES];
        reach_scroll_view installed_apps_scroll;
        reach_loader_model installed_apps_loader;
        int32_t installed_apps_loaded;
        int32_t installed_apps_busy;
        int32_t installed_apps_status;
        int32_t theme_high_refresh_rate;
        reach_scroll_view theme_scroll;
        reach_scroll_view desktop_scroll;
        reach_motion adaptive_animations_toggle;
        int32_t theme_bundled_font;
        reach_motion theme_font_toggle;
        reach_config_glass_settings glass;
        reach_motion glass_toggle;
        reach_config_night_light_schedule night_light_schedule;
        reach_motion night_light_schedule_toggle;
        int32_t night_light_times[REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT];
        int32_t night_light_focused_part;
        int32_t night_light_typed_digit;
        int32_t night_light_wheel;
        int32_t theme_light;
        reach_motion theme_reach_selection;
        int32_t theme_accent;
        reach_motion theme_accent_selection;
        reach_config_theme_preference theme_windows_system_theme;
        reach_config_theme_preference theme_windows_app_theme;
        reach_config_top_bar_style top_bar_style;
        reach_motion top_bar_style_selection;
        reach_config_top_bar_transparent_text top_bar_transparent_text;
        reach_motion top_bar_transparent_text_selection;
        reach_config_top_bar_mode top_bar_mode;
        reach_motion top_bar_mode_toggle;
        int32_t top_bar_overlay;
        reach_motion top_bar_push_toggle;
        reach_text_edit top_bar_now_playing_target_edit;
        int32_t top_bar_now_playing_target_focused;
        reach_blink top_bar_now_playing_target_caret;
        int32_t top_bar_now_playing_picker_open;
        reach_text_edit top_bar_now_playing_picker_search_edit;
        int32_t top_bar_now_playing_picker_search_focused;
        reach_blink top_bar_now_playing_picker_search_caret;
        reach_scroll_view top_bar_now_playing_picker_scroll;
        uint32_t desktop_widgets;
        reach_motion widget_checks[REACH_MAX_DESKTOP_WIDGETS];
        uint32_t glass_widgets;
        reach_motion widget_glass_toggles[REACH_MAX_DESKTOP_WIDGETS];
        int32_t widgets_free_size;
        reach_motion widgets_free_size_toggle;
        int32_t dock_size;
        int32_t dock_auto_hide;
        reach_motion dock_auto_hide_toggle;
        int32_t dock_recycle_bin;
        reach_motion dock_recycle_bin_toggle;
        reach_config_notification_sound notification_sound;
        reach_motion notification_sound_selection;
        uint16_t notification_sound_path[260];
        uint16_t wallpaper_path[260];
        uint16_t monitor_wallpaper_paths[REACH_MAX_WALLPAPER_MONITORS][260];
        size_t wallpaper_monitor_count;
        reach_settings_wallpaper_monitor wallpaper_monitors[REACH_MAX_WALLPAPER_MONITORS];
        size_t wallpaper_monitor_index;
        int32_t wallpaper_same;
        reach_motion wallpaper_same_toggle;
        reach_wallpaper_look wallpaper_look;
        reach_wallpaper_look monitor_wallpaper_looks[REACH_MAX_WALLPAPER_MONITORS];
        reach_motion wallpaper_fit_selection;
        reach_motion wallpaper_color_selection;
        size_t wallpaper_measure_count;
        reach_wallpaper_measure wallpaper_measures[REACH_MAX_WALLPAPER_MONITORS];
        reach_wallpaper_keep_status wallpaper_problem;
        uint16_t wallpaper_problem_path[260];
        size_t wallpaper_picture_count;
        int32_t wallpaper_has_more;
        reach_settings_wallpaper_picture
            wallpaper_pictures[REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY];
        reach_scroll_view wallpaper_scroll;
        int32_t desktop_icons;
        reach_motion desktop_icons_toggle;
        reach_config_desktop_icons_side desktop_icons_side;
        reach_motion desktop_icons_side_selection;
        reach_config_dock_position dock_position;
        reach_motion dock_position_selection;
        int32_t dragging_slider;
        int32_t hovered_button;
        reach_motion button_press_feedback;
        reach_pressable button_pressable;
        reach_wifi_session wifi;
        reach_settings_wifi_view wifi_view;
        int32_t wifi_focused_field;
        reach_wifi_security wifi_add_security;
        reach_text_edit wifi_add_name_edit;
        reach_text_edit wifi_add_key_edit;
        reach_blink wifi_caret;
        reach_scroll_view wifi_scroll;
        reach_loader_model wifi_loader;
        reach_motion wifi_row_motions[REACH_WIFI_MAX_NETWORKS + 1];
        reach_motion wifi_radio_toggle;
        reach_bluetooth_session bluetooth;
        uint64_t bluetooth_icons[REACH_BLUETOOTH_MAX_DEVICES];
        reach_scroll_view bluetooth_scroll;
        reach_loader_model bluetooth_loader;
        reach_motion bluetooth_row_motions[REACH_BLUETOOTH_MAX_DEVICES];
        reach_motion bluetooth_radio_toggle;
    } reach_settings_model;

    typedef struct reach_settings_nav_item
    {
        reach_settings_page page;
        uint32_t icon_id;
        const uint16_t *label;
    } reach_settings_nav_item;

    typedef struct reach_settings_wifi_gpu_motion
    {
        int32_t active;
        int32_t has_add;
        reach_motion add_progress;
        float add_full_height;
        reach_motion row_y[REACH_WIFI_MAX_NETWORKS];
        reach_motion row_dy[REACH_WIFI_MAX_NETWORKS];
        reach_motion row_height[REACH_WIFI_MAX_NETWORKS];
        float row_max_height[REACH_WIFI_MAX_NETWORKS];
        int32_t row_resizing[REACH_WIFI_MAX_NETWORKS];
    } reach_settings_wifi_gpu_motion;

    typedef struct reach_settings_bluetooth_gpu_motion
    {
        int32_t active;
        reach_motion section_dy[2];
        reach_motion row_y[REACH_BLUETOOTH_MAX_DEVICES];
        reach_motion row_dy[REACH_BLUETOOTH_MAX_DEVICES];
        reach_motion row_height[REACH_BLUETOOTH_MAX_DEVICES];
        float row_max_height[REACH_BLUETOOTH_MAX_DEVICES];
        int32_t row_resizing[REACH_BLUETOOTH_MAX_DEVICES];
    } reach_settings_bluetooth_gpu_motion;

    typedef struct reach_settings_nav_item_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 icon_background;
        reach_rect_f32 icon;
        reach_rect_f32 label;
    } reach_settings_nav_item_layout;

    typedef struct reach_settings_time_field_layout
    {
        reach_rect_f32 label;
        reach_rect_f32 field;
        reach_rect_f32 colon;
        reach_rect_f32 parts[REACH_SETTINGS_TIME_PART_COUNT];
        reach_rect_f32 up;
        reach_rect_f32 down;
    } reach_settings_time_field_layout;

    typedef struct reach_settings_slider_card_layout
    {
        reach_rect_f32 card;
        reach_rect_f32 title;
        reach_rect_f32 subtitle;
        reach_rect_f32 slider;
        reach_rect_f32 track;
        reach_rect_f32 value;
    } reach_settings_slider_card_layout;

    typedef struct reach_settings_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 close_button;
        reach_rect_f32 minimize_button;
        reach_rect_f32 nav;
        reach_rect_f32 content;
        reach_rect_f32 content_title;
        reach_rect_f32 content_placeholder;
        reach_rect_f32 update_refresh_button;
        reach_rect_f32 update_install_button;
        reach_rect_f32 update_restart_button;
        reach_rect_f32 reach_section_title;
        reach_rect_f32 reach_update_row;
        reach_rect_f32 reach_update_button;
        reach_rect_f32 retriever_card;
        reach_rect_f32 retriever_toggle;
        reach_rect_f32 retriever_rescan_button;
        reach_rect_f32 install_card;
        reach_rect_f32 install_rollback_button;
        reach_rect_f32 install_uninstall_button;
        reach_rect_f32 install_status;
        reach_rect_f32 diagnostics_row;
        reach_rect_f32 diagnostics_clear_button;
        reach_rect_f32 diagnostics_button;
        reach_rect_f32 diagnostics_notice;
        reach_rect_f32 windows_section_title;
        reach_rect_f32 update_viewport;
        reach_rect_f32 update_scrollbar_track;
        reach_rect_f32 update_scrollbar_thumb;
        double scroll_time;
        reach_rect_f32 update_section_titles[3];
        size_t update_section_ids[3];
        size_t update_section_count;
        reach_rect_f32 update_rows[REACH_WINDOWS_UPDATE_MAX_UPDATES];
        reach_rect_f32 update_checkboxes[REACH_WINDOWS_UPDATE_MAX_UPDATES];
        size_t update_indices[REACH_WINDOWS_UPDATE_MAX_UPDATES];
        size_t update_row_count;
        float update_content_height;
        reach_rect_f32 power_cards[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_icon_boxes[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_titles[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_subtitles[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_options[REACH_SETTINGS_POWER_TIMER_COUNT]
                                    [REACH_SETTINGS_POWER_OPTION_COUNT];
        reach_rect_f32 power_custom_fields[REACH_SETTINGS_POWER_TIMER_COUNT]
                                          [REACH_SETTINGS_POWER_FIELD_COUNT];
        reach_rect_f32 power_wait_toggles[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_wait_labels[REACH_SETTINGS_POWER_TIMER_COUNT];
        reach_rect_f32 power_apply_button;
        reach_rect_f32 startup_summary;
        reach_rect_f32 startup_viewport;
        reach_rect_f32 startup_scrollbar_track;
        reach_rect_f32 startup_scrollbar_thumb;
        reach_rect_f32 startup_rows[REACH_STARTUP_APP_MAX_ENTRIES];
        reach_rect_f32 startup_toggles[REACH_STARTUP_APP_MAX_ENTRIES];
        size_t startup_row_count;
        float startup_content_height;
        reach_rect_f32 installed_apps_summary;
        reach_rect_f32 installed_apps_loader_bar;
        reach_rect_f32 installed_apps_viewport;
        reach_rect_f32 installed_apps_scrollbar_track;
        reach_rect_f32 installed_apps_scrollbar_thumb;
        reach_rect_f32 installed_app_rows[REACH_INSTALLED_APP_MAX_ENTRIES];
        reach_rect_f32 installed_app_uninstall_buttons[REACH_INSTALLED_APP_MAX_ENTRIES];
        size_t installed_app_row_count;
        float installed_apps_content_height;
        reach_rect_f32 page_viewport;
        reach_rect_f32 page_scrollbar_track;
        reach_rect_f32 page_scrollbar_thumb;
        float page_content_height;
        reach_rect_f32 adaptive_animations_card;
        reach_rect_f32 adaptive_animations_icon;
        reach_rect_f32 adaptive_animations_title;
        reach_rect_f32 adaptive_animations_subtitle;
        reach_rect_f32 adaptive_animations_toggle;
        reach_rect_f32 theme_font_card;
        reach_rect_f32 theme_font_icon;
        reach_rect_f32 theme_font_title;
        reach_rect_f32 theme_font_subtitle;
        reach_rect_f32 theme_font_toggle;
        reach_rect_f32 theme_glass_card;
        reach_rect_f32 theme_glass_title;
        reach_rect_f32 theme_glass_subtitle;
        reach_rect_f32 theme_glass_toggle;
        reach_rect_f32 night_light_card;
        reach_rect_f32 night_light_toggle_row;
        reach_rect_f32 night_light_title;
        reach_rect_f32 night_light_subtitle;
        reach_rect_f32 night_light_toggle;
        reach_settings_time_field_layout night_light_times[REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT];
        reach_rect_f32 theme_reach_card;
        reach_rect_f32 theme_reach_icon;
        reach_rect_f32 theme_reach_title;
        reach_rect_f32 theme_reach_subtitle;
        reach_rect_f32 theme_reach_selector;
        reach_rect_f32 theme_accent_card;
        reach_rect_f32 theme_accent_icon;
        reach_rect_f32 theme_accent_title;
        reach_rect_f32 theme_accent_subtitle;
        reach_rect_f32 theme_accent_selector;
        reach_rect_f32 theme_accent_swatches[REACH_ACCENT_PRESET_COUNT];
        reach_rect_f32 theme_windows_section_title;
        reach_rect_f32 theme_windows_system_card;
        reach_rect_f32 theme_windows_system_title;
        reach_rect_f32 theme_windows_system_subtitle;
        reach_rect_f32 theme_windows_system_selector;
        reach_rect_f32 theme_windows_app_card;
        reach_rect_f32 theme_windows_app_title;
        reach_rect_f32 theme_windows_app_subtitle;
        reach_rect_f32 theme_windows_app_selector;
        reach_rect_f32 desktop_top_bar_section_title;
        reach_rect_f32 desktop_dock_section_title;
        reach_rect_f32 desktop_icons_section_title;
        reach_rect_f32 desktop_notifications_section_title;
        reach_rect_f32 desktop_motion_section_title;
        reach_rect_f32 top_bar_style_card;
        reach_rect_f32 top_bar_style_title;
        reach_rect_f32 top_bar_style_subtitle;
        reach_rect_f32 top_bar_style_selector;
        reach_rect_f32 top_bar_transparent_text_card;
        reach_rect_f32 top_bar_transparent_text_title;
        reach_rect_f32 top_bar_transparent_text_subtitle;
        reach_rect_f32 top_bar_transparent_text_selector;
        reach_rect_f32 widget_rows[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_checkboxes[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_glass_controls[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_glass_labels[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_glass_toggles[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_labels[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_descriptions[REACH_MAX_DESKTOP_WIDGETS];
        reach_rect_f32 widget_section_titles[REACH_SETTINGS_WIDGET_SECTION_COUNT];
        reach_rect_f32 widget_section_cards[REACH_SETTINGS_WIDGET_SECTION_COUNT];
        reach_rect_f32 widget_reset;
        reach_rect_f32 widget_free_size_control;
        reach_rect_f32 widget_free_size_label;
        reach_rect_f32 widget_free_size_toggle;
        reach_settings_slider_card_layout dock_size;
        reach_rect_f32 dock_auto_hide_card;
        reach_rect_f32 dock_auto_hide_title;
        reach_rect_f32 dock_auto_hide_subtitle;
        reach_rect_f32 dock_auto_hide_toggle;
        reach_rect_f32 dock_recycle_bin_card;
        reach_rect_f32 dock_recycle_bin_title;
        reach_rect_f32 dock_recycle_bin_subtitle;
        reach_rect_f32 dock_recycle_bin_toggle;
        reach_rect_f32 notification_sound_card;
        reach_rect_f32 notification_sound_title;
        reach_rect_f32 notification_sound_subtitle;
        reach_rect_f32 notification_sound_selector;
        reach_rect_f32 notification_sound_play_button;
        reach_rect_f32 notification_sound_browse_button;
        reach_rect_f32 wallpaper_viewport;
        reach_rect_f32 wallpaper_scrollbar_track;
        reach_rect_f32 wallpaper_scrollbar_thumb;
        reach_rect_f32 wallpaper_problem_card;
        reach_rect_f32 wallpaper_problem_title;
        reach_rect_f32 wallpaper_problem_reason;
        reach_rect_f32 wallpaper_dismiss_button;
        reach_rect_f32 wallpaper_shown_card;
        size_t wallpaper_monitor_count;
        reach_rect_f32 wallpaper_monitors[REACH_MAX_WALLPAPER_MONITORS];
        reach_rect_f32 wallpaper_shown_name;
        reach_rect_f32 wallpaper_shown_size;
        reach_rect_f32 wallpaper_fit_label;
        reach_rect_f32 wallpaper_fit_selector;
        reach_rect_f32 wallpaper_color_label;
        reach_rect_f32 wallpaper_color_swatches[REACH_WALLPAPER_COLOR_COUNT];
        reach_rect_f32 wallpaper_same_card;
        reach_rect_f32 wallpaper_same_title;
        reach_rect_f32 wallpaper_same_subtitle;
        reach_rect_f32 wallpaper_same_toggle;
        reach_rect_f32 wallpaper_pictures_card;
        reach_rect_f32 wallpaper_pictures_title;
        reach_rect_f32 wallpaper_pictures_subtitle;
        reach_rect_f32 wallpaper_add_button;
        size_t wallpaper_picture_count;
        reach_rect_f32 wallpaper_pictures[REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY];
        reach_rect_f32 wallpaper_remove_buttons[REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY];
        reach_rect_f32 desktop_icons_card;
        reach_rect_f32 desktop_icons_title;
        reach_rect_f32 desktop_icons_subtitle;
        reach_rect_f32 desktop_icons_toggle;
        reach_rect_f32 desktop_icons_side_card;
        reach_rect_f32 desktop_icons_side_title;
        reach_rect_f32 desktop_icons_side_subtitle;
        reach_rect_f32 desktop_icons_side_selector;
        reach_rect_f32 dock_position_card;
        reach_rect_f32 dock_position_title;
        reach_rect_f32 dock_position_subtitle;
        reach_rect_f32 dock_position_selector;
        reach_rect_f32 top_bar_auto_hide_card;
        reach_rect_f32 top_bar_auto_hide_title;
        reach_rect_f32 top_bar_auto_hide_subtitle;
        reach_rect_f32 top_bar_auto_hide_toggle;
        reach_rect_f32 top_bar_push_card;
        reach_rect_f32 top_bar_push_title;
        reach_rect_f32 top_bar_push_subtitle;
        reach_rect_f32 top_bar_push_toggle;
        reach_rect_f32 top_bar_now_playing_target_card;
        reach_rect_f32 top_bar_now_playing_target_title;
        reach_rect_f32 top_bar_now_playing_target_subtitle;
        reach_rect_f32 top_bar_now_playing_target_field;
        reach_rect_f32 top_bar_now_playing_picker_button;
        reach_rect_f32 top_bar_now_playing_picker_back;
        reach_rect_f32 top_bar_now_playing_picker_search_field;
        reach_rect_f32 top_bar_now_playing_picker_summary;
        reach_rect_f32 top_bar_now_playing_picker_loader_bar;
        reach_rect_f32 top_bar_now_playing_picker_viewport;
        reach_rect_f32 top_bar_now_playing_picker_scrollbar_track;
        reach_rect_f32 top_bar_now_playing_picker_scrollbar_thumb;
        reach_rect_f32 top_bar_now_playing_picker_rows[REACH_INSTALLED_APP_MAX_ENTRIES];
        reach_rect_f32 top_bar_now_playing_picker_buttons[REACH_INSTALLED_APP_MAX_ENTRIES];
        size_t top_bar_now_playing_picker_indices[REACH_INSTALLED_APP_MAX_ENTRIES];
        size_t top_bar_now_playing_picker_row_count;
        float top_bar_now_playing_picker_content_height;
        reach_rect_f32 account_card;
        reach_rect_f32 account_avatar;
        reach_rect_f32 account_name;
        reach_rect_f32 account_user;
        reach_rect_f32 account_type_badge;
        reach_rect_f32 account_password_card;
        reach_rect_f32 account_password_icon;
        reach_rect_f32 account_password_title;
        reach_rect_f32 account_password_subtitle;
        reach_rect_f32 account_password_status;
        reach_rect_f32 account_password_fields[REACH_SETTINGS_ACCOUNT_FIELD_COUNT];
        reach_rect_f32 account_password_button;
        reach_rect_f32 wifi_radio_card;
        reach_rect_f32 wifi_radio_icon;
        reach_rect_f32 wifi_radio_title;
        reach_rect_f32 wifi_radio_subtitle;
        reach_rect_f32 wifi_radio_toggle;
        reach_rect_f32 wifi_info_card;
        reach_rect_f32 wifi_info_icon;
        reach_rect_f32 wifi_info_title;
        reach_rect_f32 wifi_info_subtitle;
        reach_rect_f32 wifi_scan_button;
        reach_rect_f32 wifi_add_button;
        reach_rect_f32 wifi_known_button;
        reach_rect_f32 wifi_back_button;
        reach_rect_f32 wifi_loader_bar;
        reach_rect_f32 wifi_viewport;
        reach_rect_f32 wifi_scrollbar_track;
        reach_rect_f32 wifi_scrollbar_thumb;
        reach_rect_f32 wifi_rows[REACH_WIFI_MAX_NETWORKS];
        size_t wifi_row_indices[REACH_WIFI_MAX_NETWORKS];
        size_t wifi_row_count;
        float wifi_content_height;
        reach_rect_f32 wifi_add_row;
        reach_rect_f32 wifi_add_clip;
        reach_rect_f32 wifi_add_name_field;
        reach_rect_f32 wifi_add_security_options[REACH_SETTINGS_WIFI_SECURITY_OPTION_COUNT];
        reach_rect_f32 wifi_add_key_field;
        reach_rect_f32 wifi_add_show_button;
        reach_rect_f32 wifi_add_auto_toggle;
        reach_rect_f32 wifi_add_submit_button;
        reach_rect_f32 wifi_key_field;
        reach_rect_f32 wifi_show_button;
        reach_rect_f32 wifi_auto_toggle;
        reach_rect_f32 wifi_connect_button;
        reach_rect_f32 wifi_disconnect_button;
        reach_rect_f32 wifi_forget_button;
        reach_settings_wifi_gpu_motion wifi_gpu;
        reach_rect_f32 bluetooth_radio_card;
        reach_rect_f32 bluetooth_radio_icon;
        reach_rect_f32 bluetooth_radio_title;
        reach_rect_f32 bluetooth_radio_subtitle;
        reach_rect_f32 bluetooth_radio_toggle;
        reach_rect_f32 bluetooth_scan_button;
        reach_rect_f32 bluetooth_loader_bar;
        reach_rect_f32 bluetooth_viewport;
        reach_rect_f32 bluetooth_scrollbar_track;
        reach_rect_f32 bluetooth_scrollbar_thumb;
        reach_rect_f32 bluetooth_rows[REACH_BLUETOOTH_MAX_DEVICES];
        size_t bluetooth_row_indices[REACH_BLUETOOTH_MAX_DEVICES];
        size_t bluetooth_row_count;
        float bluetooth_content_height;
        reach_rect_f32 bluetooth_section_titles[2];
        size_t bluetooth_section_ids[2];
        size_t bluetooth_section_count;
        reach_rect_f32 bluetooth_action_button;
        reach_rect_f32 bluetooth_pin_accept_button;
        reach_rect_f32 bluetooth_pin_reject_button;
        reach_settings_bluetooth_gpu_motion bluetooth_gpu;
        reach_settings_nav_item_layout nav_items[REACH_SETTINGS_NAV_ITEM_COUNT];
        size_t nav_item_count;
        reach_rect_f32 nav_footer;
    } reach_settings_layout;

    typedef struct reach_settings_hit_result
    {
        reach_settings_hit_type type;
        reach_settings_page page;
        size_t update_index;
        size_t power_timer;
        size_t power_option;
        size_t power_custom_field;
        size_t account_field;
        size_t widget_index;
        size_t startup_index;
        size_t installed_app_index;
        int32_t theme_light;
        int32_t accent_preset;
        reach_config_theme_preference theme_preference;
        reach_config_top_bar_style top_bar_style;
        reach_config_top_bar_transparent_text top_bar_transparent_text;
        reach_config_notification_sound notification_sound;
        reach_config_desktop_icons_side desktop_icons_side;
        reach_config_dock_position dock_position;
        size_t wifi_index;
        size_t wifi_security_option;
        size_t bluetooth_index;
        size_t wallpaper_index;
        int32_t night_light_part;
        int32_t night_light_step;
    } reach_settings_hit_result;

    typedef struct reach_settings_render_input
    {
        const reach_theme *theme;
        const reach_settings_model *model;
        const reach_settings_layout *layout;
        float dpi_scale;
        int32_t text_alignment_leading;
        int32_t retained_supported;
    } reach_settings_render_input;

    void reach_settings_model_init(reach_settings_model *model);
    void reach_settings_model_set_desktop_widgets(reach_settings_model *model, uint32_t mask,
                                                  int32_t animate);
    void reach_settings_model_set_glass_widgets(reach_settings_model *model, uint32_t mask,
                                                int32_t animate);
    void reach_settings_model_set_widgets_free_size(reach_settings_model *model, int32_t free_size,
                                                    int32_t animate);
    void reach_settings_model_select_page(reach_settings_model *model, reach_settings_page page);
    double reach_settings_model_caret_deadline(const reach_settings_model *model);
    int32_t reach_settings_model_update_caret(reach_settings_model *model, double now_seconds);
    void reach_settings_model_begin_update_scan(reach_settings_model *model);
    void reach_settings_model_apply_update_scan(reach_settings_model *model,
                                                const reach_windows_update_list *updates,
                                                int32_t hresult);
    void reach_settings_model_begin_update_install(reach_settings_model *model);
    void reach_settings_model_begin_update_resume(reach_settings_model *model,
                                                  const reach_windows_update_journal *journal);
    void reach_settings_model_apply_update_operation(
        reach_settings_model *model, const reach_windows_update_operation_result *result);
    void reach_settings_model_toggle_update(reach_settings_model *model, size_t index);
    size_t reach_settings_model_selected_update_count(const reach_settings_model *model);
    size_t reach_settings_model_restart_required_count(const reach_settings_model *model);
    int32_t reach_settings_model_update_busy(const reach_settings_model *model);
    void reach_settings_model_scroll_updates(reach_settings_model *model, float delta);
    int32_t reach_settings_model_advance_scroll(reach_settings_model *model, double now_seconds);
    int32_t reach_settings_model_scroll_pending(const reach_settings_model *model);
    reach_scroll_view *reach_settings_model_scroll_for_hit(reach_settings_model *model,
                                                           int32_t hit_type);
    reach_scroll_view *reach_settings_model_dragging_scroll(reach_settings_model *model);

    void reach_settings_model_set_current_version(reach_settings_model *model,
                                                  const uint16_t *version);
    void reach_settings_model_begin_reach_check(reach_settings_model *model);
    void reach_settings_model_apply_reach_check(reach_settings_model *model,
                                                const reach_app_update_info *info, int32_t result);
    void reach_settings_model_begin_reach_download(reach_settings_model *model);
    void reach_settings_model_begin_reach_staging(reach_settings_model *model);
    void reach_settings_model_apply_reach_stage(reach_settings_model *model,
                                                reach_settings_reach_update_state state);
    void reach_settings_model_apply_retriever_state(reach_settings_model *model, int32_t installed,
                                                    int32_t running);
    void reach_settings_model_set_retriever_version(reach_settings_model *model, const char *text);
    void reach_settings_model_set_retriever_notice(reach_settings_model *model, const char *text);
    void reach_settings_model_set_retriever_busy(reach_settings_model *model, int32_t busy);
    void reach_settings_model_set_retriever_rescanning(reach_settings_model *model,
                                                       int32_t rescanning);
    void reach_settings_model_set_install_actions(reach_settings_model *model,
                                                  int32_t uninstall_available,
                                                  int32_t rollback_available);
    void reach_settings_model_set_install_rollback_state(reach_settings_model *model, int32_t busy,
                                                         const char *status_ascii);
    const uint16_t *reach_settings_model_reach_update_status(const reach_settings_model *model);
    const uint16_t *
    reach_settings_model_reach_update_button_label(const reach_settings_model *model);
    void reach_settings_model_set_diagnostics_summary(reach_settings_model *model,
                                                      const char *text);
    void reach_settings_model_set_diagnostics_notice(reach_settings_model *model, const char *text);

    int32_t reach_settings_power_option_minutes(size_t timer, size_t option);
    const uint16_t *reach_settings_power_option_label(size_t timer, size_t option);
    void reach_settings_model_set_power_minutes(reach_settings_model *model, size_t timer,
                                                int32_t minutes);
    int32_t reach_settings_model_power_minutes(const reach_settings_model *model, size_t timer);
    void reach_settings_model_select_power_option(reach_settings_model *model, size_t timer,
                                                  size_t option);
    int32_t reach_settings_model_finish_visual_motion_at(reach_settings_model *model,
                                                         double now_seconds);
    double reach_settings_model_visual_deadline(const reach_settings_model *model);
    void reach_settings_model_power_focus_custom(reach_settings_model *model, size_t timer,
                                                 size_t field);
    void reach_settings_model_power_blur(reach_settings_model *model);
    int32_t reach_settings_model_power_insert_char(reach_settings_model *model, uint16_t ch);
    int32_t reach_settings_model_power_handle_edit_key(reach_settings_model *model,
                                                       reach_text_edit_key key,
                                                       reach_text_edit_modifiers modifiers);
    int32_t reach_settings_power_timer_supports_wait(size_t timer);
    void reach_settings_model_set_power_wait_apps(reach_settings_model *model, size_t timer,
                                                  int32_t enabled);
    int32_t reach_settings_model_power_wait_apps(const reach_settings_model *model, size_t timer);
    int32_t reach_settings_model_toggle_power_wait_apps(reach_settings_model *model, size_t timer);
    void reach_settings_model_apply_startup_apps(reach_settings_model *model,
                                                 const reach_startup_app_list *list);
    void reach_settings_model_set_startup_icon(reach_settings_model *model, size_t index,
                                               uint64_t icon_id);
    void reach_settings_model_set_startup_enabled(reach_settings_model *model, size_t index,
                                                  int32_t enabled);
    int32_t reach_settings_model_startup_enabled(const reach_settings_model *model, size_t index);
    void reach_settings_model_set_startup_busy(reach_settings_model *model, int32_t busy);
    void reach_settings_model_set_startup_status(reach_settings_model *model, int32_t status);
    const uint16_t *reach_settings_startup_status_message(int32_t status);
    void reach_settings_model_scroll_startup(reach_settings_model *model, float delta);

    void reach_settings_model_apply_installed_apps(reach_settings_model *model,
                                                   const reach_installed_app_list *list);
    void reach_settings_model_set_installed_apps_busy(reach_settings_model *model, int32_t busy);
    void reach_settings_model_set_installed_apps_status(reach_settings_model *model,
                                                        int32_t status);
    const uint16_t *reach_settings_installed_apps_status_message(int32_t status);
    void reach_settings_model_scroll_installed_apps(reach_settings_model *model, float delta);

    void reach_settings_model_set_high_refresh_rate(reach_settings_model *model, int32_t enabled);
    int32_t reach_settings_model_high_refresh_rate(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_high_refresh_rate(reach_settings_model *model);
    void reach_settings_model_set_bundled_font(reach_settings_model *model, int32_t enabled);
    int32_t reach_settings_model_bundled_font(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_bundled_font(reach_settings_model *model);
    void
    reach_settings_model_set_night_light_schedule(reach_settings_model *model,
                                                  const reach_config_night_light_schedule *schedule,
                                                  int32_t animate);
    void reach_settings_model_reset_night_light_times(reach_settings_model *model);
    void reach_settings_model_focus_night_light_part(reach_settings_model *model, int32_t part);
    void reach_settings_model_step_night_light_part(reach_settings_model *model, int32_t steps);
    void reach_settings_model_wheel_night_light_part(reach_settings_model *model, int32_t delta);
    void reach_settings_model_type_night_light_part(reach_settings_model *model,
                                                    uint32_t character);
    void reach_settings_model_set_glass(reach_settings_model *model,
                                        const reach_config_glass_settings *glass);
    void reach_settings_model_set_glass_enabled(reach_settings_model *model, int32_t enabled);
    void reach_settings_model_set_light_theme(reach_settings_model *model, int32_t enabled);
    int32_t reach_settings_model_light_theme(const reach_settings_model *model);
    int32_t reach_settings_model_select_light_theme(reach_settings_model *model, int32_t enabled);
    void reach_settings_model_set_accent_preset(reach_settings_model *model, int32_t preset);
    int32_t reach_settings_model_accent_preset(const reach_settings_model *model);
    int32_t reach_settings_model_select_accent_preset(reach_settings_model *model, int32_t preset);
    void reach_settings_model_set_windows_system_theme(reach_settings_model *model,
                                                       reach_config_theme_preference preference);
    reach_config_theme_preference
    reach_settings_model_windows_system_theme(const reach_settings_model *model);
    int32_t
    reach_settings_model_select_windows_system_theme(reach_settings_model *model,
                                                     reach_config_theme_preference preference);
    void reach_settings_model_set_windows_app_theme(reach_settings_model *model,
                                                    reach_config_theme_preference preference);
    reach_config_theme_preference
    reach_settings_model_windows_app_theme(const reach_settings_model *model);
    int32_t reach_settings_model_select_windows_app_theme(reach_settings_model *model,
                                                          reach_config_theme_preference preference);
    void reach_settings_model_scroll_page(reach_settings_model *model, float delta);
    void reach_settings_model_set_top_bar_style(reach_settings_model *model,
                                                reach_config_top_bar_style style);
    reach_config_top_bar_style
    reach_settings_model_top_bar_style(const reach_settings_model *model);
    int32_t reach_settings_model_select_top_bar_style(reach_settings_model *model,
                                                      reach_config_top_bar_style style);
    void reach_settings_model_set_top_bar_transparent_text(
        reach_settings_model *model, reach_config_top_bar_transparent_text preference);
    reach_config_top_bar_transparent_text
    reach_settings_model_top_bar_transparent_text(const reach_settings_model *model);
    int32_t reach_settings_model_select_top_bar_transparent_text(
        reach_settings_model *model, reach_config_top_bar_transparent_text preference);
    void reach_settings_model_set_top_bar_mode(reach_settings_model *model,
                                               reach_config_top_bar_mode mode);
    reach_config_top_bar_mode reach_settings_model_top_bar_mode(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_top_bar_mode(reach_settings_model *model);
    void reach_settings_model_set_top_bar_overlay(reach_settings_model *model, int32_t overlay);
    int32_t reach_settings_model_top_bar_overlay(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_top_bar_overlay(reach_settings_model *model);
    void reach_settings_model_set_notification_sound(reach_settings_model *model,
                                                     reach_config_notification_sound sound,
                                                     const uint16_t *path);
    reach_config_notification_sound
    reach_settings_model_notification_sound(const reach_settings_model *model);
    const uint16_t *reach_settings_model_notification_sound_path(const reach_settings_model *model);
    int32_t reach_settings_model_select_notification_sound(reach_settings_model *model,
                                                           reach_config_notification_sound sound);
    void reach_settings_model_pick_notification_sound(reach_settings_model *model,
                                                      const uint16_t *path);
    void reach_settings_model_set_top_bar_now_playing_target(reach_settings_model *model,
                                                             const uint16_t *target);
    const uint16_t *
    reach_settings_model_top_bar_now_playing_target(const reach_settings_model *model);
    void reach_settings_model_top_bar_now_playing_focus(reach_settings_model *model);
    void reach_settings_model_top_bar_now_playing_blur(reach_settings_model *model);
    int32_t reach_settings_model_top_bar_now_playing_insert_char(reach_settings_model *model,
                                                                 uint16_t ch);
    int32_t reach_settings_model_top_bar_now_playing_paste(reach_settings_model *model,
                                                           const uint16_t *text);
    int32_t reach_settings_model_top_bar_now_playing_handle_edit_key(
        reach_settings_model *model, reach_text_edit_key key, reach_text_edit_modifiers modifiers);
    void reach_settings_model_top_bar_now_playing_picker_open(reach_settings_model *model);
    void reach_settings_model_top_bar_now_playing_picker_close(reach_settings_model *model);
    void reach_settings_model_top_bar_now_playing_picker_focus_search(reach_settings_model *model);
    void reach_settings_model_top_bar_now_playing_picker_blur_search(reach_settings_model *model);
    int32_t reach_settings_model_top_bar_now_playing_picker_insert_char(reach_settings_model *model,
                                                                        uint16_t ch);
    int32_t reach_settings_model_top_bar_now_playing_picker_paste(reach_settings_model *model,
                                                                  const uint16_t *text);
    int32_t reach_settings_model_top_bar_now_playing_picker_handle_edit_key(
        reach_settings_model *model, reach_text_edit_key key, reach_text_edit_modifiers modifiers);
    void reach_settings_model_scroll_now_playing_picker(reach_settings_model *model, float delta);
    int32_t reach_settings_model_set_dock_size(reach_settings_model *model, int32_t size);
    int32_t reach_settings_model_dock_size(const reach_settings_model *model);
    void reach_settings_model_set_dock_auto_hide(reach_settings_model *model, int32_t auto_hide);
    int32_t reach_settings_model_dock_auto_hide(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_dock_auto_hide(reach_settings_model *model);
    void reach_settings_model_set_dock_recycle_bin(reach_settings_model *model, int32_t shown);
    int32_t reach_settings_model_dock_recycle_bin(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_dock_recycle_bin(reach_settings_model *model);
    void reach_settings_model_set_wallpapers(reach_settings_model *model,
                                             const reach_config_snapshot *config);
    int32_t reach_settings_model_shows_wallpapers(const reach_settings_model *model,
                                                  const reach_config_snapshot *config);
    void reach_settings_model_set_wallpaper_monitors(reach_settings_model *model,
                                                     const reach_rect_i32 *bounds, size_t count);
    const uint16_t *reach_settings_model_monitor_wallpaper(const reach_settings_model *model,
                                                           size_t monitor_index);
    const uint16_t *reach_settings_model_wallpaper(const reach_settings_model *model);
    reach_wallpaper_look
    reach_settings_model_monitor_wallpaper_look(const reach_settings_model *model,
                                                size_t monitor_index);
    reach_wallpaper_look reach_settings_model_wallpaper_look(const reach_settings_model *model);
    int32_t reach_settings_model_select_wallpaper_fit(reach_settings_model *model, size_t fit);
    int32_t reach_settings_model_select_wallpaper_color(reach_settings_model *model, size_t index);
    size_t reach_settings_wallpaper_color_index(uint32_t color);
    const reach_wallpaper_measure *
    reach_settings_model_wallpaper_measure(const reach_settings_model *model, const uint16_t *path);
    int32_t reach_settings_model_uses_wallpaper(const reach_settings_model *model,
                                                const uint16_t *path);
    int32_t reach_settings_model_wallpaper_per_monitor(const reach_settings_model *model);
    void reach_settings_model_select_wallpaper_monitor(reach_settings_model *model,
                                                       size_t monitor_index);
    void reach_settings_model_choose_wallpaper(reach_settings_model *model, size_t monitor_index,
                                               const uint16_t *path);
    void reach_settings_model_replace_wallpaper(reach_settings_model *model, const uint16_t *source,
                                                const uint16_t *kept);
    int32_t reach_settings_model_keeps_wallpaper(const reach_settings_model *model,
                                                 const uint16_t *path);
    void reach_settings_model_toggle_same_wallpaper(reach_settings_model *model);
    void reach_settings_model_set_wallpaper_problem(reach_settings_model *model,
                                                    reach_wallpaper_keep_status problem,
                                                    const uint16_t *source);
    int32_t reach_settings_wallpaper_in_use(const reach_config_snapshot *config,
                                            const uint16_t *path);
    void reach_settings_model_set_wallpaper_pictures(reach_settings_model *model,
                                                     const reach_wallpaper_listing *listing);
    void reach_settings_model_remove_wallpaper_picture(reach_settings_model *model, size_t index);
    void reach_settings_model_scroll_wallpaper(reach_settings_model *model, float delta);
    void reach_settings_model_set_desktop_icons(reach_settings_model *model, int32_t shown);
    int32_t reach_settings_model_desktop_icons(const reach_settings_model *model);
    int32_t reach_settings_model_toggle_desktop_icons(reach_settings_model *model);
    void reach_settings_model_set_desktop_icons_side(reach_settings_model *model,
                                                     reach_config_desktop_icons_side side);
    reach_config_desktop_icons_side
    reach_settings_model_desktop_icons_side(const reach_settings_model *model);
    int32_t reach_settings_model_select_desktop_icons_side(reach_settings_model *model,
                                                           reach_config_desktop_icons_side side);
    void reach_settings_model_set_dock_position(reach_settings_model *model,
                                                reach_config_dock_position position);
    reach_config_dock_position
    reach_settings_model_dock_position(const reach_settings_model *model);
    int32_t reach_settings_model_select_dock_position(reach_settings_model *model,
                                                      reach_config_dock_position position);
    float reach_settings_slider_ratio_at(const reach_settings_slider_card_layout *slider, float x);
    int32_t reach_settings_model_power_dirty(const reach_settings_model *model);
    void reach_settings_model_power_mark_applied(reach_settings_model *model);
    int32_t reach_settings_model_apply_power_snapshot(reach_settings_model *model,
                                                      const reach_config_snapshot *snapshot);

    void reach_settings_model_set_account(reach_settings_model *model, const uint16_t *display_name,
                                          const uint16_t *user_name, int32_t is_admin,
                                          uint64_t picture);
    const uint16_t *reach_settings_account_type_label(int32_t is_admin);
    uint16_t reach_settings_account_initial(const reach_settings_model *model);
    void reach_settings_model_account_focus_password(reach_settings_model *model, size_t field);
    void reach_settings_model_account_blur(reach_settings_model *model);
    int32_t reach_settings_model_account_insert_char(reach_settings_model *model, uint16_t ch);
    int32_t reach_settings_model_account_handle_edit_key(reach_settings_model *model,
                                                         reach_text_edit_key key,
                                                         reach_text_edit_modifiers modifiers);
    int32_t reach_settings_model_account_submit_ready(reach_settings_model *model);
    void reach_settings_model_account_apply_status(reach_settings_model *model, int32_t status);
    const uint16_t *reach_settings_account_status_message(int32_t status);

    const reach_motion *reach_settings_model_button_press_motion(const reach_settings_model *model,
                                                                 int32_t hit_type);
    const reach_motion *
    reach_settings_model_item_button_press_motion(const reach_settings_model *model,
                                                  int32_t hit_type, size_t item_index);
    int32_t reach_settings_model_set_hovered_button(reach_settings_model *model, int32_t hit_type);

    int32_t
    reach_windows_update_matches_security_maintenance(const reach_windows_update_item *update);
    void reach_windows_update_apply_default_selection(reach_windows_update_list *updates);
    const uint16_t *reach_windows_update_state_label(reach_windows_update_state state);

    void reach_settings_model_apply_wifi_snapshot(reach_settings_model *model,
                                                  const reach_wifi_snapshot *snapshot);
    int32_t reach_settings_model_toggle_wifi_radio(reach_settings_model *model);
    void reach_settings_model_set_wifi_view(reach_settings_model *model,
                                            reach_settings_wifi_view view);
    void reach_settings_model_set_wifi_status(reach_settings_model *model,
                                              reach_wifi_session_status status,
                                              const uint16_t *ssid);
    int32_t reach_settings_model_wifi_row_visible(const reach_settings_model *model, size_t index);
    void reach_settings_model_wifi_expand_row(reach_settings_model *model, int32_t row);
    void reach_settings_model_wifi_focus_field(reach_settings_model *model, int32_t field);
    void reach_settings_model_wifi_blur(reach_settings_model *model);
    int32_t reach_settings_model_wifi_toggle_show_key(reach_settings_model *model);
    int32_t reach_settings_model_wifi_toggle_auto(reach_settings_model *model);
    void reach_settings_model_wifi_select_security(reach_settings_model *model, size_t option);
    reach_wifi_security reach_settings_wifi_security_option(size_t option);
    const uint16_t *reach_settings_wifi_security_option_label(size_t option);
    int32_t reach_settings_model_wifi_insert_char(reach_settings_model *model, uint16_t ch);
    int32_t reach_settings_model_wifi_handle_edit_key(reach_settings_model *model,
                                                      reach_text_edit_key key,
                                                      reach_text_edit_modifiers modifiers);
    int32_t reach_settings_model_wifi_add_ready(const reach_settings_model *model);
    int32_t reach_settings_model_wifi_build_add(const reach_settings_model *model,
                                                reach_wifi_connect_request *out_request);
    void reach_settings_model_wifi_clear_secrets(reach_settings_model *model);
    void reach_settings_model_scroll_wifi(reach_settings_model *model, float delta);
    int32_t reach_settings_model_sample_wifi_animations_at(reach_settings_model *model,
                                                           double now_seconds);
    int32_t reach_settings_model_wifi_animations_active(const reach_settings_model *model);

    void reach_settings_model_apply_bluetooth_snapshot(reach_settings_model *model,
                                                       const reach_bluetooth_snapshot *snapshot);
    void reach_settings_model_set_bluetooth_radio(reach_settings_model *model,
                                                  reach_bluetooth_state state);
    int32_t reach_settings_model_toggle_bluetooth_radio(reach_settings_model *model);
    void reach_settings_model_set_bluetooth_status(reach_settings_model *model,
                                                   reach_bluetooth_session_status status,
                                                   const uint16_t *device_id);
    void reach_settings_model_set_bluetooth_icon(reach_settings_model *model, size_t index,
                                                 uint64_t icon_id);
    void reach_settings_model_bluetooth_expand_row(reach_settings_model *model, int32_t row);
    void reach_settings_model_scroll_bluetooth(reach_settings_model *model, float delta);
    int32_t reach_settings_model_sample_bluetooth_animations_at(reach_settings_model *model,
                                                                double now_seconds);
    int32_t reach_settings_model_bluetooth_animations_active(const reach_settings_model *model);

    void reach_settings_layout_wifi(reach_settings_layout *layout, reach_settings_model *model,
                                    float scale);
    void reach_settings_layout_bluetooth(reach_settings_layout *layout, reach_settings_model *model,
                                         float scale);

    const reach_settings_nav_item *reach_settings_nav_items(size_t *out_count);
    const uint16_t *reach_settings_page_title(reach_settings_page page);
    const uint16_t *reach_settings_page_placeholder(reach_settings_page page);
    reach_settings_layout reach_settings_layout_for_bounds(reach_rect_f32 bounds,
                                                           const reach_theme *theme,
                                                           float dpi_scale,
                                                           reach_settings_model *model);
    reach_settings_hit_result reach_settings_hit_test(const reach_settings_layout *layout, float x,
                                                      float y);
    reach_result reach_settings_build_render_commands(const reach_settings_render_input *input,
                                                      reach_render_command_buffer *commands);

#ifdef __cplusplus
}
#endif
#endif
