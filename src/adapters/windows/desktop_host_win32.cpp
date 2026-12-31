#include "desktop_host_internal.h"
#include "reach/adapters/windows/render_adapters.h"

#include "reach/adapters/windows/shell_session.h"

#include <new>

static const UINT_PTR REACH_DESKTOP_HOST_SYNC_TIMER = 0x381;
static const UINT REACH_DESKTOP_HOST_SYNC_DELAY_MS = 33;
static const UINT REACH_DESKTOP_HOST_REQUEST_SYNC = WM_APP + 0x321;
static const UINT REACH_DESKTOP_HOST_SHUTDOWN = WM_APP + 0x322;

static std::atomic<DWORD> g_desktop_host_compat_thread_id{0};

static const wchar_t *reach_desktop_host_progman_class(void)
{
    return L"Progman";
}

static const wchar_t *reach_desktop_host_workerw_class(void)
{
    return L"WorkerW";
}

static const wchar_t *reach_desktop_host_defview_class(void)
{
    return L"SHELLDLL_DefView";
}

static void reach_desktop_host_schedule_sync(reach_desktop_host *host, UINT delay_ms)
{
    if (host == nullptr)
    {
        return;
    }
    HWND progman = host->progman_hwnd.load();
    if (progman != nullptr && IsWindow(progman))
    {
        if (host->sync_scheduled)
        {
            return;
        }
        if (SetTimer(progman, REACH_DESKTOP_HOST_SYNC_TIMER, delay_ms, nullptr) != 0)
        {
            host->sync_scheduled = 1;
        }
    }
}

static void reach_desktop_host_notify_display_callback(reach_desktop_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_callback_gate_call(host->display_callbacks);
}

static reach_desktop_key reach_desktop_host_key(WPARAM key, bool ctrl)
{
    if (ctrl)
    {
        switch (key)
        {
        case 'A':
            return REACH_DESKTOP_KEY_SELECT_ALL;
        case 'C':
            return REACH_DESKTOP_KEY_COPY;
        case 'X':
            return REACH_DESKTOP_KEY_CUT;
        case 'V':
            return REACH_DESKTOP_KEY_PASTE;
        case 'Z':
            return REACH_DESKTOP_KEY_UNDO;
        default:
            return REACH_DESKTOP_KEY_NONE;
        }
    }
    switch (key)
    {
    case VK_F2:
        return REACH_DESKTOP_KEY_RENAME;
    case VK_F5:
        return REACH_DESKTOP_KEY_REFRESH;
    case VK_RETURN:
        return REACH_DESKTOP_KEY_ENTER;
    case VK_ESCAPE:
        return REACH_DESKTOP_KEY_ESCAPE;
    case VK_BACK:
        return REACH_DESKTOP_KEY_BACKSPACE;
    case VK_DELETE:
        return REACH_DESKTOP_KEY_DELETE;
    case VK_LEFT:
        return REACH_DESKTOP_KEY_LEFT;
    case VK_RIGHT:
        return REACH_DESKTOP_KEY_RIGHT;
    case VK_UP:
        return REACH_DESKTOP_KEY_UP;
    case VK_DOWN:
        return REACH_DESKTOP_KEY_DOWN;
    case VK_HOME:
        return REACH_DESKTOP_KEY_HOME;
    case VK_END:
        return REACH_DESKTOP_KEY_END;
    default:
        return REACH_DESKTOP_KEY_NONE;
    }
}

bool reach_desktop_host_take_key(reach_desktop_host *host, UINT message, WPARAM key, LPARAM lparam)
{
    const auto held = [](int modifier) { return (GetKeyState(modifier) & 0x8000) != 0; };
    if (host == nullptr || held(VK_LWIN) || held(VK_RWIN))
    {
        return false;
    }
    reach_ui_event event = {};
    event.type = REACH_UI_EVENT_DESKTOP_KEY;
    if (message == WM_CHAR)
    {
        if (held(VK_CONTROL) && !held(VK_MENU))
        {
            return false;
        }
        event.id = key >= L' ' && key != 0x7F ? REACH_DESKTOP_KEY_TEXT : REACH_DESKTOP_KEY_NONE;
        event.x = (int32_t)key;
    }
    else if (!held(VK_MENU) && !(held(VK_CONTROL) && held(VK_SHIFT)))
    {
        event.id = (uint32_t)reach_desktop_host_key(key, held(VK_CONTROL));
        event.modifiers = held(VK_SHIFT) ? REACH_UI_EVENT_MODIFIER_SHIFT : 0u;
    }
    if (event.id == REACH_DESKTOP_KEY_NONE)
    {
        return false;
    }
    event.modifiers |= (HIWORD(lparam) & KF_REPEAT) != 0 ? REACH_UI_EVENT_MODIFIER_REPEAT : 0u;
    reach_callback_gate_call(host->key_callbacks, event);
    return true;
}

