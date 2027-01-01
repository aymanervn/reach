#ifndef REACH_SERVICES_NOTIFICATIONS_H
#define REACH_SERVICES_NOTIFICATIONS_H

#include <stdint.h>

#include "reach/core/config.h"
#include "reach/core/notification.h"
#include "reach/ports/application_resolver.h"
#include "reach/ports/notification_listener.h"
#include "reach/ports/system_sound.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NOTIFICATION_BATCH_ADDED_CAPACITY 8
#define REACH_NOTIFICATION_BATCH_REMOVED_CAPACITY REACH_NOTIFICATION_LIST_CAPACITY

    typedef struct reach_notification_service reach_notification_service;

    typedef struct reach_notification_batch
    {
        reach_notification_record added[REACH_NOTIFICATION_BATCH_ADDED_CAPACITY];
        uint32_t added_count;
        uint32_t folded_count;
        uint32_t removed_ids[REACH_NOTIFICATION_BATCH_REMOVED_CAPACITY];
        uint32_t removed_count;
        int32_t from_hold;
    } reach_notification_batch;

    typedef enum reach_notification_list_status
    {
        REACH_NOTIFICATION_LIST_UNREAD = 0,
        REACH_NOTIFICATION_LIST_READY = 1,
        REACH_NOTIFICATION_LIST_UNAVAILABLE = 2,
        REACH_NOTIFICATION_LIST_TURNED_OFF = 3
    } reach_notification_list_status;

    typedef struct reach_notification_list
    {
        reach_notification_list_status status;
        reach_notification_record records[REACH_NOTIFICATION_LIST_CAPACITY];
        uint32_t count;
    } reach_notification_list;

    reach_result reach_notification_service_create(reach_notification_listener_port listener,
                                                   reach_system_sound_port sound,
                                                   const reach_application_resolver_port *resolver,
                                                   void (*notify_any_thread)(void *user),
                                                   void *user,
                                                   reach_notification_service **out_service);
    void reach_notification_service_destroy(reach_notification_service *service);
    reach_result reach_notification_service_start(reach_notification_service *service);
    void reach_notification_service_stop(reach_notification_service *service);

    void reach_notification_service_set_enabled(reach_notification_service *service,
                                                int32_t enabled);
    void reach_notification_service_set_held(reach_notification_service *service, int32_t held);

    void reach_notification_service_set_sound(reach_notification_service *service,
                                              reach_config_notification_sound sound,
                                              const uint16_t *custom_path);
    int32_t reach_notification_service_take(reach_notification_service *service,
                                            reach_notification_batch *out_batch);
    void reach_notification_service_resolve_identity(reach_notification_service *service,
                                                     const uint16_t *aumid,
                                                     reach_application_identity *out_identity);

    int32_t reach_notification_service_copy_list(reach_notification_service *service,
                                                 reach_notification_list *out,
                                                 uint64_t *inout_generation);
    void reach_notification_service_set_list_open(reach_notification_service *service,
                                                  int32_t open);
    void reach_notification_service_mark_missed(reach_notification_service *service,
                                                const reach_notification_record *record);
    int32_t reach_notification_service_has_missed(reach_notification_service *service);
    void reach_notification_service_remove(reach_notification_service *service, const uint32_t *ids,
                                           uint32_t count);
    void reach_notification_service_clear(reach_notification_service *service);

#ifdef __cplusplus
}
#endif
#endif
