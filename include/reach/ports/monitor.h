#ifndef REACH_PORTS_MONITOR_H
#define REACH_PORTS_MONITOR_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/monitor.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_monitor_list reach_monitor_list;

    typedef struct reach_monitor_ops
    {
        void (*destroy)(reach_monitor_list *list);
        reach_result (*refresh)(reach_monitor_list *list);
        size_t (*count)(const reach_monitor_list *list);
        int32_t (*get)(const reach_monitor_list *list, size_t index,
                       reach_monitor_info *out_monitor);
        int32_t (*primary)(const reach_monitor_list *list, reach_monitor_info *out_monitor);
        reach_result (*set_work_area)(reach_monitor_list *list, reach_rect_i32 monitor_bounds,
                                      reach_rect_i32 work_area);
    } reach_monitor_ops;

    typedef struct reach_monitor_port
    {
        reach_monitor_list *list;
        reach_monitor_ops ops;
    } reach_monitor_port;

#ifdef __cplusplus
}
#endif

#endif
