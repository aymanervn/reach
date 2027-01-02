#ifndef REACH_FEATURES_WINDOW_SNAP_INTERNAL_H
#define REACH_FEATURES_WINDOW_SNAP_INTERNAL_H

#include "reach/features/window_snap.h"

#include "reach/features/common/presentation.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/common/selection_pill.h"

#include <vector>
#include "reach/core/motion_presets.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_snap_render_context
    {
        const reach_theme *theme;
        float dpi_scale;
        int32_t icon_size_px;
    } reach_window_snap_render_context;

    void reach_window_snap_note_manipulation(reach_window_snap *snap,
                                             const reach_window_manipulation *manipulation,
                                             reach_feature_tick_result *out);
    void reach_window_snap_note_layout_changed(reach_window_snap *snap,
                                               reach_feature_tick_result *out);
    void reach_window_snap_backing_sync(reach_window_snap *snap, reach_feature_tick_result *out);
    void reach_window_snap_fill_sync(reach_window_snap *snap, reach_feature_tick_result *out);
    int32_t reach_window_snap_fill_set_open(reach_window_snap *snap, int32_t open,
                                            reach_feature_tick_result *out);
    int32_t reach_window_snap_menu_command(reach_window_snap *snap, uint32_t command);
    uint32_t reach_window_snap_picker_monitor(const void *capsule);
    int32_t reach_window_snap_picker_arrange(reach_window_snap *snap, float dpi_scale);
    uint32_t reach_window_snap_fill_monitor(const void *capsule);
    int32_t reach_window_snap_fill_arrange(reach_window_snap *snap, float dpi_scale);
    reach_result
    reach_window_snap_picker_append_render_commands(reach_window_snap *snap,
                                                    const reach_window_snap_render_context *ctx,
                                                    reach_render_command_buffer *out);
    reach_result
    reach_window_snap_glass_append_render_commands(reach_window_snap *snap,
                                                   const reach_window_snap_render_context *ctx,
                                                   reach_render_command_buffer *out);
    reach_result
    reach_window_snap_backing_append_render_commands(reach_window_snap *snap,
                                                     const reach_window_snap_render_context *ctx,
                                                     reach_render_command_buffer *out);
    reach_result
    reach_window_snap_landing_append_render_commands(reach_window_snap *snap,
                                                     const reach_window_snap_render_context *ctx,
                                                     reach_render_command_buffer *out);
    reach_result
    reach_window_snap_fill_append_render_commands(reach_window_snap *snap,
                                                  const reach_window_snap_render_context *ctx,
                                                  reach_render_command_buffer *out);

#ifdef __cplusplus
}
#endif

enum
{
    REACH_WINDOW_SNAP_PICKER_COLUMNS = 5,
    REACH_WINDOW_SNAP_PICKER_ROWS = 2,
    REACH_WINDOW_SNAP_TILE_COUNT = REACH_SNAP_LAYOUT_MAX_SPOTS,
    REACH_WINDOW_SNAP_PANE_COUNT = 2
};

struct reach_window_snap_drag
{
    int32_t active;
    int32_t showing;
    reach_window_manipulation last;
    int32_t has_target;
    reach_snap_target target;
    reach_window_layout_preview preview;
    int32_t picked_layout;
    int32_t shared_edge;
    uint32_t pending_monitor;
    reach_snap_side pending_side;
    double pending_deadline;
    int32_t glass_shown;
    double glass_deadline;
};

struct reach_window_snap_spot_view
{
    reach_rect_f32 rect;
    int32_t fits;
    uint64_t icon_window;
};

struct reach_window_snap_picker
{
    reach_feature_transition transition;
    uint32_t monitor;
    float scale;
    reach_rect_f32 bounds;
    reach_snap_layout layouts[REACH_SNAP_PRESET_COUNT];
    reach_window_snap_spot_view spots[REACH_SNAP_PRESET_COUNT][REACH_SNAP_LAYOUT_MAX_SPOTS];
    reach_selection_pill pill;
    reach_motion pill_opacity;
    int32_t pill_layout;
    reach_rect_motion frame;
    int32_t expanded;
    float drop;
    int32_t pointer_top;
};

struct reach_window_snap_pane
{
    reach_rect_motion rect;
    reach_motion opacity;
    int32_t shown;
    reach_window_id window;
    uint64_t icon;
};

struct reach_window_snap_edge_mark
{
    reach_rect_f32 rect;
    int32_t limited;
};

struct reach_window_snap_edge_card
{
    reach_window_id window;
    uint32_t spot;
    int32_t hidden;
    int32_t pending_hide;
    reach_rect_f32 rect;
    reach_motion opacity;
};

