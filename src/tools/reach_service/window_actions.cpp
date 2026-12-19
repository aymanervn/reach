#include "window_actions.h"
#include "reach/protocol/reach_service_protocol.h"
#include "../../adapters/windows/window_management/window_focus_win32.h"

#include <stdio.h>

struct reach_window_action_state
{
    int32_t is_window;
    int32_t visible;
    int32_t iconic;
    int32_t zoomed;
    UINT show_cmd;
    RECT rect;
    POINT min_position;
};

static LONG reach_window_management_abs_long(LONG value)
{
    return value < 0 ? -value : value;
}

static int32_t reach_window_management_rect_has_monitor_extent(RECT window_rect, RECT monitor_rect)
{
    const LONG tolerance = 2;
    LONG window_width = window_rect.right - window_rect.left;
    LONG window_height = window_rect.bottom - window_rect.top;
    LONG monitor_width = monitor_rect.right - monitor_rect.left;
    LONG monitor_height = monitor_rect.bottom - monitor_rect.top;
    LONG center_x = window_rect.left + window_width / 2;
    LONG center_y = window_rect.top + window_height / 2;
    return reach_window_management_abs_long(window_width - monitor_width) <= tolerance &&
           reach_window_management_abs_long(window_height - monitor_height) <= tolerance &&
           center_x >= monitor_rect.left && center_x < monitor_rect.right &&
           center_y >= monitor_rect.top && center_y < monitor_rect.bottom;
}

static int32_t reach_window_management_window_has_fullscreen_extent(HWND hwnd, RECT window_rect)
{
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (monitor == nullptr)
    {
        return 0;
    }

    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
    {
        return 0;
    }

    return reach_window_management_rect_has_monitor_extent(window_rect, info.rcMonitor);
}

static int32_t reach_window_management_is_windowed(HWND hwnd)
{
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    int32_t has_caption = (style & WS_CAPTION) == WS_CAPTION;
    int32_t has_windowed_frame = (style & WS_THICKFRAME) != 0 && (style & WS_POPUP) == 0;
    return has_caption || has_windowed_frame;
}

int32_t reach_window_management_is_fullscreen(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd))
    {
        return 0;
    }

    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex_style & WS_EX_TOOLWINDOW) != 0)
    {
        return 0;
    }

    RECT rect = {};
    return GetWindowRect(hwnd, &rect) &&
           reach_window_management_window_has_fullscreen_extent(hwnd, rect);
}

int32_t reach_window_management_is_fullscreen_game(HWND hwnd)
{
    return reach_window_management_is_fullscreen(hwnd) && !IsZoomed(hwnd) &&
           !reach_window_management_is_windowed(hwnd);
}

static HWND reach_window_management_activation_target(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return nullptr;
    }

    HWND target = hwnd;
    HWND root_owner = GetAncestor(hwnd, GA_ROOTOWNER);
    if (root_owner != nullptr && IsWindow(root_owner))
    {
        target = root_owner;
    }

    HWND popup = GetLastActivePopup(target);
    if (popup != nullptr && IsWindow(popup) && IsWindowVisible(popup))
    {
        target = popup;
    }

    return target;
}

static reach_window_action_state reach_window_management_capture_state(HWND hwnd)
{
    reach_window_action_state state = {};
    state.is_window = hwnd != nullptr && IsWindow(hwnd) ? 1 : 0;
    if (!state.is_window)
    {
        return state;
    }

    state.visible = IsWindowVisible(hwnd) ? 1 : 0;
    state.iconic = IsIconic(hwnd) ? 1 : 0;
    state.zoomed = IsZoomed(hwnd) ? 1 : 0;
    (void)GetWindowRect(hwnd, &state.rect);

    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (GetWindowPlacement(hwnd, &placement))
    {
        state.show_cmd = placement.showCmd;
        state.min_position = placement.ptMinPosition;
    }

    return state;
}

