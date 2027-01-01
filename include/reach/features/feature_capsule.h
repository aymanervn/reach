#ifndef REACH_FEATURES_FEATURE_CAPSULE_H
#define REACH_FEATURES_FEATURE_CAPSULE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/animated_rect.h"

#include "reach/core/geometry.h"
#include "reach/core/render_commands.h"
#include "reach/support/util.h"
#include "reach/core/ui_events.h"
#include "reach/core/window_id.h"
#include "reach/features/common/bar_visibility.h"
#include "reach/features/common/feature_action.h"
#include "reach/features/common/feature_target.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_feature_tick_result
    {
        int32_t redraw;
        int32_t relayout;
        int32_t request_update;
        int32_t workspace_change_ready;
    } reach_feature_tick_result;

    typedef enum reach_feature_presentation_sync
    {
        REACH_FEATURE_PRESENTATION_SYNC_NONE = 0,
        REACH_FEATURE_PRESENTATION_SYNC_AFTER_RENDER,
        REACH_FEATURE_PRESENTATION_SYNC_AFTER_LAYOUT
    } reach_feature_presentation_sync;

    typedef enum reach_pointer_event_kind
    {
        REACH_POINTER_EVENT_DOWN = 1,
        REACH_POINTER_EVENT_UP = 2,
        REACH_POINTER_EVENT_MOVE = 3,
        REACH_POINTER_EVENT_WHEEL = 4,
        REACH_POINTER_EVENT_LEAVE = 5,
        REACH_POINTER_EVENT_CANCEL = 6
    } reach_pointer_event_kind;

    typedef enum reach_pointer_coordinate_space
    {
        REACH_POINTER_COORDINATE_SCREEN = 0,
        REACH_POINTER_COORDINATE_SURFACE_LOCAL = 1
    } reach_pointer_coordinate_space;

    typedef enum reach_pointer_surface_relation
    {
        REACH_POINTER_SURFACE_UNKNOWN = 0,
        REACH_POINTER_SURFACE_INSIDE = 1,
        REACH_POINTER_SURFACE_OUTSIDE = 2
    } reach_pointer_surface_relation;

    typedef struct reach_feature_control
    {
        uint32_t slot;
        size_t index;
        int32_t valid;
        int32_t popup_trigger;
        uint64_t identity;
    } reach_feature_control;

    typedef struct reach_pointer_event
    {
        reach_pointer_event_kind kind;
        reach_pointer_coordinate_space coordinate_space;
        int32_t x;
        int32_t y;
        int32_t wheel_delta;
        uint32_t modifiers;
        reach_pointer_button button;
        int32_t double_click;
        reach_pointer_surface_relation surface_relation;
        int32_t owner_trigger;
        uint64_t area;
    } reach_pointer_event;

    typedef struct reach_capsule_action
    {
        uint32_t kind;
        uint32_t flags;
        size_t index;
        uint64_t id;
        uintptr_t window;
        float value;

        reach_feature_target target;
        const uintptr_t *windows;
        size_t window_count;
    } reach_capsule_action;

    typedef struct reach_capsule_event_result
    {
        int32_t handled;
        int32_t redraw;
        int32_t relayout;
        int32_t request_update;
        reach_capsule_action action;
    } reach_capsule_event_result;

    typedef struct reach_capsule_pointer_result
    {
        int32_t handled;
        int32_t redraw;
        int32_t relayout;
        int32_t capture;
        int32_t sync_pointer_subscriptions;
        int32_t continue_source_sequence;
        int32_t cancel_source_sequence;
        reach_feature_control control;
        reach_capsule_action action;
    } reach_capsule_pointer_result;

    typedef enum reach_feature_bar_reveal_policy
    {
        REACH_FEATURE_BAR_REVEAL_ALWAYS = 0,
        REACH_FEATURE_BAR_REVEAL_FULLSCREEN = 1,
        REACH_FEATURE_BAR_REVEAL_DISABLED = 2
    } reach_feature_bar_reveal_policy;

    typedef struct reach_feature_surface_geometry
    {
        reach_rect_f32 visible_bounds;
        reach_rect_f32 envelope_bounds;
        reach_rect_f32 window_clip_bounds;
        int32_t has_input_bounds;
        reach_rect_motion input_bounds;
        reach_feature_presentation_sync presentation_sync;
        int32_t raise_desktop;
        reach_motion desktop_blur;
        int32_t manage_monitor_work_area;
        int32_t reserve_monitor_work_area;
        float work_area_clearance;
        reach_rect_f32 work_area_bounds;
        int32_t has_work_area_edge;
        reach_bar_edge work_area_edge;
        reach_feature_bar_reveal_policy bar_reveal_policy;
        int32_t bar_hold_shown;
        float notch_anchor_x;
        int32_t notch_side;
        double deadline_seconds;
        int32_t wait_for_presentation;
        struct
        {
            float max_scale;
            reach_rect_f32 translation_bounds;
            int32_t retained;
            reach_render_group group;
            reach_motion center_x;
            reach_motion center_y;
        } presentation;
        reach_cursor_kind cursor_kind;
        reach_rect_f32 cursor_region;
        reach_window_id stack_window;
        int32_t stack_in_front;
    } reach_feature_surface_geometry;

    typedef struct reach_feature_input_area
    {
        uint64_t id;
        reach_rect_f32 bounds;
        reach_window_id stack_window;
        reach_cursor_kind cursor_kind;
    } reach_feature_input_area;

    typedef struct reach_feature_capsule_ops
    {

        void (*reset)(void *capsule);

        void (*tick)(void *capsule, double delta_seconds, reach_feature_tick_result *out);
        int32_t (*is_open)(const void *capsule);

        void (*on_game_mode)(void *capsule, int32_t enabled);

        int32_t (*needs_frame)(const void *capsule);

        int32_t (*wants_pointer_move)(const void *capsule);

        void (*handle_pointer)(void *capsule, const reach_pointer_event *event,
                               reach_capsule_pointer_result *out);

        int32_t (*pointer_sequence_active)(const void *capsule);

        size_t (*input_regions)(const void *capsule, reach_rect_f32 *out_regions,
                                size_t max_regions);

        void (*surface_geometry)(const void *capsule, reach_feature_surface_geometry *out);

        int32_t (*pointer_capture_active)(const void *capsule);

        void (*handle_event)(void *capsule, const reach_ui_event *event,
                             reach_capsule_event_result *out);

        int32_t (*control_at_point)(const void *capsule, int32_t screen_x, int32_t screen_y,
                                    reach_feature_control *out);

        int32_t (*presentation_visible)(const void *capsule);
        void (*presentation_committed)(void *capsule, reach_result result,
                                       reach_feature_tick_result *out);
        void (*set_close_handoff_pending)(void *capsule, int32_t pending,
                                          reach_feature_tick_result *out);
        size_t (*input_regions_at)(const void *capsule, double now_seconds,
                                   reach_rect_f32 *out_regions, size_t max_regions);
        size_t (*input_areas)(const void *capsule, reach_feature_input_area *out_areas,
                              size_t max_areas);
    } reach_feature_capsule_ops;

#ifdef __cplusplus
}
#endif

#endif
