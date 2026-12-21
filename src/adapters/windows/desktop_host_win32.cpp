#include "windows_adapters_internal.h"
#include "open_with_dialog_win32.h"

#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/shell_session.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <new>
#include <vector>
#include <wchar.h>

static const UINT_PTR REACH_DESKTOP_HOST_SYNC_TIMER = 0x381;
static const UINT REACH_DESKTOP_HOST_SYNC_DELAY_MS = 33;
static const UINT REACH_DESKTOP_HOST_REQUEST_SYNC = WM_APP + 0x321;
static const UINT REACH_DESKTOP_HOST_SHUTDOWN = WM_APP + 0x322;

struct reach_desktop_host
{
    std::atomic<HWND> progman_hwnd{nullptr};
    std::atomic<HWND> defview_workerw_hwnd{nullptr};
    std::atomic<HWND> defview_hwnd{nullptr};
    std::atomic<HWND> workerw_hwnd{nullptr};
    std::atomic<HWND> focus_barrier_hwnd{nullptr};
    std::atomic<HWND> primary_surface_hwnd{nullptr};
    std::mutex display_callback_mutex;
    reach_desktop_host_display_callback display_callback = nullptr;
    void *display_callback_user = nullptr;
    std::mutex wallpaper_child_callback_mutex;
    reach_desktop_host_wallpaper_child_callback wallpaper_child_callback = nullptr;
    void *wallpaper_child_callback_user = nullptr;
    HWINEVENTHOOK wpe_create_hook = nullptr;
    HWINEVENTHOOK wpe_destroy_hook = nullptr;
    HPOWERNOTIFY power_saving_notify = nullptr;
    HANDLE host_thread = nullptr;
    HANDLE host_ready_event = nullptr;
    std::atomic<DWORD> host_thread_id{0};
    std::atomic<int32_t> host_create_result{REACH_ERROR};
    int32_t sync_scheduled = 0;
    int32_t positioning_surfaces = 0;
    std::vector<HWND> surfaces;
};

static std::atomic<DWORD> g_desktop_host_compat_thread_id{0};
static HWINEVENTHOOK g_open_with_location_hook = nullptr;
static HWND g_open_with_dialog = nullptr;

// WORKAROUND: DWM draws host backdrop brushes black until WNF_IMSN_TRANSPARENCYPOLICY is 1, and
// only Explorer's immersive shell publishes it.
static void reach_desktop_host_publish_transparency_policy(void)
{
    static const ULONGLONG wnf_imsn_transparency_policy = 0x0F950324A3BC4035ull;
    static int32_t published = -1;

    DWORD transparency = 1;
    DWORD size = sizeof(transparency);
    (void)RegGetValueW(HKEY_CURRENT_USER,
                       L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                       L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &size);
    HIGHCONTRASTW high_contrast = {sizeof(high_contrast)};
    bool high_contrast_on =
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high_contrast), &high_contrast, 0) &&
        (high_contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    SYSTEM_POWER_STATUS power = {};
    bool battery_saver_on = GetSystemPowerStatus(&power) && power.SystemStatusFlag != 0;

    DWORD allowed = transparency != 0 && !high_contrast_on && !battery_saver_on ? 1u : 0u;
    if (published == static_cast<int32_t>(allowed))
    {
        return;
    }

    typedef LONG(NTAPI * reach_publish_wnf_fn)(ULONGLONG, const void *, const void *, ULONG,
                                               const void *);
    reach_publish_wnf_fn publish = reinterpret_cast<reach_publish_wnf_fn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlPublishWnfStateData"));
    if (publish != nullptr &&
        publish(wnf_imsn_transparency_policy, nullptr, &allowed, sizeof(allowed), nullptr) >= 0)
    {
        published = static_cast<int32_t>(allowed);
    }
}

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

static const wchar_t *reach_desktop_host_surface_class(void)
{
    return L"ReachDesktopSurface";
}

static const wchar_t *reach_desktop_host_focus_barrier_class(void)
{
    return L"ReachDesktopFocusBarrier";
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
    reach_desktop_host_display_callback callback = nullptr;
    void *user = nullptr;
    {
        std::lock_guard<std::mutex> lock(host->display_callback_mutex);
        callback = host->display_callback;
        user = host->display_callback_user;
    }
    if (callback != nullptr)
    {
        callback(user);
    }
}