struct reach_window_snap_edge_view
{
    int32_t shown;
    uint32_t group;
    reach_snap_edge edge;
    float scale;
    reach_window_layout_edge_state state;
    int32_t at_low;
    int32_t at_high;
    reach_window_snap_edge_mark marks[REACH_SNAP_LAYOUT_MAX_SPOTS];
    size_t mark_count;
    reach_window_snap_edge_card cards[REACH_SNAP_LAYOUT_MAX_SPOTS];
    size_t card_count;
    int32_t covering;
    reach_motion opacity;
    reach_motion grow;
    reach_motion knob;
};

struct reach_window_snap_line
{
    uint64_t id;
    uint32_t group;
    reach_snap_edge edge;
    int32_t vertical;
    reach_rect_f32 rect;
    reach_window_id window;
    float scale;
};

struct reach_window_snap_edges_state
{
    std::vector<reach_window_snap_line> lines;
    std::vector<reach_window_snap_line> found;
    uint64_t dragged;
    int32_t captured;
    int32_t grab;
    reach_pressable pressable;
};

struct reach_window_snap_fill_state
{
    int32_t open;
    int32_t held;
    reach_feature_transition transition;
    uint32_t group;
    uint32_t spot;
    uint32_t monitor;
    reach_rect_i32 goal;
    float scale;
    reach_rect_f32 bounds;
    reach_rect_f32 viewport;
    std::vector<reach_window_id> windows;
    size_t columns;
    size_t rows;
    size_t visible_rows;
    float card_width;
    float card_height;
    float gap;
    reach_scroll_view scroll;
    reach_selection_pill pill;
    reach_motion pill_opacity;
    size_t selected;
    reach_pressable pressable;
};

struct reach_window_snap_glass_state
{
    int32_t open;
    reach_rect_f32 bounds;
    float scale;
    reach_window_id window;
    int32_t in_front;
    reach_window_snap_pane panes[REACH_WINDOW_SNAP_PANE_COUNT];
    reach_window_snap_edge_view edge;
};

struct reach_window_snap_backing_state
{
    std::vector<reach_rect_f32> bounds;
    reach_rect_f32 surface_bounds;
    std::vector<reach_rect_f32> pending;
    reach_window_id moving;
    int32_t dirty;
};

enum reach_window_snap_landing_phase
{
    REACH_WINDOW_SNAP_LANDING_CLOSED = 0,
    REACH_WINDOW_SNAP_LANDING_COVERING,
    REACH_WINDOW_SNAP_LANDING_COVERED,
    REACH_WINDOW_SNAP_LANDING_GLIDING,
    REACH_WINDOW_SNAP_LANDING_CLEARING
};

enum reach_window_snap_landing_action
{
    REACH_WINDOW_SNAP_LANDING_DROP = 0,
    REACH_WINDOW_SNAP_LANDING_CANCEL,
    REACH_WINDOW_SNAP_LANDING_FILL,
    REACH_WINDOW_SNAP_LANDING_SWAP,
    REACH_WINDOW_SNAP_LANDING_SIDE
};

struct reach_window_snap_tile
{
    reach_window_id window;
    int32_t hidden;
    uint64_t icon;
    reach_rect_motion rect;
    reach_motion radius;
    reach_motion before;
    reach_rect_f32 goal;
    reach_rect_f32 area;
};

enum reach_window_snap_press_hold
{
    REACH_WINDOW_SNAP_PRESSES_FREE = 0,
    REACH_WINDOW_SNAP_PRESSES_HELD,
    REACH_WINDOW_SNAP_PRESSES_RELEASING
};

struct reach_window_snap_landing_state
{
    reach_window_snap_landing_phase phase;
    reach_window_snap_landing_action action;
    reach_snap_target target;
    uint32_t group;
    reach_snap_edge edge;
    reach_rect_f32 bounds;
    reach_window_snap_tile tiles[REACH_WINDOW_SNAP_TILE_COUNT];
    size_t tile_count;
    reach_window_id covered;
    int32_t covered_hidden;
    int32_t press_waiting;
};

struct reach_window_snap
{
    reach_window_layout *layout;
    reach_window_tracking *windows;
    reach_app_control *apps;
    reach_icon_service *icons;
    int32_t game_mode;
    reach_window_snap_routes routes;
    uint32_t menu_group;
    reach_snap_edge menu_edge;
    reach_window_snap_drag drag;
    reach_window_snap_picker picker;
    reach_window_snap_glass_state glass;
    reach_window_snap_backing_state backing;
    reach_window_snap_landing_state landing;
    reach_window_snap_press_hold press_hold;
    reach_window_snap_edges_state edges;
    int32_t edge_view_changed;
    reach_window_snap_fill_state fill;
};

