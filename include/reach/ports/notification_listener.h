#ifndef REACH_PORTS_NOTIFICATION_LISTENER_H
#define REACH_PORTS_NOTIFICATION_LISTENER_H

#include "reach/core/notification.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_notification_listener_callbacks
    {
        void *user;
        void (*changed_any_thread)(void *user, const reach_notification_change *change);
        void (*list_read_any_thread)(void *user, const reach_notification_list_read *read);
        void (*remove_finished_any_thread)(void *user, const uint32_t *ids,
                                           const reach_result *results, uint32_t count);
        void (*clear_finished_any_thread)(void *user, reach_result result);
        void (*setting_changed_any_thread)(void *user, int32_t enabled);
    } reach_notification_listener_callbacks;

    typedef struct reach_notification_listener_port
    {
        void *userdata;

        reach_result (*start)(void *userdata,
                              const reach_notification_listener_callbacks *callbacks);

        reach_result (*request_list)(void *userdata);

        reach_result (*request_remove)(void *userdata, const uint32_t *ids, uint32_t count);

        reach_result (*request_clear)(void *userdata);

        void (*stop)(void *userdata);

        void (*destroy)(void *userdata);
    } reach_notification_listener_port;

#ifdef __cplusplus
}
#endif
#endif
