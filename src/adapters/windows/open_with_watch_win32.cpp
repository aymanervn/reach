#include "desktop_host_internal.h"
#include "open_with_dialog_win32.h"

static HWINEVENTHOOK g_open_with_location_hook = nullptr;
static HWND g_open_with_dialog = nullptr;

static int32_t reach_desktop_host_is_open_with_dialog(HWND hwnd)
{
    wchar_t class_name[32] = {};
    if (GetClassNameW(hwnd, class_name, 32) == 0 ||
        !reach_open_with_dialog_class_matches(class_name))
    {
        return 0;
    }

    wchar_t path[512] = {};
    return reach_desktop_host_process_path(hwnd, path, 512) &&
           reach_open_with_dialog_identity_matches(class_name, path);
}

// WORKAROUND: OpenWith.exe can place its dialog outside its monitor's work area; Reach moves it
// onto the work area of the monitor under the cursor.
static void reach_desktop_host_recentre_open_with(HWND hwnd)
{
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
    {
        return;
    }

    RECT window_rect = {};
    if (!GetWindowRect(hwnd, &window_rect))
    {
        return;
    }

    MONITORINFO visible = {};
    visible.cbSize = sizeof(visible);
    MONITORINFO target = {};
    target.cbSize = sizeof(target);
    POINT cursor = {};
    if (!GetMonitorInfoW(MonitorFromRect(&window_rect, MONITOR_DEFAULTTONEAREST), &visible) ||
        !GetCursorPos(&cursor) ||
        !GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &target))
    {
        return;
    }

    RECT placed = {};
    if (reach_open_with_dialog_placement(&window_rect, &visible.rcWork, &target.rcWork, &placed))
    {
        SetWindowPos(hwnd, nullptr, placed.left, placed.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
}

void reach_desktop_host_unhook_winevent(HWINEVENTHOOK *hook)
{
    if (hook != nullptr && *hook != nullptr)
    {
        UnhookWinEvent(*hook);
        *hook = nullptr;
    }
}

void reach_desktop_host_untrack_open_with(void)
{
    reach_desktop_host_unhook_winevent(&g_open_with_location_hook);
    g_open_with_dialog = nullptr;
}

static void CALLBACK reach_desktop_host_open_with_moved(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                        LONG object_id, LONG child_id,
                                                        DWORD event_thread, DWORD event_time)
{
    (void)hook;
    (void)event_thread;
    (void)event_time;

    if (event == EVENT_OBJECT_LOCATIONCHANGE && object_id == OBJID_WINDOW &&
        child_id == CHILDID_SELF && hwnd != nullptr && hwnd == g_open_with_dialog)
    {
        reach_desktop_host_recentre_open_with(hwnd);
    }
}

static void reach_desktop_host_track_open_with(HWND hwnd)
{
    if (!reach_desktop_host_is_open_with_dialog(hwnd))
    {
        return;
    }

    DWORD process_id = 0;
    GetWindowThreadProcessId(hwnd, &process_id);
    if (process_id == 0)
    {
        return;
    }

    reach_desktop_host_untrack_open_with();
    g_open_with_location_hook =
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
                        reach_desktop_host_open_with_moved, process_id, 0, WINEVENT_OUTOFCONTEXT);
    if (g_open_with_location_hook != nullptr)
    {
        g_open_with_dialog = hwnd;
    }
}

void reach_desktop_host_open_with_window_changed(HWND hwnd, DWORD event)
{
    if (event == EVENT_OBJECT_CREATE)
    {
        reach_desktop_host_track_open_with(hwnd);
    }
    else if (event == EVENT_OBJECT_DESTROY && hwnd == g_open_with_dialog)
    {
        reach_desktop_host_untrack_open_with();
    }
}
