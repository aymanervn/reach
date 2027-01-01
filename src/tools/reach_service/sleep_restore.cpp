#include "sleep_restore.h"

#include "window_actions.h"
#include "window_placement.h"

static const wchar_t *REACH_SLEEP_RESTORE_CLASS = L"ReachSleepRestoreWindow";
static const ULONGLONG REACH_SLEEP_RESTORE_ARMED_MS = 15000;
static const LONG REACH_SLEEP_RESTORE_TOLERANCE = 2;
static const LONG REACH_SLEEP_RESTORE_MAX_BORDER = 64;

struct reach_sleep_restore_entry
{
    HWND hwnd;
    DWORD process_id;
    wchar_t class_name[64];
    RECT frame;
    RECT normal;
    int32_t maximized;
    wchar_t device[CCHDEVICENAME];
    RECT monitor;
    RECT work;
};

struct reach_sleep_restore_monitor_search
{
    const wchar_t *device;
    HMONITOR found;
    MONITORINFOEXW info;
};

static reach_sleep_restore_callbacks g_callbacks;
static HANDLE g_thread;
static HANDLE g_stop_event;
static HWND g_window;
static SRWLOCK g_lock = SRWLOCK_INIT;
static std::vector<reach_sleep_restore_entry> g_entries;
static int32_t g_armed;
static ULONGLONG g_armed_tick;

static int32_t reach_sleep_restore_rect_near(const RECT &a, const RECT &b)
{
    const LONG dx_left = a.left < b.left ? b.left - a.left : a.left - b.left;
    const LONG dy_top = a.top < b.top ? b.top - a.top : a.top - b.top;
    const LONG dx_right = a.right < b.right ? b.right - a.right : a.right - b.right;
    const LONG dy_bottom = a.bottom < b.bottom ? b.bottom - a.bottom : a.bottom - b.bottom;
    return dx_left <= REACH_SLEEP_RESTORE_TOLERANCE && dy_top <= REACH_SLEEP_RESTORE_TOLERANCE &&
           dx_right <= REACH_SLEEP_RESTORE_TOLERANCE && dy_bottom <= REACH_SLEEP_RESTORE_TOLERANCE;
}

static RECT reach_sleep_restore_borders(HWND hwnd)
{
    RECT frame = {};
    RECT window = {};
    if (!reach_window_placement_frame(hwnd, &frame) || !GetWindowRect(hwnd, &window))
    {
        return {};
    }
    RECT borders = {frame.left - window.left, frame.top - window.top, window.right - frame.right,
                    window.bottom - frame.bottom};
    const LONG sides[4] = {borders.left, borders.top, borders.right, borders.bottom};
    for (LONG side : sides)
    {
        if (side < -REACH_SLEEP_RESTORE_MAX_BORDER || side > REACH_SLEEP_RESTORE_MAX_BORDER)
        {
            return {};
        }
    }
    return borders;
}

static BOOL CALLBACK reach_sleep_restore_monitor_proc(HMONITOR monitor, HDC dc, LPRECT rect,
                                                      LPARAM param)
{
    (void)dc;
    (void)rect;
    reach_sleep_restore_monitor_search *search =
        reinterpret_cast<reach_sleep_restore_monitor_search *>(param);
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info) == 0)
    {
        return TRUE;
    }
    if (lstrcmpiW(info.szDevice, search->device) == 0)
    {
        search->found = monitor;
        search->info = info;
        return FALSE;
    }
    return TRUE;
}

static int32_t reach_sleep_restore_identity_matches(const reach_sleep_restore_entry *entry)
{
    if (!IsWindow(entry->hwnd))
    {
        return 0;
    }
    DWORD process_id = 0;
    if (GetWindowThreadProcessId(entry->hwnd, &process_id) == 0 || process_id != entry->process_id)
    {
        return 0;
    }
    wchar_t class_name[64] = {};
    return GetClassNameW(entry->hwnd, class_name, 64) != 0 &&
           lstrcmpW(class_name, entry->class_name) == 0;
}

