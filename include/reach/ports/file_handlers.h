#ifndef REACH_PORTS_FILE_HANDLERS_H
#define REACH_PORTS_FILE_HANDLERS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_FILE_HANDLER_CAPACITY 64
#define REACH_FILE_HANDLER_NAME_CAPACITY 128
#define REACH_FILE_HANDLER_PATH_CAPACITY 260

    typedef struct reach_file_handler_provider reach_file_handler_provider;

    typedef struct reach_file_handler
    {
        uint16_t name[REACH_FILE_HANDLER_NAME_CAPACITY];
        uint16_t icon_ref[REACH_FILE_HANDLER_PATH_CAPACITY];
        int32_t recommended;
    } reach_file_handler;

    typedef struct reach_file_open_request
    {
        uint64_t id;
        uint16_t file_name[REACH_FILE_HANDLER_PATH_CAPACITY];
        int32_t previous_open_failed;
        size_t handler_count;
        reach_file_handler handlers[REACH_FILE_HANDLER_CAPACITY];
    } reach_file_open_request;

    typedef struct reach_file_handlers_ops
    {
        reach_result (*start)(reach_file_handler_provider *provider,
                              void (*request_ready_on_ui_thread)(void *user), void *user);
        void (*stop)(reach_file_handler_provider *provider);
        int32_t (*take_request)(reach_file_handler_provider *provider,
                                reach_file_open_request *out_request);
        reach_result (*open)(reach_file_handler_provider *provider, uint64_t request_id,
                             size_t handler_index);
        reach_result (*choose_program)(reach_file_handler_provider *provider, uint64_t request_id);
        reach_result (*show_system_chooser)(reach_file_handler_provider *provider,
                                            uint64_t request_id);
        void (*destroy)(reach_file_handler_provider *provider);
    } reach_file_handlers_ops;

    typedef struct reach_file_handlers_port
    {
        reach_file_handler_provider *provider;
        reach_file_handlers_ops ops;
    } reach_file_handlers_port;

#ifdef __cplusplus
}
#endif

#endif
