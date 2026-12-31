#ifndef REACH_PORTS_SCREEN_TIME_STORE_H
#define REACH_PORTS_SCREEN_TIME_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/screen_time.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_screen_time_store reach_screen_time_store;

    typedef struct reach_screen_time_store_ops
    {
        reach_result (*load)(reach_screen_time_store *store,
                             reach_screen_time_history *out_history);
        reach_result (*save_on_worker)(reach_screen_time_store *store,
                                       const reach_screen_time_history *history);
        void (*app_name_on_worker)(reach_screen_time_store *store, const uint16_t *key,
                                   uint16_t *out_name, size_t capacity);
        void (*destroy)(reach_screen_time_store *store);
    } reach_screen_time_store_ops;

    typedef struct reach_screen_time_store_port
    {
        reach_screen_time_store *store;
        reach_screen_time_store_ops ops;
    } reach_screen_time_store_port;

#ifdef __cplusplus
}
#endif

#endif
