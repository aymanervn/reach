#ifndef REACH_PORTS_SURFACE_STACK_H
#define REACH_PORTS_SURFACE_STACK_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/surface_plane.h"
#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_surface_stack reach_surface_stack;

    typedef struct reach_surface_stack_entry
    {
        reach_window_id window;
        reach_surface_plane plane;
    } reach_surface_stack_entry;

    typedef struct reach_surface_stack_ops
    {
        reach_result (*commit)(reach_surface_stack *stack, const reach_surface_stack_entry *entries,
                               size_t count, reach_window_id wallpaper,
                               reach_window_id primary_surface, reach_window_id parking_reference,
                               int32_t raise_desktop);
        void (*destroy)(reach_surface_stack *stack);
    } reach_surface_stack_ops;

    typedef struct reach_surface_stack_port
    {
        reach_surface_stack *stack;
        reach_surface_stack_ops ops;
    } reach_surface_stack_port;

#ifdef __cplusplus
}
#endif

#endif
