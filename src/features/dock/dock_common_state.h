#ifndef REACH_FEATURES_DOCK_COMMON_STATE_H
#define REACH_FEATURES_DOCK_COMMON_STATE_H

#include "dock_internal.h"

reach_dock_state *reach_dock_state_mut(reach_dock *dock);

static inline uint64_t reach_dock_reorder_key(uint32_t item_key)
{
    return item_key != 0 ? (uint64_t)item_key : REACH_REORDER_KEY_NONE;
}

static inline uint32_t reach_dock_drag_item_key(const reach_dock_drag_state *drag)
{
    return drag->item.key != REACH_REORDER_KEY_NONE ? (uint32_t)drag->item.key : 0;
}

reach_icon_service *reach_dock_icons(reach_dock *dock);
reach_window_tracking *reach_dock_windows(reach_dock *dock);

reach_recycle_bin *reach_dock_recycle_bin(reach_dock *dock);
int32_t reach_dock_recycle_bin_aimed(const reach_dock *dock);
void reach_dock_render_dragged(const reach_dock *dock, const reach_theme *theme, uint64_t clip_id,
                               uint64_t first_id, reach_render_command_buffer *commands);
const reach_motion *reach_dock_press_feedback(const reach_dock *dock);
const reach_dock_gpu_motion *reach_dock_gpu_motion_ptr(const reach_dock *dock);
reach_dock_render_scratch *reach_dock_render_scratch_mut(reach_dock *dock);
uint64_t reach_dock_resolve_recycle_bin_icon(reach_dock *dock, int32_t icon_size_px);

float reach_dock_item_reveal(reach_dock *dock, size_t item_index);
float reach_dock_running_separator_reveal(reach_dock *dock);
int32_t reach_dock_item_attention(const reach_dock *dock, size_t item_index, reach_motion *out_hop);

float reach_dock_slot_box_x(const reach_dock_layout *layout, size_t index);
float reach_dock_item_current_x(reach_dock *dock, const reach_dock_layout *layout, size_t index);

typedef struct reach_dock_item_x_snapshot
{
    reach_reorder_position items[REACH_MAX_DOCK_ITEMS];
    size_t count;
    float running_separator_x;
    int32_t running_separator_present;
} reach_dock_item_x_snapshot;

void reach_dock_item_x_snapshot_take(reach_dock *dock, const reach_dock_layout *old_layout,
                                     reach_dock_item_x_snapshot *out_snapshot);
void reach_dock_item_x_rebind(reach_dock *dock, const reach_dock_layout *layout,
                              const reach_dock_item_x_snapshot *snapshot);

void reach_dock_clear_item_x_animations(reach_dock *dock);

#endif
