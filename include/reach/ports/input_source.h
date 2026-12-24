#ifndef REACH_PORTS_INPUT_SOURCE_H
#define REACH_PORTS_INPUT_SOURCE_H

#include "reach/core/geometry.h"
#include "reach/core/ui_events.h"
#include "reach/core/window_id.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_input_source reach_input_source;

    typedef enum reach_window_manipulation_flag
    {
        REACH_WINDOW_MANIPULATION_MOVE = 1u << 0,
        REACH_WINDOW_MANIPULATION_RESIZE = 1u << 1,
        REACH_WINDOW_MANIPULATION_CANCELLED = 1u << 2,
        REACH_WINDOW_MANIPULATION_FROM_MAXIMIZED = 1u << 3,
        REACH_WINDOW_MANIPULATION_FROM_SPOT = 1u << 4,
        REACH_WINDOW_MANIPULATION_AT_STOP = 1u << 5,
        REACH_WINDOW_MANIPULATION_RESIZABLE = 1u << 6
    } reach_window_manipulation_flag;

    typedef struct reach_window_manipulation
    {
        reach_window_id window;
        int32_t active;
        uint32_t flags;
        uint32_t session;
        reach_point_i32 pointer;
        reach_point_i32 press;
        reach_rect_f32 start_frame;
        int32_t minimum_width;
        int32_t minimum_height;
        int32_t pointer_top;
    } reach_window_manipulation;

    typedef void (*reach_input_event_callback)(void *user, const reach_ui_event *event);

    typedef struct reach_input_source_ops
    {
        reach_result (*start)(reach_input_source *source, reach_input_event_callback callback,
                              void *user);
        reach_result (*stop)(reach_input_source *source);
        reach_result (*get_pointer_position)(reach_input_source *source,
                                             reach_point_i32 *out_position);
        reach_result (*set_pointer_region)(reach_input_source *source, uint32_t region_id,
                                           const reach_rect_union *shape);
        reach_result (*get_window_manipulation)(reach_input_source *source,
                                                reach_window_manipulation *out_manipulation);
        void (*destroy)(reach_input_source *source);
    } reach_input_source_ops;

    typedef struct reach_input_source_port
    {
        reach_input_source *source;
        reach_input_source_ops ops;
    } reach_input_source_port;

#ifdef __cplusplus
}
#endif

#endif
