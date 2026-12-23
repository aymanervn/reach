#include "reach/support/layout.h"

#include <math.h>

static const float REACH_SNAP_TWO_THIRDS = 2.0f / 3.0f;
static const float REACH_SNAP_ONE_THIRD = 1.0f / 3.0f;

int32_t reach_rect_i32_width(reach_rect_i32 rect)
{
    return rect.right - rect.left;
}

int32_t reach_rect_i32_height(reach_rect_i32 rect)
{
    return rect.bottom - rect.top;
}

int32_t reach_rect_i32_empty(reach_rect_i32 rect)
{
    return rect.right <= rect.left || rect.bottom <= rect.top;
}

static int32_t reach_layout_near(int32_t a, int32_t b, int32_t tolerance)
{
    int32_t delta = a < b ? b - a : a - b;
    return delta <= tolerance;
}

int32_t reach_rect_i32_near(reach_rect_i32 a, reach_rect_i32 b, int32_t tolerance)
{
    return reach_layout_near(a.left, b.left, tolerance) &&
           reach_layout_near(a.top, b.top, tolerance) &&
           reach_layout_near(a.right, b.right, tolerance) &&
           reach_layout_near(a.bottom, b.bottom, tolerance);
}

int32_t reach_rect_i32_contains(reach_rect_i32 rect, int32_t x, int32_t y)
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

static reach_snap_track reach_snap_track_make(float end, uint32_t cell_count)
{
    reach_snap_track track = {};
    track.end = end;
    track.cell_count = cell_count;
    for (uint32_t cell = 0; cell < cell_count; ++cell)
    {
        track.cell_ends[cell] =
            cell + 1 == cell_count ? 1.0f : (float)(cell + 1) / (float)cell_count;
    }
    return track;
}

static reach_snap_layout reach_snap_layout_tracks(float first_end, float second_end,
                                                  uint32_t track_count)
{
    reach_snap_layout layout = {};
    layout.track_count = track_count;
    layout.tracks[0] = reach_snap_track_make(track_count == 1 ? 1.0f : first_end, 1);
    if (track_count > 1)
    {
        layout.tracks[1] = reach_snap_track_make(track_count == 2 ? 1.0f : second_end, 1);
    }
    if (track_count > 2)
    {
        layout.tracks[2] = reach_snap_track_make(1.0f, 1);
    }
    return layout;
}

