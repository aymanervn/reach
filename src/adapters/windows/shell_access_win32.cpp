#include "shell_access_win32.h"

#include <dwmapi.h>

static const DWORD REACH_SHELL_ACCESS_CLOAK_ATTRIBUTE = 13;
static const WORD REACH_SHELL_ACCESS_ACQUIRE_KEY_ORDINAL = 2509;
static const WORD REACH_SHELL_ACCESS_ENABLE_ORDINAL = 2510;
static const WORD REACH_SHELL_ACCESS_SEND_EVENT_ORDINAL = 2537;
static const DWORD REACH_SHELL_ACCESS_STATE_SNAPPED = 3;
static const DWORD REACH_SHELL_ACCESS_SNAP_OPTIONS = 0x21;

struct reach_shell_access_state
{
    SRWLOCK lock;
    reach_shell_access access;
    HRESULT result;
    HANDLE thread;
    DWORD thread_id;
    LONG users;
};

static reach_shell_access_state g_state = {SRWLOCK_INIT, {}, E_FAIL, nullptr, 0, 0};

static HRESULT reach_shell_access_last_error(BOOL succeeded)
{
    const DWORD error = GetLastError();
    return succeeded ? S_OK : error != 0 ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

static HRESULT reach_shell_access_take_key(reach_shell_access *access)
{
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    access->acquire_key = reinterpret_cast<BOOL(WINAPI *)(ULONGLONG *)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_SHELL_ACCESS_ACQUIRE_KEY_ORDINAL)));
    access->enable = reinterpret_cast<BOOL(WINAPI *)(ULONGLONG, BOOL)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_SHELL_ACCESS_ENABLE_ORDINAL)));
    access->send_event = reinterpret_cast<BOOL(WINAPI *)(HWND, UINT, WPARAM, LPARAM)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_SHELL_ACCESS_SEND_EVENT_ORDINAL)));
    if (access->acquire_key == nullptr || access->enable == nullptr ||
        access->send_event == nullptr)
    {
        return E_NOTIMPL;
    }
    SetLastError(0);
    return reach_shell_access_last_error(access->acquire_key(&access->key));
}

static DWORD WINAPI reach_shell_access_thread(void *ready)
{
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    const HRESULT result = reach_shell_access_take_key(&g_state.access);
    g_state.result = result;
    SetEvent(static_cast<HANDLE>(ready));
    if (FAILED(result))
    {
        return 1;
    }
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        DispatchMessageW(&message);
    }
    return 0;
}

static HRESULT reach_shell_access_start(void)
{
    const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ready == nullptr)
    {
        return reach_shell_access_last_error(FALSE);
    }
    g_state.access = {};
    g_state.result = E_FAIL;
    g_state.thread =
        CreateThread(nullptr, 0, reach_shell_access_thread, ready, 0, &g_state.thread_id);
    HRESULT result = reach_shell_access_last_error(g_state.thread != nullptr);
    if (SUCCEEDED(result))
    {
        WaitForSingleObject(ready, INFINITE);
        result = g_state.result;
    }
    CloseHandle(ready);
    return result;
}

static void reach_shell_access_stop(void)
{
    if (g_state.thread != nullptr)
    {
        (void)PostThreadMessageW(g_state.thread_id, WM_QUIT, 0, 0);
        WaitForSingleObject(g_state.thread, INFINITE);
        CloseHandle(g_state.thread);
    }
    g_state.thread = nullptr;
    g_state.thread_id = 0;
    g_state.access = {};
    g_state.result = E_FAIL;
}

HRESULT reach_shell_access_acquire_any_thread(void)
{
    AcquireSRWLockExclusive(&g_state.lock);
    HRESULT result = g_state.users > 0 ? S_OK : reach_shell_access_start();
    if (SUCCEEDED(result))
    {
        ++g_state.users;
    }
    else
    {
        reach_shell_access_stop();
    }
    ReleaseSRWLockExclusive(&g_state.lock);
    return result;
}

void reach_shell_access_release_any_thread(void)
{
    AcquireSRWLockExclusive(&g_state.lock);
    if (g_state.users > 0 && --g_state.users == 0)
    {
        reach_shell_access_stop();
    }
    ReleaseSRWLockExclusive(&g_state.lock);
}

HRESULT reach_shell_access_run_any_thread(reach_shell_access_call_any_thread call, void *context)
{
    AcquireSRWLockExclusive(&g_state.lock);
    HRESULT result = E_ACCESSDENIED;
    if (g_state.users > 0)
    {
        const reach_shell_access *access = &g_state.access;
        SetLastError(0);
        result = reach_shell_access_last_error(access->enable(access->key, TRUE));
        if (SUCCEEDED(result))
        {
            SetLastError(0);
            result = call(access, context);
            (void)access->enable(access->key, FALSE);
        }
    }
    ReleaseSRWLockExclusive(&g_state.lock);
    return result;
}

HRESULT reach_shell_access_cloak(HWND window, BOOL cloaked)
{
    return DwmSetWindowAttribute(window, REACH_SHELL_ACCESS_CLOAK_ATTRIBUTE, &cloaked,
                                 sizeof(cloaked));
}

HRESULT reach_shell_access_snap(HWND window, const RECT *frame)
{
    typedef BOOL(WINAPI * set_window_pos)(HWND, HWND, const RECT *, DWORD, DWORD, DWORD);
    static const set_window_pos place = reinterpret_cast<set_window_pos>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "ShellSetWindowPos"));
    if (place == nullptr)
    {
        return E_NOTIMPL;
    }
    SetLastError(0);
    return reach_shell_access_last_error(place(window, nullptr, frame,
                                               REACH_SHELL_ACCESS_STATE_SNAPPED,
                                               REACH_SHELL_ACCESS_SNAP_OPTIONS, 0));
}
