#include "render_device_hint_internal.h"

#include <windows.h>

#include <atomic>
#include <stdint.h>

static std::atomic<uint32_t> reach_d2d_pending_hint{REACH_RENDER_DEVICE_HINT_NONE};
static std::atomic<HANDLE> reach_d2d_hint_wake{nullptr};

void reach_windows_render_device_hint(reach_render_device_hint hint)
{
    uint32_t none = REACH_RENDER_DEVICE_HINT_NONE;
    reach_d2d_pending_hint.compare_exchange_strong(none, (uint32_t)hint);
    HANDLE wake = reach_d2d_hint_wake.load();
    if (wake != nullptr)
    {
        SetEvent(wake);
    }
}

reach_render_device_hint reach_windows_render_device_take_hint(void)
{
    return (reach_render_device_hint)reach_d2d_pending_hint.exchange(REACH_RENDER_DEVICE_HINT_NONE);
}

void reach_windows_render_device_set_hint_wake(void *event_handle)
{
    reach_d2d_hint_wake.store(static_cast<HANDLE>(event_handle));
}