reach_result reach_snap_layout_preset(reach_snap_preset preset, int32_t portrait,
                                      reach_snap_layout *out_layout)
{
    if (out_layout == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_snap_layout layout = reach_snap_layout_tracks(0.5f, 0.0f, 2);
    switch (preset)
    {
    case REACH_SNAP_PRESET_HALVES:
        break;
    case REACH_SNAP_PRESET_WIDE_FIRST:
        layout.tracks[0].end = REACH_SNAP_TWO_THIRDS;
        break;
    case REACH_SNAP_PRESET_WIDE_SECOND:
        layout.tracks[0].end = REACH_SNAP_ONE_THIRD;
        break;
    case REACH_SNAP_PRESET_THIRDS:
        layout = reach_snap_layout_tracks(REACH_SNAP_ONE_THIRD, REACH_SNAP_TWO_THIRDS, 3);
        break;
    case REACH_SNAP_PRESET_WIDE_MIDDLE:
        layout = reach_snap_layout_tracks(0.25f, 0.75f, 3);
        break;
    case REACH_SNAP_PRESET_STACKED:
        layout.rows_first = 1;
        break;
    case REACH_SNAP_PRESET_ONE_AND_TWO:
        layout.tracks[1] = reach_snap_track_make(1.0f, 2);
        break;
    case REACH_SNAP_PRESET_TWO_AND_ONE:
        layout.tracks[0] = reach_snap_track_make(0.5f, 2);
        break;
    case REACH_SNAP_PRESET_ONE_OVER_TWO:
        layout.rows_first = 1;
        layout.tracks[1] = reach_snap_track_make(1.0f, 2);
        break;
    case REACH_SNAP_PRESET_QUARTERS:
        layout.tracks[0] = reach_snap_track_make(0.5f, 2);
        layout.tracks[1] = reach_snap_track_make(1.0f, 2);
        break;
    default:
        return REACH_INVALID_ARGUMENT;
    }
    if (portrait)
    {
        layout.rows_first = !layout.rows_first;
    }
    *out_layout = layout;
    return REACH_OK;
}

int32_t reach_snap_layout_valid(const reach_snap_layout *layout)
{
    if (layout == nullptr || layout->track_count == 0 ||
        layout->track_count > REACH_SNAP_LAYOUT_MAX_TRACKS)
    {
        return 0;
    }
    size_t spots = 0;
    float track_start = 0.0f;
    for (uint32_t index = 0; index < layout->track_count; ++index)
    {
        const reach_snap_track *track = &layout->tracks[index];
        if (!(track->end > track_start) || track->end > 1.0f || track->cell_count == 0 ||
            track->cell_count > REACH_SNAP_LAYOUT_MAX_CELLS)
        {
            return 0;
        }
        track_start = track->end;
        float cell_start = 0.0f;
        for (uint32_t cell = 0; cell < track->cell_count; ++cell)
        {
            if (!(track->cell_ends[cell] > cell_start) || track->cell_ends[cell] > 1.0f)
            {
                return 0;
            }
            cell_start = track->cell_ends[cell];
        }
        if (cell_start != 1.0f)
        {
            return 0;
        }
        spots += track->cell_count;
    }
    return track_start == 1.0f && spots <= REACH_SNAP_LAYOUT_MAX_SPOTS;
}

int32_t reach_snap_layout_same_shape(const reach_snap_layout *a, const reach_snap_layout *b)
{
    if (a == nullptr || b == nullptr || a->track_count != b->track_count ||
        a->rows_first != b->rows_first)
    {
        return 0;
    }
    for (uint32_t index = 0; index < a->track_count; ++index)
    {
        if (a->tracks[index].cell_count != b->tracks[index].cell_count)
        {
            return 0;
        }
    }
    return 1;
}

static int32_t reach_snap_fraction_equal(float a, float b)
{
    return fabsf(a - b) < 0.004f;
}

int32_t reach_snap_layout_equal(const reach_snap_layout *a, const reach_snap_layout *b)
{
    if (!reach_snap_layout_same_shape(a, b))
    {
        return 0;
    }
    for (uint32_t index = 0; index < a->track_count; ++index)
    {
        if (!reach_snap_fraction_equal(a->tracks[index].end, b->tracks[index].end))
        {
            return 0;
        }
        for (uint32_t cell = 0; cell < a->tracks[index].cell_count; ++cell)
        {
            if (!reach_snap_fraction_equal(a->tracks[index].cell_ends[cell],
                                           b->tracks[index].cell_ends[cell]))
            {
                return 0;
            }
        }
    }
    return 1;
}

static float reach_snap_layout_distance(const reach_snap_layout *a, const reach_snap_layout *b)
{
    float distance = 0.0f;
    for (uint32_t index = 0; index < a->track_count; ++index)
    {
        distance += fabsf(a->tracks[index].end - b->tracks[index].end);
        for (uint32_t cell = 0; cell < a->tracks[index].cell_count; ++cell)
        {
            distance += fabsf(a->tracks[index].cell_ends[cell] - b->tracks[index].cell_ends[cell]);
        }
    }
    return distance;
}

reach_snap_preset reach_snap_layout_nearest_preset(const reach_snap_layout *layout,
                                                   int32_t portrait)
{
    reach_snap_preset nearest = REACH_SNAP_PRESET_COUNT;
    float nearest_distance = 0.0f;
    for (int32_t index = 0; index < REACH_SNAP_PRESET_COUNT; ++index)
    {
        reach_snap_layout preset = {};
        if (reach_snap_layout_preset((reach_snap_preset)index, portrait, &preset) != REACH_OK ||
            !reach_snap_layout_same_shape(layout, &preset))
        {
            continue;
        }
        float distance = reach_snap_layout_distance(layout, &preset);
        if (nearest == REACH_SNAP_PRESET_COUNT || distance < nearest_distance)
        {
            nearest = (reach_snap_preset)index;
            nearest_distance = distance;
        }
    }
    return nearest;
}

size_t reach_snap_layout_spot_count(const reach_snap_layout *layout)
{
    size_t count = 0;
    for (uint32_t index = 0; layout != nullptr && index < layout->track_count; ++index)
    {
        count += layout->tracks[index].cell_count;
    }
    return count;
}

static int32_t reach_snap_locate_spot(const reach_snap_layout *layout, size_t spot,
                                      uint32_t *out_track, uint32_t *out_cell)
{
    for (uint32_t index = 0; index < layout->track_count; ++index)
    {
        if (spot < layout->tracks[index].cell_count)
        {
            *out_track = index;
            *out_cell = (uint32_t)spot;
            return 1;
        }
        spot -= layout->tracks[index].cell_count;
    }
    return 0;
}

static uint32_t reach_snap_first_spot(const reach_snap_layout *layout, uint32_t track)
{
    uint32_t spot = 0;
    for (uint32_t index = 0; index < track; ++index)
    {
        spot += layout->tracks[index].cell_count;
    }
    return spot;
}

typedef struct reach_snap_axes
{
    int32_t track_origin;
    int32_t track_length;
    int32_t cell_origin;
    int32_t cell_length;
} reach_snap_axes;

static reach_snap_axes reach_snap_axes_for(const reach_snap_layout *layout,
                                           reach_rect_i32 work_area)
{
    int32_t width = reach_rect_i32_width(work_area);
    int32_t height = reach_rect_i32_height(work_area);
    if (layout->rows_first)
    {
        return {work_area.top, height, work_area.left, width};
    }
    return {work_area.left, width, work_area.top, height};
}

static int32_t reach_snap_position(int32_t origin, int32_t length, float fraction)
{
    return origin + (int32_t)lroundf((float)length * fraction);
}

static int32_t reach_snap_track_start(const reach_snap_layout *layout, const reach_snap_axes *axes,
                                      uint32_t track)
{
    return track == 0 ? axes->track_origin
                      : reach_snap_position(axes->track_origin, axes->track_length,
                                            layout->tracks[track - 1].end);
}

static int32_t reach_snap_track_stop(const reach_snap_layout *layout, const reach_snap_axes *axes,
                                     uint32_t track)
{
    return reach_snap_position(axes->track_origin, axes->track_length, layout->tracks[track].end);
}

static int32_t reach_snap_cell_start(const reach_snap_layout *layout, const reach_snap_axes *axes,
                                     uint32_t track, uint32_t cell)
{
    return cell == 0 ? axes->cell_origin
                     : reach_snap_position(axes->cell_origin, axes->cell_length,
                                           layout->tracks[track].cell_ends[cell - 1]);
}

static int32_t reach_snap_cell_stop(const reach_snap_layout *layout, const reach_snap_axes *axes,
                                    uint32_t track, uint32_t cell)
{
    return reach_snap_position(axes->cell_origin, axes->cell_length,
                               layout->tracks[track].cell_ends[cell]);
}

reach_result reach_snap_layout_spot_rect(const reach_snap_layout *layout, reach_rect_i32 work_area,
                                         size_t spot, reach_rect_i32 *out_rect)
{
    uint32_t track = 0;
    uint32_t cell = 0;
    if (out_rect == nullptr || !reach_snap_layout_valid(layout) ||
        reach_rect_i32_empty(work_area) || !reach_snap_locate_spot(layout, spot, &track, &cell))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_snap_axes axes = reach_snap_axes_for(layout, work_area);
    int32_t track_start = reach_snap_track_start(layout, &axes, track);
    int32_t track_stop = reach_snap_track_stop(layout, &axes, track);
    int32_t cell_start = reach_snap_cell_start(layout, &axes, track, cell);
    int32_t cell_stop = reach_snap_cell_stop(layout, &axes, track, cell);
    *out_rect = layout->rows_first ? reach_rect_i32{cell_start, track_start, cell_stop, track_stop}
                                   : reach_rect_i32{track_start, cell_start, track_stop, cell_stop};
    return REACH_OK;
}

int32_t reach_snap_layout_spot_fits(const reach_snap_layout *layout, reach_rect_i32 work_area,
                                    size_t spot, reach_snap_size minimum)
{
    reach_rect_i32 rect = {};
    return reach_snap_layout_spot_rect(layout, work_area, spot, &rect) == REACH_OK &&
           reach_rect_i32_width(rect) >= minimum.width &&
           reach_rect_i32_height(rect) >= minimum.height;
}

size_t reach_snap_layout_edge_count(const reach_snap_layout *layout)
{
    if (layout == nullptr || layout->track_count == 0)
    {
        return 0;
    }
    return reach_snap_layout_spot_count(layout) - 1;
}

reach_result reach_snap_layout_edge_at(const reach_snap_layout *layout, size_t index,
                                       reach_snap_edge *out_edge)
{
    if (out_edge == nullptr || index >= reach_snap_layout_edge_count(layout))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (index + 1 < layout->track_count)
    {
        *out_edge = {(uint32_t)index, REACH_SNAP_LAYOUT_TRACK_EDGE};
        return REACH_OK;
    }
    index -= layout->track_count - 1;
    for (uint32_t track = 0; track < layout->track_count; ++track)
    {
        size_t edges = layout->tracks[track].cell_count - 1;
        if (index < edges)
        {
            *out_edge = {track, (int32_t)index};
            return REACH_OK;
        }
        index -= edges;
    }
    return REACH_INVALID_ARGUMENT;
}

static int32_t reach_snap_edge_valid(const reach_snap_layout *layout, reach_snap_edge edge)
{
    if (!reach_snap_layout_valid(layout) || edge.track >= layout->track_count)
    {
        return 0;
    }
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        return edge.track + 1 < layout->track_count;
    }
    return edge.cell >= 0 && (uint32_t)edge.cell + 1 < layout->tracks[edge.track].cell_count;
}

