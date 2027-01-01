#ifndef REACH_FEATURES_DOCK_INTERNAL_H
#define REACH_FEATURES_DOCK_INTERNAL_H

#include "reach/core/config.h"
#include "reach/core/metrics.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/window.h"
#include "reach/features/common/layout_input.h"
#include "reach/features/common/popup.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/reorder.h"
#include "reach/features/dock.h"
#include "reach/support/motion.h"

#include <vector>
#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_DOCK_BOTTOM_MARGIN_DP REACH_DOCK_BOTTOM_MARGIN
#define REACH_DOCK_SIDE_MARGIN_DP 32.0f

    static inline int32_t reach_dock_position_is_vertical(reach_config_dock_position position)
    {
        return position == REACH_CONFIG_DOCK_POSITION_LEFT ||
               position == REACH_CONFIG_DOCK_POSITION_RIGHT;
    }

    static inline reach_bar_edge reach_dock_bar_edge(reach_config_dock_position position)
    {
        if (position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            return REACH_BAR_EDGE_LEFT;
        }
        if (position == REACH_CONFIG_DOCK_POSITION_RIGHT)
        {
            return REACH_BAR_EDGE_RIGHT;
        }
        return REACH_BAR_EDGE_BOTTOM;
    }

    static inline int32_t reach_dock_popup_direction(reach_config_dock_position position)
    {
        if (position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            return REACH_POPUP_DROP_RIGHT;
        }
        if (position == REACH_CONFIG_DOCK_POSITION_RIGHT)
        {
            return REACH_POPUP_DROP_LEFT;
        }
        return REACH_POPUP_DROP_UP;
    }

    typedef struct reach_dock_model
    {
        float height;
        float icon_size;
        float gap;
        int32_t visible;
        reach_config_dock_position position;
    } reach_dock_model;

    typedef struct reach_dock_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 trigger_button;
        std::vector<reach_rect_f32> app_slots;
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
        reach_config_dock_position position;
    } reach_dock_layout;

    static inline float reach_dock_layout_thickness(const reach_dock_layout *layout)
    {
        return reach_dock_position_is_vertical(layout->position) ? layout->bounds.width
                                                                 : layout->bounds.height;
    }

    void reach_dock_set_position(reach_dock *dock, reach_config_dock_position position);
    reach_config_dock_position reach_dock_position(const reach_dock *dock);

    void reach_dock_model_defaults(reach_dock_model *dock);
    reach_result reach_dock_layout_compute(const reach_dock_model *dock,
                                           const reach_ui_layout_input *input,
                                           reach_dock_layout *out_layout);

    typedef int32_t (*reach_dock_window_matches_pinned_fn)(void *user,
                                                           const reach_pinned_app_model *pinned_app,
                                                           const reach_window_snapshot *window);

