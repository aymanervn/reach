#include "reach/services/idle_watch.h"

#include <string.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

static const uint64_t REACH_IDLE_WATCH_RECHECK_MILLISECONDS = 30000;
static const uint64_t REACH_IDLE_WATCH_SUSPEND_GAP_MILLISECONDS = 60000;
static const uint64_t REACH_IDLE_WATCH_WAIT_FOREVER = UINT64_MAX;

void reach_idle_watch_state_init(reach_idle_watch_state *state, uint64_t now_milliseconds)
{
    REACH_ASSERT_UI_THREAD();
    if (state == nullptr)
    {
        return;
    }
    memset(state, 0, sizeof(*state));
    state->baseline_milliseconds = now_milliseconds;
    state->last_sample_milliseconds = now_milliseconds;
}

uint32_t reach_idle_watch_evaluate(reach_idle_watch_state *state,
                                   const reach_idle_watch_config *config,
                                   const reach_idle_watch_sample *sample,
                                   uint64_t waited_milliseconds)
{
    if (state == nullptr || config == nullptr || sample == nullptr)
    {
        return 0;
    }

    uint64_t now = sample->now_milliseconds;
    uint64_t since_sample =
        now >= state->last_sample_milliseconds ? now - state->last_sample_milliseconds : 0;
    if (since_sample > waited_milliseconds &&
        since_sample - waited_milliseconds > REACH_IDLE_WATCH_SUSPEND_GAP_MILLISECONDS)
    {
        state->baseline_milliseconds = now;
    }
    state->last_sample_milliseconds = now;

    uint64_t since_baseline =
        now >= state->baseline_milliseconds ? now - state->baseline_milliseconds : 0;
    uint64_t idle = sample->input_idle_milliseconds < since_baseline
                        ? sample->input_idle_milliseconds
                        : since_baseline;

    if (idle < state->last_idle_milliseconds || idle < since_sample)
    {
        memset(state->fired, 0, sizeof(state->fired));
    }
    state->last_idle_milliseconds = idle;

    uint32_t mask = 0;
    for (size_t action = 0; action < REACH_IDLE_WATCH_ACTION_COUNT; ++action)
    {
        int32_t minutes = config->timeout_minutes[action];
        if (minutes <= 0 || state->fired[action])
        {
            continue;
        }
        uint64_t threshold = (uint64_t)minutes * 60000u;
        if (idle < threshold)
        {
            continue;
        }
        if (config->wait_awake_apps[action] && sample->awake_required)
        {
            continue;
        }
        state->fired[action] = 1;
        mask |= 1u << action;
    }
    return mask;
}

static uint64_t reach_idle_watch_next_wait(const reach_idle_watch_state *state,
                                           const reach_idle_watch_config *config)
{
    uint64_t wait = REACH_IDLE_WATCH_WAIT_FOREVER;
    for (size_t action = 0; action < REACH_IDLE_WATCH_ACTION_COUNT; ++action)
    {
        if (config->timeout_minutes[action] <= 0)
        {
            continue;
        }
        const uint64_t threshold = (uint64_t)config->timeout_minutes[action] * 60000u;
        uint64_t action_wait = REACH_IDLE_WATCH_RECHECK_MILLISECONDS;
        if (state->fired[action])
        {
            action_wait = threshold;
        }
        else if (state->last_idle_milliseconds < threshold)
        {
            action_wait = threshold - state->last_idle_milliseconds;
        }
        wait = std::min(wait, action_wait);
    }
    return wait;
}

struct reach_idle_watch
{
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    reach_power_session_port power_session = {};
    reach_idle_watch_config config = {};
    reach_idle_watch_state state = {};
    int32_t stop = 0;
    int32_t rescheduled = 0;
};