static void reach_desktop_host_notify_wallpaper_child_callback(reach_desktop_host *host,
                                                               int32_t created)
{
    if (host == nullptr)
    {
        return;
    }
    reach_desktop_host_wallpaper_child_callback callback = nullptr;
    void *user = nullptr;
    {
        std::lock_guard<std::mutex> lock(host->wallpaper_child_callback_mutex);
        callback = host->wallpaper_child_callback;
        user = host->wallpaper_child_callback_user;
    }
    if (callback != nullptr)
    {
        callback(user, created);
    }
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

static LRESULT CALLBACK reach_desktop_surface_proc(HWND hwnd, UINT message, WPARAM wparam,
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

    switch (message)
    {
    case WM_CLOSE:
        return 0;

    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_ERASEBKGND:
        return 1;

    case WM_NCHITTEST:
        return HTCLIENT;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        if (host != nullptr)
        {
            HWND progman = host->progman_hwnd.load();
            if (progman != nullptr && IsWindow(progman) && GetForegroundWindow() != progman)
            {
                (void)SetForegroundWindow(progman);
            }
        }
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT)
        {
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            return TRUE;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_WINDOWPOSCHANGING:
        if (lparam != 0 && (host == nullptr || !host->positioning_surfaces))
        {
            WINDOWPOS *position = reinterpret_cast<WINDOWPOS *>(lparam);
            position->flags |= SWP_NOZORDER;
        }
        return 0;

    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

static LRESULT CALLBACK reach_desktop_focus_barrier_proc(HWND hwnd, UINT message, WPARAM wparam,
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

    switch (message)
    {
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, message, wparam, lparam);

    case WM_CLOSE:
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_NCHITTEST:
        return HTTRANSPARENT;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_WINDOWPOSCHANGING:
        if (host != nullptr && !host->positioning_surfaces && lparam != 0)
        {
            WINDOWPOS *position = reinterpret_cast<WINDOWPOS *>(lparam);
            position->flags |= SWP_NOZORDER;
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

static reach_result reach_desktop_host_register_class(HINSTANCE instance, const wchar_t *class_name,
                                                      WNDPROC proc)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = class_name;

    ATOM atom = RegisterClassExW(&wc);
    if (atom == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_desktop_host_virtual_screen(int *out_x, int *out_y, int *out_width,
                                              int *out_height)
{
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    if (width <= 0)
    {
        x = 0;
        width = GetSystemMetrics(SM_CXSCREEN);
    }
    if (height <= 0)
    {
        y = 0;
        height = GetSystemMetrics(SM_CYSCREEN);
    }
    if (width <= 0)
    {
        width = 1;
    }
    if (height <= 0)
    {
        height = 1;
    }

    if (out_x != nullptr)
    {
        *out_x = x;
    }
    if (out_y != nullptr)
    {
        *out_y = y;
    }
    if (out_width != nullptr)
    {
        *out_width = width;
    }
    if (out_height != nullptr)
    {
        *out_height = height;
    }
}

static int32_t reach_desktop_host_process_path(HWND hwnd, wchar_t *path, DWORD path_count)
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(hwnd, &process_id);
    if (process_id == 0)
    {
        return 0;
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return 0;
    }

    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &path_count);
    CloseHandle(process);
    return ok && path[0] != 0;
}

static int32_t reach_desktop_host_process_basename_matches(HWND hwnd, const wchar_t *name_a,
                                                           const wchar_t *name_b)
{
    wchar_t path[512] = {};
    if (!reach_desktop_host_process_path(hwnd, path, 512))
    {
        return 0;
    }

    const wchar_t *base = wcsrchr(path, L'\\');
    base = base != nullptr ? base + 1 : path;
    return lstrcmpiW(base, name_a) == 0 || lstrcmpiW(base, name_b) == 0;
}

static int32_t reach_desktop_host_is_wallpaper_engine_child(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return 0;
    }

    wchar_t class_name[128] = {};
    wchar_t title[128] = {};
    GetClassNameW(hwnd, class_name, 128);
    GetWindowTextW(hwnd, title, 128);

    int32_t candidate = (lstrcmpiW(class_name, L"WPEDesktopDX11Window") == 0 &&
                         lstrcmpW(title, L"WPELiveWallpaper") == 0) ||
                        (lstrcmpiW(class_name, L"WPEVideoWallpaper") == 0 &&
                         lstrcmpW(title, L"WPEVideoWallpaper") == 0);
    if (!candidate)
    {
        return 0;
    }

    return reach_desktop_host_process_basename_matches(hwnd, L"wallpaper32.exe",
                                                       L"wallpaper64.exe");
}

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

static void reach_desktop_host_unhook_winevent(HWINEVENTHOOK *hook)
{
    if (hook != nullptr && *hook != nullptr)
    {
        UnhookWinEvent(*hook);
        *hook = nullptr;
    }
}

static void reach_desktop_host_untrack_open_with(void)
{
    reach_desktop_host_unhook_winevent(&g_open_with_location_hook);
    g_open_with_dialog = nullptr;
}

static void CALLBACK reach_desktop_host_winevent_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                      LONG object_id, LONG child_id,
                                                      DWORD event_thread, DWORD event_time);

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
                        reach_desktop_host_winevent_proc, process_id, 0, WINEVENT_OUTOFCONTEXT);
    if (g_open_with_location_hook != nullptr)
    {
        g_open_with_dialog = hwnd;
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

    if (event == EVENT_OBJECT_LOCATIONCHANGE)
    {
        if (child_id == CHILDID_SELF && hwnd != nullptr && hwnd == g_open_with_dialog)
        {
            reach_desktop_host_recentre_open_with(hwnd);
        }
        return;
    }

    if (child_id == CHILDID_SELF && hwnd != nullptr)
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

static int32_t reach_desktop_host_attach_wallpaper_engine_child(reach_desktop_host *host, HWND hwnd)
{
    HWND workerw = host != nullptr ? host->workerw_hwnd.load() : nullptr;
    if (hwnd == nullptr || !IsWindow(hwnd) || workerw == nullptr || !IsWindow(workerw))
    {
        return 0;
    }

    int32_t changed = 0;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    // WORKAROUND: Wallpaper Engine hides this window to pause while occluded; forcing WS_VISIBLE
    // fights it and flashes Reach's wallpaper.
    LONG_PTR desired_style = (style | WS_CHILD) & ~WS_POPUP;
    if (desired_style != style)
    {
        SetWindowLongPtrW(hwnd, GWL_STYLE, desired_style);
        changed = 1;
    }

    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    LONG_PTR desired_ex_style = ex_style & ~WS_EX_TOPMOST;
    if (desired_ex_style != ex_style)
    {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, desired_ex_style);
    }

    if (GetParent(hwnd) != workerw)
    {
        SetParent(hwnd, workerw);
        reach_desktop_host_notify_wallpaper_child_callback(host, 1);
        changed = 1;
    }

    return changed;
}

static void reach_desktop_host_size_wallpaper_engine_child(reach_desktop_host *host, HWND hwnd,
                                                           const RECT *worker_client,
                                                           int32_t force_frame_changed)
{
    HWND workerw = host != nullptr ? host->workerw_hwnd.load() : nullptr;
    if (hwnd == nullptr || worker_client == nullptr || workerw == nullptr || !IsWindow(hwnd))
    {
        return;
    }

    int width = worker_client->right - worker_client->left;
    int height = worker_client->bottom - worker_client->top;
    if (width <= 0)
    {
        width = 1;
    }
    if (height <= 0)
    {
        height = 1;
    }

    RECT window_rect = {};
    RECT worker_rect = {};
    int32_t needs_position = 1;
    if (GetWindowRect(hwnd, &window_rect) && GetWindowRect(workerw, &worker_rect))
    {
        needs_position = window_rect.left != worker_rect.left ||
                         window_rect.top != worker_rect.top ||
                         window_rect.right - window_rect.left != width ||
                         window_rect.bottom - window_rect.top != height;
    }

    if (!needs_position && !force_frame_changed)
    {
        return;
    }

    UINT flags = SWP_NOACTIVATE;
    if (force_frame_changed)
    {
        flags |= SWP_FRAMECHANGED;
    }
    else
    {
        flags |= SWP_NOZORDER;
    }

    SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, width, height, flags);
}

