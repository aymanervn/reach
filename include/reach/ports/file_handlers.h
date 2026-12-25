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
#define REACH_FILE_HANDLER_LIST_CAPACITY 256
#define REACH_FILE_HANDLER_NAME_CAPACITY 128
#define REACH_FILE_HANDLER_PATH_CAPACITY 260

    typedef struct reach_file_handler_provider reach_file_handler_provider;

    typedef struct reach_file_handler
    {
        uint64_t id;
        uint16_t name[REACH_FILE_HANDLER_NAME_CAPACITY];
        uint16_t icon_ref[REACH_FILE_HANDLER_PATH_CAPACITY];
        int32_t recommended;
    } reach_file_handler;

    typedef struct reach_file_handler_list
    {
        size_t count;
        reach_file_handler handlers[REACH_FILE_HANDLER_LIST_CAPACITY];
    } reach_file_handler_list;

    typedef enum reach_file_open_outcome
    {
        REACH_FILE_OPEN_OPENED = 0,
        REACH_FILE_OPEN_CANCELLED = 1,
        REACH_FILE_OPEN_FAILED = 2
    } reach_file_open_outcome;

    typedef void (*reach_file_open_request_callback_any_thread)(void *user, const uint16_t *target,
                                                                int32_t is_file_path);

    typedef struct reach_file_handlers_ops
    {
        reach_result (*start_watching)(reach_file_handler_provider *provider,
                                       reach_file_open_request_callback_any_thread callback,
                                       void *user);
        void (*stop_watching)(reach_file_handler_provider *provider);
        reach_result (*list_handlers)(reach_file_handler_provider *provider, const uint16_t *path,
                                      reach_file_handler_list *out_list);
        reach_file_open_outcome (*open_with_handler)(reach_file_handler_provider *provider,
                                                     const uint16_t *path, uint64_t handler_id);
        int32_t (*pick_program)(reach_file_handler_provider *provider, uint16_t *out_program,
                                size_t capacity);
        reach_file_open_outcome (*open_with_program)(reach_file_handler_provider *provider,
                                                     const uint16_t *path, const uint16_t *program);
        reach_result (*show_system_chooser)(reach_file_handler_provider *provider,
                                            const uint16_t *target);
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