reach_result reach_snap_layout_edge_geometry(const reach_snap_layout *layout,
                                             reach_rect_i32 work_area, reach_snap_edge edge,
                                             reach_snap_edge_geometry *out_geometry)
{
    if (out_geometry == nullptr || !reach_snap_edge_valid(layout, edge) ||
        reach_rect_i32_empty(work_area))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_snap_axes axes = reach_snap_axes_for(layout, work_area);
    reach_snap_edge_geometry geometry = {};
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        geometry.vertical = !layout->rows_first;
        geometry.position = reach_snap_track_stop(layout, &axes, edge.track);
        geometry.start = axes.cell_origin;
        geometry.end = axes.cell_origin + axes.cell_length;
    }
    else
    {
        geometry.vertical = layout->rows_first ? 1 : 0;
        geometry.position = reach_snap_cell_stop(layout, &axes, edge.track, (uint32_t)edge.cell);
        geometry.start = reach_snap_track_start(layout, &axes, edge.track);
        geometry.end = reach_snap_track_stop(layout, &axes, edge.track);
    }
    *out_geometry = geometry;
    return REACH_OK;
}

static uint32_t reach_snap_track_spots(const reach_snap_layout *layout, uint32_t track)
{
    uint32_t first = reach_snap_first_spot(layout, track);
    return ((1u << layout->tracks[track].cell_count) - 1u) << first;
}

