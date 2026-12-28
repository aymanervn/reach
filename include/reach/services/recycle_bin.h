#ifndef REACH_SERVICES_RECYCLE_BIN_H
#define REACH_SERVICES_RECYCLE_BIN_H

#include <stdint.h>

#include "reach/ports/recycle_bin.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_recycle_bin reach_recycle_bin;

    typedef enum reach_recycle_bin_viewer
    {
        REACH_RECYCLE_BIN_VIEWER_DOCK = 1u << 0,
        REACH_RECYCLE_BIN_VIEWER_DESKTOP = 1u << 1
    } reach_recycle_bin_viewer;

    typedef struct reach_recycle_bin_snapshot
    {
        reach_recycle_bin_sample sample;
        uint32_t generation;
    } reach_recycle_bin_snapshot;

    reach_result reach_recycle_bin_create(reach_recycle_bin_port port,
                                          void (*notify_on_worker)(void *user), void *notify_user,
                                          reach_recycle_bin **out_service);
    void reach_recycle_bin_stop(reach_recycle_bin *service);
    void reach_recycle_bin_destroy(reach_recycle_bin *service);

    void reach_recycle_bin_set_viewed(reach_recycle_bin *service, reach_recycle_bin_viewer viewer,
                                      int32_t viewed);
    void reach_recycle_bin_snapshot_take(reach_recycle_bin *service,
                                         reach_recycle_bin_snapshot *out_snapshot);
    reach_result reach_recycle_bin_request_empty(reach_recycle_bin *service);

#ifdef __cplusplus
}
#endif

#endif