struct reach_desktop_host_wallpaper_enum
{
    reach_desktop_host *host;
    RECT worker_client;
};

static BOOL CALLBACK reach_desktop_host_resize_child_proc(HWND hwnd, LPARAM param)
{
    const auto *context = reinterpret_cast<const reach_desktop_host_wallpaper_enum *>(param);
    if (context == nullptr || context->host == nullptr)
    {
        return TRUE;
    }
    if (!reach_desktop_host_is_wallpaper_engine_child(hwnd))
    {
        return TRUE;
    }

    int32_t changed = reach_desktop_host_attach_wallpaper_engine_child(context->host, hwnd);
    reach_desktop_host_size_wallpaper_engine_child(context->host, hwnd, &context->worker_client,
                                                   changed);
    return TRUE;
}

static BOOL CALLBACK reach_desktop_host_find_wallpaper_proc(HWND hwnd, LPARAM param)
{
    const auto *context = reinterpret_cast<const reach_desktop_host_wallpaper_enum *>(param);
    if (context == nullptr || context->host == nullptr || hwnd == nullptr || !IsWindow(hwnd))
    {
        return TRUE;
    }

    if (hwnd == context->host->progman_hwnd.load() ||
        hwnd == context->host->defview_workerw_hwnd.load() ||
        hwnd == context->host->defview_hwnd.load() || hwnd == context->host->workerw_hwnd.load() ||
        hwnd == context->host->focus_barrier_hwnd.load())
    {
        return TRUE;
    }

    if (reach_desktop_host_is_wallpaper_engine_child(hwnd))
    {
        int32_t changed = reach_desktop_host_attach_wallpaper_engine_child(context->host, hwnd);
        reach_desktop_host_size_wallpaper_engine_child(context->host, hwnd, &context->worker_client,
                                                       changed);
        return TRUE;
    }

    EnumChildWindows(hwnd, reach_desktop_host_find_wallpaper_proc, param);
    return TRUE;
}