reach_result reach_snap_layout_edge_spots(const reach_snap_layout *layout, reach_snap_edge edge,
                                          uint32_t *out_before, uint32_t *out_after)
{
    if (out_before == nullptr || out_after == nullptr || !reach_snap_edge_valid(layout, edge))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        *out_before = reach_snap_track_spots(layout, edge.track);
        *out_after = reach_snap_track_spots(layout, edge.track + 1);
        return REACH_OK;
    }
    uint32_t first = reach_snap_first_spot(layout, edge.track) + (uint32_t)edge.cell;
    *out_before = 1u << first;
    *out_after = 1u << (first + 1);
    return REACH_OK;
}

static int32_t reach_snap_largest_minimum(uint32_t spots, const reach_snap_size *spot_minimums,
                                          int32_t vertical)
{
    int32_t largest = 1;
    for (uint32_t spot = 0; spot_minimums != nullptr && spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        if ((spots & (1u << spot)) == 0)
        {
            continue;
        }
        int32_t minimum = vertical ? spot_minimums[spot].width : spot_minimums[spot].height;
        largest = minimum > largest ? minimum : largest;
    }
    return largest;
}

reach_result reach_snap_layout_edge_range(const reach_snap_layout *layout, reach_rect_i32 work_area,
                                          reach_snap_edge edge,
                                          const reach_snap_size *spot_minimums, int32_t *out_low,
                                          int32_t *out_high)
{
    reach_snap_edge_geometry geometry = {};
    uint32_t before = 0;
    uint32_t after = 0;
    if (out_low == nullptr || out_high == nullptr ||
        reach_snap_layout_edge_geometry(layout, work_area, edge, &geometry) != REACH_OK ||
        reach_snap_layout_edge_spots(layout, edge, &before, &after) != REACH_OK)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_snap_axes axes = reach_snap_axes_for(layout, work_area);
    int32_t start = 0;
    int32_t stop = 0;
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        start = reach_snap_track_start(layout, &axes, edge.track);
        stop = reach_snap_track_stop(layout, &axes, edge.track + 1);
    }
    else
    {
        start = reach_snap_cell_start(layout, &axes, edge.track, (uint32_t)edge.cell);
        stop = reach_snap_cell_stop(layout, &axes, edge.track, (uint32_t)edge.cell + 1);
    }
    *out_low = start + reach_snap_largest_minimum(before, spot_minimums, geometry.vertical);
    *out_high = stop - reach_snap_largest_minimum(after, spot_minimums, geometry.vertical);
    return REACH_OK;
}

