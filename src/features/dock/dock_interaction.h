#ifndef REACH_FEATURES_DOCK_INTERACTION_H
#define REACH_FEATURES_DOCK_INTERACTION_H

#include "reach/features/dock.h"

typedef enum reach_dock_hit_type
{
    REACH_DOCK_HIT_NONE = 0,
    REACH_DOCK_HIT_ITEM = 1,
    REACH_DOCK_HIT_TRIGGER = 5,
    REACH_DOCK_HIT_RESIZE_EDGE = 6,
    REACH_DOCK_HIT_RECYCLE_BIN = 7
} reach_dock_hit_type;

typedef struct reach_dock_hit_result
{
    reach_dock_hit_type type;
    size_t index;
} reach_dock_hit_result;

reach_rect_f32 reach_dock_resize_edge_rect(const reach_theme *theme,
                                           const reach_dock_layout *layout);
reach_dock_hit_result reach_dock_hit_test(const reach_dock_layout *layout, int32_t x, int32_t y);
float reach_dock_drag_clamped_x(const reach_theme *theme, const reach_dock_layout *layout,
                                int32_t cursor_x, float grab_offset_x);

typedef enum reach_dock_item_action_type
{
    REACH_DOCK_ITEM_ACTION_NONE = 0,
    REACH_DOCK_ITEM_ACTION_OPEN_APP = 1,
    REACH_DOCK_ITEM_ACTION_FOCUS_WINDOW = 2
} reach_dock_item_action_type;

typedef struct reach_dock_item_action
{
    reach_dock_item_action_type type;
    uintptr_t window;
} reach_dock_item_action;

typedef struct reach_dock_interaction_context
{
    const reach_theme *theme;
    const reach_dock_layout *layout;
} reach_dock_interaction_context;

typedef struct reach_dock_interaction_result
{
    int32_t redraw;
    int32_t rebuild_items;
    int32_t move_pin;
    uint32_t move_pin_id;
    size_t move_pin_target;
    int32_t pin;
    size_t pin_item_index;
    size_t pin_insert_index;
    int32_t unpin;
    uint32_t unpin_id;
} reach_dock_interaction_result;

void reach_dock_item_press(reach_dock *dock, size_t index, int32_t x, int32_t y,
                           const reach_dock_interaction_context *ctx,
                           reach_dock_interaction_result *out);
void reach_dock_drag_update(reach_dock *dock, int32_t x, int32_t y,
                            const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out);
void reach_dock_drag_end(reach_dock *dock, const reach_dock_interaction_context *ctx,
                         reach_dock_interaction_result *out);
void reach_dock_drag_cancel(reach_dock *dock, const reach_dock_interaction_context *ctx,
                            reach_dock_interaction_result *out);
reach_dock_item_action reach_dock_item_action_for_index(const reach_dock_feature_model *model,
                                                        size_t item_index);

#endif