static int32_t reach_window_management_rect_equalish(RECT a, RECT b)
{
    const LONG tolerance = 2;
    auto abs_long = [](LONG value) -> LONG { return value < 0 ? -value : value; };
    return abs_long(a.left - b.left) <= tolerance && abs_long(a.top - b.top) <= tolerance &&
           abs_long(a.right - b.right) <= tolerance && abs_long(a.bottom - b.bottom) <= tolerance;
}

typedef int32_t (*reach_window_predicate)(HWND, const RECT *);

struct reach_window_waiter
{
    HWND hwnd;
    reach_window_predicate predicate;
    const RECT *expected;
    HANDLE signal;
};

static const size_t REACH_WINDOW_WAITER_CAPACITY = 4;
static reach_window_waiter g_window_waiters[REACH_WINDOW_WAITER_CAPACITY] = {};
static SRWLOCK g_window_waiter_lock = SRWLOCK_INIT;
static DWORD g_window_event_thread_id = 0;

void reach_window_management_set_event_thread(DWORD thread_id)
{
    g_window_event_thread_id = thread_id;
}

void reach_window_management_note_window_event(HWND hwnd)
{
    REACH_ASSERT(g_window_event_thread_id == 0 || GetCurrentThreadId() == g_window_event_thread_id);
    AcquireSRWLockShared(&g_window_waiter_lock);
    for (const reach_window_waiter &waiter : g_window_waiters)
    {
        if (waiter.hwnd == hwnd && waiter.signal != nullptr &&
            waiter.predicate(waiter.hwnd, waiter.expected))
        {
            SetEvent(waiter.signal);
        }
    }
    ReleaseSRWLockShared(&g_window_waiter_lock);
}

static void reach_window_management_wait_signal(HANDLE signal, DWORD timeout_ms)
{
    if (GetCurrentThreadId() != g_window_event_thread_id)
    {
        (void)WaitForSingleObject(signal, timeout_ms);
        return;
    }

    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;)
    {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline)
        {
            return;
        }
        DWORD result = MsgWaitForMultipleObjectsEx(1, &signal, (DWORD)(deadline - now), QS_ALLINPUT,
                                                   MWMO_INPUTAVAILABLE);
        if (result != WAIT_OBJECT_0 + 1)
        {
            return;
        }
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

static int32_t reach_window_management_wait_for(HWND hwnd, reach_window_predicate predicate,
                                                const RECT *expected, DWORD timeout_ms)
{
    if (predicate(hwnd, expected))
    {
        return 1;
    }

    HANDLE signal = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (signal == nullptr)
    {
        return 0;
    }

    reach_window_waiter *slot = nullptr;
    AcquireSRWLockExclusive(&g_window_waiter_lock);
    for (reach_window_waiter &waiter : g_window_waiters)
    {
        if (waiter.signal == nullptr)
        {
            waiter = {hwnd, predicate, expected, signal};
            slot = &waiter;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_window_waiter_lock);
    REACH_ASSERT(slot != nullptr);

    if (slot != nullptr && !predicate(hwnd, expected))
    {
        reach_window_management_wait_signal(signal, timeout_ms);
    }

    if (slot != nullptr)
    {
        AcquireSRWLockExclusive(&g_window_waiter_lock);
        *slot = {};
        ReleaseSRWLockExclusive(&g_window_waiter_lock);
    }
    CloseHandle(signal);
    return predicate(hwnd, expected);
}

static int32_t reach_window_management_minimized(HWND hwnd, const RECT *expected)
{
    (void)expected;
    if (hwnd == nullptr || !IsWindow(hwnd) || !IsIconic(hwnd))
    {
        return 0;
    }

    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    return GetWindowPlacement(hwnd, &placement) && placement.showCmd == SW_SHOWMINIMIZED;
}

static int32_t reach_window_management_restored(HWND hwnd, const RECT *expected)
{
    (void)expected;
    if (hwnd == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
    {
        return 0;
    }

    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(hwnd, &placement))
    {
        return 0;
    }

    return placement.showCmd == SW_SHOWNORMAL || placement.showCmd == SW_SHOWMAXIMIZED ||
           placement.showCmd == SW_SHOW || placement.showCmd == SW_RESTORE;
}

static int32_t reach_window_management_rect_matches(HWND hwnd, const RECT *expected)
{
    if (hwnd == nullptr || expected == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
    {
        return 0;
    }

    RECT actual = {};
    return GetWindowRect(hwnd, &actual) && reach_window_management_rect_equalish(actual, *expected);
}

static int32_t reach_window_management_closed(HWND hwnd, const RECT *expected)
{
    (void)expected;
    return hwnd == nullptr || !IsWindow(hwnd);
}

void reach_window_management_prepare_minimize(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return;
    }

    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(hwnd, &placement))
    {
        return;
    }

    placement.flags |= WPF_SETMINPOSITION;
    placement.ptMinPosition.x = GetSystemMetrics(SM_XVIRTUALSCREEN) - 32000;
    placement.ptMinPosition.y = GetSystemMetrics(SM_YVIRTUALSCREEN) - 32000;
    (void)SetWindowPlacement(hwnd, &placement);
}

