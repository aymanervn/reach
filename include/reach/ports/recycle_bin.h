#ifndef REACH_PORTS_RECYCLE_BIN_H
#define REACH_PORTS_RECYCLE_BIN_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_RECYCLE_BIN_ICON_CAPACITY 260

    typedef struct reach_recycle_bin_source reach_recycle_bin_source;

    typedef struct reach_recycle_bin_sample
    {
        int32_t full;
        uint16_t icon_ref[REACH_RECYCLE_BIN_ICON_CAPACITY];
    } reach_recycle_bin_sample;

    typedef struct reach_recycle_bin_ops
    {
        reach_result (*sample)(reach_recycle_bin_source *source,
                               reach_recycle_bin_sample *out_sample);
        reach_result (*start_watch)(reach_recycle_bin_source *source,
                                    void (*changed_on_watch_thread)(void *user), void *user);
        void (*stop_watch)(reach_recycle_bin_source *source);
        reach_result (*request_empty)(reach_recycle_bin_source *source);
        void (*destroy)(reach_recycle_bin_source *source);
    } reach_recycle_bin_ops;

    typedef struct reach_recycle_bin_port
    {
        reach_recycle_bin_source *source;
        reach_recycle_bin_ops ops;
    } reach_recycle_bin_port;

#ifdef __cplusplus
}
#endif

#endif
