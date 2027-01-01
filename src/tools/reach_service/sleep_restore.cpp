#include "sleep_restore.h"

#include "window_actions.h"
#include "window_placement.h"

#include <string.h>
#include <string>

static const wchar_t *REACH_SLEEP_RESTORE_CLASS = L"ReachSleepRestoreWindow";
static const ULONGLONG REACH_SLEEP_RESTORE_ARMED_MS = 15000;
static const UINT_PTR REACH_SLEEP_RESTORE_TIMER_ID = 1;
static const UINT REACH_SLEEP_RESTORE_RETRY_MS = 250;
static const int32_t REACH_SLEEP_RESTORE_MAX_ATTEMPTS = 4;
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
    int32_t attempts;
    std::wstring device;
    RECT monitor;
    RECT work;
};

struct reach_sleep_restore_monitor_search
{
    const std::wstring *device;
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
static int32_t g_display_off;
static ULONGLONG g_armed_tick;

static std::wstring reach_sleep_restore_monitor_identity(const wchar_t *device)
{
    DISPLAY_DEVICEW panel = {};
    panel.cb = sizeof(panel);
    if (EnumDisplayDevicesW(device, 0, &panel, EDD_GET_DEVICE_INTERFACE_NAME) &&
        panel.DeviceID[0] != L'\0')
    {
        return panel.DeviceID;
    }
    return device != nullptr ? device : L"";
}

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
    const std::wstring identity = reach_sleep_restore_monitor_identity(info.szDevice);
    if (search->device != nullptr && lstrcmpiW(identity.c_str(), search->device->c_str()) == 0)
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

static int32_t reach_sleep_restore_record_attempt(HWND hwnd)
{
    int32_t attempts = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (reach_sleep_restore_entry &entry : g_entries)
    {
        if (entry.hwnd == hwnd)
        {
            entry.attempts += 1;
            attempts = entry.attempts;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return attempts;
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
        entry.device = reach_sleep_restore_monitor_identity(info.szDevice);
        entry.monitor = info.rcMonitor;
        entry.work = info.rcWork;
        if (!entry.device.empty())
        {
            entries.push_back(entry);
        }
    }
    if (g_window != nullptr)
    {
        (void)KillTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID);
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
    placement.flags =
        reach_window_placement_needs_direct_call(entry->hwnd) ? 0 : WPF_ASYNCWINDOWPLACEMENT;
    placement.showCmd = SW_SHOWMAXIMIZED;
    (void)reach_window_placement_set_normal(entry->hwnd, &placement, &entry->normal);
}

static int32_t reach_sleep_restore_move(const reach_sleep_restore_entry *entry)
{
    RECT frame = {};
    if (!reach_window_placement_frame(entry->hwnd, &frame))
    {
        return 0;
    }
    if (!IsZoomed(entry->hwnd) && reach_sleep_restore_rect_near(frame, entry->frame))
    {
        return 0;
    }
    const RECT borders = reach_sleep_restore_borders(entry->hwnd);
    RECT target = {entry->frame.left - borders.left, entry->frame.top - borders.top,
                   entry->frame.right + borders.right, entry->frame.bottom + borders.bottom};
    if (IsZoomed(entry->hwnd))
    {
        WINDOWPLACEMENT placement = {};
        placement.length = sizeof(placement);
        if (!GetWindowPlacement(entry->hwnd, &placement))
        {
            return 0;
        }
        placement.flags =
            reach_window_placement_needs_direct_call(entry->hwnd) ? 0 : WPF_ASYNCWINDOWPLACEMENT;
        placement.showCmd = SW_SHOWNOACTIVATE;
        (void)reach_window_placement_set_normal(entry->hwnd, &placement, &target);
        return 1;
    }
    const UINT delivery =
        reach_window_placement_needs_direct_call(entry->hwnd) ? 0u : SWP_ASYNCWINDOWPOS;
    const DPI_AWARENESS_CONTEXT own = reach_window_placement_enter_app_scale(entry->hwnd, &target);
    (void)SetWindowPos(entry->hwnd, nullptr, target.left, target.top, target.right - target.left,
                       target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE | delivery);
    reach_window_placement_leave_app_scale(own);
    return 1;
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
    int32_t needs_retry = 0;
    for (const reach_sleep_restore_entry &entry : entries)
    {
        if (!reach_sleep_restore_identity_matches(&entry))
        {
            reach_sleep_restore_forget(entry.hwnd);
            continue;
        }
        reach_sleep_restore_monitor_search search = {};
        search.device = &entry.device;
        EnumDisplayMonitors(nullptr, nullptr, reach_sleep_restore_monitor_proc,
                            reinterpret_cast<LPARAM>(&search));
        if (search.found == nullptr || !EqualRect(&search.info.rcMonitor, &entry.monitor))
        {
            continue;
        }
        const int32_t waiting_for_work_area =
            (search.info.dwFlags & MONITORINFOF_PRIMARY) != 0 &&
            !EqualRect(&entry.work, &entry.monitor) &&
            EqualRect(&search.info.rcWork, &search.info.rcMonitor);
        if (waiting_for_work_area)
        {
            continue;
        }
        if (!IsWindowVisible(entry.hwnd) || IsIconic(entry.hwnd) || IsHungAppWindow(entry.hwnd) ||
            entry.hwnd == manipulated)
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
            const RECT expected_frame =
                EqualRect(&search.info.rcWork, &entry.work) ? entry.frame : search.info.rcWork;
            const int32_t maximized = IsZoomed(entry.hwnd);
            const int32_t refit =
                maximized &&
                (MonitorFromWindow(entry.hwnd, MONITOR_DEFAULTTONEAREST) != search.found ||
                 !reach_sleep_restore_rect_near(frame, expected_frame));
            const int32_t restore_normal =
                !maximized || !reach_sleep_restore_rect_near(normal, entry.normal);
            if (refit)
            {
                reach_window_placement_refit_maximized(entry.hwnd, expected_frame);
            }
            if (restore_normal)
            {
                reach_sleep_restore_maximize(&entry);
            }
            if (refit || restore_normal)
            {
                if (reach_sleep_restore_record_attempt(entry.hwnd) >=
                    REACH_SLEEP_RESTORE_MAX_ATTEMPTS)
                {
                    reach_sleep_restore_forget(entry.hwnd);
                }
                else
                {
                    needs_retry = 1;
                }
            }
            else if (entry.attempts > 0)
            {
                reach_sleep_restore_forget(entry.hwnd);
            }
            continue;
        }
        if (reach_sleep_restore_move(&entry))
        {
            if (reach_sleep_restore_record_attempt(entry.hwnd) >= REACH_SLEEP_RESTORE_MAX_ATTEMPTS)
            {
                reach_sleep_restore_forget(entry.hwnd);
            }
            else
            {
                needs_retry = 1;
            }
        }
        else if (entry.attempts > 0)
        {
            reach_sleep_restore_forget(entry.hwnd);
        }
    }

    int32_t remaining = 0;
    AcquireSRWLockExclusive(&g_lock);
    remaining = !g_entries.empty() ? 1 : 0;
    if (!remaining)
    {
        g_armed = 0;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (g_window != nullptr)
    {
        if (needs_retry && remaining)
        {
            (void)SetTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID, REACH_SLEEP_RESTORE_RETRY_MS,
                           nullptr);
        }
        else
        {
            (void)KillTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID);
        }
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
        if (g_window != nullptr)
        {
            (void)KillTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID);
        }
        return;
    }
    if (GetTickCount64() - tick > REACH_SLEEP_RESTORE_ARMED_MS)
    {
        if (g_window != nullptr)
        {
            (void)KillTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID);
        }
        AcquireSRWLockExclusive(&g_lock);
        std::vector<reach_sleep_restore_entry>().swap(g_entries);
        g_armed = 0;
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    reach_sleep_restore_pass();
}

