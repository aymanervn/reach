#ifndef REACH_SERVICES_CLIPBOARD_H
#define REACH_SERVICES_CLIPBOARD_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/clipboard.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_clipboard_service reach_clipboard_service;

    reach_result reach_clipboard_service_create(reach_clipboard_port port,
                                                void (*changed)(void *user), void *user,
                                                reach_clipboard_service **out_service);
    void reach_clipboard_service_destroy(reach_clipboard_service *service);

    reach_result reach_clipboard_service_start(reach_clipboard_service *service);
    void reach_clipboard_service_stop(reach_clipboard_service *service);

    int32_t reach_clipboard_service_take_changed(reach_clipboard_service *service);
    reach_result reach_clipboard_service_capture_current(reach_clipboard_service *service,
                                                         reach_clipboard_item *out_item);
    reach_result reach_clipboard_service_restore(reach_clipboard_service *service,
                                                 uint64_t item_id);
    void reach_clipboard_service_release(reach_clipboard_service *service, uint64_t item_id);
    reach_result reach_clipboard_service_save(reach_clipboard_service *service, uint64_t item_id);
    reach_result reach_clipboard_service_set_image(reach_clipboard_service *service,
                                                   const reach_image_view *image);
    reach_result reach_clipboard_service_read_text(reach_clipboard_service *service,
                                                   uint16_t *out_text, size_t capacity);
    int32_t reach_clipboard_service_has_files(reach_clipboard_service *service);

#ifdef __cplusplus
}
#endif

#endif
