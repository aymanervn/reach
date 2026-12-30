#ifndef REACH_SERVICES_WINDOW_LAYOUT_INTERNAL_H
#define REACH_SERVICES_WINDOW_LAYOUT_INTERNAL_H

#include "reach/services/window_layout.h"

#include <vector>

struct reach_window_layout_entry
{
    reach_window_layout_group group;
    uint32_t home_monitor;
    int32_t portrait;
    uint32_t batch;
};

struct reach_window_layout_limits
{
    reach_window_id window;
    int32_t dpi;
    reach_snap_size minimum;
    int32_t resizable;
};

struct reach_window_layout_own
{
    reach_window_id window;
    reach_rect_i32 bounds;
};

struct reach_window_layout_plan
{
    reach_snap_target target;
    reach_snap_layout layout;
    reach_snap_layout join_layout;
    reach_rect_i32 bounds;
    reach_rect_i32 monitor_bounds;
    reach_workspace_id workspace;
    uint32_t join_group;
    reach_window_id occupant;
    int32_t occupant_displaceable;
    uint32_t occupant_group;
    uint32_t occupant_spot;
    int32_t occupant_free;
    reach_rect_i32 occupant_bounds;
};

struct reach_window_layout_lifted
{
    reach_window_id window;
    reach_rect_i32 start;
    int32_t from_maximized;
    uint32_t group;
    uint32_t spot;
    int32_t plan_valid;
    reach_window_layout_plan plan;
};

enum reach_window_layout_request_kind
{
    REACH_WINDOW_LAYOUT_REQUEST_PLACE,
    REACH_WINDOW_LAYOUT_REQUEST_RESTACK,
    REACH_WINDOW_LAYOUT_REQUEST_DROP_RESTACK,
    REACH_WINDOW_LAYOUT_REQUEST_MEASURE,
    REACH_WINDOW_LAYOUT_REQUEST_MEASURE_FILL,
    REACH_WINDOW_LAYOUT_REQUEST_MEASURE_ARRIVAL,
};

struct reach_window_layout_request
{
    uint64_t id;
    reach_window_layout_request_kind kind;
    uint32_t group;
    uint32_t attempt;
    int32_t offer_fill;
    std::vector<reach_window_id> windows;
};

struct reach_window_layout_edge_drag
{
    int32_t active;
    uint32_t group;
    reach_snap_edge edge;
    reach_snap_layout original;
    int32_t low;
    int32_t high;
    int32_t position;
    uint32_t deferred_spots;
};

struct reach_window_layout_known
{
    reach_window_id window;
    reach_saved_app app;
    int32_t can_snap;
    int32_t seen;
    int32_t arriving;
};

struct reach_window_layout_arrival
{
    reach_window_id window;
    reach_window_place place;
    uint32_t batch;
    double deadline;
};

struct reach_window_layout
{
    reach_app_control *apps = nullptr;
    reach_window_tracking *windows = nullptr;
    uint32_t generation = 1;
    uint32_t next_group = 1;
    std::vector<reach_monitor_info> monitors;
    std::vector<reach_window_layout_entry> groups;
    std::vector<reach_window_layout_limits> limits;
    std::vector<reach_window_layout_own> own;
    std::vector<reach_window_layout_request> requests;
    reach_window_layout_lifted lifted = {};
    reach_window_layout_edge_drag edge = {};
    reach_window_layout_fill fill = {};
    std::vector<reach_window_id> fill_candidates;
    int32_t fill_open = 0;
    reach_window_id foreground = 0;
    reach_window_id brought = 0;
    reach_config_service *config = nullptr;
    reach_application_resolver_port resolver = {};
    std::vector<reach_saved_layout> saved;
    std::vector<reach_window_place> places;
    std::vector<reach_window_layout_known> known;
    std::vector<reach_window_layout_arrival> expected;
    std::vector<reach_window_layout_arrival> arrivals;
    uint32_t next_batch = 1;
    int32_t known_ready = 0;
    reach_color edge_color = {};
};

void reach_window_layout_changed(reach_window_layout *service);
int32_t reach_window_layout_can_hold(const reach_window_layout *service,
                                     const reach_window_snapshot *window);
reach_window_layout_entry *reach_window_layout_find_member(reach_window_layout *service,
                                                           reach_window_id window,
                                                           uint32_t *out_spot);
void reach_window_layout_leave(reach_window_layout *service, reach_window_id window);
void reach_window_layout_drop_empty(reach_window_layout *service);
reach_window_layout_entry *reach_window_layout_add_group(reach_window_layout *service,
                                                         const reach_monitor_info *monitor,
                                                         const reach_snap_layout *layout,
                                                         reach_workspace_id workspace);
reach_result reach_window_layout_join(reach_window_layout *service, uint32_t group, uint32_t spot,
                                      reach_window_id window);
int32_t reach_window_layout_snap_free(reach_window_layout *service, reach_window_id window,
                                      const reach_snap_target *target);
void reach_window_layout_restore_group(reach_window_layout *service, uint32_t group);
void reach_window_layout_track_request(reach_window_layout *service, uint64_t id,
                                       reach_window_layout_request_kind kind, uint32_t group,
                                       uint32_t attempt, int32_t offer_fill,
                                       const reach_window_id *windows, size_t count);

void reach_window_layout_note_windows(reach_window_layout *service);
void reach_window_layout_set_arriving(reach_window_layout *service, reach_window_id window,
                                      int32_t arriving);
int32_t reach_window_layout_arriving(const reach_window_layout *service, reach_window_id window);
void reach_window_layout_finish_arrival(reach_window_layout *service, reach_window_id window,
                                        int32_t resizable);

#endif
