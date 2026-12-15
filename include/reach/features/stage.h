#ifndef REACH_FEATURES_STAGE_H
#define REACH_FEATURES_STAGE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/limits.h"
#include "reach/services/window_tracking.h"
#include "reach/services/icon_service.h"
#include "reach/services/app_control.h"
#include "reach/core/ui_layout.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/features/feature_capsule.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_STAGE_MAX_TILES (REACH_MAX_OPEN_WINDOWS + 1)

    typedef struct reach_stage reach_stage;

    typedef struct reach_stage_tile
    {
        uintptr_t window;
        uint64_t icon_id;
        uint16_t label[260];
        int32_t minimized;
        int32_t desktop;
        // The window's centre as a fraction of its own monitor, where Stage places its tile.
        reach_point_f32 anchor;
        int32_t departing;
        float presence;
        float presence_from;
        float bar_height;
        reach_rect_f32 source_rect;
        reach_rect_f32 target_rect;
        reach_rect_f32 reflow_from;
        reach_rect_f32 current_rect;
        reach_rect_f32 current_bar;
        reach_rect_f32 close_from_rect;
        reach_rect_f32 close_destination_rect;
        float close_from_progress;
        int32_t close_retargeting;
        reach_rect_f32 open_from_rect;
        float open_from_progress;
        int32_t reopening;
    } reach_stage_tile;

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
        reach_stage_close_phase close_phase;
        int32_t close_failed;
        float backdrop_opacity;
        float progress;
        float reflow;
        float departure_progress;
        float retarget_progress;
        float animation_seconds;
        reach_rect_f32 bounds;
        reach_rect_f32 available_bounds;
        float dpi_scale;
        size_t tile_count;
        size_t tile_generation;
        size_t hover_index;
        int32_t has_hover;
        size_t close_hover_index;
        int32_t close_handoff_pending;
        int32_t close_aligned_committed;
        reach_stage_tile tiles[REACH_STAGE_MAX_TILES];
    } reach_stage_state;

    typedef struct reach_stage_open_window
    {
        uintptr_t window;
        uint64_t icon_id;
        const uint16_t *label;
        int32_t minimized;
        int32_t desktop;
        reach_point_f32 anchor;
        reach_rect_f32 frame;
    } reach_stage_open_window;

    typedef struct reach_stage_thumbnail_placement
    {
        uintptr_t window;
        reach_rect_f32 destination;
        reach_rect_f32 source_screen;
        float opacity;
        int32_t visible;
        int32_t source_screen_valid;
        int32_t minimized;
        int32_t desktop;
        int32_t behind_surface;
        float backdrop_opacity;
    } reach_stage_thumbnail_placement;

    typedef struct reach_stage_routes
    {
        void *user;
        void (*desktop_hidden)(void *user, int32_t hidden);
    } reach_stage_routes;

    reach_result reach_stage_create(reach_stage **out_stage);
    void reach_stage_destroy(reach_stage *stage);

    const reach_stage_state *reach_stage_state_ptr(const reach_stage *stage);

    int32_t reach_stage_is_open(const reach_stage *stage);

    void reach_stage_attach_services(reach_stage *stage, reach_window_tracking *windows,
                                     reach_icon_service *icons, reach_app_control *apps);
    void reach_stage_set_routes(reach_stage *stage, const reach_stage_routes *routes);
    void reach_stage_set_display(reach_stage *stage, const reach_display_environment *display);
    int32_t reach_stage_set_available_bounds(reach_stage *stage, reach_rect_f32 bounds);
    // Enabled when the surface renderer composes live window thumbnails: tiles then move on the
    // compositor instead of being resampled every frame. Returns whether the mode changed.
    int32_t reach_stage_set_compositor_motion(reach_stage *stage, int32_t enabled);
    int32_t reach_stage_set_open(reach_stage *stage, int32_t open);
    int32_t reach_stage_sync_windows(reach_stage *stage);
    int32_t reach_stage_animation_active(const reach_stage *stage);

    void reach_stage_set_animation_seconds(reach_stage *stage, float seconds);

    reach_result reach_stage_open(reach_stage *stage, reach_rect_f32 monitor_bounds,
                                  float dpi_scale, const reach_stage_open_window *windows,
                                  size_t window_count);
    void reach_stage_begin_close(reach_stage *stage);
    void reach_stage_force_close(reach_stage *stage);

    int32_t reach_stage_update_windows(reach_stage *stage, const reach_stage_open_window *windows,
                                       size_t window_count);
    void reach_stage_refresh_tile_frames(reach_stage *stage, const reach_stage_open_window *windows,
                                         size_t window_count);
    size_t reach_stage_tile_generation(const reach_stage *stage);

    size_t reach_stage_thumbnail_count(const reach_stage *stage);
    reach_result reach_stage_thumbnail_at(const reach_stage *stage, size_t index,
                                          reach_stage_thumbnail_placement *out_placement);

    int32_t reach_stage_tile_at_point(const reach_stage *stage, reach_point_f32 point,
                                      size_t *out_index);
    int32_t reach_stage_close_button_at_point(const reach_stage *stage, reach_point_f32 point,
                                              size_t *out_index);
    reach_rect_f32 reach_stage_tile_close_button_rect(const reach_stage *stage, size_t index);

    const reach_feature_capsule_ops *reach_stage_capsule_ops(void);
    const reach_ui_event_type *reach_stage_open_events(size_t *out_count);
    const reach_ui_event_type *reach_stage_close_events(size_t *out_count);
    typedef struct reach_stage_render_context
    {
        const reach_theme *theme;
        reach_rect_f32 bounds;
        float dpi_scale;
        uintptr_t preferred_front_window;
    } reach_stage_render_context;

    reach_result reach_stage_append_render_commands(reach_stage *stage,
                                                    const reach_stage_render_context *ctx,
                                                    reach_render_command_buffer *out_commands);

#ifdef __cplusplus
}
#endif

#endif
