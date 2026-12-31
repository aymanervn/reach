#ifndef REACH_SERVICES_DESKTOP_ITEMS_H
#define REACH_SERVICES_DESKTOP_ITEMS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/desktop_items.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_desktop_items reach_desktop_items;

    reach_result reach_desktop_items_create(reach_desktop_items_port port,
                                            void (*notify_on_worker)(void *user), void *notify_user,
                                            reach_desktop_items **out_service);
    void reach_desktop_items_start(reach_desktop_items *service);
    void reach_desktop_items_stop(reach_desktop_items *service);
    void reach_desktop_items_destroy(reach_desktop_items *service);

    void reach_desktop_items_set_active(reach_desktop_items *service, int32_t active);
    void reach_desktop_items_refresh(reach_desktop_items *service);
    uint32_t reach_desktop_items_generation(reach_desktop_items *service);
    size_t reach_desktop_items_copy(reach_desktop_items *service, reach_desktop_item *out_items,
                                    reach_desktop_cell *out_cells, size_t capacity,
                                    size_t *out_total, uint32_t *out_generation);
    void reach_desktop_items_place(reach_desktop_items *service,
                                   const reach_desktop_placement *placements, size_t count);

#ifdef __cplusplus
}
#endif

#endif
