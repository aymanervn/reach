#include "reach/support/lazy_worker.h"

#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>
#include <utility>

struct reach_lazy_worker
{
    reach_lazy_worker_ops ops = {};
    void *user = nullptr;
    std::mutex mutex;
    std::condition_variable cv;
    std::thread thread;
    int32_t started = 0;
    int32_t stopping = 0;
    int32_t pending = 0;
};

static void reach_lazy_worker_main(reach_lazy_worker *worker)
{
    if (worker->ops.attach_on_worker != nullptr)
    {
        worker->ops.attach_on_worker(worker->user);
    }

    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock, [worker]() { return worker->stopping || worker->pending; });
            if (worker->stopping)
            {
                break;
            }
            worker->pending = 0;
        }
        if (worker->ops.run_on_worker != nullptr)
        {
            worker->ops.run_on_worker(worker->user);
        }
    }

    if (worker->ops.detach_on_worker != nullptr)
    {
        worker->ops.detach_on_worker(worker->user);
    }
}

reach_result reach_lazy_worker_create(reach_lazy_worker_ops ops, void *user,
                                      reach_lazy_worker **out_worker)
{
    if (out_worker == nullptr || ops.run_on_worker == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_worker = nullptr;
    reach_lazy_worker *worker = new (std::nothrow) reach_lazy_worker();
    if (worker == nullptr)
    {
        return REACH_ERROR;
    }
    worker->ops = ops;
    worker->user = user;
    *out_worker = worker;
    return REACH_OK;
}

reach_result reach_lazy_worker_wake_any_thread(reach_lazy_worker *worker)
{
    if (worker == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        if (worker->stopping)
        {
            return REACH_ERROR;
        }
        if (!worker->started)
        {
            try
            {
                worker->thread = std::thread(reach_lazy_worker_main, worker);
                worker->started = 1;
            }
            catch (...)
            {
                return REACH_ERROR;
            }
        }
        worker->pending = 1;
    }
    worker->cv.notify_one();
    return REACH_OK;
}

void reach_lazy_worker_allow_start(reach_lazy_worker *worker)
{
    if (worker == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(worker->mutex);
    if (!worker->started)
    {
        worker->stopping = 0;
        worker->pending = 0;
    }
}

void reach_lazy_worker_stop(reach_lazy_worker *worker)
{
    if (worker == nullptr)
    {
        return;
    }
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        worker->stopping = 1;
        worker->pending = 0;
        if (worker->started)
        {
            to_join = std::move(worker->thread);
            worker->started = 0;
        }
    }
    worker->cv.notify_all();
    if (to_join.joinable())
    {
        to_join.join();
    }
}

void reach_lazy_worker_destroy(reach_lazy_worker *worker)
{
    if (worker == nullptr)
    {
        return;
    }
    reach_lazy_worker_stop(worker);
    delete worker;
}
