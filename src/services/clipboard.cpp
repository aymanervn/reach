#include "reach/services/clipboard.h"

#include <new>
#include <thread>

struct reach_clipboard_service
{
    reach_clipboard_port port = {};
    void (*changed)(void *user) = nullptr;
    void *changed_user = nullptr;
    int32_t started = 0;
    int32_t change_pending = 0;
};

static void reach_clipboard_service_on_changed(void *user)
{
    auto *service = static_cast<reach_clipboard_service *>(user);
    service->change_pending = 1;
    if (service->changed != nullptr)
    {
        service->changed(service->changed_user);
    }
}

static void reach_clipboard_service_save_ready(void *user, reach_clipboard_save_request *request)
{
    const auto *service = static_cast<const reach_clipboard_service *>(user);
    try
    {
        std::thread(service->port.ops.write_save_on_worker, request).detach();
    }
    catch (...)
    {
        service->port.ops.discard_save(request);
    }
}

reach_result reach_clipboard_service_create(reach_clipboard_port port, void (*changed)(void *user),
                                            void *user, reach_clipboard_service **out_service)
{
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    if (port.provider == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    auto *service = new (std::nothrow) reach_clipboard_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->changed = changed;
    service->changed_user = user;
    *out_service = service;
    return REACH_OK;
}

void reach_clipboard_service_destroy(reach_clipboard_service *service)
{
    reach_clipboard_service_stop(service);
    delete service;
}

reach_result reach_clipboard_service_start(reach_clipboard_service *service)
{
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->started)
    {
        return REACH_OK;
    }
    service->change_pending = 1;
    reach_result result = service->port.ops.start != nullptr
                              ? service->port.ops.start(service->port.provider,
                                                        reach_clipboard_service_on_changed, service)
                              : REACH_OK;
    service->started = result == REACH_OK;
    return result;
}

void reach_clipboard_service_stop(reach_clipboard_service *service)
{
    if (service == nullptr || !service->started)
    {
        return;
    }
    if (service->port.ops.stop != nullptr)
    {
        (void)service->port.ops.stop(service->port.provider);
    }
    service->started = 0;
}

int32_t reach_clipboard_service_take_changed(reach_clipboard_service *service)
{
    if (service == nullptr)
    {
        return 0;
    }
    const int32_t pending = service->change_pending;
    service->change_pending = 0;
    return pending;
}

reach_result reach_clipboard_service_capture_current(reach_clipboard_service *service,
                                                     reach_clipboard_item *out_item)
{
    return service != nullptr && service->port.ops.capture_current != nullptr
               ? service->port.ops.capture_current(service->port.provider, out_item)
               : REACH_ERROR;
}

reach_result reach_clipboard_service_restore(reach_clipboard_service *service, uint64_t item_id)
{
    return service != nullptr && service->port.ops.restore != nullptr
               ? service->port.ops.restore(service->port.provider, item_id)
               : REACH_ERROR;
}

void reach_clipboard_service_release(reach_clipboard_service *service, uint64_t item_id)
{
    if (service != nullptr && service->port.ops.release != nullptr)
    {
        service->port.ops.release(service->port.provider, item_id);
    }
}

reach_result reach_clipboard_service_save(reach_clipboard_service *service, uint64_t item_id)
{
    return service != nullptr && service->port.ops.save_item != nullptr
               ? service->port.ops.save_item(service->port.provider, item_id,
                                             reach_clipboard_service_save_ready, service)
               : REACH_ERROR;
}

reach_result reach_clipboard_service_set_image(reach_clipboard_service *service,
                                               const reach_image_view *image)
{
    return service != nullptr && service->port.ops.set_image != nullptr
               ? service->port.ops.set_image(service->port.provider, image)
               : REACH_ERROR;
}
