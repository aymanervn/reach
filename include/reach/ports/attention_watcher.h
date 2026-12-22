#ifndef REACH_PORTS_ATTENTION_WATCHER_H
#define REACH_PORTS_ATTENTION_WATCHER_H

#include "reach/core/window_id.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_attention_watcher reach_attention_watcher;

    typedef void (*reach_attention_watcher_callback)(void *user, reach_window_id window,
                                                     reach_window_id root_owner);

    typedef struct reach_attention_watcher_ops
    {
        reach_result (*start)(reach_attention_watcher *watcher,
                              reach_attention_watcher_callback callback, void *user);

        reach_result (*stop)(reach_attention_watcher *watcher);

        void (*destroy)(reach_attention_watcher *watcher);
    } reach_attention_watcher_ops;

    typedef struct reach_attention_watcher_port
    {
        reach_attention_watcher *watcher;
        reach_attention_watcher_ops ops;
    } reach_attention_watcher_port;

#ifdef __cplusplus
}
#endif

#endif
