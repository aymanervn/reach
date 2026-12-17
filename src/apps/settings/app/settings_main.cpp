#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <stdlib.h>
#include <wchar.h>

#include "settings_app.h"
#include "reach/core/frame_clock.h"
#include "reach/support/workload.h"
#include "reach/adapters/windows/crash_dump.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/frame_wait.h"

#include "reach/protocol/reach_service_protocol.h"

static const wchar_t *REACH_SHELL_INSTANCE_MUTEX = REACH_SHELL_INSTANCE_MUTEX_NAME;
static const wchar_t *REACH_SETTINGS_INSTANCE_MUTEX = L"Local\\Reach.Settings.Instance";
static const wchar_t *REACH_SETTINGS_ACTIVATE_EVENT = L"Local\\Reach.Settings.Activate";
static const wchar_t *REACH_SETTINGS_HOST_ERROR = L"Unable to connect to Reach Host.";
static const wchar_t *REACH_SETTINGS_LAUNCH_ERROR =
    L"Launching Reach Settings failed. Please restart Reach.";

static void reach_settings_signal_wake_any_thread(void *user)
{
    SetEvent(static_cast<HANDLE>(user));
}

static void reach_settings_show_error(const wchar_t *message)
{
    MessageBoxW(nullptr, message, L"Reach Settings", MB_OK | MB_ICONERROR);
}

static int32_t reach_settings_shell_path(wchar_t *path, size_t capacity)
{
    if (path == nullptr || capacity == 0)
    {
        return 0;
    }
    DWORD length = GetModuleFileNameW(nullptr, path, (DWORD)capacity);
    if (length == 0 || length >= capacity)
    {
        return 0;
    }
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash == nullptr)
    {
        return 0;
    }
    return wcscpy_s(slash + 1, capacity - (size_t)(slash + 1 - path), L"reach.exe") == 0;
}

static HANDLE reach_settings_open_shell_process(DWORD process_id)
{
    if (process_id == 0)
    {
        return nullptr;
    }
    HANDLE process =
        OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return nullptr;
    }

    wchar_t expected[MAX_PATH] = {};
    wchar_t actual[MAX_PATH] = {};
    DWORD actual_count = MAX_PATH;
    int32_t valid = reach_settings_shell_path(expected, MAX_PATH) &&
                    QueryFullProcessImageNameW(process, 0, actual, &actual_count) &&
                    lstrcmpiW(actual, expected) == 0 &&
                    WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    if (!valid)
    {
        CloseHandle(process);
        return nullptr;
    }
    return process;
}

static DWORD reach_settings_shell_pid_from_arguments()
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    DWORD process_id = 0;
    for (int index = 1; argv != nullptr && index + 1 < argc; ++index)
    {
        if (lstrcmpiW(argv[index], L"--shell-pid") == 0)
        {
            wchar_t *end = nullptr;
            unsigned long value = wcstoul(argv[index + 1], &end, 10);
            if (end != argv[index + 1] && *end == 0)
            {
                process_id = (DWORD)value;
            }
            break;
        }
    }
    if (argv != nullptr)
    {
        LocalFree(argv);
    }
    return process_id;
}

static void reach_settings_section_from_arguments(wchar_t *out_section, size_t capacity)
{
    if (out_section == nullptr || capacity == 0)
    {
        return;
    }
    out_section[0] = 0;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int index = 1; argv != nullptr && index + 1 < argc; ++index)
    {
        if (lstrcmpiW(argv[index], L"--section") == 0)
        {
            (void)wcscpy_s(out_section, capacity, argv[index + 1]);
            break;
        }
    }
    if (argv != nullptr)
    {
        LocalFree(argv);
    }
}

