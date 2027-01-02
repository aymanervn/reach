#ifndef REACH_SERVICES_WINDOW_LAYOUT_H
#define REACH_SERVICES_WINDOW_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/saved_layout.h"
#include "reach/core/workspace_id.h"
#include "reach/ports/application_resolver.h"
#include "reach/ports/input_source.h"
#include "reach/ports/monitor.h"
#include "reach/services/app_control.h"
#include "reach/services/config.h"
#include "reach/services/window_tracking.h"
#include "reach/core/snap_layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_layout reach_window_layout;

    typedef enum reach_snap_side
    {
        REACH_SNAP_SIDE_LEFT = 0,
        REACH_SNAP_SIDE_RIGHT = 1,
        REACH_SNAP_SIDE_TOP = 2,
        REACH_SNAP_SIDE_BOTTOM = 3
    } reach_snap_side;

    typedef struct reach_snap_target
    {
        uint32_t monitor;
        reach_snap_layout layout;
        uint32_t spot;
        int32_t picked;
        int32_t fill_screen;
    } reach_snap_target;

    typedef struct reach_window_layout_group
    {
        uint32_t id;
        uint32_t monitor;
        reach_workspace_id workspace;
        reach_snap_layout layout;
        reach_window_id members[REACH_SNAP_LAYOUT_MAX_SPOTS];
    } reach_window_layout_group;

    typedef struct reach_window_layout_preview
    {
        reach_rect_i32 bounds;
        reach_window_id displaced;
        reach_rect_i32 displaced_bounds;
    } reach_window_layout_preview;

    typedef struct reach_window_layout_fill
    {
        uint32_t group;
        uint32_t spot;
        uint32_t monitor;
        reach_rect_i32 bounds;
        const reach_window_id *candidates;
        size_t candidate_count;
    } reach_window_layout_fill;

    typedef struct reach_window_layout_edge_state
    {
        reach_snap_edge_geometry geometry;
        int32_t low;
        int32_t high;
        int32_t track_start;
        int32_t track_end;
    } reach_window_layout_edge_state;

    reach_result reach_window_layout_create(reach_app_control *apps, reach_window_tracking *windows,
                                            reach_config_service *config,
                                            reach_application_resolver_port resolver,
                                            reach_window_layout **out_service);
    void reach_window_layout_destroy(reach_window_layout *service);
    uint32_t reach_window_layout_generation(const reach_window_layout *service);

    void reach_window_layout_set_monitors(reach_window_layout *service,
                                          const reach_monitor_info *monitors, size_t count);
    void reach_window_layout_set_edge_color(reach_window_layout *service, reach_color color);
    const reach_monitor_info *reach_window_layout_monitor(const reach_window_layout *service,
                                                          uint32_t id);
    const reach_monitor_info *reach_window_layout_monitor_at(const reach_window_layout *service,
                                                             int32_t x, int32_t y);
    size_t reach_window_layout_monitor_count(const reach_window_layout *service);
    const reach_monitor_info *
    reach_window_layout_monitor_by_index(const reach_window_layout *service, size_t index);

    void reach_window_layout_refresh(reach_window_layout *service);
    void reach_window_layout_note_foreground(reach_window_layout *service, reach_window_id window);
    int32_t reach_window_layout_complete(reach_window_layout *service,
                                         const reach_window_control_completion *completion);
    int32_t reach_window_layout_placing(const reach_window_layout *service, reach_window_id window);

    const reach_window_layout_group *
    reach_window_layout_group_by_id(const reach_window_layout *service, uint32_t id);
    const reach_window_layout_group *
    reach_window_layout_group_of(const reach_window_layout *service, reach_window_id window,
                                 uint32_t *out_spot);
    const reach_window_layout_group *
    reach_window_layout_current_group(const reach_window_layout *service, uint32_t monitor);
    reach_result reach_window_layout_member_bounds(const reach_window_layout *service,
                                                   uint32_t group, uint32_t spot,
                                                   reach_rect_i32 *out_bounds);

    reach_snap_target reach_window_layout_side_target(const reach_monitor_info *monitor,
                                                      reach_snap_side side);
    int32_t reach_window_layout_can_snap(const reach_window_layout *service,
                                         reach_window_id window);
    int32_t reach_window_layout_fits(const reach_window_layout *service, reach_window_id window,
                                     uint32_t monitor, const reach_snap_layout *layout,
                                     uint32_t spot);
    reach_result reach_window_layout_preview_side(const reach_window_layout *service,
                                                  reach_window_id window, reach_snap_side side,
                                                  int32_t maximized, reach_snap_target *out_target,
                                                  reach_window_layout_preview *out_preview);
    reach_result reach_window_layout_snap_target(reach_window_layout *service,
                                                 reach_window_id window,
                                                 const reach_snap_target *target);

    void reach_window_layout_lift(reach_window_layout *service,
                                  const reach_window_manipulation *manipulation);
    reach_result reach_window_layout_preview_drop(reach_window_layout *service,
                                                  const reach_snap_target *target,
                                                  reach_window_layout_preview *out_preview);
    reach_result reach_window_layout_drop(reach_window_layout *service,
                                          const reach_snap_target *target);
    void reach_window_layout_release(reach_window_layout *service);
    void reach_window_layout_cancel(reach_window_layout *service);
    void reach_window_layout_resized(reach_window_layout *service, reach_window_id window);

    const reach_window_layout_fill *
    reach_window_layout_fill_spot(const reach_window_layout *service);
    reach_result reach_window_layout_fill_pick(reach_window_layout *service,
                                               reach_window_id window);
    void reach_window_layout_fill_next(reach_window_layout *service, uint32_t group);
    void reach_window_layout_fill_end(reach_window_layout *service);

    reach_result reach_window_layout_edge_state_get(const reach_window_layout *service,
                                                    uint32_t group, reach_snap_edge edge,
                                                    reach_window_layout_edge_state *out_state);
    reach_result reach_window_layout_edge_begin(reach_window_layout *service, uint32_t group,
                                                reach_snap_edge edge);
    void reach_window_layout_edge_move(reach_window_layout *service, int32_t position);
    void reach_window_layout_edge_defer(reach_window_layout *service, reach_window_id window);
    void reach_window_layout_edge_end(reach_window_layout *service, int32_t cancelled);
    reach_result reach_window_layout_swap_sides(reach_window_layout *service, uint32_t group,
                                                reach_snap_edge edge);
    reach_result reach_window_layout_separate(reach_window_layout *service, uint32_t group);

    void reach_window_layout_apply_config(reach_window_layout *service,
                                          const reach_config_snapshot *snapshot);
    reach_result reach_window_layout_save(reach_window_layout *service, uint32_t group);
    size_t reach_window_layout_saved_count(const reach_window_layout *service);
    const reach_saved_layout *reach_window_layout_saved_at(const reach_window_layout *service,
                                                           size_t index);
    reach_result reach_window_layout_open_saved(reach_window_layout *service, uint32_t id);
    reach_result reach_window_layout_remove_saved(reach_window_layout *service, uint32_t id);

#ifdef __cplusplus
}
#endif

#endif
