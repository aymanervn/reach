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
#include "reach/core/window_id.h"
#include "reach/core/workspace_id.h"
#include "reach/features/feature_capsule.h"
#include "reach/ports/audio_volume.h"
#include "reach/ports/input_source.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/text_measure.h"
#include "reach/ports/window_manager.h"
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
        reach_desktop_layer desktop_layers[REACH_DESKTOP_LAYER_MAX];
        size_t desktop_layer_count;
    } reach_feature_workspace_change;

    typedef enum reach_feature_workspace_cover
    {
        REACH_FEATURE_WORKSPACE_UNCOVERED = 0,
        REACH_FEATURE_WORKSPACE_COVERED = 1,
        REACH_FEATURE_WORKSPACE_COVER_PENDING = 2
    } reach_feature_workspace_cover;

    typedef struct reach_feature_menu_context
    {
        const reach_theme *theme;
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
    } reach_feature_control_ops;

    typedef struct reach_feature_surface_context
    {
        const reach_theme *theme;
        uint32_t theme_revision;
        reach_rect_f32 monitor_bounds;
        reach_rect_f32 available_bounds;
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
        float bar_height;
        int32_t direction;
    } reach_feature_anchor;

#ifdef __cplusplus
}
#endif

#endif
