#include "reach/adapters/windows/app_adapters.h"
#include <windows.h>

#include <new>

struct reach_attention_watcher
{
    HWND window;
    UINT shell_hook_message;
    reach_attention_watcher_callback callback;
    void *user;
};

static const wchar_t *REACH_ATTENTION_WATCHER_CLASS = L"ReachAttentionWatcherWindow";

static LRESULT CALLBACK reach_attention_watcher_proc(HWND hwnd, UINT message, WPARAM wparam,
                                                     LPARAM lparam)
{
    if (message == WM_NCCREATE)
    {
        const CREATESTRUCTW *create = reinterpret_cast<const CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }

    const reach_attention_watcher *watcher =
        reinterpret_cast<const reach_attention_watcher *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (watcher == nullptr || watcher->shell_hook_message == 0 ||
        message != watcher->shell_hook_message)
    {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    if (wparam == HSHELL_FLASH && lparam != 0 && watcher->callback != nullptr)
    {
        HWND flashed = reinterpret_cast<HWND>(lparam);
        watcher->callback(watcher->user, reinterpret_cast<reach_window_id>(flashed),
                          reinterpret_cast<reach_window_id>(GetAncestor(flashed, GA_ROOTOWNER)));
    }
    return 0;
}

static reach_result reach_attention_watcher_stop(reach_attention_watcher *watcher)
{
    if (watcher == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (watcher->window != nullptr)
    {
        (void)DeregisterShellHookWindow(watcher->window);
        DestroyWindow(watcher->window);
        watcher->window = nullptr;
    }
    watcher->callback = nullptr;
    watcher->user = nullptr;
    return REACH_OK;
}

static reach_result reach_attention_watcher_start(reach_attention_watcher *watcher,
                                                  reach_attention_watcher_callback callback,
                                                  void *user)
{
    if (watcher == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    watcher->callback = callback;
    watcher->user = user;
    if (watcher->window != nullptr)
    {
        return REACH_OK;
    }

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = reach_attention_watcher_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = REACH_ATTENTION_WATCHER_CLASS;
    if (RegisterClassW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        (void)reach_attention_watcher_stop(watcher);
        return REACH_ERROR;
    }

    watcher->shell_hook_message = RegisterWindowMessageW(L"SHELLHOOK");
    watcher->window =
        CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, REACH_ATTENTION_WATCHER_CLASS, L"",
                        WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, watcher);
    if (watcher->shell_hook_message == 0 || watcher->window == nullptr ||
        !RegisterShellHookWindow(watcher->window))
    {
        (void)reach_attention_watcher_stop(watcher);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_attention_watcher_destroy(reach_attention_watcher *watcher)
{
    if (watcher != nullptr)
    {
        (void)reach_attention_watcher_stop(watcher);
        delete watcher;
    }
}

reach_result reach_windows_create_attention_watcher(reach_attention_watcher_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_attention_watcher *watcher = new (std::nothrow) reach_attention_watcher();
    if (watcher == nullptr)
    {
        return REACH_ERROR;
    }

    *out_port = {};
    out_port->watcher = watcher;
    out_port->ops.start = reach_attention_watcher_start;
    out_port->ops.stop = reach_attention_watcher_stop;
    out_port->ops.destroy = reach_attention_watcher_destroy;
    return REACH_OK;
}
