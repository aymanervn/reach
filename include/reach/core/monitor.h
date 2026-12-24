#ifndef REACH_CORE_MONITOR_H
#define REACH_CORE_MONITOR_H

#include <stdint.h>
#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_monitor_info
    {
        uint32_t id;
        reach_rect_i32 bounds;
        reach_rect_i32 work_area;
        int32_t dpi_x;
        int32_t dpi_y;
        int32_t primary;
        int32_t refresh_rate_hz;
    } reach_monitor_info;

    static inline int32_t reach_monitor_portrait(const reach_monitor_info *monitor)
    {
        return reach_rect_i32_height(monitor->bounds) > reach_rect_i32_width(monitor->bounds);
    }

#ifdef __cplusplus
}
#endif

#endif
