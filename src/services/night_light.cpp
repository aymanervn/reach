#include "reach/services/night_light.h"

#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

struct reach_night_light_service
{
    reach_display_tint_port port;
    void (*notify)(void *user);
    void *notify_user;

    std::thread thread;
    std::mutex mutex;
    std::condition_variable changed;
    int32_t kelvin = REACH_NIGHT_LIGHT_OFF;
    int32_t available = 1;
    bool configured = false;
    bool pending = false;
    bool published = false;
    bool stopping = false;
};

static void reach_night_light_service_main(reach_night_light_service *service)
{
    bool tinted = true;
    std::unique_lock<std::mutex> lock(service->mutex);
    for (;;)
    {
        service->changed.wait(lock, [service] { return service->pending || service->stopping; });
        if (service->stopping)
        {
            break;
        }
        service->pending = false;
        const int32_t kelvin = service->kelvin;
        if (kelvin == REACH_NIGHT_LIGHT_OFF && !tinted)
        {
            continue;
        }

        lock.unlock();
        const reach_result result = kelvin == REACH_NIGHT_LIGHT_OFF
                                        ? service->port.clear()
                                        : service->port.set_temperature(kelvin);
        lock.lock();

        tinted = kelvin != REACH_NIGHT_LIGHT_OFF || result != REACH_OK;
        const int32_t available = result == REACH_OK ? 1 : 0;
        if (kelvin == REACH_NIGHT_LIGHT_OFF || service->available == available)
        {
            continue;
        }
        service->available = available;
        service->published = true;
        lock.unlock();
        if (service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
        lock.lock();
    }
    lock.unlock();
    if (tinted)
    {
        (void)service->port.clear();
    }
}

static reach_result reach_night_light_service_ensure_worker(reach_night_light_service *service)
{
    if (service->thread.joinable())
    {
        return REACH_OK;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stopping = false;
    }
    try
    {
        service->thread = std::thread(reach_night_light_service_main, service);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

reach_result reach_night_light_service_create(reach_display_tint_port port,
                                              void (*notify_any_thread)(void *user),
                                              void *notify_user,
                                              reach_night_light_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    if (port.set_temperature == nullptr || port.clear == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_night_light_service *service = new (std::nothrow) reach_night_light_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    *out_service = service;
    return REACH_OK;
}

void reach_night_light_service_stop(reach_night_light_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->thread.joinable())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stopping = true;
    }
    service->changed.notify_one();
    service->thread.join();
}

void reach_night_light_service_destroy(reach_night_light_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_night_light_service_stop(service);
    delete service;
}

void reach_night_light_service_set_temperature(reach_night_light_service *service, int32_t kelvin)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->configured && service->kelvin == kelvin)
        {
            return;
        }
        service->configured = true;
        service->kelvin = kelvin;
        service->pending = true;
    }
    if (reach_night_light_service_ensure_worker(service) == REACH_OK)
    {
        service->changed.notify_one();
    }
}

void reach_night_light_service_reapply(reach_night_light_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    bool should_start = false;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->configured)
        {
            return;
        }
        service->pending = true;
        should_start = true;
    }
    if (should_start && reach_night_light_service_ensure_worker(service) == REACH_OK)
    {
        service->changed.notify_one();
    }
}

int32_t reach_night_light_service_take(reach_night_light_service *service, int32_t *out_available)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_available == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (!service->published)
    {
        return 0;
    }
    service->published = false;
    *out_available = service->available;
    return 1;
}