static inline float reach_window_snap_scale(const reach_monitor_info *monitor)
{
    return monitor != nullptr && monitor->dpi_x > 0 ? (float)monitor->dpi_x / 96.0f : 1.0f;
}

static inline void reach_window_snap_request_redraw(reach_feature_tick_result *out)
{
    out->redraw = 1;
    out->request_update = 1;
}

reach_rect_f32 reach_window_snap_rect_union(reach_rect_f32 a, reach_rect_f32 b);
void reach_window_snap_rect_set(reach_rect_motion *rect, reach_rect_f32 value);
void reach_window_snap_animate_together(reach_motion *const *motions, const float *goals,
                                        size_t count, reach_motion_preset preset, double now);
void reach_window_snap_rect_animate(reach_rect_motion *rect, reach_rect_f32 target,
                                    reach_motion_preset preset, double now);
reach_rect_f32 reach_window_snap_all_monitors(const reach_window_snap *snap);
int32_t reach_window_snap_window_visible(const reach_window_snap *snap, reach_window_id window);
int32_t reach_window_snap_window_frame(const reach_window_snap *snap, reach_window_id window,
                                       reach_rect_f32 *out_frame);
uint64_t reach_window_snap_window_icon(reach_window_snap *snap, reach_window_id window,
                                       int32_t size_px);

void reach_window_snap_picker_init(reach_window_snap_picker *picker);
void reach_window_snap_picker_open(reach_window_snap *snap, const reach_monitor_info *monitor);
int32_t reach_window_snap_picker_reached(const reach_window_snap *snap,
                                         const reach_monitor_info *monitor,
                                         reach_point_i32 pointer);
int32_t reach_window_snap_picker_expand(reach_window_snap *snap, int32_t expanded);
int32_t reach_window_snap_picker_make_reachable(reach_window_snap *snap, int32_t pointer_top);
void reach_window_snap_picker_close(reach_window_snap *snap);
int32_t reach_window_snap_picker_hit(const reach_window_snap *snap, reach_point_i32 pointer,
                                     reach_snap_target *out_target, int32_t *out_layout);
void reach_window_snap_picker_select(reach_window_snap *snap, int32_t layout, uint32_t spot);

void reach_window_snap_glass_show(reach_window_snap *snap,
                                  const reach_window_layout_preview *preview);
void reach_window_snap_glass_hide(reach_window_snap *snap);
void reach_window_snap_glass_close(reach_window_snap *snap);

int32_t reach_window_snap_landing_begin(reach_window_snap *snap,
                                        reach_window_snap_landing_action action,
                                        const reach_snap_target *target, reach_window_id window,
                                        reach_rect_i32 goal, reach_window_id other,
                                        reach_rect_i32 other_goal);
int32_t reach_window_snap_landing_begin_fill(reach_window_snap *snap, reach_window_id window,
                                             reach_rect_f32 from, float radius,
                                             reach_rect_i32 goal);
int32_t reach_window_snap_landing_begin_swap(reach_window_snap *snap, uint32_t group,
                                             reach_snap_edge edge);
void reach_window_snap_landing_retarget(reach_window_snap *snap);
void reach_window_snap_landing_close(reach_window_snap *snap);

void reach_window_snap_edges_close(reach_window_snap *snap);
void reach_window_snap_edges_sync(reach_window_snap *snap);
void reach_window_snap_edges_tick(reach_window_snap *snap, reach_feature_tick_result *out);
void reach_window_snap_edges_pointer(void *capsule, const reach_pointer_event *event,
                                     reach_capsule_pointer_result *out);
void reach_window_snap_edges_event(void *capsule, const reach_ui_event *event,
                                   reach_capsule_event_result *out);
int32_t reach_window_snap_edges_captured(const void *capsule);
int32_t reach_window_snap_edges_sequence(const void *capsule);
size_t reach_window_snap_edges_areas(const void *capsule, reach_feature_input_area *out,
                                     size_t max_areas);
void reach_window_snap_edge_cards_show_windows(reach_window_snap *snap);
void reach_window_snap_edges_committed(reach_window_snap *snap, reach_result result,
                                       reach_feature_tick_result *out);
int32_t reach_window_snap_edge_view_visible(const reach_window_snap_edge_view *view);
double reach_window_snap_edge_view_deadline(const reach_window_snap_edge_view *view);
reach_result reach_window_snap_edge_view_render(reach_window_snap *snap,
                                                const reach_window_snap_render_context *ctx,
                                                reach_render_command_buffer *out);

void reach_window_snap_fill_init(reach_window_snap_fill_state *fill);
void reach_window_snap_fill_release(reach_window_snap *snap);
void reach_window_snap_fill_reset(reach_window_snap *snap);

#endif
