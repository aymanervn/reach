#ifndef REACH_FEATURES_FEATURE_CONTRACT_H
#define REACH_FEATURES_FEATURE_CONTRACT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/config.h"
#include "reach/features/common/display_environment.h"
#include "reach/core/geometry.h"
#include "reach/features/common/menu_commands.h"
#include "reach/core/pinned_app.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/window_flags.h"
#include "reach/core/window_id.h"
#include "reach/core/workspace_id.h"
#include "reach/features/feature_capsule.h"
#include "reach/core/audio.h"
#include "reach/core/system_state.h"
#include "reach/ports/text_measure.h"
#include "reach/core/window.h"
#include "reach/services/now_playing.h"
#include "reach/services/system_stats.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_feature_notification_kind
    {
        REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED = 1,
        REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED = 2,
        REACH_FEATURE_NOTIFICATION_MEDIA_ACTION = 3,
        REACH_FEATURE_NOTIFICATION_MAIN_VOLUME = 4,
        REACH_FEATURE_NOTIFICATION_BRIGHTNESS = 5,
        REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED = 6,
        REACH_FEATURE_NOTIFICATION_PINNED_APPS_CHANGED = 7,
        REACH_FEATURE_NOTIFICATION_ICONS_RETAIN = 8,
        REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED = 9,
        REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED = 10,
        REACH_FEATURE_NOTIFICATION_POPUPS_CLOSED = 11,
        REACH_FEATURE_NOTIFICATION_APP_LAUNCH_FAILED = 12,
        REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED = 13,
        REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION = 14,
        REACH_FEATURE_NOTIFICATION_MENU_COMMAND = 15
    } reach_feature_notification_kind;

    typedef struct reach_feature_notification
    {
        reach_feature_notification_kind kind;
        reach_text_measure_port text_measure;
        float dpi_scale;
        reach_system_stats_snapshot system_stats;
        reach_now_playing_action media_action;
        reach_audio_volume_state volume;
        reach_brightness_state brightness;
        reach_window_tracking_refresh_report windows;
        int32_t window_restack_pending;
        const reach_pinned_app_model *pinned_apps;
        size_t pinned_app_count;
        int32_t icon_size_px;
        reach_display_environment display;
        const reach_config_snapshot *config;
        int32_t app_unpinned;
        uint16_t app_name[REACH_APPLICATION_TEXT_CAPACITY];
        reach_window_manipulation manipulation;
        uint32_t menu_command;
    } reach_feature_notification;

    typedef struct reach_feature_render_resource
    {
        uint64_t render_icon_id;
        uint64_t source_id;
        int32_t release_source;
    } reach_feature_render_resource;

    typedef struct reach_feature_render_resource_ops
    {
        size_t (*take_retired)(void *capsule, reach_feature_render_resource *out, size_t cap);
        size_t (*active_count)(const void *capsule);
        int32_t (*active_at)(const void *capsule, size_t index, reach_feature_render_resource *out);
        void (*release_source)(void *capsule, const reach_feature_render_resource *resource);
        void (*clear_active)(void *capsule);
    } reach_feature_render_resource_ops;

    typedef struct reach_feature_workspace_change
    {
        reach_workspace_id target;
        int32_t direction;
        int32_t edge;
        uintptr_t focus_window;
        int32_t restore_focus_window;
    } reach_feature_workspace_change;

    typedef enum reach_feature_workspace_cover
    {
        REACH_FEATURE_WORKSPACE_UNCOVERED = 0,
        REACH_FEATURE_WORKSPACE_COVERED = 1,
        REACH_FEATURE_WORKSPACE_COVER_PENDING = 2
    } reach_feature_workspace_cover;

    typedef struct reach_feature_menu_context
    {
        reach_rect_f32 monitor;
        float dpi_scale;
        reach_text_measure_port text_measure;
    } reach_feature_menu_context;

    typedef enum reach_feature_pointer_hold
    {
        REACH_FEATURE_POINTER_HOLD_IDLE = 0,
        REACH_FEATURE_POINTER_HOLD_KEEP = 1,
        REACH_FEATURE_POINTER_HOLD_RELEASE = 2
    } reach_feature_pointer_hold;

    typedef struct reach_feature_control_ops
    {
        int32_t (*set_open)(void *capsule, int32_t open, reach_feature_tick_result *out);
        void (*surface_hidden)(void *capsule, reach_feature_tick_result *out);
        void (*notify)(void *capsule, const reach_feature_notification *notification,
                       reach_feature_tick_result *out);
        const reach_feature_render_resource_ops *render_resources;
        reach_feature_workspace_cover (*cover_workspace_change)(
            void *capsule, const reach_feature_workspace_change *change,
            reach_feature_tick_result *out);
        void (*open_menu)(void *capsule, const reach_menu_request *request,
                          const reach_feature_menu_context *ctx);
        void (*refresh_menu)(void *capsule, const reach_menu_request *request);
        reach_feature_pointer_hold (*pointer_hold)(void *capsule, const reach_point_i32 *point,
                                                   int32_t owner_sequence_active);
        int32_t (*set_open_popups)(void *capsule, uint32_t slots);
    } reach_feature_control_ops;

    typedef struct reach_feature_surface_context
    {
        const reach_theme *theme;
        uint32_t theme_revision;
        reach_rect_f32 monitor_bounds;
        reach_rect_f32 available_bounds;
        reach_rect_f32 left_reserved_bounds;
        reach_rect_f32 right_reserved_bounds;
        reach_rect_f32 anchor_bounds;
        reach_rect_f32 last_bounds;
        reach_rect_f32 visible_bounds;
        reach_rect_f32 render_bounds;
        reach_rect_f32 content_rect;
        reach_transform_f32 render_transform;
        reach_text_measure_port text_measure;
        float dpi_scale;
        int32_t icon_size_px;
        int32_t transition_visible;
        int32_t bounds_valid;
        reach_rect_f32 anchor_button;
        float anchor_bar_edge_y;
        float anchor_bar_edge_x;
        float anchor_bar_height;
        int32_t anchor_direction;
        int32_t anchor_valid;
        int32_t retained_supported;
        int32_t window_thumbnails_supported;
        int32_t content_transform_active;
        reach_window_id preferred_front_source;
    } reach_feature_surface_context;

    typedef struct reach_feature_surface_ops
    {
        int32_t (*arrange)(void *capsule, const reach_feature_surface_context *ctx);
        reach_result (*append_render_commands)(void *capsule,
                                               const reach_feature_surface_context *ctx,
                                               reach_render_command_buffer *out_commands);
        int32_t (*pointer_observation)(const void *capsule, reach_rect_union *out);
        uint32_t (*monitor)(const void *capsule);
    } reach_feature_surface_ops;

    typedef struct reach_feature_anchor
    {
        reach_rect_f32 button;
        float bar_edge_y;
        float bar_edge_x;
        float bar_height;
        int32_t direction;
    } reach_feature_anchor;

    typedef enum reach_surface_class
    {
        REACH_SURFACE_CLASS_PERSISTENT = 0,
        REACH_SURFACE_CLASS_TRANSIENT = 1,
        REACH_SURFACE_CLASS_POPUP = 2,
        REACH_SURFACE_CLASS_OVERLAY = 3
    } reach_surface_class;

    typedef enum reach_surface_shadow
    {
        REACH_SURFACE_SHADOW_NONE = 0,
        REACH_SURFACE_SHADOW_BAR = 1,
        REACH_SURFACE_SHADOW_POPUP = 2
    } reach_surface_shadow;

    typedef enum reach_surface_pointer_flags
    {
        REACH_SURFACE_POINTER_NONE = 0,
        REACH_SURFACE_POINTER_RELAYOUT_REDRAWS = 1u << 0,
        REACH_SURFACE_POINTER_SOURCE_GATED = 1u << 1,

        REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED = 1u << 2,

        REACH_SURFACE_POINTER_DOWN_APPLIES_UNHANDLED = 1u << 3,

        REACH_SURFACE_POINTER_EXCLUSIVE_WHILE_OPEN = 1u << 4,

        REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE = 1u << 5,

        REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE = 1u << 6,
        REACH_SURFACE_POINTER_CANCEL_BEFORE_DOWN = 1u << 7
    } reach_surface_pointer_flags;

    typedef enum reach_surface_behavior_flags
    {
        REACH_SURFACE_BEHAVIOR_NONE = 0,

        REACH_SURFACE_BEHAVIOR_EXCLUSIVE = 1u << 0,
        REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE = 1u << 1,
        REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH = 1u << 2,
        REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE = 1u << 3,
        REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR = 1u << 4,
        REACH_SURFACE_BEHAVIOR_STAY_BELOW_RAISED_DESKTOP = 1u << 5
    } reach_surface_behavior_flags;

    typedef enum reach_surface_redraw_reason
    {
        REACH_SURFACE_REDRAW_OPEN_WINDOWS = 1u << 0,
        REACH_SURFACE_REDRAW_FOREGROUND = 1u << 1,
        REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED = 1u << 2,
        REACH_SURFACE_REDRAW_ACTIVATION_COMPLETED = 1u << 3,
        REACH_SURFACE_REDRAW_CLOCK = 1u << 4,
        REACH_SURFACE_REDRAW_INPUT_LANGUAGE = 1u << 5,
        REACH_SURFACE_REDRAW_WALLPAPER_TONE = 1u << 6
    } reach_surface_redraw_reason;

    typedef struct reach_surface_traits
    {
        reach_surface_class cls;
        reach_surface_shadow shadow;
        uint32_t pointer_flags;
        uint32_t behavior_flags;
        uint32_t redraw_on;
        uint32_t window_flags;
        int32_t popup_chrome;
        int32_t bar_shown_while_open;
        int32_t restores_focus_on_close;
        int32_t close_on_persistent_press;
        int32_t refresh_world_on_open;
        int32_t opens_without_control;
        int32_t retarget_in_place;
    } reach_surface_traits;

#ifdef __cplusplus
}
#endif

#endif