reach_result reach_snap_layout_set_edge(reach_snap_layout *layout, reach_rect_i32 work_area,
                                        reach_snap_edge edge, int32_t position)
{
    int32_t low = 0;
    int32_t high = 0;
    if (reach_snap_layout_edge_range(layout, work_area, edge, nullptr, &low, &high) != REACH_OK ||
        low > high)
    {
        return REACH_INVALID_ARGUMENT;
    }
    position = position < low ? low : position > high ? high : position;
    reach_snap_axes axes = reach_snap_axes_for(layout, work_area);
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        layout->tracks[edge.track].end =
            (float)(position - axes.track_origin) / (float)axes.track_length;
    }
    else
    {
        layout->tracks[edge.track].cell_ends[edge.cell] =
            (float)(position - axes.cell_origin) / (float)axes.cell_length;
    }
    return REACH_OK;
}

reach_result reach_snap_layout_swap_edge(reach_snap_layout *layout, reach_snap_edge edge,
                                         uint32_t *out_previous_spots)
{
    if (out_previous_spots == nullptr || !reach_snap_edge_valid(layout, edge))
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        out_previous_spots[spot] = spot;
    }
    uint32_t first = reach_snap_first_spot(layout, edge.track);
    reach_snap_track *track = &layout->tracks[edge.track];
    if (edge.cell == REACH_SNAP_LAYOUT_TRACK_EDGE)
    {
        reach_snap_track before = track[0];
        reach_snap_track after = track[1];
        float start = edge.track > 0 ? layout->tracks[edge.track - 1].end : 0.0f;
        float stop = after.end;
        after.end = start + (stop - before.end);
        before.end = stop;
        track[0] = after;
        track[1] = before;
        for (uint32_t cell = 0; cell < after.cell_count + before.cell_count; ++cell)
        {
            out_previous_spots[first + cell] =
                first +
                (cell < after.cell_count ? before.cell_count + cell : cell - after.cell_count);
        }
        return REACH_OK;
    }
    uint32_t cell = (uint32_t)edge.cell;
    float start = cell > 0 ? track->cell_ends[cell - 1] : 0.0f;
    track->cell_ends[cell] = start + (track->cell_ends[cell + 1] - track->cell_ends[cell]);
    out_previous_spots[first + cell] = first + cell + 1;
    out_previous_spots[first + cell + 1] = first + cell;
    return REACH_OK;
}

