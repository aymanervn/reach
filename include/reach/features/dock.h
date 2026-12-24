#ifndef REACH_FEATURES_DOCK_H
#define REACH_FEATURES_DOCK_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/menu_commands.h"
#include "reach/core/pinned_app.h"
#include "reach/features/common/popup.h"
#include "reach/core/render_commands.h"
#include "reach/ports/icon_provider.h"
#include "reach/ports/window_manager.h"
#include "reach/core/theme.h"
#include "reach/features/common/bar_visibility.h"
#include "reach/features/common/reorder.h"
#include "reach/features/common/layout_input.h"
#include "reach/features/common/pressable.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/icon_service.h"
#include "reach/services/recycle_bin.h"
#include "reach/services/window_tracking.h"
#include "reach/support/motion.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_DOCK_BOTTOM_MARGIN_DP 4.0f
#define REACH_DOCK_SIDE_MARGIN_DP 32.0f

    typedef struct reach_dock_model
    {
        float height;
        float icon_size;
        float gap;
        int32_t visible;
    } reach_dock_model;

    typedef struct reach_dock_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 trigger_button;
        reach_rect_f32 app_slots[REACH_MAX_DOCK_ITEMS];
        size_t app_slot_count;
        size_t pinned_slot_count;
        reach_rect_f32 running_separator;
        reach_rect_f32 recycle_bin;
        reach_rect_f32 recycle_bin_separator;
        float available_width;
        float native_height;
        float content_scale;
        float max_size_scale;
        reach_rect_f32 resize_edge;
    } reach_dock_layout;

    void reach_dock_model_defaults(reach_dock_model *dock);

    reach_result reach_dock_layout_compute(const reach_dock_model *dock,
                                           const reach_ui_layout_input *input,
                                           reach_dock_layout *out_layout);

    typedef int32_t (*reach_dock_window_matches_pinned_fn)(void *user,
                                                           const reach_pinned_app_model *pinned_app,
                                                           const reach_window_snapshot *window);

#define REACH_DOCK_TEXT_CAPACITY 260
#define REACH_DOCK_MAX_INSTANCES REACH_MAX_OPEN_WINDOWS

    typedef struct reach_dock_item_model
    {
        uint32_t key;
        int32_t pinned;
        uint32_t pin_id;

        reach_application application;

        uintptr_t instances[REACH_DOCK_MAX_INSTANCES];
        size_t instance_count;
        uintptr_t window;
    } reach_dock_item_model;

    typedef struct reach_dock_feature_model
    {
        reach_dock_item_model *items;
        size_t item_count;
        uint32_t order[REACH_MAX_DOCK_ITEMS];
        size_t order_count;
    } reach_dock_feature_model;

    reach_result reach_dock_feature_model_init(reach_dock_feature_model *model);
    void reach_dock_feature_model_reset(reach_dock_feature_model *model);
    void reach_dock_feature_model_destroy(reach_dock_feature_model *model);
    size_t reach_dock_feature_model_find_item_key(const reach_dock_feature_model *model,
                                                  uint32_t key);
    size_t reach_dock_feature_model_find_order_key(const reach_dock_feature_model *model,
                                                   uint32_t key);
    void reach_dock_feature_model_move_order(reach_dock_feature_model *model, size_t source,
                                             size_t target);
    uint32_t reach_dock_item_key_at(const reach_dock_feature_model *model, size_t index);
    int32_t reach_dock_item_identity_matches(const reach_dock_item_model *item,
                                             const reach_application_identity *identity);
    size_t reach_dock_feature_model_pinned_order_index(const reach_dock_feature_model *model,
                                                       uint32_t pin_id);
    size_t
    reach_dock_find_pinned_for_window(const reach_pinned_app_model *pinned_apps,
                                      size_t pinned_app_count, const reach_window_snapshot *window,
                                      reach_dock_window_matches_pinned_fn window_matches_pinned,
                                      void *match_user);
    void reach_dock_feature_model_build_items(
        reach_dock_feature_model *model, uint32_t *next_key,
        const reach_pinned_app_model *pinned_apps, size_t pinned_app_count,
        const reach_window_snapshot *open_windows, const uint32_t *window_group_ids,
        size_t open_window_count, reach_dock_window_matches_pinned_fn window_matches_pinned,
        void *match_user);
    typedef struct reach_dock_render_item
    {
        reach_icon_handle icon;
        uint16_t fallback_initial;
    } reach_dock_render_item;

    typedef struct reach_dock_render_input
    {
        const reach_theme *theme;
        const reach_dock_layout *layout;
        const reach_dock_feature_model *model;
        const reach_dock_render_item *render_items;
        size_t render_item_count;
        const reach_motion *item_motion;
        const reach_motion *item_hop;
        const int32_t *item_attention;
        const reach_motion *running_separator_motion;
        const float *running_separator_reveal;

        const float *item_reveal;
        size_t item_reveal_count;
        size_t dragged_render_index;
        size_t click_feedback_index;
        const reach_motion *click_feedback;
        size_t trigger_feedback_index;
        uint64_t recycle_bin_icon_id;
        size_t recycle_bin_feedback_index;
        int32_t text_alignment_center;
        float dpi_scale;
    } reach_dock_render_input;

    reach_result reach_dock_build_render_commands(const reach_dock_render_input *input,
                                                  reach_render_command_buffer *out_commands);

    typedef enum reach_dock_pointer_region
    {
        REACH_DOCK_POINTER_REGION_NONE = 0,
        REACH_DOCK_POINTER_REGION_ITEM = 1,
        REACH_DOCK_POINTER_REGION_TRIGGER = 5,
        REACH_DOCK_POINTER_REGION_RESIZE_EDGE = 6
    } reach_dock_pointer_region;

    typedef enum reach_dock_control_slot
    {
        REACH_DOCK_CONTROL_NONE = 0,
        REACH_DOCK_CONTROL_ITEM = 1,
        REACH_DOCK_CONTROL_TRIGGER = 2
    } reach_dock_control_slot;

    typedef struct reach_dock_routes
    {
        void *user;

        void (*item_context_menu)(void *user, const reach_menu_request *request);

        void (*item_hovered)(void *user, const reach_menu_request *request);
        double (*hover_takeover_seconds)(void *user);
        void (*trigger_activated)(void *user, size_t trigger);
        void (*item_windows_changed)(void *user, const reach_menu_request *request);
    } reach_dock_routes;

    typedef reach_result reach_dock_size_submit(void *context, int32_t size_percent);

    typedef struct reach_dock_size_writer
    {
        void *context;
        reach_dock_size_submit *submit;
    } reach_dock_size_writer;

