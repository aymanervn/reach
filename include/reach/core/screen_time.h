#ifndef REACH_CORE_SCREEN_TIME_H
#define REACH_CORE_SCREEN_TIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SCREEN_TIME_DAY_CAPACITY 90
#define REACH_SCREEN_TIME_APP_CAPACITY 256
#define REACH_SCREEN_TIME_NAME_CAPACITY 128
#define REACH_SCREEN_TIME_MILLISECONDS_PER_DAY 86400000

    typedef struct reach_screen_time_app
    {
        uint16_t key[260];
        uint16_t icon_ref[260];
        uint16_t name[REACH_SCREEN_TIME_NAME_CAPACITY];
    } reach_screen_time_app;

    typedef struct reach_screen_time_day
    {
        int32_t day;
        uint32_t milliseconds[REACH_SCREEN_TIME_APP_CAPACITY];
    } reach_screen_time_day;

    typedef struct reach_screen_time_history
    {
        reach_screen_time_app apps[REACH_SCREEN_TIME_APP_CAPACITY];
        size_t app_count;
        reach_screen_time_day days[REACH_SCREEN_TIME_DAY_CAPACITY];
    } reach_screen_time_history;

    typedef struct reach_screen_time_usage
    {
        size_t app;
        uint32_t milliseconds;
    } reach_screen_time_usage;

    size_t reach_screen_time_find_or_add_app(reach_screen_time_history *history,
                                             const uint16_t *key, const uint16_t *icon_ref);
    int32_t reach_screen_time_same_app(const uint16_t *a, const uint16_t *b);
    void reach_screen_time_add(reach_screen_time_history *history, size_t app, int32_t day,
                               uint32_t milliseconds_into_day, uint64_t elapsed_milliseconds,
                               int32_t date_settled);
    void reach_screen_time_merge(reach_screen_time_history *history,
                                 const reach_screen_time_history *added, int32_t date_settled);
    int32_t reach_screen_time_forget_before(reach_screen_time_history *history, int32_t first_day);
    size_t reach_screen_time_day_usage(const reach_screen_time_history *history, int32_t day,
                                       reach_screen_time_usage *out_usage, size_t capacity,
                                       uint32_t *out_total);

#ifdef __cplusplus
}
#endif

#endif
