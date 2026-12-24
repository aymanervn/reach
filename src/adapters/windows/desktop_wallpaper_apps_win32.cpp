#include "desktop_host_internal.h"

#include <wchar.h>

int32_t reach_desktop_host_process_path(HWND hwnd, wchar_t *path, DWORD path_count)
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

void reach_desktop_host_resize_wallpaper_children(reach_desktop_host *host)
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