static void reach_desktop_host_resize_wallpaper_children(reach_desktop_host *host)
{
    HWND workerw = host != nullptr ? host->workerw_hwnd.load() : nullptr;
    if (workerw == nullptr || !IsWindow(workerw))
    {
        return;
    }

    reach_desktop_host_wallpaper_enum context = {};
    context.host = host;
    GetClientRect(workerw, &context.worker_client);

    EnumWindows(reach_desktop_host_find_wallpaper_proc, reinterpret_cast<LPARAM>(&context));
    HWND progman = host->progman_hwnd.load();
    if (progman != nullptr && IsWindow(progman))
    {
        EnumChildWindows(progman, reach_desktop_host_resize_child_proc,
                         reinterpret_cast<LPARAM>(&context));
    }
    HWND defview_workerw = host->defview_workerw_hwnd.load();
    if (defview_workerw != nullptr && IsWindow(defview_workerw))
    {
        EnumChildWindows(defview_workerw, reach_desktop_host_resize_child_proc,
                         reinterpret_cast<LPARAM>(&context));
    }
    EnumChildWindows(workerw, reach_desktop_host_resize_child_proc,
                     reinterpret_cast<LPARAM>(&context));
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

static HWND reach_desktop_host_create_surface_window(reach_desktop_host *host,
                                                     reach_rect_i32 bounds)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (instance == nullptr ||
        reach_desktop_host_register_class(instance, reach_desktop_host_surface_class(),
                                          reach_desktop_surface_proc) != REACH_OK)
    {
        return nullptr;
    }

    int width = bounds.right - bounds.left;
    int height = bounds.bottom - bounds.top;
    if (width < 1)
    {
        width = 1;
    }
    if (height < 1)
    {
        height = 1;
    }

    return CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                           reach_desktop_host_surface_class(), L"",
                           WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, bounds.left, bounds.top,
                           width, height, nullptr, nullptr, instance, host);
}

static HWND reach_desktop_host_create_focus_barrier_window(reach_desktop_host *host, int x, int y)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (instance == nullptr ||
        reach_desktop_host_register_class(instance, reach_desktop_host_focus_barrier_class(),
                                          reach_desktop_focus_barrier_proc) != REACH_OK)
    {
        return nullptr;
    }

    return CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT,
                           reach_desktop_host_focus_barrier_class(), L"",
                           WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, x, y, 1, 1, nullptr,
                           nullptr, instance, host);
}

