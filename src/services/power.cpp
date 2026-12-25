#include "reach/services/power.h"

#include "reach/ports/port_contract.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <new>
#include <thread>

typedef reach_result (*reach_power_command)(reach_power_session *session);

struct reach_power_service
{
    reach_power_session_port port = {};
    int32_t has_port = 0;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<reach_power_command> commands;
    int32_t stop = 0;
};

static void reach_power_service_main(reach_power_service *service)
{
    for (;;)
    {
        reach_power_command command = nullptr;
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(lock,
                             [service] { return service->stop || !service->commands.empty(); });
            if (service->stop)
            {
                return;
            }
            command = service->commands.front();
            service->commands.pop_front();
        }
        (void)command(service->port.session);
    }
}

reach_result reach_power_service_create(reach_power_session_port port,
                                        reach_power_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = new (std::nothrow) reach_power_service();
    if (*out_service == nullptr)
    {
        return REACH_ERROR;
    }
    (*out_service)->port = port;
    (*out_service)->has_port = REACH_PORT_PRESENT((*out_service)->port);
    return REACH_OK;
}

void reach_power_service_stop(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->worker.joinable())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    service->cv.notify_one();
    service->worker.join();
    service->commands.clear();
    service->stop = 0;
}

void reach_power_service_destroy(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_power_service_stop(service);
    delete service;
}

reach_result reach_power_service_uptime(const reach_power_service *service,
                                        uint64_t *out_milliseconds)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_milliseconds == nullptr || !service->has_port)
    {
        return REACH_ERROR;
    }
    *out_milliseconds = service->port.ops.now_milliseconds(service->port.session);
    return REACH_OK;
}

static reach_result reach_power_service_request(reach_power_service *service,
                                                reach_power_command command)
{
    if (command == nullptr)
    {
        return REACH_ERROR;
    }
    try
    {
        if (!service->worker.joinable())
        {
            service->worker = std::thread(reach_power_service_main, service);
        }
        std::lock_guard<std::mutex> lock(service->mutex);
        service->commands.push_back(command);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    service->cv.notify_one();
    return REACH_OK;
}

reach_result reach_power_service_request_lock(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_power_service_request(service, service->port.ops.lock)
                              : REACH_ERROR;
}

reach_result reach_power_service_request_sleep(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_power_service_request(service, service->port.ops.sleep)
                              : REACH_ERROR;
}

reach_result reach_power_service_request_restart(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_power_service_request(service, service->port.ops.restart)
                              : REACH_ERROR;
}

reach_result reach_power_service_request_shutdown(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_power_service_request(service, service->port.ops.shutdown)
                              : REACH_ERROR;
}

reach_result reach_power_service_request_sign_out(reach_power_service *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_power_service_request(service, service->port.ops.sign_out)
                              : REACH_ERROR;
}
