#ifndef REACH_SERVICES_MONITOR_REFRESH_RETRY_H
#define REACH_SERVICES_MONITOR_REFRESH_RETRY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_monitor_refresh_retry
    {
        double next_attempt_seconds;
        uint32_t failures;
        int32_t scheduled;
    } reach_monitor_refresh_retry;

    void reach_monitor_refresh_retry_reset(reach_monitor_refresh_retry *retry);
    int32_t reach_monitor_refresh_retry_defer(reach_monitor_refresh_retry *retry);
    int32_t reach_monitor_refresh_retry_due(const reach_monitor_refresh_retry *retry);
    uint32_t reach_monitor_refresh_retry_wait_ms(const reach_monitor_refresh_retry *retry);

#ifdef __cplusplus
}
#endif

#endif
