#include "reach/services/screen_capture.h"

#include "reach/ports/port_contract.h"

#include <new>

struct reach_screen_capture_service
{
    reach_screen_capture_port port = {};
    int32_t has_port = 0;
};

reach_result reach_screen_capture_service_create(reach_screen_capture_port port,
                                                 reach_screen_capture_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = new (std::nothrow) reach_screen_capture_service{port, REACH_PORT_PRESENT(port)};
    return *out_service != nullptr ? REACH_OK : REACH_ERROR;
}

void reach_screen_capture_service_destroy(reach_screen_capture_service *service)
{
    REACH_ASSERT_UI_THREAD();
    delete service;
}

reach_result reach_screen_capture_service_capture(reach_screen_capture_service *service,
                                                  reach_rect_f32 screen_bounds,
                                                  reach_screen_image *out_image)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_port
               ? service->port.ops.capture(service->port.capture, screen_bounds, out_image)
               : REACH_ERROR;
}

void reach_screen_capture_service_release(reach_screen_capture_service *service, uint64_t image_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_port)
    {
        service->port.ops.release(service->port.capture, image_id);
    }
}
