#include "reach/services/item_drag.h"

#include "reach/ports/port_contract.h"
#include "reach/support/lazy_worker.h"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

struct reach_item_drag_received
{
    reach_item_drop drop;
    std::vector<reach_desktop_item> items;
};

struct reach_item_drag_service
{
    reach_item_drag_port port;
    int32_t has_port = 0;
    void (*notify)(void *user);
    void *notify_user;
    reach_lazy_worker *worker = nullptr;
    reach_lazy_worker *saver = nullptr;
    std::vector<reach_item_drag_received> received;
    reach_item_drag_received taken = {};
    int32_t accepting = 0;
    int32_t refusing = 0;

    std::mutex mutex;
    std::vector<reach_desktop_item> dragged;
    std::vector<reach_item_drag_received> saved;
};

static int32_t reach_item_drag_service_saved_on_worker(void *user, const reach_item_drop *drop)
{
    auto *service = static_cast<reach_item_drag_service *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->saved.push_back({*drop, {drop->items, drop->items + drop->count}});
    }
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
    return 1;
}

static void reach_item_drag_service_run_on_worker(void *user)
{
    auto *service = static_cast<reach_item_drag_service *>(user);
    std::vector<reach_desktop_item> items;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        items.swap(service->dragged);
    }
    if (!items.empty() && service->port.ops.drag_on_worker(service->port.drag, items.data(),
                                                           items.size()) != REACH_OK)
    {
        reach_log_error("item drag: the drag could not start");
    }
}

static void reach_item_drag_service_save_on_worker(void *user)
{
    auto *service = static_cast<reach_item_drag_service *>(user);
    while (service->port.ops.save_drop_on_worker(service->port.drag,
                                                 reach_item_drag_service_saved_on_worker, service))
    {
    }
}

static int32_t reach_item_drag_service_receive(void *user, const reach_item_drop *drop)
{
    REACH_ASSERT_UI_THREAD();
    auto *service = static_cast<reach_item_drag_service *>(user);
    if (!service->accepting && drop->kind != REACH_ITEM_DROP_LEFT)
    {
        return 0;
    }
    if (drop->kind == REACH_ITEM_DROP_SAVING &&
        reach_lazy_worker_wake_any_thread(service->saver) != REACH_OK)
    {
        return 0;
    }
    auto &received = service->received;
    received.erase(std::remove_if(received.begin(), received.end(),
                                  [](const reach_item_drag_received &earlier)
                                  {
                                      return earlier.drop.kind == REACH_ITEM_DROP_OVER ||
                                             earlier.drop.kind == REACH_ITEM_DROP_LEFT;
                                  }),
                   received.end());
    std::vector<reach_desktop_item> drop_items;
    if (drop->items != nullptr && drop->count > 0)
    {
        drop_items.assign(drop->items, drop->items + drop->count);
    }
    received.push_back({*drop, std::move(drop_items)});
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
    return drop->kind != REACH_ITEM_DROP_OVER || !service->refusing;
}

reach_result reach_item_drag_service_create(reach_item_drag_port port,
                                            void (*notify_any_thread)(void *user),
                                            void *notify_user,
                                            reach_item_drag_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    auto *service = new (std::nothrow) reach_item_drag_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_PORT_PRESENT(service->port);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    reach_lazy_worker_ops worker_ops = {};
    worker_ops.run_on_worker = reach_item_drag_service_run_on_worker;
    reach_lazy_worker_ops saver_ops = {};
    saver_ops.run_on_worker = reach_item_drag_service_save_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK ||
        reach_lazy_worker_create(saver_ops, service, &service->saver) != REACH_OK)
    {
        reach_lazy_worker_destroy(service->worker);
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

void reach_item_drag_service_start(reach_item_drag_service *service, const reach_window_id *windows,
                                   size_t count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_port)
    {
        return;
    }
    service->port.ops.set_cancelled_any_thread(service->port.drag, 0);
    reach_lazy_worker_allow_start(service->worker);
    reach_lazy_worker_allow_start(service->saver);
    if (count == 0 ||
        service->port.ops.accept_drops(service->port.drag, windows, count,
                                       reach_item_drag_service_receive, service) != REACH_OK)
    {
        reach_log_error("item drag: files cannot be dropped on the desktop");
    }
}

void reach_item_drag_service_stop(reach_item_drag_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->has_port)
    {
        service->port.ops.set_cancelled_any_thread(service->port.drag, 1);
        service->port.ops.finish_drag(service->port.drag);
        (void)service->port.ops.accept_drops(service->port.drag, nullptr, 0, nullptr, nullptr);
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->dragged.clear();
    }
    service->received.clear();
    reach_lazy_worker_stop(service->worker);
    reach_lazy_worker_stop(service->saver);
    service->saved.clear();
}

void reach_item_drag_service_destroy(reach_item_drag_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_item_drag_service_stop(service);
    reach_lazy_worker_destroy(service->worker);
    reach_lazy_worker_destroy(service->saver);
    delete service;
}

void reach_item_drag_service_set_accepting(reach_item_drag_service *service, int32_t accepting)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr)
    {
        service->accepting = accepting;
    }
}

void reach_item_drag_service_set_refusing(reach_item_drag_service *service, int32_t refusing)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr)
    {
        service->refusing = refusing;
    }
}

int32_t reach_item_drag_service_is_over_other_app(reach_item_drag_service *service, int32_t x,
                                                  int32_t y)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_port &&
           service->port.ops.is_over_other_app(service->port.drag, x, y);
}

void reach_item_drag_service_begin(reach_item_drag_service *service,
                                   const reach_desktop_item *items, size_t count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_port || items == nullptr || count == 0)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->dragged.assign(items, items + count);
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

int32_t reach_item_drag_service_take_drop(reach_item_drag_service *service,
                                          reach_item_drop *out_drop)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_drop == nullptr)
    {
        return 0;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        std::move(service->saved.begin(), service->saved.end(),
                  std::back_inserter(service->received));
        service->saved.clear();
    }
    if (service->received.empty())
    {
        return 0;
    }
    service->taken = std::move(service->received.front());
    service->received.erase(service->received.begin());
    *out_drop = service->taken.drop;
    out_drop->items = service->taken.items.data();
    out_drop->count = service->taken.items.size();
    return 1;
}
