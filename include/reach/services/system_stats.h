#ifndef REACH_SERVICES_SYSTEM_STATS_H
#define REACH_SERVICES_SYSTEM_STATS_H

#include <stdint.h>

#include "reach/ports/system_stats.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_system_stats reach_system_stats;

    typedef struct reach_system_stats_snapshot
    {
        float cpu_percent;
        float memory_percent;
        uint64_t network_received_bytes_per_second;
        uint64_t network_sent_bytes_per_second;
        int32_t valid;
        float gpu_percent;
        float gpu_temperature_c;
        int32_t gpu_available;
        int32_t gpu_temperature_available;
        uint32_t cpu_clock_mhz;
        uint32_t memory_speed_mt_s;
        uint32_t gpu_clock_mhz;
        uint32_t gpu_clock_max_mhz;
        float vram_percent;
        int32_t vram_available;
        int32_t dedicated_gpu_present;
        int32_t gpu_integrated;
    } reach_system_stats_snapshot;

    reach_result reach_system_stats_create(reach_system_stats_port source,
                                           void (*notify_any_thread)(void *user), void *notify_user,
                                           reach_system_stats **out_service);
    void reach_system_stats_destroy(reach_system_stats *service);

    reach_result reach_system_stats_start(reach_system_stats *service);
    void reach_system_stats_stop(reach_system_stats *service);

    void reach_system_stats_acquire_monitor(reach_system_stats *service);
    void reach_system_stats_release_monitor(reach_system_stats *service);
    void reach_system_stats_set_enabled(reach_system_stats *service, int32_t enabled);

    void reach_system_stats_snapshot_take(const reach_system_stats *service,
                                          reach_system_stats_snapshot *out_snapshot);

#ifdef __cplusplus
}
#endif

#endif
