#include "reach/services/clipboard.h"

#include "reach/support/lazy_worker.h"

#include <deque>
#include <mutex>
#include <new>

struct reach_clipboard_service
{
    reach_clipboard_port port = {};
    void (*changed)(void *user) = nullptr;
    void *changed_user = nullptr;
    int32_t started = 0;
    int32_t change_pending = 0;
    reach_lazy_worker *save_worker = nullptr;
    std::mutex save_mutex;
    std::deque<reach_clipboard_save_request *> pending_saves;
    int32_t save_stopping = 0;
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

static void reach_clipboard_service_run_saves_on_worker(void *user)
{
    auto *service = static_cast<reach_clipboard_service *>(user);
    if (service == nullptr)
    {
        return;
    }
    for (;;)
    {
        reach_clipboard_save_request *request = nullptr;
        {
            std::lock_guard<std::mutex> lock(service->save_mutex);
            if (service->save_stopping || service->pending_saves.empty())
            {
                break;
            }
            request = service->pending_saves.front();
            service->pending_saves.pop_front();
        }
        if (service->port.ops.write_save_on_worker != nullptr)
        {
            service->port.ops.write_save_on_worker(request);
        }
        if (service->port.ops.destroy_save_any_thread != nullptr)
        {
            service->port.ops.destroy_save_any_thread(request);
        }
    }
}

static void reach_clipboard_service_save_ready(void *user, reach_clipboard_save_request *request)
{
    auto *service = static_cast<reach_clipboard_service *>(user);
    if (service == nullptr || request == nullptr)
    {
        return;
    }
    int32_t queued = 0;
    {
        std::lock_guard<std::mutex> lock(service->save_mutex);
        if (!service->save_stopping && service->save_worker != nullptr)
        {
            try
            {
                service->pending_saves.push_back(request);
                queued = 1;
            }
            catch (...)
            {
                queued = 0;
            }
        }
    }
    if (!queued || reach_lazy_worker_wake_any_thread(service->save_worker) != REACH_OK)
    {
        if (queued)
        {
            std::lock_guard<std::mutex> lock(service->save_mutex);
            if (!service->pending_saves.empty() && service->pending_saves.back() == request)
            {
                service->pending_saves.pop_back();
            }
        }
        if (service->port.ops.destroy_save_any_thread != nullptr)
        {
            service->port.ops.destroy_save_any_thread(request);
        }
    }
}

reach_result reach_clipboard_service_create(reach_clipboard_port port, void (*changed)(void *user),
                                            void *user, reach_clipboard_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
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
    reach_lazy_worker_ops worker_ops = {};
    worker_ops.run_on_worker = reach_clipboard_service_run_saves_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->save_worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

void reach_clipboard_service_destroy(reach_clipboard_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_clipboard_service_stop(service);
    reach_lazy_worker_destroy(service->save_worker);
    service->save_worker = nullptr;
    delete service;
}

reach_result reach_clipboard_service_start(reach_clipboard_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->started)
    {
        return REACH_OK;
    }
    {
        std::lock_guard<std::mutex> lock(service->save_mutex);
        service->save_stopping = 0;
    }
    reach_lazy_worker_allow_start(service->save_worker);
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
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->started && service->port.ops.stop != nullptr)
    {
        (void)service->port.ops.stop(service->port.provider);
    }
    service->started = 0;
    std::deque<reach_clipboard_save_request *> leftover;
    {
        std::lock_guard<std::mutex> lock(service->save_mutex);
        service->save_stopping = 1;
        leftover.swap(service->pending_saves);
    }
    reach_lazy_worker_stop(service->save_worker);
    for (reach_clipboard_save_request *request : leftover)
    {
        if (service->port.ops.destroy_save_any_thread != nullptr)
        {
            service->port.ops.destroy_save_any_thread(request);
        }
    }
}

int32_t reach_clipboard_service_take_changed(reach_clipboard_service *service)
{
    REACH_ASSERT_UI_THREAD();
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
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->port.ops.capture_current != nullptr
               ? service->port.ops.capture_current(service->port.provider, out_item)
               : REACH_ERROR;
}

reach_result reach_clipboard_service_restore(reach_clipboard_service *service, uint64_t item_id)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->port.ops.restore != nullptr
               ? service->port.ops.restore(service->port.provider, item_id)
               : REACH_ERROR;
}

void reach_clipboard_service_release(reach_clipboard_service *service, uint64_t item_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->port.ops.release != nullptr)
    {
        service->port.ops.release(service->port.provider, item_id);
    }
}

reach_result reach_clipboard_service_save(reach_clipboard_service *service, uint64_t item_id)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->port.ops.save_item != nullptr
               ? service->port.ops.save_item(service->port.provider, item_id,
                                             reach_clipboard_service_save_ready, service)
               : REACH_ERROR;
}

reach_result reach_clipboard_service_set_image(reach_clipboard_service *service,
                                               const reach_image_view *image)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->port.ops.set_image != nullptr
               ? service->port.ops.set_image(service->port.provider, image)
               : REACH_ERROR;
}
