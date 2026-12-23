#include "press_hold.h"

#include "../../adapters/windows/mouse_hook_thread_win32.h"
#include "../../adapters/windows/window_management/reach_service_shared_state_win32.h"

#include <windows.h>

#include <utility>
#include <vector>

static const DWORD REACH_PRESS_HOLD_LIMIT_MS = 1000;
static const ULONG_PTR REACH_PRESS_HOLD_REPLAY = 0x52505253;
static const ULONG_PTR REACH_PRESS_HOLD_TOUCH_MASK = 0xFFFFFF00;
static const ULONG_PTR REACH_PRESS_HOLD_TOUCH = 0xFF515700;

struct reach_held_press
{
    POINT point;
    DWORD flags;
    DWORD data;
};

struct reach_press_hold_state
{
    reach_service_press_area areas[REACH_SERVICE_MAX_PRESS_AREAS];
    uint32_t area_count;
    int32_t replaying;
    std::vector<reach_held_press> held;
};

static SRWLOCK g_lock = SRWLOCK_INIT;
static SRWLOCK g_hook_lock = SRWLOCK_INIT;
static reach_press_hold_state g_state;
static reach_mouse_hook *g_hook;
static PTP_TIMER g_limit;
static uint64_t g_sequence;

static DWORD reach_press_hold_button_flags(WPARAM message, int32_t *out_down)
{
    const int32_t swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    *out_down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
                message == WM_MBUTTONDOWN || message == WM_XBUTTONDOWN;
    switch (message)
    {
    case WM_LBUTTONDOWN:
        return swapped ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    case WM_LBUTTONUP:
        return swapped ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    case WM_RBUTTONDOWN:
        return swapped ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_RIGHTDOWN;
    case WM_RBUTTONUP:
        return swapped ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_RIGHTUP;
    case WM_MBUTTONDOWN:
        return MOUSEEVENTF_MIDDLEDOWN;
    case WM_MBUTTONUP:
        return MOUSEEVENTF_MIDDLEUP;
    case WM_XBUTTONDOWN:
        return MOUSEEVENTF_XDOWN;
    case WM_XBUTTONUP:
        return MOUSEEVENTF_XUP;
    default:
        return 0;
    }
}

static int32_t reach_press_hold_covers_locked(POINT point)
{
    for (uint32_t index = 0; index < g_state.area_count; ++index)
    {
        const reach_service_press_area &area = g_state.areas[index];
        if (point.x >= area.left && point.x < area.right && point.y >= area.top &&
            point.y < area.bottom)
        {
            return 1;
        }
    }
    return 0;
}

