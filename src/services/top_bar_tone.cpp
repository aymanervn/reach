#include "reach/services/top_bar_tone.h"

#include <atomic>
#include <mutex>
#include <new>

struct reach_top_bar_tone_service
{
    reach_wallpaper_luminance_port port;
    reach_top_bar_tone_notify_any_thread notify;
    void *notify_user;
    mutable std::mutex mutex;
    reach_config_top_bar_style style;
    reach_config_top_bar_transparent_text transparent_text;
    reach_top_bar_tone measured_tone;
    float measured_luminance;
    int32_t has_luminance;
    int32_t measure_enabled;
    reach_wallpaper_strip strip_bounds;
};

static reach_top_bar_tone
reach_top_bar_tone_resolve_locked(const reach_top_bar_tone_service *service)
{
    if (service->transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT)
    {
        return REACH_TOP_BAR_TONE_LIGHT_TEXT;
    }
    if (service->transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK)
    {
        return REACH_TOP_BAR_TONE_DARK_TEXT;
    }
    return service->measured_tone;
}

static void reach_top_bar_tone_on_luminance(void *user, float luminance)
{
    reach_top_bar_tone_service *service = static_cast<reach_top_bar_tone_service *>(user);
    if (service == nullptr)
    {
        return;
    }
    int32_t changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->measured_luminance = luminance;
        service->has_luminance = 1;
        reach_top_bar_tone previous = reach_top_bar_tone_resolve_locked(service);
        service->measured_tone =
            reach_wallpaper_tone_from_luminance(luminance, service->measured_tone);
        reach_top_bar_tone next = reach_top_bar_tone_resolve_locked(service);
        changed = previous != next;
    }
    if (changed && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

reach_result
reach_top_bar_tone_service_create(reach_wallpaper_luminance_port port,
                                  reach_top_bar_tone_notify_any_thread notify_any_thread,
                                  void *notify_user, reach_top_bar_tone_service **out_service)
{
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_top_bar_tone_service *service = new (std::nothrow) reach_top_bar_tone_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    service->style = REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT;
    service->transparent_text = REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO;
    service->measured_tone = REACH_TOP_BAR_TONE_UNSET;
    service->measured_luminance = 0.0f;
    service->has_luminance = 0;
    service->measure_enabled = 0;
    service->strip_bounds = {};
    if (service->port.ops.set_callback != nullptr)
    {
        service->port.ops.set_callback(service->port.impl, reach_top_bar_tone_on_luminance,
                                       service);
    }
    *out_service = service;
    return REACH_OK;
}

void reach_top_bar_tone_service_destroy(reach_top_bar_tone_service *service)
{
    if (service == nullptr)
    {
        return;
    }
    if (service->port.ops.set_callback != nullptr)
    {
        service->port.ops.set_callback(service->port.impl, nullptr, nullptr);
    }
    if (service->port.ops.destroy != nullptr)
    {
        service->port.ops.destroy(service->port.impl);
    }
    delete service;
}

void reach_top_bar_tone_service_set_config(reach_top_bar_tone_service *service,
                                           reach_config_top_bar_style style,
                                           reach_config_top_bar_transparent_text transparent_text)
{
    if (service == nullptr)
    {
        return;
    }
    int32_t enabled = 0;
    int32_t enabled_changed = 0;
    int32_t tone_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_top_bar_tone previous = reach_top_bar_tone_resolve_locked(service);
        service->style = style;
        service->transparent_text = transparent_text;
        enabled = style == REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT &&
                  transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO;
        enabled_changed = service->measure_enabled != enabled;
        service->measure_enabled = enabled;
        reach_top_bar_tone next = reach_top_bar_tone_resolve_locked(service);
        tone_changed = previous != next;
    }
    if (service->port.ops.set_enabled != nullptr)
    {
        service->port.ops.set_enabled(service->port.impl, enabled);
    }
    if (enabled && enabled_changed && service->port.ops.request_measure != nullptr)
    {
        service->port.ops.request_measure(service->port.impl, 0);
    }
    if (tone_changed && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

void reach_top_bar_tone_service_set_strip(reach_top_bar_tone_service *service,
                                          reach_wallpaper_strip strip_bounds)
{
    if (service == nullptr)
    {
        return;
    }
    int32_t changed = 0;
    int32_t enabled = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        changed = service->strip_bounds.left != strip_bounds.left ||
                  service->strip_bounds.top != strip_bounds.top ||
                  service->strip_bounds.right != strip_bounds.right ||
                  service->strip_bounds.bottom != strip_bounds.bottom;
        service->strip_bounds = strip_bounds;
        enabled = service->measure_enabled;
    }
    if (changed && service->port.ops.set_strip != nullptr)
    {
        service->port.ops.set_strip(service->port.impl, strip_bounds);
        if (enabled && service->port.ops.request_measure != nullptr)
        {
            service->port.ops.request_measure(service->port.impl, 0);
        }
    }
}

void reach_top_bar_tone_service_request_measure(reach_top_bar_tone_service *service)
{
    if (service == nullptr)
    {
        return;
    }
    int32_t enabled = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        enabled = service->measure_enabled;
    }
    if (enabled && service->port.ops.request_measure != nullptr)
    {
        service->port.ops.request_measure(service->port.impl, 0);
    }
}

reach_top_bar_tone reach_top_bar_tone_service_tone(const reach_top_bar_tone_service *service)
{
    if (service == nullptr)
    {
        return REACH_TOP_BAR_TONE_UNSET;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return reach_top_bar_tone_resolve_locked(service);
}

float reach_top_bar_tone_service_luminance(const reach_top_bar_tone_service *service)
{
    if (service == nullptr)
    {
        return 0.0f;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return service->measured_luminance;
}
