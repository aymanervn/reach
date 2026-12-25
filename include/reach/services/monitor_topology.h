#ifndef REACH_SERVICES_MONITOR_TOPOLOGY_H
#define REACH_SERVICES_MONITOR_TOPOLOGY_H

#include <stdint.h>

#include "reach/ports/monitor.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_monitor_topology_result
    {
        REACH_MONITOR_TOPOLOGY_FAILED = 0,
        REACH_MONITOR_TOPOLOGY_UNCHANGED = 1,
        REACH_MONITOR_TOPOLOGY_CHANGED = 2
    } reach_monitor_topology_result;

    typedef struct reach_monitor_topology
    {
        double confirmation_due_seconds;
        int32_t hint_active;
        int32_t confirmation_scheduled;
        int32_t confirmation_attempted;
    } reach_monitor_topology;

    void reach_monitor_topology_cancel(reach_monitor_topology *topology);
    void reach_monitor_topology_request(reach_monitor_topology *topology);
    void reach_monitor_topology_confirm_later(reach_monitor_topology *topology);
    int32_t reach_monitor_topology_confirmation_due(const reach_monitor_topology *topology);
    uint32_t reach_monitor_topology_confirmation_wait_ms(const reach_monitor_topology *topology);
    reach_monitor_topology_result reach_monitor_topology_refresh(reach_monitor_port *port);

#ifdef __cplusplus
}
#endif

#endif