static const DWORD REACH_WINDOW_PREPARE_MINIMIZE_MS = 250;

static DWORD WINAPI reach_window_management_prepare_minimize_proc(void *hwnd)
{
    reach_window_management_prepare_minimize(static_cast<HWND>(hwnd));
    return 0;
}

// WORKAROUND: SetWindowPlacement waits on the target's thread, so it runs on a disposable thread a
// non-pumping app can hold.
static void reach_window_management_prepare_minimize_bounded(HWND hwnd)
{
    if (hwnd == nullptr || IsHungAppWindow(hwnd))
    {
        return;
    }
    HANDLE thread =
        CreateThread(nullptr, 0, reach_window_management_prepare_minimize_proc, hwnd, 0, nullptr);
    if (thread != nullptr)
    {
        (void)WaitForSingleObject(thread, REACH_WINDOW_PREPARE_MINIMIZE_MS);
        CloseHandle(thread);
    }
}

static void reach_window_management_log_failure(const char *action, HWND hwnd,
                                                const reach_window_action_state *before,
                                                const reach_window_action_state *after)
{
    wchar_t class_name[64] = {};
    if (hwnd != nullptr)
    {
        (void)GetClassNameW(hwnd, class_name, 64);
    }
    char line[256] = {};
    snprintf(line, sizeof(line),
             "window %s failed hwnd=%p class=%ls visible=%d>%d iconic=%d>%d zoomed=%d>%d "
             "foreground=%p",
             action, (void *)hwnd, class_name, before->visible, after->visible, before->iconic,
             after->iconic, before->zoomed, after->zoomed, (void *)GetForegroundWindow());
    reach_log_error(line);
}

static void reach_window_management_log_position_failure(const char *action, HWND hwnd, DWORD error)
{
    char line[192] = {};
    snprintf(line, sizeof(line), "window %s failed hwnd=%p error=%lu", action, (void *)hwnd,
             (unsigned long)error);
    reach_log_error(line);
}

static reach_result reach_window_management_activate_impl(HWND hwnd, int32_t exact)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (IsIconic(hwnd))
    {
        reach_window_action_state before = reach_window_management_capture_state(hwnd);
        WINDOWPLACEMENT placement = {};
        placement.length = sizeof(placement);
        const bool restore_to_maximized = GetWindowPlacement(hwnd, &placement) &&
                                          (placement.showCmd == SW_SHOWMAXIMIZED ||
                                           (placement.flags & WPF_RESTORETOMAXIMIZED) != 0);

        (void)ShowWindowAsync(hwnd, restore_to_maximized ? SW_SHOWMAXIMIZED : SW_RESTORE);
        int32_t restored =
            reach_window_management_wait_for(hwnd, reach_window_management_restored, nullptr, 750);
        if (!restored)
        {
            reach_window_action_state after = reach_window_management_capture_state(hwnd);
            reach_window_management_log_failure("activate.restore", hwnd, &before, &after);
            return REACH_ERROR;
        }
    }
    else if (!IsWindowVisible(hwnd))
    {
        ShowWindow(hwnd, SW_SHOW);
    }

    HWND target = exact ? hwnd : reach_window_management_activation_target(hwnd);
    if (target == nullptr)
    {
        return REACH_ERROR;
    }

    SetWindowPos(target, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    BringWindowToTop(target);

    if (reach_window_take_foreground_any_thread(target, REACH_WINDOW_FOCUS_RAISE |
                                                            REACH_WINDOW_FOCUS_KEYBOARD))
    {
        return REACH_OK;
    }

    reach_window_action_state state = reach_window_management_capture_state(target);
    reach_window_management_log_failure("activate.foreground", target, &state, &state);
    return REACH_ERROR;
}

