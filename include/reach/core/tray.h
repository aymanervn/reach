#ifndef REACH_CORE_TRAY_H
#define REACH_CORE_TRAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_TRAY_ITEMS 64

    typedef enum reach_tray_action
    {
        REACH_TRAY_ACTION_LEFT_CLICK = 1,
        REACH_TRAY_ACTION_RIGHT_CLICK = 2
    } reach_tray_action;

    typedef struct reach_tray_item
    {
        uint32_t id;
        uint16_t title[128];
        uint16_t icon_ref[260];
        uint64_t icon_id;
    } reach_tray_item;

#ifdef __cplusplus
}
#endif

#endif