static DWORD reach_settings_find_shell_process()
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    DWORD process_id = 0;
    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (lstrcmpiW(entry.szExeFile, L"reach.exe") != 0)
            {
                continue;
            }
            HANDLE process = reach_settings_open_shell_process(entry.th32ProcessID);
            if (process == nullptr)
            {
                continue;
            }
            CloseHandle(process);
            process_id = entry.th32ProcessID;
            break;
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return process_id;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous_instance, PWSTR command_line,
                    int show_command)
{
    (void)instance;
    (void)previous_instance;
    (void)command_line;
    (void)show_command;

    reach_diagnostics_log_install("settings");
    reach_crash_dump_install("settings");

    HANDLE shell_mutex = OpenMutexW(SYNCHRONIZE, FALSE, REACH_SHELL_INSTANCE_MUTEX);
    if (shell_mutex == nullptr)
    {
        reach_settings_show_error(REACH_SETTINGS_HOST_ERROR);
        return 0;
    }

    DWORD shell_process_id = reach_settings_shell_pid_from_arguments();
    HANDLE shell_process = reach_settings_open_shell_process(shell_process_id);
    if (shell_process == nullptr)
    {
        shell_process_id = reach_settings_find_shell_process();
        shell_process = reach_settings_open_shell_process(shell_process_id);
    }
    CloseHandle(shell_mutex);
    if (shell_process == nullptr)
    {
        reach_settings_show_error(REACH_SETTINGS_HOST_ERROR);
        return 0;
    }

    HANDLE activate_event = CreateEventW(nullptr, FALSE, FALSE, REACH_SETTINGS_ACTIVATE_EVENT);
    if (activate_event == nullptr)
    {
        CloseHandle(shell_process);
        reach_settings_show_error(REACH_SETTINGS_LAUNCH_ERROR);
        return 1;
    }

    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, REACH_SETTINGS_INSTANCE_MUTEX);
    if (instance_mutex == nullptr)
    {
        CloseHandle(activate_event);
        CloseHandle(shell_process);
        reach_settings_show_error(REACH_SETTINGS_LAUNCH_ERROR);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        BOOL activated = SetEvent(activate_event);
        CloseHandle(instance_mutex);
        CloseHandle(activate_event);
        CloseHandle(shell_process);
        if (!activated)
        {
            reach_settings_show_error(REACH_SETTINGS_LAUNCH_ERROR);
            return 1;
        }
        return 0;
    }

    (void)SetCurrentProcessExplicitAppUserModelID(L"Reach.Settings");
    reach_workload_session workload("settings");
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        CloseHandle(activate_event);
        CloseHandle(instance_mutex);
        CloseHandle(shell_process);
        reach_settings_show_error(REACH_SETTINGS_LAUNCH_ERROR);
        return 1;
    }

    reach_settings_app *app = nullptr;
    HANDLE wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    reach_result result =
        wake_event != nullptr
            ? reach_settings_app_create(&app, reach_settings_signal_wake_any_thread, wake_event)
            : REACH_ERROR;
    if (result == REACH_OK)
    {
        result = reach_settings_app_start(app);
        if (result == REACH_OK)
        {
            wchar_t initial_section[64] = {};
            reach_settings_section_from_arguments(initial_section, 64);
            if (initial_section[0] != 0)
            {
                reach_settings_app_open_section(app, initial_section);
            }
        }
    }
    if (result != REACH_OK)
    {
        reach_settings_app_destroy(app);
        if (wake_event != nullptr)
            CloseHandle(wake_event);
        CoUninitialize();
        CloseHandle(activate_event);
        CloseHandle(instance_mutex);
        CloseHandle(shell_process);
        reach_settings_show_error(REACH_SETTINGS_LAUNCH_ERROR);
        return 1;
    }

    LARGE_INTEGER frequency = {};
    LARGE_INTEGER previous_counter = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&previous_counter);

    const reach_render_device_port *device_port = reach_settings_app_render_device(app);
    HANDLE waits[] = {shell_process, activate_event, wake_event,
                      (HANDLE)device_port->ops.wait_handle(device_port->device)};
    uint32_t wait_count = waits[3] != nullptr ? 4 : 3;
    MSG message = {};
    reach_frame_clock frame_clock = {};
    void *frame_timer = reach_windows_frame_timer_create();
    int exit_code = 0;
    while (reach_settings_app_running(app))
    {
        reach_render_device_status device_status = device_port->ops.status(device_port->device);
        int32_t device_lost = device_status.state != REACH_RENDER_DEVICE_READY;
        int32_t needed_frame_before_wait = !device_lost && reach_settings_app_needs_frame(app);
        LARGE_INTEGER wait_counter = {};
        QueryPerformanceCounter(&wait_counter);
        uint32_t frame_wait_ms = reach_frame_clock_wait_ms(
            &frame_clock, (double)wait_counter.QuadPart / (double)frequency.QuadPart,
            reach_settings_app_frame_rate_hz(app), needed_frame_before_wait);
        DWORD wait_ms = device_lost                ? device_status.retry_wait_ms
                        : needed_frame_before_wait ? frame_wait_ms
                                                   : (DWORD)reach_settings_app_idle_wait_ms(app);
        DWORD wait_result = reach_windows_frame_wait(
            frame_timer, waits, wait_count, wait_ms,
            needed_frame_before_wait ? frame_clock.next_frame_seconds : -1.0);
        reach_workload_add(REACH_WORKLOAD_WAKEUPS, 1);
        if (wait_result == WAIT_OBJECT_0)
        {
            break;
        }
        if (wait_result == WAIT_OBJECT_0 + 1)
        {
            reach_settings_app_activate(app);
        }

        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                exit_code = (int)message.wParam;
                goto exit_loop;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (reach_settings_app_has_pending_events(app))
        {
            (void)reach_settings_app_dispatch_events(app);
        }
        if ((wait_count == 4 && wait_result == WAIT_OBJECT_0 + 3) || device_lost)
        {
            if (reach_settings_app_recover_render_device(app) == REACH_ERROR)
            {
                exit_code = 1;
                break;
            }
            device_lost =
                device_port->ops.status(device_port->device).state != REACH_RENDER_DEVICE_READY;
        }
        if (!device_lost && reach_settings_app_needs_frame(app))
        {
            LARGE_INTEGER current_counter = {};
            QueryPerformanceCounter(&current_counter);
            double current_seconds = (double)current_counter.QuadPart / (double)frequency.QuadPart;
            if (needed_frame_before_wait && wait_result != WAIT_TIMEOUT &&
                current_seconds < frame_clock.next_frame_seconds)
                continue;
            double delta_seconds =
                needed_frame_before_wait && frequency.QuadPart > 0
                    ? (double)(current_counter.QuadPart - previous_counter.QuadPart) /
                          (double)frequency.QuadPart
                    : 0.0;
            previous_counter = current_counter;
            reach_result update_result = reach_settings_app_update(app, delta_seconds);
            if (update_result != REACH_OK && update_result != REACH_DEVICE_LOST)
            {
                exit_code = 1;
                break;
            }
            reach_frame_clock_presented(&frame_clock, current_seconds);
        }
    }

exit_loop:
    reach_windows_frame_timer_destroy(frame_timer);
    reach_settings_app_destroy(app);
    CloseHandle(wake_event);
    CoUninitialize();
    CloseHandle(activate_event);
    CloseHandle(instance_mutex);
    CloseHandle(shell_process);
    return exit_code;
}