static void reach_sleep_restore_arm(void)
{
    AcquireSRWLockExclusive(&g_lock);
    g_display_off = 0;
    if (!g_armed && !g_entries.empty())
    {
        g_armed = 1;
        g_armed_tick = GetTickCount64();
    }
    ReleaseSRWLockExclusive(&g_lock);
    reach_sleep_restore_settle();
}

static LRESULT CALLBACK reach_sleep_restore_window_proc(HWND hwnd, UINT message, WPARAM wParam,
                                                        LPARAM lParam)
{
    if (message == WM_POWERBROADCAST)
    {
        if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0)
        {
            const POWERBROADCAST_SETTING *setting =
                reinterpret_cast<const POWERBROADCAST_SETTING *>(lParam);
            if (IsEqualGUID(setting->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) &&
                setting->DataLength >= sizeof(DWORD))
            {
                DWORD state = 0;
                memcpy(&state, setting->Data, sizeof(state));
                if (state == 0)
                {
                    int32_t should_snapshot = 0;
                    AcquireSRWLockExclusive(&g_lock);
                    if (!g_display_off)
                    {
                        g_display_off = 1;
                        should_snapshot = 1;
                    }
                    ReleaseSRWLockExclusive(&g_lock);
                    if (should_snapshot)
                    {
                        reach_sleep_restore_snapshot();
                    }
                }
                else if (state == 1)
                {
                    reach_sleep_restore_arm();
                }
            }
            return TRUE;
        }
        if (wParam == PBT_APMSUSPEND)
        {
            int32_t should_snapshot = 0;
            AcquireSRWLockExclusive(&g_lock);
            should_snapshot = !g_display_off || g_entries.empty();
            ReleaseSRWLockExclusive(&g_lock);
            if (should_snapshot)
            {
                reach_sleep_restore_snapshot();
            }
            return TRUE;
        }
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND ||
            wParam == PBT_APMRESUMECRITICAL)
        {
            reach_sleep_restore_arm();
            return TRUE;
        }
    }
    if (message == WM_TIMER && wParam == REACH_SLEEP_RESTORE_TIMER_ID)
    {
        reach_sleep_restore_settle();
        return 0;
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
    HPOWERNOTIFY suspend_notification =
        g_window != nullptr
            ? RegisterSuspendResumeNotification(g_window, DEVICE_NOTIFY_WINDOW_HANDLE)
            : nullptr;
    HPOWERNOTIFY display_notification =
        g_window != nullptr
            ? RegisterPowerSettingNotification(g_window, &GUID_CONSOLE_DISPLAY_STATE,
                                               DEVICE_NOTIFY_WINDOW_HANDLE)
            : nullptr;
    if (g_window == nullptr || suspend_notification == nullptr || display_notification == nullptr)
    {
        if (display_notification != nullptr)
        {
            (void)UnregisterPowerSettingNotification(display_notification);
        }
        if (suspend_notification != nullptr)
        {
            (void)UnregisterSuspendResumeNotification(suspend_notification);
        }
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
        int32_t quit = 0;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                quit = 1;
                break;
            }
            DispatchMessageW(&message);
        }
        if (quit)
        {
            break;
        }
    }
    (void)KillTimer(g_window, REACH_SLEEP_RESTORE_TIMER_ID);
    (void)UnregisterPowerSettingNotification(display_notification);
    (void)UnregisterSuspendResumeNotification(suspend_notification);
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
    g_display_off = 0;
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
