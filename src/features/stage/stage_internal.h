#ifndef REACH_FEATURES_STAGE_INTERNAL_H
#define REACH_FEATURES_STAGE_INTERNAL_H

#include "reach/features/stage.h"

#include <vector>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_STAGE_MAX_TILES REACH_MAX_OPEN_WINDOWS

    typedef struct reach_stage_tile
    {
        uintptr_t window;
        uint64_t icon_id;
        uint16_t label[260];
        int32_t offscreen;
        reach_point_f32 anchor;
        int32_t departing;
        int32_t dragged;
        int32_t dropping;
        int32_t carried;
        int32_t every_workspace;
        float page_offset;
        float presence;
        float presence_from;
        float pill_width;
        float pill_width_tile_width;
        float pill_width_dpi_scale;
        reach_rect_f32 source_rect;
        reach_rect_f32 target_rect;
        reach_rect_f32 reflow_from;
        reach_rect_f32 current_rect;
        reach_rect_f32 close_from_rect;
        reach_rect_f32 close_destination_rect;
        float close_from_progress;
        int32_t close_retargeting;
        reach_rect_f32 open_from_rect;
        float open_from_progress;
        int32_t reopening;
    } reach_stage_tile;

    typedef enum reach_stage_open_phase
    {
        REACH_STAGE_OPEN_PRESENTING = 0,
        REACH_STAGE_OPEN_RAISED,
        REACH_STAGE_OPEN_MOVING
    } reach_stage_open_phase;

    typedef enum reach_stage_close_phase
    {
        REACH_STAGE_CLOSE_NONE = 0,
        REACH_STAGE_CLOSE_MOVING,
        REACH_STAGE_CLOSE_ALIGNED,
        REACH_STAGE_CLOSE_TRANSPARENT,
        REACH_STAGE_CLOSE_FINISHED
    } reach_stage_close_phase;

    typedef struct reach_stage_state
    {
        int32_t open;
        int32_t closing;
        reach_stage_open_phase open_phase;
        reach_stage_close_phase close_phase;
        int32_t close_failed;
        float progress;
        float reflow;
        float departure_progress;
        float page_slide;
        float retarget_progress;
        float animation_seconds;
        reach_rect_f32 bounds;
        reach_rect_f32 available_bounds;
        reach_rect_f32 left_reserved_bounds;
        reach_rect_f32 right_reserved_bounds;
        float dpi_scale;
        size_t tile_count;
        size_t tile_generation;
        size_t hover_index;
        int32_t has_hover;
        size_t close_hover_index;
        int32_t close_handoff_pending;
        int32_t close_aligned_committed;
        std::vector<reach_stage_tile> tiles;
    } reach_stage_state;

    typedef struct reach_stage_open_window
    {
        uintptr_t window;
        uint64_t icon_id;
        const uint16_t *label;
        int32_t offscreen;
        int32_t every_workspace;
        reach_point_f32 anchor;
        reach_rect_f32 frame;
    } reach_stage_open_window;

    const reach_stage_state *reach_stage_state_ptr(const reach_stage *stage);
    int32_t reach_stage_is_open(const reach_stage *stage);
    void reach_stage_set_display(reach_stage *stage, const reach_display_environment *display);
    int32_t reach_stage_set_available_bounds(reach_stage *stage, reach_rect_f32 bounds);
    int32_t reach_stage_set_side_reserved_bounds(reach_stage *stage, reach_rect_f32 left_bounds,
                                                 reach_rect_f32 right_bounds);
    int32_t reach_stage_set_open(reach_stage *stage, int32_t open);
    int32_t reach_stage_sync_windows(reach_stage *stage);
    int32_t reach_stage_cover_workspace_change(reach_stage *stage, int32_t direction, int32_t edge);
    int32_t reach_stage_animation_active(const reach_stage *stage);
    void reach_stage_set_animation_seconds(reach_stage *stage, float seconds);
    reach_result reach_stage_open(reach_stage *stage, reach_rect_f32 monitor_bounds,
                                  float dpi_scale, const reach_stage_open_window *windows,
                                  size_t window_count);
    void reach_stage_begin_close(reach_stage *stage);
    int32_t reach_stage_update_windows(reach_stage *stage, const reach_stage_open_window *windows,
                                       size_t window_count);
    void reach_stage_refresh_tile_frames(reach_stage *stage, const reach_stage_open_window *windows,
                                         size_t window_count);
    int32_t reach_stage_tile_at_point(const reach_stage *stage, reach_point_f32 point,
                                      size_t *out_index);
    int32_t reach_stage_close_button_at_point(const reach_stage *stage, reach_point_f32 point,
                                              size_t *out_index);
    reach_rect_f32 reach_stage_tile_close_button_rect(const reach_stage *stage, size_t index);

    typedef struct reach_stage_render_context
    {
        const reach_theme *theme;
        reach_rect_f32 bounds;
        float dpi_scale;
        uintptr_t preferred_front_window;
        reach_text_measure_port text_measure;
    } reach_stage_render_context;

    reach_result reach_stage_append_render_commands(const reach_stage *stage,
                                                    const reach_stage_render_context *ctx,
                                                    reach_render_command_buffer *out_commands);

#ifdef __cplusplus
}
#endif

#endif
