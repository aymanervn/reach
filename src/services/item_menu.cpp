#include "reach/services/item_menu.h"

#include "reach/ports/port_contract.h"
#include "reach/support/lazy_worker.h"

#include <algorithm>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

struct reach_item_menu_queued
{
    reach_item_menu_request request;
    std::vector<reach_desktop_item> items;
};

struct reach_item_menu_answer
{
    reach_item_menu_reply reply;
    reach_item_menu_queued queued;
};

struct reach_item_menu_service
{
    reach_item_menu_port port;
    int32_t has_port = 0;
    void (*notify)(void *user);
    void *notify_user;
    reach_lazy_worker *worker = nullptr;
    reach_item_menu_answer taken = {};

    std::mutex mutex;
    std::vector<reach_item_menu_queued> requests;
    std::vector<reach_item_menu_answer> answers;
    int32_t running = 0;
    int32_t opening = 0;
    int32_t replaced = 0;
    int32_t stopped = 0;
    int32_t failed = 0;
    reach_item_menu_action failed_action = REACH_ITEM_MENU_ACTION_OPEN;
};

static bool reach_item_menu_service_take_request(reach_item_menu_service *service,
                                                 reach_item_menu_queued *out_queued)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->stopped || service->requests.empty())
    {
        return false;
    }
    *out_queued = std::move(service->requests.front());
    service->requests.erase(service->requests.begin());
    service->running = 1;
    service->opening = out_queued->request.action == REACH_ITEM_MENU_ACTION_OPEN;
    service->replaced = 0;
    service->port.ops.set_cancelled_any_thread(service->port.menu, 0);
    return true;
}

static bool reach_item_menu_service_finish_request(reach_item_menu_service *service,
                                                   reach_item_menu_queued *queued,
                                                   reach_result result, reach_item_menu_reply reply)
{
    const reach_item_menu_action action = queued->request.action;
    std::lock_guard<std::mutex> lock(service->mutex);
    service->opening = 0;
    service->running = 0;
    if (service->stopped || (result != REACH_OK && service->replaced))
    {
        return false;
    }
    if (result == REACH_OK)
    {
        if (reply != REACH_ITEM_MENU_REPLY_NONE)
        {
            service->answers.push_back({reply, std::move(*queued)});
        }
        return true;
    }
    if (action != REACH_ITEM_MENU_ACTION_OPEN)
    {
        auto &requests = service->requests;
        requests.erase(std::remove_if(requests.begin(), requests.end(),
                                      [](const reach_item_menu_queued &waiting)
                                      {
                                          return waiting.request.action !=
                                                     REACH_ITEM_MENU_ACTION_OPEN ||
                                                 !waiting.items.empty();
                                      }),
                       requests.end());
    }
    service->failed = 1;
    service->failed_action = action;
    return true;
}

static void reach_item_menu_service_run_on_worker(void *user)
{
    auto *service = static_cast<reach_item_menu_service *>(user);
    reach_item_menu_queued queued = {};
    while (reach_item_menu_service_take_request(service, &queued))
    {
        queued.request.items = queued.items.data();
        reach_item_menu_reply reply = REACH_ITEM_MENU_REPLY_NONE;
        const reach_result result =
            service->port.ops.run_on_worker(service->port.menu, &queued.request, &reply);
        if (reach_item_menu_service_finish_request(service, &queued, result, reply) &&
            service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
    }
}

reach_result reach_item_menu_service_create(reach_item_menu_port port,
                                            void (*notify_on_worker)(void *user), void *notify_user,
                                            reach_item_menu_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    auto *service = new (std::nothrow) reach_item_menu_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_PORT_PRESENT(service->port);
    service->notify = notify_on_worker;
    service->notify_user = notify_user;
    reach_lazy_worker_ops worker_ops = {};
    worker_ops.run_on_worker = reach_item_menu_service_run_on_worker;
    if (reach_lazy_worker_create(worker_ops, service, &service->worker) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

void reach_item_menu_service_start(reach_item_menu_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stopped = 0;
    }
    reach_lazy_worker_allow_start(service->worker);
}

void reach_item_menu_service_stop(reach_item_menu_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stopped = 1;
        service->requests.clear();
        service->answers.clear();
        if (service->has_port)
        {
            service->port.ops.set_cancelled_any_thread(service->port.menu, 1);
        }
    }
    reach_lazy_worker_stop(service->worker);
}

void reach_item_menu_service_destroy(reach_item_menu_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_item_menu_service_stop(service);
    reach_lazy_worker_destroy(service->worker);
    if (service->has_port)
    {
        service->port.ops.destroy(service->port.menu);
    }
    delete service;
}

void reach_item_menu_service_run(reach_item_menu_service *service,
                                 const reach_item_menu_request *request)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_port || request == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->stopped)
        {
            return;
        }
        auto &requests = service->requests;
        requests.erase(
            std::remove_if(requests.begin(), requests.end(),
                           [](const reach_item_menu_queued &waiting)
                           { return waiting.request.action == REACH_ITEM_MENU_ACTION_OPEN; }),
            requests.end());
        requests.push_back({*request, {request->items, request->items + request->count}});
        service->failed = 0;
        service->replaced |= service->opening;
        if (service->opening || request->action == REACH_ITEM_MENU_ACTION_OPEN)
        {
            service->port.ops.set_cancelled_any_thread(service->port.menu, 1);
        }
    }
    (void)reach_lazy_worker_wake_any_thread(service->worker);
}

int32_t reach_item_menu_service_take_reply(reach_item_menu_service *service,
                                           reach_item_menu_reply *out_reply,
                                           reach_item_menu_request *out_request)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_reply == nullptr || out_request == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->answers.empty())
    {
        return 0;
    }
    service->taken = std::move(service->answers.front());
    service->answers.erase(service->answers.begin());
    *out_reply = service->taken.reply;
    *out_request = service->taken.queued.request;
    out_request->items = service->taken.queued.items.data();
    return 1;
}

uint32_t reach_item_menu_service_find_extras(reach_item_menu_service *service, const uint16_t *path)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->has_port
               ? service->port.ops.find_extras(service->port.menu, path)
               : 0;
}

int32_t reach_item_menu_service_is_changing_files(reach_item_menu_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return (service->running && !service->opening) || !service->requests.empty() ||
           !service->answers.empty();
}

int32_t reach_item_menu_service_take_failure(reach_item_menu_service *service,
                                             reach_item_menu_action *out_action)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_action == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    *out_action = service->failed_action;
    return std::exchange(service->failed, 0);
}