#define REACH_DOCK_TEXT_CAPACITY 260

    typedef struct reach_dock_item_model
    {
        uint32_t key;
        int32_t pinned;
        uint32_t pin_id;
        uint32_t group_id;
        uint16_t window_icon_ref[80];
        int32_t prefer_window_icon;
        int32_t pinning_prevented;
        reach_application application;

        uintptr_t *instances;
        size_t instance_count;
        uintptr_t window;
    } reach_dock_item_model;

    typedef struct reach_dock_feature_model
    {
        reach_dock_item_model *items;
        size_t item_capacity;
        uintptr_t *window_storage;
        size_t window_capacity;
        size_t item_count;
        std::vector<uint32_t> order;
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
        uint64_t icon_id;
        uint16_t fallback_initial;
    } reach_dock_render_item;

    typedef enum reach_dock_gpu_mode
    {
        REACH_DOCK_GPU_STATIC = 0,
        REACH_DOCK_GPU_SLOTS = 1,
        REACH_DOCK_GPU_SIZE_SCALE = 2,
        REACH_DOCK_GPU_CPU_FALLBACK = 3
    } reach_dock_gpu_mode;

    typedef struct reach_dock_gpu_motion
    {
        reach_dock_gpu_mode mode;
        reach_rect_f32 active_bounds;
        reach_rect_motion body_motion;
        double deadline_seconds;
        reach_dock_layout raster_layout;
        reach_motion content_scale;
        reach_motion content_x;
        reach_motion content_y;
        reach_motion trigger_x;
        reach_motion recycle_bin_x;
        reach_motion recycle_sep_x;
        reach_motion running_sep_x;
        reach_motion running_sep_reveal;
        size_t item_count;
        std::vector<reach_motion> item_x;
        std::vector<reach_motion> item_reveal;
    } reach_dock_gpu_motion;

    typedef struct reach_dock_render_scratch
    {
        reach_dock_layout layout;
        std::vector<reach_motion> item_motion;
        std::vector<reach_motion> item_hop;
        std::vector<int32_t> item_attention;
        std::vector<float> item_reveal;
        std::vector<reach_dock_render_item> render_items;
    } reach_dock_render_scratch;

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
        const reach_dock_gpu_motion *gpu_motion;

        const float *item_reveal;
        size_t item_reveal_count;
        size_t dragged_render_index;
        size_t click_feedback_index;
        const reach_motion *click_feedback;
        size_t trigger_feedback_index;
        uint64_t recycle_bin_icon_id;
        size_t recycle_bin_feedback_index;
        int32_t recycle_bin_aimed;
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

    size_t reach_dock_reorder_target(const reach_dock_feature_model *model,
                                     const reach_dock_layout *layout, size_t current_index,
                                     float dragged_box_x);

#define REACH_DOCK_RECYCLE_BIN_INDEX (SIZE_MAX - 1)
#define REACH_DOCK_RECYCLE_BIN_KEY UINT32_MAX

    void reach_dock_mark_items_changed(reach_dock *dock);
    void reach_dock_apply_pinned_apps(reach_dock *dock, const reach_pinned_app_model *apps,
                                      size_t count);

    typedef struct reach_dock_build_context
    {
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
    void reach_dock_set_recycle_bin_shown(reach_dock *dock, int32_t shown);
    size_t reach_dock_index_for_key(const reach_dock *dock, uint32_t key);
    int32_t reach_dock_arrange(reach_dock *dock, const reach_dock_arrange_context *ctx);
    const reach_dock_layout *reach_dock_arranged_layout(const reach_dock *dock);
    reach_point_i32 reach_dock_local_point(const reach_dock_layout *layout, int32_t x, int32_t y);
    reach_rect_f32 reach_dock_rect_to_screen(const reach_dock_layout *layout, reach_rect_f32 rect);
    int32_t reach_dock_item_anchor(const reach_dock *dock, size_t index, reach_rect_f32 *out_button,
                                   float *out_bar_edge_x, float *out_bar_edge_y);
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
    void reach_dock_prefetch_icons(reach_dock *dock, int32_t icon_size_px);
    void reach_dock_mark_icons_dirty(reach_dock *dock);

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
        double pending_deadline;
    } reach_dock_drag_state;

    typedef struct reach_dock_state
    {
        reach_dock_feature_model model;

        reach_bar_visibility_state visibility;
        reach_pressable pressable;

        reach_dock_drag_state drag;
        size_t hovered_item;

        std::vector<reach_reorder_slide> item_slides;
        reach_motion running_separator_x;
        int32_t items_changed;
    } reach_dock_state;

    size_t reach_dock_item_count(reach_dock *dock);
    const reach_dock_item_model *reach_dock_item_at(reach_dock *dock, size_t index);
    size_t reach_dock_build_item_context_commands(reach_dock *dock, size_t item_index,
                                                  uint32_t *out_commands, size_t cap);

    size_t reach_dock_collect_item_windows(reach_dock *dock, size_t item_index,
                                           reach_menu_window *out, size_t cap);
    int32_t reach_dock_build_menu_request(reach_dock *dock, size_t item_index, float pointer_x,
                                          float pointer_y, reach_menu_request *out_request);
    uint32_t reach_dock_order_key_at(reach_dock *dock, size_t index);
    void reach_dock_restore_order(reach_dock *dock, const uint32_t *keys, size_t count);

#ifdef __cplusplus
}
#endif

#endif
