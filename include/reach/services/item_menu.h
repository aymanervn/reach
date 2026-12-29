#ifndef REACH_SERVICES_ITEM_MENU_H
#define REACH_SERVICES_ITEM_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/item_menu.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_item_menu_service reach_item_menu_service;

    reach_result reach_item_menu_service_create(reach_item_menu_port port,
                                                void (*notify_on_worker)(void *user),
                                                void *notify_user,
                                                reach_item_menu_service **out_service);
    void reach_item_menu_service_start(reach_item_menu_service *service);
    void reach_item_menu_service_stop(reach_item_menu_service *service);
    void reach_item_menu_service_destroy(reach_item_menu_service *service);

    void reach_item_menu_service_run(reach_item_menu_service *service,
                                     const reach_item_menu_request *request);
    int32_t reach_item_menu_service_take_reply(reach_item_menu_service *service,
                                               reach_item_menu_reply *out_reply,
                                               reach_item_menu_request *out_request);
    uint32_t reach_item_menu_service_find_extras(reach_item_menu_service *service,
                                                 const uint16_t *path);
    int32_t reach_item_menu_service_is_changing_files(reach_item_menu_service *service);
    int32_t reach_item_menu_service_take_failure(reach_item_menu_service *service,
                                                 reach_item_menu_action *out_action);

#ifdef __cplusplus
}
#endif

#endif
