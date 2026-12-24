#ifndef REACH_CORE_NOTIFICATION_H
#define REACH_CORE_NOTIFICATION_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NOTIFICATION_AUMID_CAPACITY 260
#define REACH_NOTIFICATION_APP_NAME_CAPACITY 128
#define REACH_NOTIFICATION_LINE_COUNT 3
#define REACH_NOTIFICATION_LINE_CAPACITY 260
#define REACH_NOTIFICATION_LIST_CAPACITY 200

    typedef struct reach_notification_record
    {
        uint32_t id;
        int64_t created_unix_ms;
        uint16_t aumid[REACH_NOTIFICATION_AUMID_CAPACITY];
        uint16_t app_name[REACH_NOTIFICATION_APP_NAME_CAPACITY];
        uint16_t lines[REACH_NOTIFICATION_LINE_COUNT][REACH_NOTIFICATION_LINE_CAPACITY];
        uint32_t line_count;
    } reach_notification_record;

    typedef enum reach_notification_change_kind
    {
        REACH_NOTIFICATION_ADDED = 0,
        REACH_NOTIFICATION_REMOVED = 1
    } reach_notification_change_kind;

    typedef struct reach_notification_change
    {
        reach_notification_change_kind kind;
        reach_notification_record record;
    } reach_notification_change;

    typedef struct reach_notification_list_read
    {
        reach_result result;
        const reach_notification_record *records;
        uint32_t count;
        uint32_t dropped_count;
        int32_t initial;
        int64_t live_since_unix_ms;
    } reach_notification_list_read;

#ifdef __cplusplus
}
#endif
#endif
