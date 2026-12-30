#include "reach/services/tray.h"

#include "reach/ports/port_contract.h"

#include <new>
#include <vector>

struct reach_tray_service
{
    reach_tray_provider_port provider;
    int32_t has_provider;
    std::vector<reach_tray_item> items;
};

reach_result reach_tray_service_create(reach_tray_provider_port provider,
                                       reach_tray_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_tray_service *service = new (std::nothrow) reach_tray_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->provider = provider;
    service->has_provider = REACH_PORT_PRESENT(service->provider);
    *out_service = service;
    return REACH_OK;
}

void reach_tray_service_destroy(reach_tray_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->has_provider)
    {
        service->provider.ops.destroy(service->provider.provider);
    }
    delete service;
}

reach_result reach_tray_service_refresh(reach_tray_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_provider)
    {
        return REACH_OK;
    }
    reach_result result = service->provider.ops.refresh(service->provider.provider);
    if (result != REACH_OK)
    {
        return result;
    }
    size_t count = service->provider.ops.item_count(service->provider.provider);
    try
    {
        service->items.resize(count);
        if (count <= service->items.capacity() / 4)
        {
            service->items.shrink_to_fit();
        }
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    for (size_t index = 0; index < count; ++index)
    {
        if (service->provider.ops.item_at(service->provider.provider, index,
                                          &service->items[index]) != REACH_OK)
        {
            service->items[index] = {};
        }
    }
    return REACH_OK;
}

int32_t reach_tray_service_needs_refresh(const reach_tray_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_provider
               ? service->provider.ops.needs_refresh(service->provider.provider)
               : 0;
}

size_t reach_tray_service_item_count(const reach_tray_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->items.size() : 0;
}

const reach_tray_item *reach_tray_service_item_at(const reach_tray_service *service, size_t index)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && index < service->items.size() ? &service->items[index] : nullptr;
}

reach_result reach_tray_service_activate(reach_tray_service *service, uint32_t item_id,
                                         reach_tray_action action)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_provider
               ? service->provider.ops.activate(service->provider.provider, item_id, action)
               : REACH_OK;
}

int32_t reach_tray_service_take_retired_icon(reach_tray_service *service, uint64_t *out_icon_id)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_provider
               ? service->provider.ops.take_retired_icon(service->provider.provider, out_icon_id)
               : 0;
}

void reach_tray_service_release_retired_icon(reach_tray_service *service, uint64_t icon_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_provider)
    {
        service->provider.ops.release_retired_icon(service->provider.provider, icon_id);
    }
}

void reach_tray_service_set_changed_callback(reach_tray_service *service,
                                             reach_tray_changed_callback callback, void *user)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_provider)
    {
        service->provider.ops.set_changed_callback(service->provider.provider, callback, user);
    }
}
