#ifndef REACH_CRASH_LOOP_H
#define REACH_CRASH_LOOP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_CRASH_LOOP_STARTS 3u
#define REACH_CRASH_LOOP_WINDOW_MS 60000ull

    typedef struct reach_crash_loop
    {
        uint64_t start_ms[REACH_CRASH_LOOP_STARTS];
    } reach_crash_loop;

    int32_t reach_crash_loop_record_start(reach_crash_loop *loop, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
