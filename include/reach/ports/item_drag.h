#ifndef REACH_PORTS_ITEM_DRAG_H
#define REACH_PORTS_ITEM_DRAG_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/window_id.h"
#include "reach/ports/desktop_items.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_item_drop_kind
    {
        REACH_ITEM_DROP_NONE = 0,
        REACH_ITEM_DROP_OVER,
        REACH_ITEM_DROP_LEFT,
        REACH_ITEM_DROP_DROPPED,
        REACH_ITEM_DROP_SAVING,
        REACH_ITEM_DROP_FAILED
    } reach_item_drop_kind;

    typedef struct reach_item_drop
    {
        reach_item_drop_kind kind;
        int32_t x;
        int32_t y;
        int32_t copy;
        int32_t saved;
        const reach_desktop_item *items;
        size_t count;
    } reach_item_drop;

    typedef int32_t (*reach_item_drop_callback)(void *user, const reach_item_drop *drop);
    typedef int32_t (*reach_item_drop_callback_on_worker)(void *user, const reach_item_drop *drop);

    typedef struct reach_item_drag reach_item_drag;

    typedef struct reach_item_drag_ops
    {
        reach_result (*drag_on_worker)(reach_item_drag *drag, const reach_desktop_item *items,
                                       size_t count);
        void (*set_cancelled_any_thread)(reach_item_drag *drag, int32_t cancelled);
        int32_t (*is_over_other_app)(reach_item_drag *drag, int32_t x, int32_t y);
        reach_result (*accept_drops)(reach_item_drag *drag, const reach_window_id *windows,
                                     size_t count, reach_item_drop_callback callback, void *user);
        int32_t (*save_drop_on_worker)(reach_item_drag *drag,
                                       reach_item_drop_callback_on_worker callback_on_worker,
                                       void *user);
        void (*finish_drag)(reach_item_drag *drag);
        void (*destroy)(reach_item_drag *drag);
    } reach_item_drag_ops;

    typedef struct reach_item_drag_port
    {
        reach_item_drag *drag;
        reach_item_drag_ops ops;
    } reach_item_drag_port;

#ifdef __cplusplus
}
#endif

#endif
