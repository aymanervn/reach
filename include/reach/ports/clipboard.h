#ifndef REACH_PORTS_CLIPBOARD_H
#define REACH_PORTS_CLIPBOARD_H

#include "reach/core/clipboard.h"
#include "reach/core/image.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_clipboard_provider reach_clipboard_provider;
    typedef struct reach_clipboard_save_request reach_clipboard_save_request;
    typedef void (*reach_clipboard_changed_callback)(void *user);
    typedef void (*reach_clipboard_save_ready_callback)(void *user,
                                                        reach_clipboard_save_request *request);

    typedef struct reach_clipboard_provider_ops
    {
        reach_result (*start)(reach_clipboard_provider *provider,
                              reach_clipboard_changed_callback callback, void *user);
        reach_result (*stop)(reach_clipboard_provider *provider);
        reach_result (*capture_current)(reach_clipboard_provider *provider,
                                        reach_clipboard_item *out_item);
        reach_result (*restore)(reach_clipboard_provider *provider, uint64_t item_id);
        void (*release)(reach_clipboard_provider *provider, uint64_t item_id);
        void (*destroy)(reach_clipboard_provider *provider);
        reach_result (*set_image)(reach_clipboard_provider *provider,
                                  const reach_image_view *image);
        reach_result (*save_item)(reach_clipboard_provider *provider, uint64_t item_id,
                                  reach_clipboard_save_ready_callback ready, void *user);
        void (*write_save_on_worker)(reach_clipboard_save_request *request);
        void (*destroy_save_any_thread)(reach_clipboard_save_request *request);
        reach_result (*read_text)(reach_clipboard_provider *provider, uint16_t *out_text,
                                  size_t capacity);
        int32_t (*has_files)(reach_clipboard_provider *provider);
    } reach_clipboard_provider_ops;

    typedef struct reach_clipboard_port
    {
        reach_clipboard_provider *provider;
        reach_clipboard_provider_ops ops;
    } reach_clipboard_port;

#ifdef __cplusplus
}
#endif

#endif
