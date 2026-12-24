#ifndef REACH_PORTS_WINDOW_MANAGER_H
#define REACH_PORTS_WINDOW_MANAGER_H

#include <stdint.h>

#include "reach/support/layout.h"
#include "reach/core/geometry.h"
#include "reach/core/pinned_app.h"
#include "reach/core/process_id.h"
#include "reach/core/theme.h"
#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_manager reach_window_manager;

    typedef struct reach_window_snapshot
    {
        reach_window_id id;
        reach_process_id process_id;
        uint16_t title[260];
        reach_application_identity identity;
        uint16_t icon_ref[260];
        int32_t visible;
        int32_t maximized;
        int32_t minimized;
        int32_t fullscreen;
        int32_t fullscreen_game;
        int32_t system_prompt;
        int32_t dialog;
        reach_window_id owner_window;
        int32_t topmost;
        int32_t behind_desktop;
    } reach_window_snapshot;

#define REACH_WINDOW_MAX_PLACEMENTS 32

    typedef enum reach_window_placement_flag
    {
        REACH_WINDOW_PLACE_POSITION = 1u << 0,
        REACH_WINDOW_PLACE_SPOT = 1u << 1,
        REACH_WINDOW_PLACE_FREE = 1u << 2,
        REACH_WINDOW_PLACE_MAXIMIZE = 1u << 3,
        REACH_WINDOW_PLACE_STACK_BEHIND = 1u << 4,
        REACH_WINDOW_PLACE_STACK_FRONT = 1u << 5,
        REACH_WINDOW_PLACE_END = 1u << 6,
        REACH_WINDOW_PLACE_CLEAR = 1u << 7,
        REACH_WINDOW_PLACE_DROPPED = 1u << 8,
        REACH_WINDOW_PLACE_EDGE_COLOR = 1u << 9
    } reach_window_placement_flag;

    typedef struct reach_window_placement
    {
        reach_window_id window;
        reach_window_id reference;
        reach_rect_f32 bounds;
        uint32_t flags;
        reach_color edge_color;
    } reach_window_placement;

    typedef struct reach_window_placement_result
    {
        reach_window_id window;
        reach_result result;
        reach_rect_f32 frame;
        reach_rect_f32 own_frame;
        int32_t minimum_width;
        int32_t minimum_height;
        int32_t resizable;
    } reach_window_placement_result;

#define REACH_WINDOW_RESTACK_RESTORE_TOP (1u << 0)
#define REACH_WINDOW_RESTACK_KEEP_FOCUS (1u << 1)

    typedef struct reach_window_restack_request
    {
        reach_window_id lower_reference;
        const reach_window_id *lower_windows;
        size_t lower_count;
        const reach_window_id *raise_windows;
        size_t raise_count;
        uint32_t flags;
    } reach_window_restack_request;

    typedef struct reach_window_manager_ops
    {
        reach_result (*start)(reach_window_manager *manager);
        reach_result (*stop)(reach_window_manager *manager);
        reach_result (*refresh)(reach_window_manager *manager);

        int32_t (*game_mode_active)(const reach_window_manager *manager);
        int32_t (*needs_refresh)(const reach_window_manager *manager);
        size_t (*window_count)(const reach_window_manager *manager);
        reach_result (*window_at)(const reach_window_manager *manager, size_t index,
                                  reach_window_snapshot *out_window);
        reach_result (*frame_bounds)(const reach_window_manager *manager, reach_window_id window_id,
                                     reach_rect_f32 *out_bounds);
        reach_result (*outer_bounds)(const reach_window_manager *manager, reach_window_id window_id,
                                     reach_rect_f32 *out_bounds);
        reach_result (*stream_windows)(reach_window_manager *manager,
                                       const reach_window_placement *placements, size_t count);
        reach_result (*place_windows)(reach_window_manager *manager,
                                      const reach_window_placement *placements, size_t count,
                                      reach_window_placement_result *out_results);
        reach_result (*measure_windows)(reach_window_manager *manager,
                                        const reach_window_id *windows, size_t count,
                                        reach_window_placement_result *out_results);
        reach_result (*set_window_hidden)(reach_window_manager *manager, reach_window_id window,
                                          int32_t hidden);
        reach_result (*hold_presses)(reach_window_manager *manager, const reach_rect_i32 *areas,
                                     size_t count);
        int32_t (*privileged_control_available)(const reach_window_manager *manager);
        reach_result (*start_privileged_control)(reach_window_manager *manager);
        reach_result (*activate)(reach_window_manager *manager, reach_window_id window_id);
        reach_result (*minimize)(reach_window_manager *manager, reach_window_id window_id);
        reach_result (*close)(reach_window_manager *manager, reach_window_id window_id);
        reach_result (*restack)(reach_window_manager *manager,
                                const reach_window_restack_request *request);
        void (*destroy)(reach_window_manager *manager);
        int32_t (*is_foreground)(const reach_window_manager *manager, reach_window_id window);
    } reach_window_manager_ops;

    typedef struct reach_window_manager_port
    {
        reach_window_manager *manager;
        reach_window_manager_ops ops;
    } reach_window_manager_port;

#ifdef __cplusplus
}
#endif

#endif
