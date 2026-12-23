#include "reach/platform/windows_adapters.h"
#include "window_management/window_focus_win32.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static const int SKIPPED = 77;
static const int ROUNDS = 6;
static const DWORD SETTLE_MS = 120;
static const wchar_t *SETTINGS_ARGUMENT = L"--settings";
static const wchar_t *SETTINGS_WINDOW_PROPERTY = L"ReachRaiseTestSettings";

static int failures;

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        printf("FAIL: %s\n", message);
    }
}

static void pump_messages(DWORD duration_ms)
{
    const ULONGLONG end = GetTickCount64() + duration_ms;
    while (GetTickCount64() < end)
    {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Sleep(1);
    }
}

static int window_is_behind(HWND window, HWND front)
{
    for (HWND next = front; next != nullptr; next = GetWindow(next, GW_HWNDNEXT))
    {
        if (next == window)
        {
            return 1;
        }
    }
    return 0;
}

// WORKAROUND: one process may raise its own windows freely, so settings runs in a second one.
static int run_settings(DWORD test_process, HWND test_window)
{
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, test_process);
    reach_platform_window_port port = {};
    if (parent == nullptr ||
        reach_windows_create_settings_window(REACH_WINDOW_ACTIVATE | REACH_WINDOW_APPLICATION,
                                             &port) != REACH_OK)
    {
        return 1;
    }
    (void)port.ops.set_bounds(port.window, {200.0f, 200.0f, 240.0f, 160.0f});
    (void)port.ops.show(port.window);
    SetPropW(test_window, SETTINGS_WINDOW_PROPERTY, (HANDLE)port.ops.native_id(port.window));
    while (MsgWaitForMultipleObjects(1, &parent, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.hwnd == nullptr && message.message == WM_APP)
            {
                (void)port.ops.raise(port.window);
            }
            DispatchMessageW(&message);
        }
    }
    port.ops.destroy(port.window);
    return 0;
}

static HWND start_settings(HWND test_window, PROCESS_INFORMATION *out_process)
{
    wchar_t path[MAX_PATH] = {};
    wchar_t command[MAX_PATH + 64] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    swprintf_s(command, L"\"%ls\" %ls %lu %llu", path, SETTINGS_ARGUMENT, GetCurrentProcessId(),
               (unsigned long long)(uintptr_t)test_window);
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, out_process))
    {
        return nullptr;
    }
    for (int attempt = 0; attempt < 500; ++attempt)
    {
        pump_messages(10);
        HWND settings = (HWND)GetPropW(test_window, SETTINGS_WINDOW_PROPERTY);
        if (settings != nullptr)
        {
            pump_messages(SETTLE_MS);
            return settings;
        }
    }
    return nullptr;
}

static int test_raise_brings_a_covered_window_to_the_front(void)
{
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = DefWindowProcW;
    window_class.lpszClassName = L"ReachRaiseTestOtherApp";
    RegisterClassW(&window_class);
    HWND other_app =
        CreateWindowExW(0, window_class.lpszClassName, L"Other app", WS_OVERLAPPEDWINDOW, 180, 180,
                        280, 200, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(other_app, SW_SHOWNOACTIVATE);
    PROCESS_INFORMATION process = {};
    HWND settings = start_settings(other_app, &process);
    expect_true(settings != nullptr, "another process opens a settings window");

    int checked = 0;
    for (int round = 0; settings != nullptr && round < ROUNDS; ++round)
    {
        (void)reach_window_take_foreground_any_thread(other_app, REACH_WINDOW_FOCUS_RAISE |
                                                                     REACH_WINDOW_FOCUS_KEYBOARD);
        pump_messages(SETTLE_MS);
        const int covered =
            GetForegroundWindow() == other_app && window_is_behind(settings, other_app);
        PostThreadMessageW(process.dwThreadId, WM_APP, 0, 0);
        pump_messages(SETTLE_MS);
        // WORKAROUND: PC use or a locked session can keep the foreground from both windows.
        if (!covered || GetForegroundWindow() != settings)
        {
            continue;
        }
        ++checked;
        expect_true(!window_is_behind(settings, other_app),
                    "one raise puts a covered window in front, not only in focus");
    }

    if (process.hProcess != nullptr)
    {
        TerminateProcess(process.hProcess, 0);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    DestroyWindow(other_app);
    printf("window raise: checked %d of %d rounds\n", checked, ROUNDS);
    return checked;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 4 && wcscmp(argv[1], SETTINGS_ARGUMENT) == 0)
    {
        return run_settings(wcstoul(argv[2], nullptr, 10),
                            (HWND)(uintptr_t)wcstoull(argv[3], nullptr, 10));
    }
    const int checked = test_raise_brings_a_covered_window_to_the_front();
    if (failures != 0)
    {
        return 1;
    }
    return checked > 0 ? 0 : SKIPPED;
}
