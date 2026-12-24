#ifndef REACH_SERVICES_SCREEN_CAPTURE_H
#define REACH_SERVICES_SCREEN_CAPTURE_H

#include <stdint.h>

#include "reach/ports/screen_capture.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_screen_capture_service reach_screen_capture_service;

    reach_result reach_screen_capture_service_create(reach_screen_capture_port port,
                                                     reach_screen_capture_service **out_service);
    void reach_screen_capture_service_destroy(reach_screen_capture_service *service);
    reach_result reach_screen_capture_service_capture(reach_screen_capture_service *service,
                                                      reach_rect_f32 screen_bounds,
                                                      reach_screen_image *out_image);
    void reach_screen_capture_service_release(reach_screen_capture_service *service,
                                              uint64_t image_id);

#ifdef __cplusplus
}
#endif

#endif
