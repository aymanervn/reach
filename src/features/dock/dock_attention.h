#ifndef REACH_FEATURES_DOCK_ATTENTION_H
#define REACH_FEATURES_DOCK_ATTENTION_H

#include "reach/core/theme.h"
#include "reach/features/dock.h"
#include "reach/services/window_tracking.h"
#include "reach/support/motion.h"

struct reach_dock_attention
{
    uint32_t generation;
    double hold_deadline;
};

struct reach_dock_attention_slot
{
    uint32_t seen_request;
    int32_t asking;
    reach_motion hop;
    int32_t hop_phase;
    double hop_phase_end;
};

int32_t reach_dock_attention_take_changed(reach_dock_attention *attention,
                                          const reach_window_tracking *windows);
uint32_t reach_dock_attention_newest_request(const reach_window_tracking *windows,
                                             const reach_dock_item_model *item);
uintptr_t reach_dock_attention_window(const reach_window_tracking *windows,
                                      const reach_dock_item_model *item);

int32_t reach_dock_attention_slot_observe(reach_dock_attention_slot *slot, uint32_t newest_request,
                                          int32_t bar_hidden, double now);
int32_t reach_dock_attention_slot_tick(reach_dock_attention_slot *slot, const reach_motion *slide,
                                       double now);
double reach_dock_attention_slot_deadline(const reach_dock_attention_slot *slot);
reach_motion reach_dock_attention_slot_hop(const reach_dock_attention_slot *slot, double now);

void reach_dock_attention_update_hold(reach_dock_attention *attention, int32_t asking,
                                      int32_t started, double now);
int32_t reach_dock_attention_tick_hold(reach_dock_attention *attention, int32_t hopping,
                                       double now);

float reach_dock_attention_hop_height(const reach_theme *theme, const reach_dock_layout *layout,
                                      float dpi_scale, reach_rect_f32 icon);

#endif