static int32_t reach_idle_watch_any_timer(const reach_idle_watch_config *config)
{
    for (size_t action = 0; action < REACH_IDLE_WATCH_ACTION_COUNT; ++action)
    {
        if (config->timeout_minutes[action] > 0)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_idle_watch_fire(reach_idle_watch *service, uint32_t mask)
{
    reach_power_session *session = service->power_session.session;
    const reach_power_session_ops *ops = &service->power_session.ops;
    if (mask & (1u << REACH_IDLE_WATCH_ACTION_SHUTDOWN))
    {
        if (ops->shutdown != nullptr)
        {
            (void)ops->shutdown(session);
        }
        return;
    }
    if (mask & (1u << REACH_IDLE_WATCH_ACTION_RESTART))
    {
        if (ops->restart != nullptr)
        {
            (void)ops->restart(session);
        }
        return;
    }
    if ((mask & (1u << REACH_IDLE_WATCH_ACTION_SCREEN_OFF)) && ops->screen_off != nullptr)
    {
        (void)ops->screen_off(session);
    }
    if ((mask & (1u << REACH_IDLE_WATCH_ACTION_LOCK)) && ops->lock != nullptr)
    {
        (void)ops->lock(session);
    }
    if ((mask & (1u << REACH_IDLE_WATCH_ACTION_SLEEP)) && ops->sleep != nullptr)
    {
        (void)ops->sleep(session);
    }
}

static void reach_idle_watch_restart_locked(reach_idle_watch *service)
{
    reach_idle_watch_state_init(&service->state, service->power_session.ops.now_milliseconds(
                                                     service->power_session.session));
}

static void reach_idle_watch_resumed_on_worker(void *user)
{
    auto *service = static_cast<reach_idle_watch *>(user);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_idle_watch_restart_locked(service);
        service->rescheduled = 1;
    }
    service->cv.notify_all();
}

static void reach_idle_watch_worker_main(reach_idle_watch *service)
{
    const reach_power_session_ops *ops = &service->power_session.ops;
    reach_power_session *session = service->power_session.session;
    uint64_t wait = REACH_IDLE_WATCH_WAIT_FOREVER;
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            const auto woken = [service] { return service->stop || service->rescheduled; };
            if (wait == REACH_IDLE_WATCH_WAIT_FOREVER)
            {
                service->cv.wait(lock, woken);
            }
            else
            {
                service->cv.wait_for(lock, std::chrono::milliseconds(wait), woken);
            }
            if (service->stop)
            {
                return;
            }
            service->rescheduled = 0;
            if (!reach_idle_watch_any_timer(&service->config))
            {
                wait = REACH_IDLE_WATCH_WAIT_FOREVER;
                continue;
            }
        }

        reach_idle_watch_sample sample = {};
        sample.now_milliseconds = ops->now_milliseconds(session);
        if (ops->input_idle_milliseconds(session, &sample.input_idle_milliseconds) != REACH_OK)
        {
            sample.input_idle_milliseconds = 0;
        }
        if (ops->system_awake_required != nullptr &&
            ops->system_awake_required(session, &sample.awake_required) != REACH_OK)
        {
            sample.awake_required = 0;
        }

        uint32_t mask = 0;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            mask = reach_idle_watch_evaluate(&service->state, &service->config, &sample, wait);
            wait = reach_idle_watch_next_wait(&service->state, &service->config);
        }
        if (mask != 0)
        {
            reach_idle_watch_fire(service, mask);
        }
    }
}

reach_result reach_idle_watch_start(reach_idle_watch *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->worker.joinable())
    {
        return REACH_OK;
    }
    if (service->power_session.ops.now_milliseconds == nullptr ||
        service->power_session.ops.input_idle_milliseconds == nullptr)
    {
        return REACH_OK;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 0;
        service->rescheduled = 0;
        reach_idle_watch_restart_locked(service);
    }
    try
    {
        service->worker = std::thread(reach_idle_watch_worker_main, service);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    if (service->power_session.ops.start_watching_resume != nullptr)
    {
        (void)service->power_session.ops.start_watching_resume(
            service->power_session.session, reach_idle_watch_resumed_on_worker, service);
    }
    return REACH_OK;
}

reach_result reach_idle_watch_create(reach_power_session_port power_session,
                                     reach_idle_watch **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;

    reach_idle_watch *service = new (std::nothrow) reach_idle_watch();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->power_session = power_session;
    if (reach_idle_watch_start(service) != REACH_OK)
    {
        delete service;
        return REACH_ERROR;
    }
    *out_service = service;
    return REACH_OK;
}

void reach_idle_watch_set_config(reach_idle_watch *service, const reach_idle_watch_config *config)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || config == nullptr || !service->worker.joinable())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!reach_idle_watch_any_timer(&service->config))
        {
            reach_idle_watch_restart_locked(service);
        }
        service->config = *config;
        memset(service->state.fired, 0, sizeof(service->state.fired));
        service->rescheduled = 1;
    }
    service->cv.notify_all();
}

void reach_idle_watch_stop(reach_idle_watch *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->worker.joinable())
    {
        return;
    }
    if (service->power_session.ops.stop_watching_resume != nullptr)
    {
        service->power_session.ops.stop_watching_resume(service->power_session.session);
    }
    {
        std::unique_lock<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    service->cv.notify_all();
    service->worker.join();
}

void reach_idle_watch_destroy(reach_idle_watch *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_idle_watch_stop(service);
    delete service;
}
