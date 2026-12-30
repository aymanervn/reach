#ifndef REACH_ADAPTERS_WINDOWS_WORKLOAD_METRICS_H
#define REACH_ADAPTERS_WINDOWS_WORKLOAD_METRICS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_windows_workload_monitor reach_windows_workload_monitor;

    reach_windows_workload_monitor *reach_windows_workload_monitor_create(const char *application,
                                                                          int32_t background_wait);
    void *reach_windows_workload_monitor_event(const reach_windows_workload_monitor *monitor);
    void reach_windows_workload_monitor_destroy(reach_windows_workload_monitor *monitor);

#ifdef __cplusplus
}
#endif

#endif