static void reach_desktop_host_place_surfaces_above_workerw(
    reach_desktop_host *host, const std::vector<reach_rect_i32> &rects, int32_t force_restack)
{
    if (host == nullptr || host->surfaces.empty())
    {
        return;
    }

    HWND workerw = host->workerw_hwnd.load();
    HWND defview_workerw = host->defview_workerw_hwnd.load();
    HWND barrier = host->focus_barrier_hwnd.load();
    HWND anchor =
        defview_workerw != nullptr && IsWindow(defview_workerw) ? defview_workerw : workerw;
    int32_t needs_restack = force_restack;
    if (!needs_restack && workerw != nullptr && IsWindow(workerw))
    {
        needs_restack =
            barrier == nullptr || !IsWindow(barrier) ||
            GetWindow(host->surfaces.back(), GW_HWNDNEXT) != barrier ||
            GetWindow(barrier, GW_HWNDNEXT) != anchor ||
            (anchor == defview_workerw && GetWindow(defview_workerw, GW_HWNDNEXT) != workerw);
    }

    if (!needs_restack || workerw == nullptr || !IsWindow(workerw))
    {
        for (size_t index = 0; index < host->surfaces.size(); ++index)
        {
            HWND surface = host->surfaces[index];
            const reach_rect_i32 &rect = rects[index];
            int width = rect.right - rect.left;
            int height = rect.bottom - rect.top;
            if (width < 1)
            {
                width = 1;
            }
            if (height < 1)
            {
                height = 1;
            }
            RECT current = {};
            if (!GetWindowRect(surface, &current) || current.left != rect.left ||
                current.top != rect.top || current.right - current.left != width ||
                current.bottom - current.top != height || !IsWindowVisible(surface))
            {
                SetWindowPos(surface, nullptr, rect.left, rect.top, width, height,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
        if (barrier != nullptr && IsWindow(barrier))
        {
            RECT current = {};
            if (!GetWindowRect(barrier, &current) || current.left != rects[0].left ||
                current.top != rects[0].top || current.right - current.left != 1 ||
                current.bottom - current.top != 1 || !IsWindowVisible(barrier))
            {
                SetWindowPos(barrier, nullptr, rects[0].left, rects[0].top, 1, 1,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
            }
        }
        return;
    }

    host->positioning_surfaces = 1;
    HWND insert_after = workerw;
    for (size_t index = 0; index < host->surfaces.size(); ++index)
    {
        HWND surface = host->surfaces[index];
        const reach_rect_i32 &rect = rects[index];
        int width = rect.right - rect.left;
        int height = rect.bottom - rect.top;
        if (width < 1)
        {
            width = 1;
        }
        if (height < 1)
        {
            height = 1;
        }
        UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW;
        if (index != 0)
        {
            flags |= SWP_NOOWNERZORDER;
        }
        if (!SetWindowPos(surface, insert_after, rect.left, rect.top, width, height, flags))
        {
            reach_log_error("desktop surface positioning failed");
        }
        insert_after = surface;
    }
    if (barrier != nullptr && IsWindow(barrier))
    {
        if (!SetWindowPos(barrier, insert_after, rects[0].left, rects[0].top, 1, 1,
                          SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW))
        {
            reach_log_error("desktop focus barrier positioning failed");
        }
        insert_after = barrier;
    }
    if (anchor == defview_workerw)
    {
        if (!SetWindowPos(defview_workerw, insert_after, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
        {
            reach_log_error("desktop defview host ordering failed");
        }
        insert_after = defview_workerw;
    }
    if (!SetWindowPos(workerw, insert_after, 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
    {
        reach_log_error("desktop wallpaper surface ordering failed");
    }
    host->positioning_surfaces = 0;
}

static reach_result reach_desktop_host_sync_monitors(reach_desktop_host *host,
                                                     const reach_rect_i32 *monitors, size_t count,
                                                     size_t primary_index)
{
    if (host == nullptr || (monitors == nullptr && count > 0))
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::vector<reach_rect_i32> ordered;
    if (count > 0)
    {
        size_t clamped_primary = primary_index < count ? primary_index : 0;
        ordered.reserve(count);
        ordered.push_back(monitors[clamped_primary]);
        for (size_t index = 0; index < count; ++index)
        {
            if (index != clamped_primary)
            {
                ordered.push_back(monitors[index]);
            }
        }
    }
    else
    {
        int x = 0;
        int y = 0;
        int width = 1;
        int height = 1;
        reach_desktop_host_virtual_screen(&x, &y, &width, &height);
        ordered.push_back({x, y, x + width, y + height});
    }

    while (host->surfaces.size() > ordered.size() && host->surfaces.size() > 1)
    {
        HWND surface = host->surfaces.back();
        host->surfaces.pop_back();
        if (surface != nullptr)
        {
            DestroyWindow(surface);
        }
    }

    int32_t created_any = 0;
    while (host->surfaces.size() < ordered.size())
    {
        size_t index = host->surfaces.size();
        HWND surface = reach_desktop_host_create_surface_window(host, ordered[index]);
        if (surface == nullptr)
        {
            return REACH_ERROR;
        }
        host->surfaces.push_back(surface);
        created_any = 1;
    }

    HWND barrier = host->focus_barrier_hwnd.load();
    if (barrier == nullptr || !IsWindow(barrier))
    {
        barrier =
            reach_desktop_host_create_focus_barrier_window(host, ordered[0].left, ordered[0].top);
        if (barrier == nullptr)
        {
            return REACH_ERROR;
        }
        host->focus_barrier_hwnd.store(barrier);
        created_any = 1;
    }

    host->primary_surface_hwnd.store(host->surfaces.empty() ? nullptr : host->surfaces[0]);
    reach_desktop_host_place_surfaces_above_workerw(host, ordered, created_any);
    return REACH_OK;
}

struct reach_desktop_host_initial_monitors
{
    std::vector<reach_rect_i32> rects;
    size_t primary_index;
};

static BOOL CALLBACK reach_desktop_host_enum_monitors_proc(HMONITOR monitor, HDC dc, LPRECT rect,
                                                           LPARAM param)
{
    (void)dc;
    (void)rect;
    auto *collected = reinterpret_cast<reach_desktop_host_initial_monitors *>(param);
    if (collected == nullptr)
    {
        return FALSE;
    }

    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
    {
        return TRUE;
    }

    if ((info.dwFlags & MONITORINFOF_PRIMARY) != 0)
    {
        collected->primary_index = collected->rects.size();
    }
    collected->rects.push_back(
        {info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.bottom});
    return TRUE;
}

static reach_window_id reach_desktop_host_shell_window(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : reinterpret_cast<reach_window_id>(host->progman_hwnd.load());
}

static reach_window_id reach_desktop_host_wallpaper_window(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : reinterpret_cast<reach_window_id>(host->workerw_hwnd.load());
}

static reach_window_id reach_desktop_host_primary_surface(const reach_desktop_host *host)
{
    return host == nullptr ? 0
                           : reinterpret_cast<reach_window_id>(host->primary_surface_hwnd.load());
}

static size_t reach_desktop_host_surface_count(const reach_desktop_host *host)
{
    return host == nullptr ? 0 : host->surfaces.size();
}

static reach_window_id reach_desktop_host_surface_at(const reach_desktop_host *host, size_t index)
{
    if (host == nullptr || index >= host->surfaces.size())
    {
        return 0;
    }
    return reinterpret_cast<reach_window_id>(host->surfaces[index]);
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
    reach_desktop_host *host, reach_desktop_host_display_callback callback_on_worker, void *user)
{
    if (host == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(host->display_callback_mutex);
    host->display_callback = callback_on_worker;
    host->display_callback_user = user;
}

static void reach_desktop_host_set_wallpaper_child_callback(
    reach_desktop_host *host, reach_desktop_host_wallpaper_child_callback callback_on_worker,
    void *user)
{
    if (host == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(host->wallpaper_child_callback_mutex);
    host->wallpaper_child_callback = callback_on_worker;
    host->wallpaper_child_callback_user = user;
}

static void reach_desktop_host_destroy(reach_desktop_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_desktop_host_set_display_callback(host, nullptr, nullptr);
    reach_desktop_host_set_wallpaper_child_callback(host, nullptr, nullptr);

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

    reach_desktop_host_initial_monitors monitors = {};
    (void)EnumDisplayMonitors(nullptr, nullptr, reach_desktop_host_enum_monitors_proc,
                              reinterpret_cast<LPARAM>(&monitors));
    reach_result surface_result = reach_desktop_host_sync_monitors(
        host, monitors.rects.empty() ? nullptr : monitors.rects.data(), monitors.rects.size(),
        monitors.primary_index);
    if (surface_result != REACH_OK)
    {
        reach_desktop_host_destroy(host);
        return surface_result;
    }

    out_port->host = host;
    out_port->ops.shell_window = reach_desktop_host_shell_window;
    out_port->ops.wallpaper_window = reach_desktop_host_wallpaper_window;
    out_port->ops.primary_surface = reach_desktop_host_primary_surface;
    out_port->ops.surface_count = reach_desktop_host_surface_count;
    out_port->ops.surface_at = reach_desktop_host_surface_at;
    out_port->ops.sync_monitors = reach_desktop_host_sync_monitors;
    out_port->ops.request_sync = reach_desktop_host_request_sync;
    out_port->ops.set_display_callback = reach_desktop_host_set_display_callback;
    out_port->ops.set_wallpaper_child_callback = reach_desktop_host_set_wallpaper_child_callback;
    out_port->ops.destroy = reach_desktop_host_destroy;
    return REACH_OK;
}