#define REACH_DOCK_TRIGGER_PRIMARY 0

    size_t reach_dock_reorder_target(const reach_dock_feature_model *model,
                                     const reach_dock_layout *layout, size_t current_index,
                                     float dragged_box_x);

#define REACH_DOCK_SLOT_CAPACITY (REACH_MAX_DOCK_ITEMS + 3)

#define REACH_DOCK_RECYCLE_BIN_INDEX (REACH_MAX_DOCK_ITEMS + 1)
#define REACH_DOCK_RECYCLE_BIN_KEY UINT32_MAX

    typedef struct reach_dock reach_dock;

    reach_result reach_dock_create(reach_dock **out_animations);
    void reach_dock_destroy(reach_dock *animations);

    void reach_dock_attach_services(reach_dock *dock, reach_icon_service *icons,
                                    reach_window_tracking *windows);

    void reach_dock_bind_size_writer(reach_dock *dock, reach_dock_size_writer writer);

    void reach_dock_set_routes(reach_dock *dock, const reach_dock_routes *routes);

    const reach_feature_capsule_ops *reach_dock_capsule_ops(void);

    void reach_dock_mark_items_changed(reach_dock *dock);

    void reach_dock_apply_pinned_apps(reach_dock *dock, const reach_pinned_app_model *apps,
                                      size_t count);

    const reach_bar_reveal_ops *reach_dock_reveal_ops(void);

    typedef struct reach_dock_build_context
    {
        const reach_theme *theme;
        float dpi_scale;
        float icon_size;
        float gap;
        float size_scale;
        const reach_pinned_app_model *pinned_apps;
        size_t pinned_app_count;
    } reach_dock_build_context;

    typedef struct reach_dock_fit_result
    {
        float scale;
        float width;
        float height;
        float icon_size;
        float gap;
        float outer_padding;
    } reach_dock_fit_result;

    reach_dock_fit_result reach_dock_fit_metrics(float native_height, float native_icon_size,
                                                 float native_gap, float native_border_thickness,
                                                 float available_width, float app_slot_units,
                                                 float size_scale);

    typedef struct reach_dock_arrange_context
    {
        const reach_theme *theme;
        reach_rect_f32 monitor_bounds;
        float dpi_scale;
    } reach_dock_arrange_context;

    void reach_dock_build_layout(reach_dock *dock, const reach_dock_build_context *ctx,
                                 reach_dock_layout *layout);
    void reach_dock_rebuild_items(reach_dock *dock, const reach_dock_build_context *ctx,
                                  const reach_dock_layout *old_layout,
                                  reach_dock_layout *out_layout);
    int32_t reach_dock_take_items_changed(reach_dock *dock);
    int32_t reach_dock_slots_animating(const reach_dock *dock);

    void reach_dock_apply_config(reach_dock *dock, float height, int32_t size);
    void reach_dock_set_auto_hide(reach_dock *dock, int32_t auto_hide);
    void reach_dock_attach_recycle_bin(reach_dock *dock, reach_recycle_bin *recycle_bin);
    void reach_dock_set_recycle_bin_shown(reach_dock *dock, int32_t shown);
    size_t reach_dock_index_for_key(const reach_dock *dock, uint32_t key);
    int32_t reach_dock_arrange(reach_dock *dock, const reach_dock_arrange_context *ctx);
    const reach_dock_layout *reach_dock_arranged_layout(const reach_dock *dock);

    reach_point_i32 reach_dock_local_point(const reach_dock_layout *layout, int32_t x, int32_t y);
    reach_rect_f32 reach_dock_rect_to_screen(const reach_dock_layout *layout, reach_rect_f32 rect);
    int32_t reach_dock_item_anchor(const reach_dock *dock, size_t index, reach_rect_f32 *out_button,
                                   float *out_bar_edge_y);

    enum
    {
        REACH_DOCK_FEEDBACK_TRIGGER = REACH_MAX_DOCK_ITEMS
    };

    int32_t reach_dock_retain_context_feedback(reach_dock *dock);
    int32_t reach_dock_clear_context_feedback(reach_dock *dock);

    typedef struct reach_dock_render_context
    {
        const reach_theme *theme;
        const reach_dock_layout *layout;
        int32_t icon_size_px;
        float dpi_scale;
    } reach_dock_render_context;

    reach_result reach_dock_append_render_commands(reach_dock *dock,
                                                   const reach_dock_render_context *ctx,
                                                   reach_render_command_buffer *out_commands);

    typedef struct reach_dock_surface_render_context
    {
        const reach_theme *theme;
        reach_rect_f32 bounds;
        int32_t icon_size_px;
        float dpi_scale;
    } reach_dock_surface_render_context;

    reach_result
    reach_dock_append_surface_render_commands(reach_dock *dock,
                                              const reach_dock_surface_render_context *ctx,
                                              reach_render_command_buffer *out_commands);

    void reach_dock_touch_icons(reach_dock *dock, int32_t icon_size_px);

    typedef struct reach_dock_drag_state
    {
        reach_reorder_drag item;
        size_t target_index;
        int32_t preview_active;
        int32_t preview_pinned;
        int32_t started_pinned;
        uint32_t started_pin_id;
        int32_t pending_active;
        uint32_t pending_key;
        int32_t pending_pinned;
    } reach_dock_drag_state;

    typedef struct reach_dock_state
    {
        reach_dock_feature_model model;

        reach_bar_visibility_state visibility;
        reach_pressable pressable;

        reach_dock_drag_state drag;
        size_t hovered_item;

        reach_reorder_slide item_slides[REACH_MAX_DOCK_ITEMS];
        reach_motion running_separator_x;
        int32_t items_changed;
    } reach_dock_state;

    size_t reach_dock_item_count(reach_dock *dock);
    const reach_dock_item_model *reach_dock_item_at(reach_dock *dock, size_t index);

    size_t reach_dock_build_item_context_commands(reach_dock *dock, size_t item_index,
                                                  uint32_t *out_commands, size_t cap);

    typedef struct reach_dock_item_window
    {
        uintptr_t window;
        const uint16_t *title;
    } reach_dock_item_window;

    size_t reach_dock_collect_item_windows(reach_dock *dock, size_t item_index,
                                           reach_dock_item_window *out, size_t cap);

    int32_t reach_dock_build_menu_request(reach_dock *dock, size_t item_index, float pointer_x,
                                          float pointer_y, reach_menu_request *out_request);

    uint32_t reach_dock_order_key_at(reach_dock *dock, size_t index);
    void reach_dock_restore_order(reach_dock *dock, const uint32_t *keys, size_t count);

    const reach_feature_control_ops *reach_dock_control_ops(void);
    const reach_feature_surface_ops *reach_dock_surface_ops(void);
    int32_t reach_dock_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                      uint64_t identity, reach_feature_anchor *out);

#ifdef __cplusplus
}
#endif

#endif