reach_result reach_window_management_activate(HWND hwnd)
{
    return reach_window_management_activate_impl(hwnd, 0);
}

reach_result reach_window_management_activate_exact(HWND hwnd)
{
    return reach_window_management_activate_impl(hwnd, 1);
}

reach_result reach_window_management_activate_system_prompt(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0))
    {
        return REACH_OK;
    }

    reach_window_action_state state = reach_window_management_capture_state(hwnd);
    reach_window_management_log_failure("activate.system_prompt", hwnd, &state, &state);
    return REACH_ERROR;
}

reach_result reach_window_management_minimize(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    HWND target = hwnd;

    reach_window_action_state before = reach_window_management_capture_state(target);
    reach_window_management_prepare_minimize_bounded(target);
    (void)ShowWindowAsync(target, SW_MINIMIZE);
    (void)PostMessageW(target, WM_SYSCOMMAND, SC_MINIMIZE, 0);

    if (reach_window_management_wait_for(target, reach_window_management_minimized, nullptr, 750))
    {
        return REACH_OK;
    }

    reach_window_action_state after = reach_window_management_capture_state(target);
    reach_window_management_log_failure("minimize", target, &before, &after);
    return REACH_ERROR;
}

reach_result reach_window_management_restack(HWND lower_reference, const HWND *lower_windows,
                                             size_t lower_count, const HWND *raise_windows,
                                             size_t raise_count, uint32_t flags)
{
    if (raise_count > 0 && raise_windows == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (lower_count > 0 &&
        (lower_windows == nullptr || lower_reference == nullptr || !IsWindow(lower_reference)))
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t anchor_index = 0;
    HWND anchor_hwnd = nullptr;
    int32_t raised_any = 0;
    reach_result raise_failure = REACH_OK;
    if (raise_count > 0)
    {
        int32_t had_eligible = 0;
        reach_result last_failure = REACH_OK;
        int32_t restore_top = (flags & REACH_SERVICE_RESTACK_RESTORE_TOP) != 0;
        for (size_t index = raise_count; index > 0; --index)
        {
            size_t window_index = index - 1;
            HWND hwnd = raise_windows[window_index];
            if (hwnd == nullptr || !IsWindow(hwnd))
            {
                continue;
            }
            int32_t topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            int32_t top_restored = restore_top && window_index == raise_count - 1;
            if (topmost && !top_restored)
            {
                continue;
            }
            if (IsIconic(hwnd) && !top_restored)
            {
                continue;
            }
            had_eligible = 1;
            reach_result result = reach_window_management_activate(hwnd);
            if (result == REACH_OK)
            {
                raised_any = 1;
                if (!topmost)
                {
                    anchor_index = window_index;
                    anchor_hwnd = hwnd;
                }
                break;
            }
            last_failure = result;
        }
        if (anchor_hwnd == nullptr)
        {
            raise_failure = had_eligible ? last_failure : REACH_OK;
        }
    }

    if (anchor_hwnd != nullptr)
    {
        HWND insert_after = anchor_hwnd;
        HWND activated = reach_window_management_activation_target(anchor_hwnd);
        if (activated != nullptr && IsWindow(activated) && activated != anchor_hwnd &&
            (GetWindowLongPtrW(activated, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0)
        {
            UINT anchor_flags =
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
            int32_t anchor_hung = IsHungAppWindow(anchor_hwnd);
            if (anchor_hung)
            {
                anchor_flags |= SWP_ASYNCWINDOWPOS;
            }
            BOOL anchor_ok = SetWindowPos(anchor_hwnd, activated, 0, 0, 0, 0, anchor_flags);
            if (!anchor_ok || anchor_hung)
            {
                insert_after = activated;
            }
        }

        for (size_t index = anchor_index; index > 0; --index)
        {
            HWND hwnd = raise_windows[index - 1];
            if (hwnd == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
            {
                continue;
            }
            if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
            {
                continue;
            }
            UINT position_flags =
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
            int32_t hung = IsHungAppWindow(hwnd);
            if (hung)
            {
                position_flags |= SWP_ASYNCWINDOWPOS;
            }
            if (!SetWindowPos(hwnd, insert_after, 0, 0, 0, 0, position_flags))
            {
                DWORD error = GetLastError();
                reach_window_management_log_position_failure("restack", hwnd, error);
                continue;
            }
            if (!hung)
            {
                insert_after = hwnd;
            }
        }
    }

    int32_t lowered_any = 0;
    if (lower_count > 0)
    {
        if (!raised_any)
        {
            HWND desktop = GetShellWindow();
            if (desktop == nullptr || !IsWindow(desktop))
            {
                return REACH_ERROR;
            }
            if (!reach_window_take_foreground_any_thread(desktop, REACH_WINDOW_FOCUS_KEYBOARD))
            {
                return REACH_ERROR;
            }
        }
        (void)ClipCursor(nullptr);
        for (size_t index = 0; index < lower_count; ++index)
        {
            HWND hwnd = lower_windows[index];
            if (hwnd == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
            {
                continue;
            }
            if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
            {
                if (reach_window_management_is_fullscreen_game(hwnd))
                {
                    reach_result minimize_result = reach_window_management_minimize(hwnd);
                    (void)ClipCursor(nullptr);
                    if (minimize_result == REACH_OK)
                    {
                        lowered_any = 1;
                    }
                }
                continue;
            }
            UINT position_flags =
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
            if (IsHungAppWindow(hwnd))
            {
                position_flags |= SWP_ASYNCWINDOWPOS;
            }
            if (!SetWindowPos(hwnd, lower_reference, 0, 0, 0, 0, position_flags))
            {
                DWORD error = GetLastError();
                reach_window_management_log_position_failure("restack", hwnd, error);
                continue;
            }
            lowered_any = 1;
        }
    }

    if (raise_failure != REACH_OK && !lowered_any)
    {
        return raise_failure;
    }
    return REACH_OK;
}

static int32_t reach_window_management_frame_bounds(HWND hwnd, RECT *out_frame)
{
    typedef HRESULT(WINAPI * reach_dwm_get_window_attribute_fn)(HWND, DWORD, PVOID, DWORD);
    static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    static reach_dwm_get_window_attribute_fn get_window_attribute =
        dwm != nullptr ? reinterpret_cast<reach_dwm_get_window_attribute_fn>(
                             GetProcAddress(dwm, "DwmGetWindowAttribute"))
                       : nullptr;
    static const DWORD reach_dwma_extended_frame_bounds = 9;

    return get_window_attribute != nullptr &&
           SUCCEEDED(get_window_attribute(hwnd, reach_dwma_extended_frame_bounds, out_frame,
                                          sizeof(*out_frame)));
}

static void reach_window_management_expand_by_invisible_borders(HWND hwnd, RECT *rect)
{
    RECT frame = {};
    RECT window = {};
    if (!reach_window_management_frame_bounds(hwnd, &frame) || !GetWindowRect(hwnd, &window))
    {
        return;
    }

    LONG deltas[4] = {window.left - frame.left, window.top - frame.top, window.right - frame.right,
                      window.bottom - frame.bottom};
    const LONG max_border = 64;
    for (size_t index = 0; index < 4; ++index)
    {
        if (deltas[index] < -max_border || deltas[index] > max_border)
        {
            return;
        }
    }

    rect->left += deltas[0];
    rect->top += deltas[1];
    rect->right += deltas[2];
    rect->bottom += deltas[3];
}

static int32_t reach_window_management_maximized(HWND hwnd, const RECT *expected)
{
    (void)expected;
    return hwnd != nullptr && IsWindow(hwnd) && IsZoomed(hwnd);
}

static int32_t reach_window_management_matches_split(HWND hwnd, reach_rect_i32 work_area,
                                                     reach_split_mode mode)
{
    RECT frame = {};
    if (!reach_window_management_frame_bounds(hwnd, &frame) && !GetWindowRect(hwnd, &frame))
    {
        return 0;
    }

    reach_rect_i32 rect = {frame.left, frame.top, frame.right, frame.bottom};
    const int32_t tolerance = 8;
    return reach_layout_rect_matches_split(work_area, rect, mode, tolerance);
}

reach_result reach_window_management_snap(HWND hwnd, reach_split_mode mode)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
    {
        return REACH_ERROR;
    }

    reach_rect_i32 work_area = {info.rcWork.left, info.rcWork.top, info.rcWork.right,
                                info.rcWork.bottom};
    reach_rect_i32 target = {};
    reach_result result = reach_layout_compute_split(work_area, mode, &target);
    if (result != REACH_OK)
    {
        return result;
    }

    if (!IsZoomed(hwnd) && reach_window_management_matches_split(hwnd, work_area, mode))
    {
        reach_window_action_state before = reach_window_management_capture_state(hwnd);
        (void)ShowWindowAsync(hwnd, SW_MAXIMIZE);
        if (reach_window_management_wait_for(hwnd, reach_window_management_maximized, nullptr, 750))
        {
            return REACH_OK;
        }

        reach_window_action_state after = reach_window_management_capture_state(hwnd);
        reach_window_management_log_failure("snap.maximize", hwnd, &before, &after);
        return REACH_ERROR;
    }

    if (IsZoomed(hwnd))
    {
        (void)ShowWindowAsync(hwnd, SW_RESTORE);
        if (!reach_window_management_wait_for(hwnd, reach_window_management_restored, nullptr, 750))
        {
            reach_window_action_state after = reach_window_management_capture_state(hwnd);
            reach_window_management_log_failure("snap.restore", hwnd, &after, &after);
            return REACH_ERROR;
        }
    }

    reach_window_action_state before = reach_window_management_capture_state(hwnd);
    RECT expected = {target.left, target.top, target.right, target.bottom};
    reach_window_management_expand_by_invisible_borders(hwnd, &expected);
    BOOL ok = SetWindowPos(hwnd, nullptr, expected.left, expected.top,
                           expected.right - expected.left, expected.bottom - expected.top,
                           SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    if (ok && reach_window_management_wait_for(hwnd, reach_window_management_rect_matches,
                                               &expected, 750))
    {
        return REACH_OK;
    }

    reach_window_action_state after = reach_window_management_capture_state(hwnd);
    reach_window_management_log_failure("snap", hwnd, &before, &after);
    return REACH_ERROR;
}

reach_result reach_window_management_move(HWND hwnd, int32_t x, int32_t y)
{
    if (hwnd == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    return SetWindowPos(hwnd, nullptr, x, y, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING |
                            SWP_ASYNCWINDOWPOS)
               ? REACH_OK
               : REACH_ERROR;
}

static reach_result reach_window_management_close_with(HWND hwnd, UINT message, WPARAM wparam)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_action_state before = reach_window_management_capture_state(hwnd);
    if (!PostMessageW(hwnd, message, wparam, 0))
    {
        reach_window_action_state after = reach_window_management_capture_state(hwnd);
        reach_window_management_log_failure("close.post", hwnd, &before, &after);
        return REACH_ERROR;
    }

    if (reach_window_management_wait_for(hwnd, reach_window_management_closed, nullptr, 750))
    {
        return REACH_OK;
    }

    reach_window_action_state after = reach_window_management_capture_state(hwnd);
    reach_window_management_log_failure("close", hwnd, &before, &after);
    return REACH_ERROR;
}

reach_result reach_window_management_close(HWND hwnd)
{
    return reach_window_management_close_with(hwnd, WM_CLOSE, 0);
}

reach_result reach_window_management_close_system_prompt(HWND hwnd)
{
    return reach_window_management_close_with(hwnd, WM_SYSCOMMAND, SC_CLOSE);
}
