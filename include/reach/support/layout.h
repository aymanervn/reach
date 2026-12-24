#ifndef REACH_LAYOUT_H
#define REACH_LAYOUT_H

#include "reach/support/util.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_rect_i32
    {
        int32_t left;
        int32_t top;
        int32_t right;
        int32_t bottom;
    } reach_rect_i32;

    static inline int32_t reach_rect_i32_equal(reach_rect_i32 left, reach_rect_i32 right)
    {
        return left.left == right.left && left.top == right.top && left.right == right.right &&
               left.bottom == right.bottom;
    }

#define REACH_SNAP_LAYOUT_MAX_TRACKS 4
#define REACH_SNAP_LAYOUT_MAX_CELLS 4
#define REACH_SNAP_LAYOUT_MAX_SPOTS 4
#define REACH_SNAP_LAYOUT_MAX_EDGES 4
#define REACH_SNAP_LAYOUT_TRACK_EDGE (-1)

    typedef enum reach_snap_preset
    {
        REACH_SNAP_PRESET_HALVES = 0,
        REACH_SNAP_PRESET_WIDE_FIRST,
        REACH_SNAP_PRESET_WIDE_SECOND,
        REACH_SNAP_PRESET_THIRDS,
        REACH_SNAP_PRESET_WIDE_MIDDLE,
        REACH_SNAP_PRESET_STACKED,
        REACH_SNAP_PRESET_ONE_AND_TWO,
        REACH_SNAP_PRESET_TWO_AND_ONE,
        REACH_SNAP_PRESET_ONE_OVER_TWO,
        REACH_SNAP_PRESET_QUARTERS,
        REACH_SNAP_PRESET_COUNT
    } reach_snap_preset;

    typedef struct reach_snap_track
    {
        float end;
        uint32_t cell_count;
        float cell_ends[REACH_SNAP_LAYOUT_MAX_CELLS];
    } reach_snap_track;

    typedef struct reach_snap_layout
    {
        int32_t rows_first;
        uint32_t track_count;
        reach_snap_track tracks[REACH_SNAP_LAYOUT_MAX_TRACKS];
    } reach_snap_layout;

    typedef struct reach_snap_edge
    {
        uint32_t track;
        int32_t cell;
    } reach_snap_edge;

    typedef struct reach_snap_size
    {
        int32_t width;
        int32_t height;
    } reach_snap_size;

    typedef struct reach_snap_edge_geometry
    {
        int32_t vertical;
        int32_t position;
        int32_t start;
        int32_t end;
    } reach_snap_edge_geometry;

    int32_t reach_rect_i32_width(reach_rect_i32 rect);
    int32_t reach_rect_i32_height(reach_rect_i32 rect);
    int32_t reach_rect_i32_empty(reach_rect_i32 rect);
    int32_t reach_rect_i32_near(reach_rect_i32 a, reach_rect_i32 b, int32_t tolerance);
    int32_t reach_rect_i32_contains(reach_rect_i32 rect, int32_t x, int32_t y);

    reach_result reach_snap_layout_preset(reach_snap_preset preset, int32_t portrait,
                                          reach_snap_layout *out_layout);
    int32_t reach_snap_layout_valid(const reach_snap_layout *layout);
    int32_t reach_snap_layout_same_shape(const reach_snap_layout *a, const reach_snap_layout *b);
    int32_t reach_snap_layout_equal(const reach_snap_layout *a, const reach_snap_layout *b);
    reach_snap_preset reach_snap_layout_nearest_preset(const reach_snap_layout *layout,
                                                       int32_t portrait);
    size_t reach_snap_layout_spot_count(const reach_snap_layout *layout);
    reach_result reach_snap_layout_spot_rect(const reach_snap_layout *layout,
                                             reach_rect_i32 work_area, size_t spot,
                                             reach_rect_i32 *out_rect);
    int32_t reach_snap_layout_spot_fits(const reach_snap_layout *layout, reach_rect_i32 work_area,
                                        size_t spot, reach_snap_size minimum);

    size_t reach_snap_layout_edge_count(const reach_snap_layout *layout);
    reach_result reach_snap_layout_edge_at(const reach_snap_layout *layout, size_t index,
                                           reach_snap_edge *out_edge);
    reach_result reach_snap_layout_edge_geometry(const reach_snap_layout *layout,
                                                 reach_rect_i32 work_area, reach_snap_edge edge,
                                                 reach_snap_edge_geometry *out_geometry);
    reach_result reach_snap_layout_edge_spots(const reach_snap_layout *layout, reach_snap_edge edge,
                                              uint32_t *out_before, uint32_t *out_after);
    reach_result reach_snap_layout_edge_range(const reach_snap_layout *layout,
                                              reach_rect_i32 work_area, reach_snap_edge edge,
                                              const reach_snap_size *spot_minimums,
                                              int32_t *out_low, int32_t *out_high);
    reach_result reach_snap_layout_set_edge(reach_snap_layout *layout, reach_rect_i32 work_area,
                                            reach_snap_edge edge, int32_t position);
    reach_result reach_snap_layout_swap_edge(reach_snap_layout *layout, reach_snap_edge edge,
                                             uint32_t *out_previous_spots);
    int32_t reach_snap_layout_fit_spot(reach_snap_layout *layout, reach_rect_i32 work_area,
                                       size_t spot, reach_snap_size needed,
                                       const reach_snap_size *spot_minimums);

#ifdef __cplusplus
}
#endif

#endif
