#include "desktop_host_internal.h"

#include "reach/adapters/windows/diagnostics_log.h"

static const wchar_t *reach_desktop_host_surface_class(void)
{
    return L"ReachDesktopSurface";
}

static const wchar_t *reach_desktop_host_focus_barrier_class(void)
{
    return L"ReachDesktopFocusBarrier";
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

    case WM_KEYDOWN:
    case WM_CHAR:
        if (reach_desktop_host_take_key(host, message, wparam, lparam))
        {
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);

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

static void reach_desktop_host_order_new_surface(reach_desktop_host *host, HWND window)
{
    if (window == nullptr || !host->wallpaper_raised.load() || host->surfaces.empty())
        return;
    const int32_t was_positioning = host->positioning_surfaces;
    host->positioning_surfaces = 1;
    if (!SetWindowPos(window, host->surfaces.back(), 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
        reach_log_error("desktop hotplug ordering failed");
    host->positioning_surfaces = was_positioning;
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

    HWND surface = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                   reach_desktop_host_surface_class(), L"",
                                   WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, bounds.left,
                                   bounds.top, width, height, nullptr, nullptr, instance, host);
    reach_desktop_host_order_new_surface(host, surface);
    return surface;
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

    HWND barrier = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT,
                                   reach_desktop_host_focus_barrier_class(), L"",
                                   WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, x, y, 1, 1,
                                   nullptr, nullptr, instance, host);
    reach_desktop_host_order_new_surface(host, barrier);
    return barrier;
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
    int32_t raised = host->wallpaper_raised.load();
    int32_t needs_restack = raised ? 0 : force_restack;
    if (!needs_restack && !raised && workerw != nullptr && IsWindow(workerw))
    {
        needs_restack = defview_workerw == nullptr || !IsWindow(defview_workerw) ||
                        barrier == nullptr || !IsWindow(barrier) ||
                        GetWindow(host->surfaces.back(), GW_HWNDNEXT) != defview_workerw ||
                        GetWindow(defview_workerw, GW_HWNDNEXT) != workerw ||
                        GetWindow(workerw, GW_HWNDNEXT) != barrier;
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
    if (defview_workerw != nullptr && IsWindow(defview_workerw))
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
        reach_log_error("desktop wallpaper ordering failed");
    }
    insert_after = workerw;
    if (barrier != nullptr && IsWindow(barrier))
    {
        if (!SetWindowPos(barrier, insert_after, rects[0].left, rects[0].top, 1, 1,
                          SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW))
        {
            reach_log_error("desktop focus barrier positioning failed");
        }
    }
    host->positioning_surfaces = 0;
}

reach_result reach_desktop_host_sync_monitors(reach_desktop_host *host,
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
    if (barrier == nullptr || !IsWindow(barrier))
    {
        return REACH_ERROR;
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

reach_result reach_desktop_host_sync_initial_monitors(reach_desktop_host *host)
{
    reach_desktop_host_initial_monitors monitors = {};
    (void)EnumDisplayMonitors(nullptr, nullptr, reach_desktop_host_enum_monitors_proc,
                              reinterpret_cast<LPARAM>(&monitors));
    return reach_desktop_host_sync_monitors(
        host, monitors.rects.empty() ? nullptr : monitors.rects.data(), monitors.rects.size(),
        monitors.primary_index);
}