static void reach_desktop_host_paint_background(HWND hwnd, HDC dc)
{
    RECT client = {};
    GetClientRect(hwnd, &client);
    FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
}

static void reach_desktop_host_resize_compat_windows(reach_desktop_host *host);

static LRESULT CALLBACK reach_desktop_host_compat_proc(HWND hwnd, UINT message, WPARAM wparam,
                                                       LPARAM lparam)
{
    if (message == WM_NCCREATE)
    {
        CREATESTRUCTW *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    reach_desktop_host *host =
        reinterpret_cast<reach_desktop_host *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    HWND progman = host != nullptr ? host->progman_hwnd.load() : nullptr;
    HWND defview_workerw = host != nullptr ? host->defview_workerw_hwnd.load() : nullptr;
    HWND defview = host != nullptr ? host->defview_hwnd.load() : nullptr;
    HWND workerw = host != nullptr ? host->workerw_hwnd.load() : nullptr;

    switch (message)
    {
    case WM_CLOSE:
        return 0;

    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        if (hwnd == workerw || hwnd == defview_workerw || hwnd == defview)
        {
            PAINTSTRUCT paint = {};
            HDC dc = BeginPaint(hwnd, &paint);
            if (dc != nullptr && hwnd == workerw)
            {
                reach_desktop_host_paint_background(hwnd, dc);
            }
            EndPaint(hwnd, &paint);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case REACH_DESKTOP_HOST_REQUEST_SYNC:
        reach_desktop_host_schedule_sync(host, REACH_DESKTOP_HOST_SYNC_DELAY_MS);
        return 0;

    case WM_WINDOWPOSCHANGING:
        if (hwnd == progman && lparam != 0)
        {
            WINDOWPOS *position = reinterpret_cast<WINDOWPOS *>(lparam);
            position->hwndInsertAfter = HWND_BOTTOM;
            position->flags &= ~SWP_NOZORDER;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_DISPLAYCHANGE:
        if (hwnd == progman)
        {
            reach_desktop_host_schedule_sync(host, REACH_DESKTOP_HOST_SYNC_DELAY_MS);
            reach_desktop_host_notify_display_callback(host);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_SETTINGCHANGE:
        if (hwnd == progman)
        {
            reach_desktop_host_publish_transparency_policy();
            reach_desktop_host_notify_display_callback(host);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_POWERBROADCAST:
        if (hwnd == progman && wparam == PBT_POWERSETTINGCHANGE)
        {
            reach_desktop_host_publish_transparency_policy();
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_KEYDOWN:
    case WM_CHAR:
        if (hwnd == progman && reach_desktop_host_take_key(host, message, wparam, lparam))
        {
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_NCHITTEST:
        return HTTRANSPARENT;

    case WM_PARENTNOTIFY:
        if (LOWORD(wparam) == WM_CREATE || LOWORD(wparam) == WM_DESTROY)
        {
            reach_desktop_host_schedule_sync(host, REACH_DESKTOP_HOST_SYNC_DELAY_MS);
            if (hwnd == workerw)
            {
                reach_desktop_host_notify_wallpaper_child_callback(
                    host, LOWORD(wparam) == WM_CREATE ? 1 : 0);
            }
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_TIMER:
        if (wparam == REACH_DESKTOP_HOST_SYNC_TIMER && host != nullptr)
        {
            KillTimer(hwnd, REACH_DESKTOP_HOST_SYNC_TIMER);
            host->sync_scheduled = 0;
            reach_desktop_host_resize_compat_windows(host);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

static void CALLBACK reach_desktop_host_winevent_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                      LONG object_id, LONG child_id,
                                                      DWORD event_thread, DWORD event_time)
{
    (void)hook;
    (void)event_thread;
    (void)event_time;

    if (object_id != OBJID_WINDOW)
    {
        return;
    }

    if (child_id == CHILDID_SELF && hwnd != nullptr)
    {
        reach_desktop_host_open_with_window_changed(hwnd, event);
    }

    if (event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_DESTROY)
    {
        DWORD host_thread_id = g_desktop_host_compat_thread_id.load();
        if (host_thread_id != 0)
        {
            PostThreadMessageW(host_thread_id, REACH_DESKTOP_HOST_REQUEST_SYNC, 0, 0);
        }
    }
}

static reach_result reach_desktop_host_start_winevent_hooks(reach_desktop_host *host)
{
    if (host->wpe_create_hook == nullptr)
    {
        host->wpe_create_hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr,
                                                reach_desktop_host_winevent_proc, 0, 0,
                                                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (host->wpe_destroy_hook == nullptr)
    {
        host->wpe_destroy_hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY,
                                                 nullptr, reach_desktop_host_winevent_proc, 0, 0,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    return host->wpe_create_hook != nullptr && host->wpe_destroy_hook != nullptr ? REACH_OK
                                                                                 : REACH_ERROR;
}

static void reach_desktop_host_stop_winevent_hooks(reach_desktop_host *host)
{
    reach_desktop_host_unhook_winevent(&host->wpe_create_hook);
    reach_desktop_host_unhook_winevent(&host->wpe_destroy_hook);
    reach_desktop_host_untrack_open_with();
}

static void reach_desktop_host_resize_compat_windows(reach_desktop_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    HWND progman = host->progman_hwnd.load();
    HWND workerw = host->workerw_hwnd.load();
    if (progman == nullptr || workerw == nullptr || !IsWindow(progman) || !IsWindow(workerw))
    {
        return;
    }

    int x = 0;
    int y = 0;
    int width = 1;
    int height = 1;
    reach_desktop_host_virtual_screen(&x, &y, &width, &height);

    // WORKAROUND: any z-order change makes win32k send a synthetic WM_MOUSEMOVE that re-shows a
    // pointer hidden while typing, so restack only when a window is below.
    if (GetWindow(progman, GW_HWNDNEXT) != nullptr)
    {
        SetWindowPos(progman, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    RECT progman_rect = {};
    if (!GetWindowRect(progman, &progman_rect) || progman_rect.left != x || progman_rect.top != y ||
        progman_rect.right - progman_rect.left != width ||
        progman_rect.bottom - progman_rect.top != height || !IsWindowVisible(progman))
    {
        SetWindowPos(progman, HWND_BOTTOM, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    RECT worker_rect = {};
    if (!GetWindowRect(workerw, &worker_rect) || worker_rect.left != x || worker_rect.top != y ||
        worker_rect.right - worker_rect.left != width ||
        worker_rect.bottom - worker_rect.top != height || !IsWindowVisible(workerw))
    {
        SetWindowPos(workerw, nullptr, x, y, width, height,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    HWND defview_workerw = host->defview_workerw_hwnd.load();
    if (defview_workerw != nullptr && IsWindow(defview_workerw))
    {
        RECT defview_worker_rect = {};
        if (!GetWindowRect(defview_workerw, &defview_worker_rect) ||
            defview_worker_rect.left != x || defview_worker_rect.top != y ||
            defview_worker_rect.right - defview_worker_rect.left != width ||
            defview_worker_rect.bottom - defview_worker_rect.top != height ||
            !IsWindowVisible(defview_workerw))
        {
            SetWindowPos(defview_workerw, nullptr, x, y, width, height,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    HWND defview = host->defview_hwnd.load();
    if (defview != nullptr && IsWindow(defview))
    {
        RECT defview_rect = {};
        if (!GetWindowRect(defview, &defview_rect) || defview_rect.left != x ||
            defview_rect.top != y || defview_rect.right - defview_rect.left != width ||
            defview_rect.bottom - defview_rect.top != height || !IsWindowVisible(defview))
        {
            SetWindowPos(defview, nullptr, 0, 0, width, height,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    reach_desktop_host_resize_wallpaper_children(host);
    reach_desktop_host_notify_display_callback(host);
}

static reach_result reach_desktop_host_create_compat_windows(reach_desktop_host *host)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (instance == nullptr)
    {
        return REACH_ERROR;
    }

    reach_result result = reach_desktop_host_register_class(
        instance, reach_desktop_host_progman_class(), reach_desktop_host_compat_proc);
    if (result != REACH_OK)
    {
        return result;
    }

    result = reach_desktop_host_register_class(instance, reach_desktop_host_workerw_class(),
                                               reach_desktop_host_compat_proc);
    if (result != REACH_OK)
    {
        return result;
    }

    result = reach_desktop_host_register_class(instance, reach_desktop_host_defview_class(),
                                               reach_desktop_host_compat_proc);
    if (result != REACH_OK)
    {
        return result;
    }

    int x = 0;
    int y = 0;
    int width = 1;
    int height = 1;
    reach_desktop_host_virtual_screen(&x, &y, &width, &height);

    DWORD progman_style = WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    DWORD progman_ex_style = WS_EX_TOOLWINDOW;

    HWND progman =
        CreateWindowExW(progman_ex_style, reach_desktop_host_progman_class(), L"Program Manager",
                        progman_style, x, y, width, height, nullptr, nullptr, instance, host);
    if (progman == nullptr)
    {
        return REACH_ERROR;
    }

    host->progman_hwnd.store(progman);
    ShowWindow(progman, SW_SHOWNOACTIVATE);
    SetWindowPos(progman, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    // WORKAROUND: SetShellWindow on the fake Progman makes win32k keep it bottom-most and activate
    // it when the foreground window minimizes, as for Explorer's.
    (void)reach_windows_shell_session_register_any_thread(progman);
    host->power_saving_notify = RegisterPowerSettingNotification(progman, &GUID_POWER_SAVING_STATUS,
                                                                 DEVICE_NOTIFY_WINDOW_HANDLE);
    reach_desktop_host_publish_transparency_policy();

    DWORD defview_worker_style =
        WS_POPUP | WS_VISIBLE | WS_DISABLED | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    DWORD defview_worker_ex_style =
        WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;

    HWND defview_workerw = CreateWindowExW(
        defview_worker_ex_style, reach_desktop_host_workerw_class(), L"", defview_worker_style, x,
        y, width, height, nullptr, nullptr, instance, host);
    if (defview_workerw == nullptr)
    {
        host->progman_hwnd.store(nullptr);
        DestroyWindow(progman);
        return REACH_ERROR;
    }

    HWND defview =
        CreateWindowExW(WS_EX_TRANSPARENT, reach_desktop_host_defview_class(), L"",
                        WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
                        0, width, height, defview_workerw, nullptr, instance, host);
    if (defview == nullptr)
    {
        DestroyWindow(defview_workerw);
        host->progman_hwnd.store(nullptr);
        DestroyWindow(progman);
        return REACH_ERROR;
    }

    DWORD worker_style = WS_POPUP | WS_VISIBLE | WS_DISABLED | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    DWORD worker_ex_style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;

    HWND workerw =
        CreateWindowExW(worker_ex_style, reach_desktop_host_workerw_class(), L"", worker_style, x,
                        y, width, height, nullptr, nullptr, instance, host);
    if (workerw == nullptr)
    {
        DestroyWindow(defview);
        DestroyWindow(defview_workerw);
        host->progman_hwnd.store(nullptr);
        DestroyWindow(progman);
        return REACH_ERROR;
    }

    host->defview_workerw_hwnd.store(defview_workerw);
    host->defview_hwnd.store(defview);
    host->workerw_hwnd.store(workerw);
    SetWindowPos(defview_workerw, HWND_BOTTOM, x, y, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowPos(workerw, defview_workerw, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (GetWindow(progman, GW_HWNDNEXT) != nullptr)
    {
        SetWindowPos(progman, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    result = reach_desktop_host_start_winevent_hooks(host);
    if (result != REACH_OK)
    {
        host->workerw_hwnd.store(nullptr);
        DestroyWindow(workerw);
        host->defview_hwnd.store(nullptr);
        DestroyWindow(defview);
        host->defview_workerw_hwnd.store(nullptr);
        DestroyWindow(defview_workerw);
        host->progman_hwnd.store(nullptr);
        DestroyWindow(progman);
        return result;
    }

    return REACH_OK;
}

static void reach_desktop_host_destroy_compat_windows(reach_desktop_host *host)
{
    reach_desktop_host_stop_winevent_hooks(host);

    HWND progman = host->progman_hwnd.load();
    if (progman != nullptr && IsWindow(progman))
    {
        KillTimer(progman, REACH_DESKTOP_HOST_SYNC_TIMER);
    }
    host->sync_scheduled = 0;

    if (host->power_saving_notify != nullptr)
    {
        UnregisterPowerSettingNotification(host->power_saving_notify);
        host->power_saving_notify = nullptr;
    }

    HWND workerw = host->workerw_hwnd.exchange(nullptr);
    if (workerw != nullptr)
    {
        DestroyWindow(workerw);
    }

    HWND defview = host->defview_hwnd.exchange(nullptr);
    if (defview != nullptr)
    {
        DestroyWindow(defview);
    }

    HWND defview_workerw = host->defview_workerw_hwnd.exchange(nullptr);
    if (defview_workerw != nullptr)
    {
        DestroyWindow(defview_workerw);
    }

    progman = host->progman_hwnd.exchange(nullptr);
    if (progman != nullptr)
    {
        DestroyWindow(progman);
    }
}

static DWORD WINAPI reach_desktop_host_compat_thread_proc(void *param)
{
    reach_desktop_host *host = static_cast<reach_desktop_host *>(param);
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    DWORD thread_id = GetCurrentThreadId();
    host->host_thread_id.store(thread_id);
    g_desktop_host_compat_thread_id.store(thread_id);

    reach_result create_result = reach_desktop_host_create_compat_windows(host);
    host->host_create_result.store(create_result);
    if (host->host_ready_event != nullptr)
    {
        SetEvent(host->host_ready_event);
    }

    if (create_result != REACH_OK)
    {
        reach_desktop_host_destroy_compat_windows(host);
        g_desktop_host_compat_thread_id.store(0);
        return 1;
    }

    reach_desktop_host_schedule_sync(host, REACH_DESKTOP_HOST_SYNC_DELAY_MS);

    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (message.message == REACH_DESKTOP_HOST_REQUEST_SYNC)
        {
            reach_desktop_host_schedule_sync(host, REACH_DESKTOP_HOST_SYNC_DELAY_MS);
            continue;
        }
        if (message.message == REACH_DESKTOP_HOST_SHUTDOWN)
        {
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    reach_desktop_host_destroy_compat_windows(host);
    g_desktop_host_compat_thread_id.store(0);
    return 0;
}

static reach_window_id reach_desktop_host_shell_window(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : reinterpret_cast<reach_window_id>(host->progman_hwnd.load());
}

static reach_window_id reach_desktop_host_wallpaper_window(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : reinterpret_cast<reach_window_id>(host->workerw_hwnd.load());
}

static reach_window_id reach_desktop_host_parking_reference(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : reinterpret_cast<reach_window_id>(host->focus_barrier_hwnd.load());
}

static reach_window_id reach_desktop_host_primary_surface(const reach_desktop_host *host)
{
    return host == nullptr ? 0
                           : reinterpret_cast<reach_window_id>(host->primary_surface_hwnd.load());
}

static reach_result reach_desktop_host_set_raised(reach_desktop_host *host, int32_t raised)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    HWND workerw = host->workerw_hwnd.load();
    HWND defview_workerw = host->defview_workerw_hwnd.load();
    HWND barrier = host->focus_barrier_hwnd.load();
    if (workerw == nullptr || !IsWindow(workerw) || defview_workerw == nullptr ||
        !IsWindow(defview_workerw) || barrier == nullptr || !IsWindow(barrier))
    {
        return REACH_ERROR;
    }
    host->wallpaper_raised.store(raised != 0 ? 1 : 0);
    return REACH_OK;
}

static void reach_desktop_host_request_sync(reach_desktop_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    DWORD thread_id = host->host_thread_id.load();
    if (thread_id != 0)
    {
        PostThreadMessageW(thread_id, REACH_DESKTOP_HOST_REQUEST_SYNC, 0, 0);
    }
}

static void reach_desktop_host_set_display_callback(
    reach_desktop_host *host, reach_desktop_host_display_callback_on_worker callback_on_worker,
    void *user)
{
    if (host == nullptr)
    {
        return;
    }
    if (callback_on_worker == nullptr)
    {
        reach_callback_gate_close(host->display_callbacks);
    }
    else
    {
        reach_callback_gate_open(host->display_callbacks, callback_on_worker, user);
    }
}

static void reach_desktop_host_set_wallpaper_child_callback(
    reach_desktop_host *host,
    reach_desktop_host_wallpaper_child_callback_on_worker callback_on_worker, void *user)
{
    if (host == nullptr)
    {
        return;
    }
    if (callback_on_worker == nullptr)
    {
        reach_callback_gate_close(host->wallpaper_child_callbacks);
    }
    else
    {
        reach_callback_gate_open(host->wallpaper_child_callbacks, callback_on_worker, user);
    }
}

static void
reach_desktop_host_set_key_callback(reach_desktop_host *host,
                                    reach_desktop_host_key_callback_any_thread callback_any_thread,
                                    void *user)
{
    if (host == nullptr)
    {
        return;
    }
    if (callback_any_thread == nullptr)
    {
        reach_callback_gate_close(host->key_callbacks);
    }
    else
    {
        reach_callback_gate_open(host->key_callbacks, callback_any_thread, user);
    }
}

static void reach_desktop_host_destroy(reach_desktop_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_desktop_host_set_display_callback(host, nullptr, nullptr);
    reach_desktop_host_set_wallpaper_child_callback(host, nullptr, nullptr);
    reach_desktop_host_set_key_callback(host, nullptr, nullptr);

    host->primary_surface_hwnd.store(nullptr);
    for (HWND surface : host->surfaces)
    {
        if (surface != nullptr && IsWindow(surface))
        {
            DestroyWindow(surface);
        }
    }
    host->surfaces.clear();
    HWND focus_barrier = host->focus_barrier_hwnd.exchange(nullptr);
    if (focus_barrier != nullptr && IsWindow(focus_barrier))
    {
        DestroyWindow(focus_barrier);
    }

    if (host->host_thread != nullptr)
    {
        DWORD thread_id = host->host_thread_id.load();
        if (thread_id != 0)
        {
            PostThreadMessageW(thread_id, REACH_DESKTOP_HOST_SHUTDOWN, 0, 0);
        }
        WaitForSingleObject(host->host_thread, INFINITE);
        CloseHandle(host->host_thread);
        host->host_thread = nullptr;
        host->host_thread_id.store(0);
    }

    delete host;
}

reach_result reach_windows_create_desktop_host(reach_desktop_host_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_desktop_host *host = new (std::nothrow) reach_desktop_host();
    if (host == nullptr)
    {
        return REACH_ERROR;
    }

    host->host_ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (host->host_ready_event == nullptr)
    {
        delete host;
        return REACH_ERROR;
    }

    host->host_thread =
        CreateThread(nullptr, 0, reach_desktop_host_compat_thread_proc, host, 0, nullptr);
    if (host->host_thread == nullptr)
    {
        CloseHandle(host->host_ready_event);
        host->host_ready_event = nullptr;
        delete host;
        return REACH_ERROR;
    }

    WaitForSingleObject(host->host_ready_event, INFINITE);
    CloseHandle(host->host_ready_event);
    host->host_ready_event = nullptr;

    reach_result create_result = static_cast<reach_result>(host->host_create_result.load());
    if (create_result != REACH_OK)
    {
        WaitForSingleObject(host->host_thread, INFINITE);
        CloseHandle(host->host_thread);
        host->host_thread = nullptr;
        delete host;
        return create_result;
    }

    reach_result surface_result = reach_desktop_host_sync_initial_monitors(host);
    if (surface_result != REACH_OK)
    {
        reach_desktop_host_destroy(host);
        return surface_result;
    }

    out_port->host = host;
    out_port->ops.shell_window = reach_desktop_host_shell_window;
    out_port->ops.wallpaper_window = reach_desktop_host_wallpaper_window;
    out_port->ops.parking_reference = reach_desktop_host_parking_reference;
    out_port->ops.primary_surface = reach_desktop_host_primary_surface;
    out_port->ops.set_raised = reach_desktop_host_set_raised;
    out_port->ops.sync_monitors = reach_desktop_host_sync_monitors;
    out_port->ops.request_sync = reach_desktop_host_request_sync;
    out_port->ops.set_display_callback = reach_desktop_host_set_display_callback;
    out_port->ops.set_wallpaper_child_callback = reach_desktop_host_set_wallpaper_child_callback;
    out_port->ops.set_key_callback = reach_desktop_host_set_key_callback;
    out_port->ops.destroy = reach_desktop_host_destroy;
    return REACH_OK;
}
