#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

#include "config_commands.h"
#include "display_tint_release.h"

#include "reach/composition/composition_root.h"
#include "reach/core/frame_clock.h"
#include "reach/support/workload.h"
#include "reach/adapters/windows/crash_dump.h"
#include "reach/adapters/windows/deploy.h"
#include "reach/adapters/windows/crash_report.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/frame_wait.h"
#include "reach/adapters/windows/hang_guard.h"
#include "reach/adapters/windows/install_check.h"
#include "reach/adapters/windows/shell_session.h"
#include "reach/adapters/windows/shell_registration.h"
#include "reach/adapters/windows/workload_metrics.h"
#include "reach/protocol/build_info.h"
#include "reach/protocol/reach_service_protocol.h"
#include "reach/protocol/version.h"
#include "reach/support/util.h"

static const wchar_t *REACH_LAUNCH_ARG = L"--launch";
static const DWORD REACH_INSTANCE_WAIT_MS = 2000;

static int32_t reach_arg_present(int argc, wchar_t **argv, const wchar_t *arg)
{
    if (arg == nullptr)
    {
        return 0;
    }

    for (int index = 0; index < argc; ++index)
    {
        if (lstrcmpiW(argv[index], arg) == 0)
        {
            return 1;
        }
    }

    return 0;
}

static void reach_show_wallpaper_problem(reach_config_command_result result)
{
    const wchar_t *message = nullptr;
    if (result == REACH_CONFIG_COMMAND_NEEDS_CODEC)
    {
        message = L"This picture needs a codec from Microsoft Store.";
    }
    else if (result == REACH_CONFIG_COMMAND_UNREADABLE_PICTURE)
    {
        message = L"Windows can't open this picture.";
    }
    else if (result == REACH_CONFIG_COMMAND_COPY_FAILED)
    {
        message = L"Could not save a copy of this picture.";
    }
    if (message != nullptr)
    {
        MessageBoxW(nullptr, message, L"Reach", MB_OK | MB_ICONINFORMATION);
    }
}

static int reach_config_command_exit_code(reach_config_command_result result)
{
    if (result == REACH_CONFIG_COMMAND_OK || result == REACH_CONFIG_COMMAND_UNCHANGED)
    {
        return 0;
    }

    if (result == REACH_CONFIG_COMMAND_INVALID_ARGUMENT ||
        result == REACH_CONFIG_COMMAND_INVALID_MONITOR_INDEX)
    {
        return 2;
    }

    return 1;
}

static DWORD reach_parent_process_id(void)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    DWORD self = GetCurrentProcessId();
    DWORD parent = 0;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more && parent == 0;
         more = Process32NextW(snapshot, &entry))
    {
        if (entry.th32ProcessID == self)
        {
            parent = entry.th32ParentProcessID;
        }
    }
    CloseHandle(snapshot);
    return parent;
}

static HANDLE reach_acquire_instance_mutex(void)
{
    HANDLE mutex = CreateMutexW(nullptr, FALSE, REACH_SHELL_INSTANCE_MUTEX_NAME);
    if (mutex == nullptr)
    {
        return nullptr;
    }

    DWORD wait = WaitForSingleObject(mutex, REACH_INSTANCE_WAIT_MS);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
    {
        CloseHandle(mutex);
        return nullptr;
    }

    return mutex;
}

