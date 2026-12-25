#ifndef REACH_SUPPORT_LAZY_WORKER_H
#define REACH_SUPPORT_LAZY_WORKER_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_lazy_worker reach_lazy_worker;

    typedef struct reach_lazy_worker_ops
    {
        void (*attach_on_worker)(void *user);
        void (*detach_on_worker)(void *user);
        void (*run_on_worker)(void *user);
    } reach_lazy_worker_ops;

    reach_result reach_lazy_worker_create(reach_lazy_worker_ops ops, void *user,
                                          reach_lazy_worker **out_worker);
    reach_result reach_lazy_worker_wake_any_thread(reach_lazy_worker *worker);
    void reach_lazy_worker_allow_start(reach_lazy_worker *worker);
    void reach_lazy_worker_stop(reach_lazy_worker *worker);
    void reach_lazy_worker_destroy(reach_lazy_worker *worker);

#ifdef __cplusplus
}
#endif

#endif