static int32_t reach_snap_fit_axis(reach_snap_layout *layout, reach_rect_i32 work_area,
                                   const reach_snap_edge *leading, const reach_snap_edge *trailing,
                                   int32_t missing, const reach_snap_size *spot_minimums)
{
    const reach_snap_edge *edges[2] = {trailing, leading};
    for (size_t index = 0; index < 2 && missing > 0; ++index)
    {
        reach_snap_edge_geometry geometry = {};
        int32_t low = 0;
        int32_t high = 0;
        if (edges[index] == nullptr ||
            reach_snap_layout_edge_geometry(layout, work_area, *edges[index], &geometry) !=
                REACH_OK ||
            reach_snap_layout_edge_range(layout, work_area, *edges[index], spot_minimums, &low,
                                         &high) != REACH_OK)
        {
            continue;
        }
        int32_t room = index == 0 ? high - geometry.position : geometry.position - low;
        int32_t step = room < missing ? room : missing;
        if (step <= 0)
        {
            continue;
        }
        int32_t position = index == 0 ? geometry.position + step : geometry.position - step;
        if (reach_snap_layout_set_edge(layout, work_area, *edges[index], position) == REACH_OK)
        {
            missing -= step;
        }
    }
    return missing <= 0;
}

int32_t reach_snap_layout_fit_spot(reach_snap_layout *layout, reach_rect_i32 work_area, size_t spot,
                                   reach_snap_size needed, const reach_snap_size *spot_minimums)
{
    uint32_t track = 0;
    uint32_t cell = 0;
    reach_rect_i32 rect = {};
    if (reach_snap_layout_spot_rect(layout, work_area, spot, &rect) != REACH_OK ||
        !reach_snap_locate_spot(layout, spot, &track, &cell))
    {
        return 0;
    }
    reach_snap_layout adjusted = *layout;
    int32_t missing_width = needed.width - reach_rect_i32_width(rect);
    int32_t missing_height = needed.height - reach_rect_i32_height(rect);
    int32_t missing_track = layout->rows_first ? missing_height : missing_width;
    int32_t missing_cell = layout->rows_first ? missing_width : missing_height;

    reach_snap_edge track_leading = {track - 1, REACH_SNAP_LAYOUT_TRACK_EDGE};
    reach_snap_edge track_trailing = {track, REACH_SNAP_LAYOUT_TRACK_EDGE};
    reach_snap_edge cell_leading = {track, (int32_t)cell - 1};
    reach_snap_edge cell_trailing = {track, (int32_t)cell};
    if (!reach_snap_fit_axis(&adjusted, work_area, track > 0 ? &track_leading : nullptr,
                             track + 1 < layout->track_count ? &track_trailing : nullptr,
                             missing_track, spot_minimums) ||
        !reach_snap_fit_axis(&adjusted, work_area, cell > 0 ? &cell_leading : nullptr,
                             cell + 1 < layout->tracks[track].cell_count ? &cell_trailing : nullptr,
                             missing_cell, spot_minimums))
    {
        return 0;
    }
    *layout = adjusted;
    return 1;
}