[[noreturn]] static void reach_end_after_fatal_error(const char *step, int result)
{
    char line[96] = {};
    snprintf(line, sizeof(line), "%s failed result=%d action=restart", step, result);
    reach_log_error(line);
    reach_windows_shell_session_end_for_restart();
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous_instance, PWSTR command_line,
                    int show_command)
{
    (void)instance;
    (void)previous_instance;
    (void)command_line;
    (void)show_command;

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr)
    {
        for (int index = 1; index < argc; ++index)
        {
            if (lstrcmpiW(argv[index], L"--pin") == 0)
            {
                reach_config_command_result result = index + 1 < argc
                                                         ? reach_config_command_pin(argv[index + 1])
                                                         : REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
                LocalFree(argv);
                return reach_config_command_exit_code(result);
            }

            if (lstrcmpiW(argv[index], L"--wallpaper") == 0)
            {
                reach_config_command_result result =
                    index + 1 < argc ? reach_config_command_wallpaper(argv[index + 1])
                                     : REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
                LocalFree(argv);
                reach_show_wallpaper_problem(result);
                return reach_config_command_exit_code(result);
            }

            if (lstrcmpiW(argv[index], L"--wallpaper-monitor") == 0)
            {
                reach_config_command_result result =
                    index + 2 < argc
                        ? reach_config_command_wallpaper_monitor(argv[index + 1], argv[index + 2])
                        : REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
                LocalFree(argv);
                reach_show_wallpaper_problem(result);
                return reach_config_command_exit_code(result);
            }
        }
    }

    int32_t launched_as_shell = argv != nullptr && reach_arg_present(argc, argv, REACH_LAUNCH_ARG);
    if (argv != nullptr)
    {
        LocalFree(argv);
    }

    reach_diagnostics_log_install("reach");
    reach_crash_dump_install("reach");

    if (!reach_windows_reach_is_installed())
    {
        reach_log_info("launch refused reason=not_installed exit=0");
        MessageBoxW(nullptr,
                    L"Reach is not installed. Run reachctl --install as administrator first.",
                    L"Reach", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    if (!launched_as_shell && reach_windows_other_shell_running())
    {
        reach_log_info("launch refused reason=other_shell exit=0");
        MessageBoxW(nullptr, L"Another shell is running. Sign out and back in to start Reach.",
                    L"Reach", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    if (!launched_as_shell && reach_windows_process_elevated())
    {
        reach_log_info("launch refused reason=elevated exit=0");
        MessageBoxW(nullptr, L"Open Reach without administrator rights.", L"Reach",
                    MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    HANDLE instance_mutex = reach_acquire_instance_mutex();
    if (instance_mutex == nullptr)
    {
        reach_log_info("start skipped reason=instance_running exit=0");
        return 0;
    }

    if (reach_windows_shell_session_record_start())
    {
        reach_log_error("crash loop detected action=fallback_explorer");
        reach_tool_release_display_tint();
        if (reach_windows_shell_session_try_rollback_previous())
        {
            CloseHandle(instance_mutex);
            return 0;
        }
        reach_windows_shell_session_fall_back();
        CloseHandle(instance_mutex);
        return 0;
    }

    reach_result claim = reach_windows_shell_session_claim();
    reach_windows_shell_session_start_health_timer();
    char build_id[REACH_CRASH_REPORT_BUILD_ID_CAPACITY] = {};
    if (!reach_crash_report_build_id_any_thread(build_id, sizeof(build_id)))
    {
        strcpy_s(build_id, "unknown");
    }
    char start_line[256] = {};
    snprintf(start_line, sizeof(start_line),
             "start version=%s commit=%s build=%s parent=%lu as_shell=%d claim=%s",
             REACH_VERSION_STRING, REACH_BUILD_COMMIT, build_id,
             (unsigned long)reach_parent_process_id(), launched_as_shell,
             claim == REACH_OK ? "ok" : "failed");
    reach_log_info(start_line);
    reach_crash_report_begin_run();
    if (reach_windows_snap_turn_off() != REACH_OK)
    {
        reach_log_error("windows snap not turned off");
    }
    if (reach_windows_window_animation_turn_off() != REACH_OK)
    {
        reach_log_error("windows window animation not turned off");
    }

    reach_workload_session workload("reach");
    reach_windows_workload_monitor *workload_monitor =
        reach_windows_workload_monitor_create("reach", 0);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        reach_windows_workload_monitor_destroy(workload_monitor);
        reach_end_after_fatal_error("com initialization", (int)hr);
    }

    int exit_code = 0;
    reach_app *app = nullptr;
    reach_host_desc desc = {};
    desc.owns_shell = claim == REACH_OK;

    reach_result result = reach_app_create(&desc, &app);
    if (result == REACH_OK)
    {
        result = reach_app_start(app);
        if (result == REACH_OK)
        {
            (void)reach_app_update(app, 0.0);
            reach_workload_record_phase("first_frame");
        }
    }

    if (result != REACH_OK)
    {
        reach_windows_workload_monitor_destroy(workload_monitor);
        reach_end_after_fatal_error("start", (int)result);
    }

    HANDLE shutdown_stop_event = CreateEventW(nullptr, TRUE, FALSE, REACH_SHUTDOWN_STOP_EVENT_NAME);
    HANDLE shutdown_restart_event =
        CreateEventW(nullptr, TRUE, FALSE, REACH_SHUTDOWN_RESTART_EVENT_NAME);
    if (shutdown_stop_event != nullptr)
    {
        ResetEvent(shutdown_stop_event);
    }
    if (shutdown_restart_event != nullptr)
    {
        ResetEvent(shutdown_restart_event);
    }

    MSG message = {};
    LARGE_INTEGER frequency = {};
    LARGE_INTEGER previous_counter = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&previous_counter);

    reach_frame_clock frame_clock = {};
    void *frame_timer = reach_windows_frame_timer_create();
    const reach_render_device_port *device_port = reach_app_render_device(app);
    void *wait_handles[4] = {};
    uint32_t wait_count = 0;
    uint32_t device_wait_index = UINT32_MAX;
    uint32_t snapshot_wait_index = UINT32_MAX;
    uint32_t shutdown_stop_wait_index = UINT32_MAX;
    uint32_t shutdown_restart_wait_index = UINT32_MAX;
    void *device_handle = device_port->ops.wait_handle(device_port->device);
    if (device_handle != nullptr)
    {
        device_wait_index = wait_count;
        wait_handles[wait_count++] = device_handle;
    }
    void *snapshot_handle = reach_windows_workload_monitor_event(workload_monitor);
    if (snapshot_handle != nullptr)
    {
        snapshot_wait_index = wait_count;
        wait_handles[wait_count++] = snapshot_handle;
    }
    if (shutdown_stop_event != nullptr)
    {
        shutdown_stop_wait_index = wait_count;
        wait_handles[wait_count++] = shutdown_stop_event;
    }
    if (shutdown_restart_event != nullptr)
    {
        shutdown_restart_wait_index = wait_count;
        wait_handles[wait_count++] = shutdown_restart_event;
    }
    int running = 1;
    reach_hang_guard_start(reach_hang_history_allow_restart);
    while (running)
    {
        reach_render_device_status device_status = device_port->ops.status(device_port->device);
        int32_t device_lost = device_status.state != REACH_RENDER_DEVICE_READY;
        int32_t needed_frame_before_wait = !device_lost && reach_app_needs_frame(app);
        LARGE_INTEGER wait_counter = {};
        QueryPerformanceCounter(&wait_counter);
        double wait_seconds = (double)wait_counter.QuadPart / (double)frequency.QuadPart;
        uint32_t frame_wait_ms = reach_frame_clock_wait_ms(
            &frame_clock, wait_seconds, reach_app_frame_rate_hz(app), needed_frame_before_wait);
        DWORD wait_ms = INFINITE;
        if (device_lost)
        {
            wait_ms = device_status.retry_wait_ms;
        }
        else if (needed_frame_before_wait)
        {
            wait_ms = frame_wait_ms;
        }
        else if (app != nullptr)
        {
            uint32_t idle_wait = reach_app_idle_wait_ms(app);
            wait_ms = idle_wait == REACH_APP_WAIT_FOREVER ? INFINITE : (DWORD)idle_wait;
        }
        reach_hang_guard_idle();
        DWORD wait_result = reach_windows_frame_wait(
            frame_timer, wait_handles, wait_count, wait_ms,
            needed_frame_before_wait ? frame_clock.next_frame_seconds : -1.0);
        reach_hang_guard_busy();
        int32_t device_signalled =
            device_wait_index != UINT32_MAX && wait_result == WAIT_OBJECT_0 + device_wait_index;
        int32_t snapshot_signalled =
            snapshot_wait_index != UINT32_MAX && wait_result == WAIT_OBJECT_0 + snapshot_wait_index;
        int32_t shutdown_stop_signalled = shutdown_stop_wait_index != UINT32_MAX &&
                                          wait_result == WAIT_OBJECT_0 + shutdown_stop_wait_index;
        int32_t shutdown_restart_signalled =
            shutdown_restart_wait_index != UINT32_MAX &&
            wait_result == WAIT_OBJECT_0 + shutdown_restart_wait_index;
        if (shutdown_stop_signalled || shutdown_restart_signalled)
        {
            reach_log_info(shutdown_stop_signalled ? "shutdown stop signalled exit=1"
                                                   : "shutdown restart signalled exit=0");
            running = 0;
            exit_code = shutdown_restart_signalled ? 0 : 1;
            break;
        }
        if (snapshot_signalled)
        {
            reach_workload_record_phase("on_demand");
        }
        reach_workload_add(REACH_WORKLOAD_WAKEUPS, 1);

        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                running = 0;
                exit_code = (int)message.wParam;
                break;
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (app != nullptr)
        {
            if (reach_app_has_pending_events(app))
            {
                (void)reach_app_dispatch_events(app);
            }

            if (device_signalled || device_lost)
            {
                if (reach_app_recover_render_device(app) == REACH_ERROR)
                {
                    reach_end_after_fatal_error("render device recovery", (int)REACH_ERROR);
                }
                device_lost =
                    device_port->ops.status(device_port->device).state != REACH_RENDER_DEVICE_READY;
            }

            LARGE_INTEGER current_counter = {};
            QueryPerformanceCounter(&current_counter);

            int32_t needs_frame_after_messages = !device_lost && reach_app_needs_frame(app);
            double current_seconds = (double)current_counter.QuadPart / (double)frequency.QuadPart;
            int32_t frame_due =
                needed_frame_before_wait
                    ? wait_result == WAIT_TIMEOUT ||
                          current_seconds >= frame_clock.next_frame_seconds
                    : reach_frame_clock_input_frame_due(&frame_clock, current_seconds,
                                                        reach_app_frame_rate_hz(app));
            if (needs_frame_after_messages && frame_due)
            {
                double delta_seconds =
                    needed_frame_before_wait && frequency.QuadPart > 0
                        ? (double)(current_counter.QuadPart - previous_counter.QuadPart) /
                              (double)frequency.QuadPart
                        : 0.0;

                previous_counter = current_counter;

                reach_result update_result = reach_app_update(app, delta_seconds);
                reach_frame_clock_presented(&frame_clock, current_seconds);
                if (update_result != REACH_OK && update_result != REACH_DEVICE_LOST)
                {
                    reach_end_after_fatal_error("update", (int)update_result);
                }
            }
            else if (!needs_frame_after_messages)
            {
                previous_counter = current_counter;
            }
        }
    }

    reach_hang_guard_stop();
    if (app != nullptr)
    {
        (void)reach_app_stop(app);
        reach_app_destroy(app);
    }
    reach_windows_workload_monitor_destroy(workload_monitor);
    reach_windows_frame_timer_destroy(frame_timer);
    CoUninitialize();
    if (shutdown_stop_event != nullptr)
    {
        CloseHandle(shutdown_stop_event);
    }
    if (shutdown_restart_event != nullptr)
    {
        CloseHandle(shutdown_restart_event);
    }
    CloseHandle(instance_mutex);
    reach_crash_report_end_run();
    return exit_code;
}
