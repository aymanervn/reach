#ifndef REACH_PORTS_UWP_HOST_H
#define REACH_PORTS_UWP_HOST_H

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_uwp_host reach_uwp_host;

    typedef int32_t (*reach_uwp_host_restart_callback_on_worker)(void *user);

    typedef struct reach_uwp_host_ops
    {
        reach_result (*start)(reach_uwp_host *host,
                              reach_uwp_host_restart_callback_on_worker should_restart_on_worker,
                              void *user);

        void (*stop)(reach_uwp_host *host);

        void (*destroy)(reach_uwp_host *host);
    } reach_uwp_host_ops;

    typedef struct reach_uwp_host_port
    {
        reach_uwp_host *host;
        reach_uwp_host_ops ops;
    } reach_uwp_host_port;

#ifdef __cplusplus
}
#endif

#endif
