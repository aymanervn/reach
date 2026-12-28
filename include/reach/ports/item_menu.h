#ifndef REACH_PORTS_ITEM_MENU_H
#define REACH_PORTS_ITEM_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/desktop_items.h"
#include "reach/protocol/item_menu_protocol.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_item_menu reach_item_menu;

    typedef struct reach_item_menu_request
    {
        reach_item_menu_action action;
        const reach_desktop_item *items;
        size_t count;
        int32_t x;
        int32_t y;
        reach_item_menu_reply checked;
        int32_t can_undo;
        int64_t deleted_after;
    } reach_item_menu_request;

    typedef struct reach_item_menu_ops
    {
        reach_result (*run_on_worker)(reach_item_menu *menu, const reach_item_menu_request *request,
                                      reach_item_menu_reply *out_reply);
        void (*set_cancelled_any_thread)(reach_item_menu *menu, int32_t cancelled);
        void (*destroy)(reach_item_menu *menu);
    } reach_item_menu_ops;

    typedef struct reach_item_menu_port
    {
        reach_item_menu *menu;
        reach_item_menu_ops ops;
    } reach_item_menu_port;

#ifdef __cplusplus
}
#endif

#endif
