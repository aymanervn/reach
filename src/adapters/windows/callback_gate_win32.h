#ifndef REACH_CALLBACK_GATE_WIN32_H
#define REACH_CALLBACK_GATE_WIN32_H

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>

template <typename Callback> struct reach_callback_gate
{
    std::mutex mutex;
    std::condition_variable idle;
    uint32_t active = 0;
    Callback callback = nullptr;
    void *user = nullptr;
    DWORD wake_thread_id = 0;
};

template <typename Callback>
void reach_callback_gate_open(reach_callback_gate<Callback> &gate, Callback callback, void *user)
{
    std::lock_guard<std::mutex> lock(gate.mutex);
    gate.callback = callback;
    gate.user = user;
    gate.wake_thread_id = GetCurrentThreadId();
}

template <typename Callback> bool reach_callback_gate_is_open(reach_callback_gate<Callback> &gate)
{
    std::lock_guard<std::mutex> lock(gate.mutex);
    return gate.callback != nullptr;
}

template <typename Callback, typename... Args>
void reach_callback_gate_call(reach_callback_gate<Callback> &gate, Args... args)
{
    std::unique_lock<std::mutex> lock(gate.mutex);
    const Callback callback = gate.callback;
    void *const user = gate.user;
    const DWORD wake_thread_id = gate.wake_thread_id;
    if (callback == nullptr)
    {
        return;
    }
    ++gate.active;
    lock.unlock();

    callback(user, args...);
    if (wake_thread_id != 0)
    {
        PostThreadMessageW(wake_thread_id, WM_NULL, 0, 0);
    }

    lock.lock();
    if (--gate.active == 0)
    {
        gate.idle.notify_all();
    }
}

template <typename Callback> void reach_callback_gate_close(reach_callback_gate<Callback> &gate)
{
    std::unique_lock<std::mutex> lock(gate.mutex);
    gate.callback = nullptr;
    gate.user = nullptr;
    gate.wake_thread_id = 0;
    gate.idle.wait(lock, [&gate] { return gate.active == 0; });
}

#endif
