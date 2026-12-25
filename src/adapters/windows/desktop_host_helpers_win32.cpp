#include "desktop_host_internal.h"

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

void reach_desktop_host_unhook_winevent(HWINEVENTHOOK *hook)
{
    if (hook != nullptr && *hook != nullptr)
    {
        UnhookWinEvent(*hook);
        *hook = nullptr;
    }
}

void reach_desktop_host_notify_wallpaper_child_callback(reach_desktop_host *host, int32_t created)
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

reach_result reach_desktop_host_register_class(HINSTANCE instance, const wchar_t *class_name,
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

void reach_desktop_host_virtual_screen(int *out_x, int *out_y, int *out_width, int *out_height)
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
