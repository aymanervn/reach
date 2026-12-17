#include "reach/services/wallpaper_tone.h"

#include <mutex>
#include <new>

struct reach_wallpaper_tone_service
{
    reach_wallpaper_luminance_port port;
    reach_wallpaper_tone_notify_any_thread notify;
    void *notify_user;
    mutable std::mutex mutex;
    reach_wallpaper_tone_mode mode;
    reach_wallpaper_tone measured_tone;
    float measured_luminance;
    int32_t has_luminance;
    uint32_t suspend_mask;
    int32_t measure_enabled;
    reach_wallpaper_strip strip_bounds;
};

static reach_wallpaper_tone
reach_wallpaper_tone_resolve_locked(const reach_wallpaper_tone_service *service)
{
    if (service->mode == REACH_WALLPAPER_TONE_MODE_LIGHT_TEXT)
    {
        return REACH_WALLPAPER_TONE_LIGHT_TEXT;
    }
    if (service->mode == REACH_WALLPAPER_TONE_MODE_DARK_TEXT)
    {
        return REACH_WALLPAPER_TONE_DARK_TEXT;
    }
    if (service->mode == REACH_WALLPAPER_TONE_MODE_AUTO)
    {
        return service->measured_tone;
    }
    return REACH_WALLPAPER_TONE_UNSET;
}

static void reach_wallpaper_tone_on_luminance(void *user, float luminance)
{
    reach_wallpaper_tone_service *service = static_cast<reach_wallpaper_tone_service *>(user);
    if (service == nullptr)
    {
        return;
    }
    int32_t changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->measured_luminance = luminance;
        service->has_luminance = 1;
        reach_wallpaper_tone previous = reach_wallpaper_tone_resolve_locked(service);
        service->measured_tone =
            reach_wallpaper_tone_from_luminance(luminance, service->measured_tone);
        reach_wallpaper_tone next = reach_wallpaper_tone_resolve_locked(service);
        changed = previous != next;
    }
    if (changed && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

reach_result
reach_wallpaper_tone_service_create(reach_wallpaper_luminance_port port,
                                    reach_wallpaper_tone_notify_any_thread notify_any_thread,
                                    void *notify_user, reach_wallpaper_tone_service **out_service)
{
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_wallpaper_tone_service *service = new (std::nothrow) reach_wallpaper_tone_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    service->mode = REACH_WALLPAPER_TONE_MODE_DISABLED;
    service->measured_tone = REACH_WALLPAPER_TONE_UNSET;
    service->measured_luminance = 0.0f;
    service->has_luminance = 0;
    service->suspend_mask = 0;
    service->measure_enabled = 0;
    service->strip_bounds = {};
    if (service->port.ops.set_callback != nullptr)
    {
        service->port.ops.set_callback(service->port.impl, reach_wallpaper_tone_on_luminance,
                                       service);
    }
    *out_service = service;
    return REACH_OK;
}

void reach_wallpaper_tone_service_destroy(reach_wallpaper_tone_service *service)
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

void reach_wallpaper_tone_service_set_mode(reach_wallpaper_tone_service *service,
                                           reach_wallpaper_tone_mode mode)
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
        reach_wallpaper_tone previous = reach_wallpaper_tone_resolve_locked(service);
        service->mode = mode;
        enabled = mode == REACH_WALLPAPER_TONE_MODE_AUTO && service->suspend_mask == 0 ? 1 : 0;
        enabled_changed = service->measure_enabled != enabled;
        service->measure_enabled = enabled;
        reach_wallpaper_tone next = reach_wallpaper_tone_resolve_locked(service);
        tone_changed = previous != next;
    }
    if (enabled_changed && service->port.ops.set_enabled != nullptr)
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

void reach_wallpaper_tone_service_set_suspended(reach_wallpaper_tone_service *service,
                                                uint32_t reason_mask, int32_t suspended)
{
    if (service == nullptr || reason_mask == 0)
    {
        return;
    }
    int32_t enabled = 0;
    int32_t enabled_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (suspended)
        {
            service->suspend_mask |= reason_mask;
        }
        else
        {
            service->suspend_mask &= ~reason_mask;
        }
        enabled =
            service->mode == REACH_WALLPAPER_TONE_MODE_AUTO && service->suspend_mask == 0 ? 1 : 0;
        enabled_changed = service->measure_enabled != enabled;
        service->measure_enabled = enabled;
    }
    if (enabled_changed && service->port.ops.set_enabled != nullptr)
    {
        service->port.ops.set_enabled(service->port.impl, enabled);
    }
    if (enabled && enabled_changed && service->port.ops.request_measure != nullptr)
    {
        service->port.ops.request_measure(service->port.impl, 0);
    }
}

void reach_wallpaper_tone_service_set_strip(reach_wallpaper_tone_service *service,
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

void reach_wallpaper_tone_service_request_measure(reach_wallpaper_tone_service *service)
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

void reach_wallpaper_tone_service_notify_wallpaper_frame(reach_wallpaper_tone_service *service,
                                                         reach_rect_i32 monitor_bounds,
                                                         uint32_t width, uint32_t height,
                                                         const uint8_t *pixels, int32_t hdr)
{
    if (service == nullptr || service->port.ops.on_wallpaper_frame == nullptr)
    {
        return;
    }
    service->port.ops.on_wallpaper_frame(service->port.impl, monitor_bounds, width, height, pixels,
                                         hdr);
}

reach_wallpaper_tone reach_wallpaper_tone_service_tone(const reach_wallpaper_tone_service *service)
{
    if (service == nullptr)
    {
        return REACH_WALLPAPER_TONE_UNSET;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return reach_wallpaper_tone_resolve_locked(service);
}

float reach_wallpaper_tone_service_luminance(const reach_wallpaper_tone_service *service)
{
    if (service == nullptr)
    {
        return 0.0f;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return service->measured_luminance;
}
