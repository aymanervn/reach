#ifndef REACH_ADAPTERS_WINDOWS_SHELL_ACCESS_WIN32_H
#define REACH_ADAPTERS_WINDOWS_SHELL_ACCESS_WIN32_H

#include <windows.h>

struct reach_shell_access
{
    BOOL(WINAPI *acquire_key)(ULONGLONG *);
    BOOL(WINAPI *enable)(ULONGLONG, BOOL);
    BOOL(WINAPI *send_event)(HWND, UINT, WPARAM, LPARAM);
    ULONGLONG key;
};

typedef HRESULT (*reach_shell_access_call_any_thread)(const reach_shell_access *access,
                                                      void *context);

HRESULT reach_shell_access_acquire_any_thread(void);
void reach_shell_access_release_any_thread(void);
HRESULT reach_shell_access_run_any_thread(reach_shell_access_call_any_thread call, void *context);
HRESULT reach_shell_access_cloak(HWND window, BOOL cloaked);
HRESULT reach_shell_access_snap(HWND window, const RECT *frame);

#endif
