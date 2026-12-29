#ifndef REACH_SERVICES_ITEM_DRAG_H
#define REACH_SERVICES_ITEM_DRAG_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/item_drag.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_item_drag_service reach_item_drag_service;

    reach_result reach_item_drag_service_create(reach_item_drag_port port,
                                                void (*notify_any_thread)(void *user),
                                                void *notify_user,
                                                reach_item_drag_service **out_service);
    void reach_item_drag_service_start(reach_item_drag_service *service,
                                       const reach_window_id *windows, size_t count);
    void reach_item_drag_service_stop(reach_item_drag_service *service);
    void reach_item_drag_service_destroy(reach_item_drag_service *service);

    void reach_item_drag_service_set_accepting(reach_item_drag_service *service, int32_t accepting);
    void reach_item_drag_service_set_refusing(reach_item_drag_service *service, int32_t refusing);
    int32_t reach_item_drag_service_is_over_other_app(reach_item_drag_service *service, int32_t x,
                                                      int32_t y);
    void reach_item_drag_service_begin(reach_item_drag_service *service,
                                       const reach_desktop_item *items, size_t count);
    int32_t reach_item_drag_service_take_drop(reach_item_drag_service *service,
                                              reach_item_drop *out_drop);

#ifdef __cplusplus
}
#endif

#endif
