#ifndef REACH_CORE_SURFACE_PLANE_H
#define REACH_CORE_SURFACE_PLANE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_surface_plane
    {
        REACH_SURFACE_PLANE_DESKTOP = 0,
        REACH_SURFACE_PLANE_APPS = 1,
        REACH_SURFACE_PLANE_SHELL = 2
    } reach_surface_plane;

    static inline int32_t reach_surface_outranks(reach_surface_plane plane, int32_t layer,
                                                 reach_surface_plane other_plane,
                                                 int32_t other_layer)
    {
        return plane != other_plane ? plane > other_plane : layer > other_layer;
    }

#ifdef __cplusplus
}
#endif

#endif