static int32_t reach_sleep_restore_tracked(HWND hwnd)
{
    AcquireSRWLockExclusive(&g_lock);
    int32_t tracked = 0;
    for (const reach_sleep_restore_entry &entry : g_entries)
    {
        if (entry.hwnd == hwnd)
        {
            tracked = 1;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return tracked;
}

static void reach_sleep_restore_snapshot(void)
{
    std::vector<reach_sleep_restore_entry> entries;
    std::vector<HWND> windows;
    if (g_callbacks.list_tracked_any_thread != nullptr)
    {
        g_callbacks.list_tracked_any_thread(windows);
    }
    for (HWND hwnd : windows)
    {
        if (hwnd == nullptr || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd) ||
            reach_window_placement_in_spot(hwnd) ||
            (!IsZoomed(hwnd) && reach_window_management_is_fullscreen(hwnd)))
        {
            continue;
        }
        reach_sleep_restore_entry entry = {};
        entry.hwnd = hwnd;
        DWORD process_id = 0;
        if (GetWindowThreadProcessId(hwnd, &process_id) == 0 || process_id == 0 ||
            GetClassNameW(hwnd, entry.class_name, 64) == 0 ||
            !reach_window_placement_frame(hwnd, &entry.frame))
        {
            continue;
        }
        entry.process_id = process_id;
        entry.maximized = IsZoomed(hwnd) ? 1 : 0;
        if (entry.maximized && !reach_window_placement_own_rect(hwnd, &entry.normal))
        {
            continue;
        }
        HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (monitor == nullptr || !GetMonitorInfoW(monitor, &info))
        {
            continue;
        }
        lstrcpynW(entry.device, info.szDevice, CCHDEVICENAME);
        entry.monitor = info.rcMonitor;
        entry.work = info.rcWork;
        if (entry.device[0] != 0)
        {
            entries.push_back(entry);
        }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_entries.swap(entries);
    g_armed = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

static void reach_sleep_restore_maximize(const reach_sleep_restore_entry *entry)
{
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(entry->hwnd, &placement))
    {
        return;
    }
    placement.showCmd = SW_SHOWMAXIMIZED;
    placement.flags =
        reach_window_placement_needs_direct_call(entry->hwnd) ? 0 : WPF_ASYNCWINDOWPLACEMENT;
    (void)reach_window_placement_set_normal(entry->hwnd, &placement, &entry->normal);
}

static void reach_sleep_restore_move(const reach_sleep_restore_entry *entry)
{
    RECT frame = {};
    if (!reach_window_placement_frame(entry->hwnd, &frame))
    {
        return;
    }
    if (!IsZoomed(entry->hwnd) && reach_sleep_restore_rect_near(frame, entry->frame))
    {
        return;
    }
    if (IsZoomed(entry->hwnd))
    {
        (void)ShowWindowAsync(entry->hwnd, SW_SHOWNOACTIVATE);
    }
    const RECT borders = reach_sleep_restore_borders(entry->hwnd);
    RECT target = {entry->frame.left - borders.left, entry->frame.top - borders.top,
                   entry->frame.right + borders.right, entry->frame.bottom + borders.bottom};
    const UINT delivery =
        reach_window_placement_needs_direct_call(entry->hwnd) ? 0u : SWP_ASYNCWINDOWPOS;
    const DPI_AWARENESS_CONTEXT own = reach_window_placement_enter_app_scale(entry->hwnd, &target);
    (void)SetWindowPos(entry->hwnd, nullptr, target.left, target.top, target.right - target.left,
                       target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE | delivery);
    reach_window_placement_leave_app_scale(own);
}

static void reach_sleep_restore_pass(void)
{
    std::vector<reach_sleep_restore_entry> entries;
    AcquireSRWLockExclusive(&g_lock);
    entries = g_entries;
    ReleaseSRWLockExclusive(&g_lock);

    const HWND manipulated = g_callbacks.manipulated_any_thread != nullptr
                                 ? g_callbacks.manipulated_any_thread()
                                 : nullptr;
    for (const reach_sleep_restore_entry &entry : entries)
    {
        reach_sleep_restore_monitor_search search = {};
        search.device = entry.device;
        EnumDisplayMonitors(nullptr, nullptr, reach_sleep_restore_monitor_proc,
                            reinterpret_cast<LPARAM>(&search));
        if (search.found == nullptr || !EqualRect(&search.info.rcMonitor, &entry.monitor) ||
            !EqualRect(&search.info.rcWork, &entry.work))
        {
            continue;
        }
        if (!reach_sleep_restore_identity_matches(&entry) || !IsWindowVisible(entry.hwnd) ||
            IsIconic(entry.hwnd) || IsHungAppWindow(entry.hwnd) || entry.hwnd == manipulated)
        {
            continue;
        }
        if (!reach_sleep_restore_tracked(entry.hwnd))
        {
            continue;
        }
        if (entry.maximized)
        {
            RECT frame = {};
            RECT normal = {};
            if (!reach_window_placement_frame(entry.hwnd, &frame) ||
                !reach_window_placement_own_rect(entry.hwnd, &normal))
            {
                continue;
            }
            if (!IsZoomed(entry.hwnd) ||
                MonitorFromWindow(entry.hwnd, MONITOR_DEFAULTTONEAREST) != search.found ||
                !reach_sleep_restore_rect_near(frame, entry.frame) ||
                !reach_sleep_restore_rect_near(normal, entry.normal))
            {
                reach_sleep_restore_maximize(&entry);
            }
            continue;
        }
        reach_sleep_restore_move(&entry);
    }
}

static void reach_sleep_restore_settle(void)
{
    AcquireSRWLockExclusive(&g_lock);
    const int32_t armed = g_armed;
    const ULONGLONG tick = g_armed_tick;
    const int32_t empty = g_entries.empty();
    ReleaseSRWLockExclusive(&g_lock);
    if (!armed || empty)
    {
        return;
    }
    if (GetTickCount64() - tick > REACH_SLEEP_RESTORE_ARMED_MS)
    {
        AcquireSRWLockExclusive(&g_lock);
        std::vector<reach_sleep_restore_entry>().swap(g_entries);
        g_armed = 0;
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    reach_sleep_restore_pass();
}

static LRESULT CALLBACK reach_sleep_restore_window_proc(HWND hwnd, UINT message, WPARAM wParam,
                                                        LPARAM lParam)
{
    if (message == WM_POWERBROADCAST)
    {
        if (wParam == PBT_APMSUSPEND)
        {
            reach_sleep_restore_snapshot();
            return TRUE;
        }
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)
        {
            AcquireSRWLockExclusive(&g_lock);
            if (!g_armed && !g_entries.empty())
            {
                g_armed = 1;
                g_armed_tick = GetTickCount64();
            }
            ReleaseSRWLockExclusive(&g_lock);
            reach_sleep_restore_settle();
            return TRUE;
        }
    }
    if (message == WM_DISPLAYCHANGE || (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA))
    {
        reach_sleep_restore_settle();
        return TRUE;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static DWORD WINAPI reach_sleep_restore_thread(void *ready_event)
{
    MSG message = {};
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW, REACH_SLEEP_RESTORE_CLASS, L"", WS_POPUP, 0, 0, 0,
                               0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HPOWERNOTIFY notification =
        g_window != nullptr
            ? RegisterSuspendResumeNotification(g_window, DEVICE_NOTIFY_WINDOW_HANDLE)
            : nullptr;
    if (g_window == nullptr || notification == nullptr)
    {
        if (g_window != nullptr)
        {
            (void)DestroyWindow(g_window);
            g_window = nullptr;
        }
        SetEvent(static_cast<HANDLE>(ready_event));
        return 1;
    }
    SetEvent(static_cast<HANDLE>(ready_event));
    while (MsgWaitForMultipleObjectsEx(1, &g_stop_event, INFINITE, QS_ALLINPUT,
                                       MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1)
    {
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                break;
            }
            DispatchMessageW(&message);
        }
    }
    (void)UnregisterSuspendResumeNotification(notification);
    (void)DestroyWindow(g_window);
    g_window = nullptr;
    return 0;
}

reach_result reach_sleep_restore_start(const reach_sleep_restore_callbacks *callbacks)
{
    if (callbacks == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (g_thread != nullptr)
    {
        return REACH_ERROR;
    }
    g_callbacks = *callbacks;

    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = reach_sleep_restore_window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = REACH_SLEEP_RESTORE_CLASS;
    if (RegisterClassExW(&window_class) == 0)
    {
        return REACH_ERROR;
    }

    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ready == nullptr)
    {
        (void)UnregisterClassW(REACH_SLEEP_RESTORE_CLASS, GetModuleHandleW(nullptr));
        return REACH_ERROR;
    }
    g_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stop_event == nullptr)
    {
        CloseHandle(ready);
        (void)UnregisterClassW(REACH_SLEEP_RESTORE_CLASS, GetModuleHandleW(nullptr));
        return REACH_ERROR;
    }
    g_thread = CreateThread(nullptr, 0, reach_sleep_restore_thread, ready, 0, nullptr);
    if (g_thread == nullptr)
    {
        CloseHandle(ready);
        CloseHandle(g_stop_event);
        g_stop_event = nullptr;
        (void)UnregisterClassW(REACH_SLEEP_RESTORE_CLASS, GetModuleHandleW(nullptr));
        return REACH_ERROR;
    }
    HANDLE waits[2] = {ready, g_thread};
    (void)WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    CloseHandle(ready);
    if (g_window == nullptr)
    {
        (void)WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
        g_thread = nullptr;
        CloseHandle(g_stop_event);
        g_stop_event = nullptr;
        (void)UnregisterClassW(REACH_SLEEP_RESTORE_CLASS, GetModuleHandleW(nullptr));
        return REACH_ERROR;
    }
    return REACH_OK;
}

void reach_sleep_restore_stop(void)
{
    if (g_thread == nullptr)
    {
        return;
    }
    (void)SetEvent(g_stop_event);
    (void)WaitForSingleObject(g_thread, INFINITE);
    CloseHandle(g_thread);
    g_thread = nullptr;
    CloseHandle(g_stop_event);
    g_stop_event = nullptr;
    g_window = nullptr;
    AcquireSRWLockExclusive(&g_lock);
    std::vector<reach_sleep_restore_entry>().swap(g_entries);
    g_armed = 0;
    ReleaseSRWLockExclusive(&g_lock);
    (void)UnregisterClassW(REACH_SLEEP_RESTORE_CLASS, GetModuleHandleW(nullptr));
}

void reach_sleep_restore_forget(HWND hwnd)
{
    if (hwnd == nullptr)
    {
        return;
    }
    AcquireSRWLockExclusive(&g_lock);
    for (size_t index = 0; index < g_entries.size(); ++index)
    {
        if (g_entries[index].hwnd == hwnd)
        {
            g_entries.erase(g_entries.begin() + index);
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}
