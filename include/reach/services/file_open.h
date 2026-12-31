#ifndef REACH_SERVICES_FILE_OPEN_H
#define REACH_SERVICES_FILE_OPEN_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/file_handlers.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_file_open_service reach_file_open_service;

    typedef struct reach_file_open_snapshot
    {
        uint64_t generation;
        int32_t previous_open_failed;
        uint16_t file_name[REACH_FILE_HANDLER_PATH_CAPACITY];
        size_t handler_count;
        reach_file_handler handlers[REACH_FILE_HANDLER_CAPACITY];
    } reach_file_open_snapshot;

    reach_result reach_file_open_service_create(reach_file_handlers_port file_handlers,
                                                void (*notify_any_thread)(void *user),
                                                void *notify_user,
                                                reach_file_open_service **out_service);
    void reach_file_open_service_destroy(reach_file_open_service *service);
    reach_result reach_file_open_service_start(reach_file_open_service *service);
    void reach_file_open_service_stop(reach_file_open_service *service);

    void reach_file_open_service_snapshot(const reach_file_open_service *service,
                                          reach_file_open_snapshot *out_snapshot);

    void reach_file_open_service_request(reach_file_open_service *service, const uint16_t *path);
    int32_t reach_file_open_service_try_open(reach_file_open_service *service, uint64_t generation,
                                             size_t handler);
    int32_t reach_file_open_service_try_choose_program(reach_file_open_service *service,
                                                       uint64_t generation);
    void reach_file_open_service_decline(reach_file_open_service *service);

#ifdef __cplusplus
}
#endif

#endif