static LRESULT CALLBACK reach_press_hold_mouse_proc(int code, WPARAM wparam, LPARAM lparam)
{
    const MSLLHOOKSTRUCT *mouse = reinterpret_cast<const MSLLHOOKSTRUCT *>(lparam);
    if (code != HC_ACTION || mouse->dwExtraInfo == REACH_PRESS_HOLD_REPLAY ||
        (mouse->dwExtraInfo & REACH_PRESS_HOLD_TOUCH_MASK) == REACH_PRESS_HOLD_TOUCH)
    {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    int32_t down = 0;
    const DWORD flags = reach_press_hold_button_flags(wparam, &down);
    if (flags == 0)
    {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    AcquireSRWLockExclusive(&g_lock);
    const int32_t first = g_state.held.empty() && !g_state.replaying;
    const int32_t hold = !first || (down && reach_press_hold_covers_locked(mouse->pt));
    if (hold)
    {
        g_state.held.push_back({mouse->pt, flags, HIWORD(mouse->mouseData)});
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (!hold)
    {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    if (first)
    {
        (void)reach_service_shared_append_hotkey(REACH_SERVICE_HOTKEY_PRESS_HELD,
                                                 REACH_SERVICE_HOTKEY_PRESSED, 0);
    }
    return 1;
}

static INPUT reach_press_hold_input(POINT point, DWORD flags, DWORD data)
{
    const int64_t left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int64_t top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int64_t width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int64_t height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT input = {};
    input.type = INPUT_MOUSE;
    input.mi.dx = width > 0 ? (LONG)(((point.x - left) * 65536 + 32768) / width) : 0;
    input.mi.dy = height > 0 ? (LONG)(((point.y - top) * 65536 + 32768) / height) : 0;
    input.mi.mouseData = data;
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | flags;
    input.mi.dwExtraInfo = REACH_PRESS_HOLD_REPLAY;
    return input;
}

static void reach_press_hold_replay(void)
{
    std::vector<reach_held_press> batch;
    AcquireSRWLockExclusive(&g_lock);
    g_state.area_count = 0;
    if (g_state.replaying)
    {
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    g_state.replaying = 1;
    while (!g_state.held.empty())
    {
        batch.clear();
        std::swap(batch, g_state.held);
        ReleaseSRWLockExclusive(&g_lock);
        std::vector<INPUT> inputs;
        for (const reach_held_press &press : batch)
        {
            inputs.push_back(reach_press_hold_input(press.point, press.flags, press.data));
        }
        POINT pointer = {};
        if (GetCursorPos(&pointer))
        {
            inputs.push_back(reach_press_hold_input(pointer, 0, 0));
        }
        (void)SendInput((UINT)inputs.size(), inputs.data(), sizeof(INPUT));
        AcquireSRWLockExclusive(&g_lock);
    }
    g_state.replaying = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

static void reach_press_hold_unhook(void)
{
    AcquireSRWLockExclusive(&g_hook_lock);
    AcquireSRWLockShared(&g_lock);
    const int32_t idle = g_state.area_count == 0 && g_state.held.empty() && !g_state.replaying;
    ReleaseSRWLockShared(&g_lock);
    if (idle && g_hook != nullptr)
    {
        reach_windows_remove_mouse_hook(g_hook);
        g_hook = nullptr;
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
}

static void CALLBACK reach_press_hold_expired(PTP_CALLBACK_INSTANCE instance, void *context,
                                              PTP_TIMER timer)
{
    (void)instance;
    (void)context;
    (void)timer;
    reach_press_hold_replay();
    reach_press_hold_unhook();
}

static void reach_press_hold_set_limit(DWORD milliseconds)
{
    if (milliseconds == 0)
    {
        SetThreadpoolTimer(g_limit, nullptr, 0, 0);
        return;
    }
    ULARGE_INTEGER due = {};
    due.QuadPart = (ULONGLONG)(-(LONGLONG)milliseconds * 10000);
    FILETIME time = {due.LowPart, due.HighPart};
    SetThreadpoolTimer(g_limit, &time, 0, 0);
}

static void reach_press_hold_start(const reach_service_press_area *areas, uint32_t count)
{
    if (g_limit == nullptr)
    {
        g_limit = CreateThreadpoolTimer(reach_press_hold_expired, nullptr, nullptr);
    }
    if (g_limit == nullptr)
    {
        return;
    }
    AcquireSRWLockExclusive(&g_hook_lock);
    const int32_t hooked =
        g_hook != nullptr ||
        reach_windows_install_mouse_hook(reach_press_hold_mouse_proc, &g_hook) == REACH_OK;
    if (hooked)
    {
        AcquireSRWLockExclusive(&g_lock);
        g_state.area_count = count;
        for (uint32_t index = 0; index < count; ++index)
        {
            g_state.areas[index] = areas[index];
        }
        ReleaseSRWLockExclusive(&g_lock);
        reach_press_hold_set_limit(REACH_PRESS_HOLD_LIMIT_MS);
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
}

static void reach_press_hold_finish(void)
{
    if (g_limit == nullptr)
    {
        return;
    }
    reach_press_hold_set_limit(0);
    reach_press_hold_replay();
    reach_press_hold_unhook();
}

void reach_press_hold_sync(void)
{
    reach_service_press_area areas[REACH_SERVICE_MAX_PRESS_AREAS] = {};
    uint32_t count = 0;
    const uint64_t sequence =
        reach_service_shared_copy_press_areas(areas, REACH_SERVICE_MAX_PRESS_AREAS, &count);
    if (sequence == 0 || sequence == g_sequence)
    {
        return;
    }
    g_sequence = sequence;
    if (count > 0)
    {
        reach_press_hold_start(areas, count);
    }
    else
    {
        reach_press_hold_finish();
    }
}

void reach_press_hold_stop(void)
{
    if (g_limit == nullptr)
    {
        return;
    }
    reach_press_hold_set_limit(0);
    WaitForThreadpoolTimerCallbacks(g_limit, TRUE);
    CloseThreadpoolTimer(g_limit);
    reach_press_hold_replay();
    reach_press_hold_unhook();
    g_limit = nullptr;
}
