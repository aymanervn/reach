#include "windows_adapters_internal.h"

#include "user_launch_win32.h"

#include "reach/protocol/uwp_host_protocol.h"

#include <windows.h>
#include <dwmapi.h>
#include <shlwapi.h>

#include <cstdio>
#include <mutex>
#include <new>

static const wchar_t *REACH_UWP_HOST_EXECUTABLE = L"reachUwp.exe";
static const DWORD REACH_UWP_HOST_CLOAK_ATTRIBUTE = 13;
static const UINT REACH_UWP_HOST_VISIBILITY_EVENT = 0x270;
static const LPARAM REACH_UWP_HOST_VISIBILITY_EVENT_FLAGS = 0x10;
static const WORD REACH_UWP_HOST_ACQUIRE_KEY_ORDINAL = 2509;
static const WORD REACH_UWP_HOST_ENABLE_ACCESS_ORDINAL = 2510;
static const WORD REACH_UWP_HOST_SEND_EVENT_ORDINAL = 2537;

struct reach_uwp_host_access
{
    BOOL(WINAPI *acquire_key)(ULONGLONG *);
    BOOL(WINAPI *enable)(ULONGLONG, BOOL);
    BOOL(WINAPI *send_event)(HWND, UINT, WPARAM, LPARAM);
    ULONGLONG key;
};

struct reach_uwp_host_process
{
    HANDLE process;
    HANDLE requests;
    HANDLE responses;
};

struct reach_uwp_host
{
    std::mutex mutex;
    HANDLE thread = nullptr;
    HANDLE access_thread = nullptr;
    DWORD access_thread_id = 0;
    HRESULT access_result = E_FAIL;
    reach_uwp_host_access access = {};
    HANDLE job = nullptr;
    int32_t stopping = 0;
    reach_uwp_host_restart_callback_on_worker should_restart_on_worker = nullptr;
    void *user = nullptr;
};

static void reach_uwp_host_log_error(const char *step, unsigned long code)
{
    char line[128] = {};
    snprintf(line, sizeof(line), "uwp host: %s code=0x%08lX", step, code);
    reach_log_error(line);
}

static HRESULT reach_uwp_host_last_error(BOOL succeeded)
{
    const DWORD error = GetLastError();
    return succeeded ? S_OK : error != 0 ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

static HRESULT reach_uwp_host_acquire_access(reach_uwp_host_access *access)
{
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    access->acquire_key = reinterpret_cast<BOOL(WINAPI *)(ULONGLONG *)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_UWP_HOST_ACQUIRE_KEY_ORDINAL)));
    access->enable = reinterpret_cast<BOOL(WINAPI *)(ULONGLONG, BOOL)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_UWP_HOST_ENABLE_ACCESS_ORDINAL)));
    access->send_event = reinterpret_cast<BOOL(WINAPI *)(HWND, UINT, WPARAM, LPARAM)>(
        GetProcAddress(user32, MAKEINTRESOURCEA(REACH_UWP_HOST_SEND_EVENT_ORDINAL)));
    if (access->acquire_key == nullptr || access->enable == nullptr ||
        access->send_event == nullptr)
    {
        return E_NOTIMPL;
    }
    SetLastError(0);
    return reach_uwp_host_last_error(access->acquire_key(&access->key));
}

struct reach_uwp_host_access_start
{
    reach_uwp_host *host;
    HANDLE ready;
};

static DWORD WINAPI reach_uwp_host_access_thread(void *context)
{
    const auto *start = static_cast<const reach_uwp_host_access_start *>(context);
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    const HRESULT result = reach_uwp_host_acquire_access(&start->host->access);
    start->host->access_result = result;
    SetEvent(start->ready);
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

static HRESULT reach_uwp_host_start_access(reach_uwp_host *host)
{
    if (host->access_thread != nullptr)
    {
        return host->access_result;
    }

    reach_uwp_host_access_start start = {host, CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (start.ready == nullptr)
    {
        return reach_uwp_host_last_error(FALSE);
    }
    host->access_thread =
        CreateThread(nullptr, 0, reach_uwp_host_access_thread, &start, 0, &host->access_thread_id);
    HRESULT result = reach_uwp_host_last_error(host->access_thread != nullptr);
    if (SUCCEEDED(result))
    {
        WaitForSingleObject(start.ready, INFINITE);
        result = host->access_result;
    }
    CloseHandle(start.ready);
    return result;
}

static HRESULT reach_uwp_host_run(const reach_uwp_host_access *access, DWORD process_id,
                                  const reach_uwp_host_request *request)
{
    SetLastError(0);
    HRESULT result = reach_uwp_host_last_error(access->enable(access->key, TRUE));
    if (FAILED(result))
    {
        return result;
    }

    const HWND window = reinterpret_cast<HWND>((uintptr_t)request->window);
    const BOOL enabled = request->enabled != 0;
    SetLastError(0);
    switch (request->command)
    {
    case REACH_UWP_HOST_COMMAND_CLOAK:
        result = DwmSetWindowAttribute(window, REACH_UWP_HOST_CLOAK_ATTRIBUTE, &enabled,
                                       sizeof(enabled));
        break;
    case REACH_UWP_HOST_COMMAND_VISIBILITY:
        result = reach_uwp_host_last_error(
            access->send_event(window, REACH_UWP_HOST_VISIBILITY_EVENT, 0,
                               enabled | REACH_UWP_HOST_VISIBILITY_EVENT_FLAGS));
        break;
    case REACH_UWP_HOST_COMMAND_ALLOW_FOREGROUND:
        result = reach_uwp_host_last_error(AllowSetForegroundWindow(process_id));
        break;
    default:
        result = E_INVALIDARG;
        break;
    }
    (void)access->enable(access->key, FALSE);
    return result;
}

static void reach_uwp_host_serve(const reach_uwp_host_access *access,
                                 const reach_uwp_host_process *process)
{
    const DWORD process_id = GetProcessId(process->process);
    for (;;)
    {
        reach_uwp_host_request request = {};
        DWORD transferred = 0;
        if (!ReadFile(process->requests, &request, sizeof(request), &transferred, nullptr) ||
            transferred != sizeof(request))
        {
            return;
        }
        const reach_uwp_host_response response = {
            (int32_t)reach_uwp_host_run(access, process_id, &request)};
        if (!WriteFile(process->responses, &response, sizeof(response), &transferred, nullptr) ||
            transferred != sizeof(response))
        {
            return;
        }
    }
}

static void reach_uwp_host_close(HANDLE *handle)
{
    if (*handle != nullptr)
    {
        CloseHandle(*handle);
        *handle = nullptr;
    }
}

static reach_result reach_uwp_host_launch(reach_uwp_host *host, reach_uwp_host_process *out_process)
{
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathRemoveFileSpecW(path) ||
        !PathAppendW(path, REACH_UWP_HOST_EXECUTABLE))
    {
        return REACH_ERROR;
    }

    HANDLE child_output = nullptr;
    HANDLE child_input = nullptr;
    reach_result result = CreatePipe(&out_process->requests, &child_output, nullptr, 0) &&
                                  CreatePipe(&child_input, &out_process->responses, nullptr, 0)
                              ? REACH_OK
                              : REACH_ERROR;
    if (result == REACH_OK)
    {
        std::lock_guard<std::mutex> lock(host->mutex);
        result = host->stopping
                     ? REACH_ERROR
                     : reach_windows_start_helper_in_job(path, child_input, child_output, host->job,
                                                         &out_process->process);
    }
    reach_uwp_host_close(&child_output);
    reach_uwp_host_close(&child_input);
    return result;
}

static DWORD WINAPI reach_uwp_host_thread(void *context)
{
    reach_uwp_host *host = static_cast<reach_uwp_host *>(context);
    const HRESULT access_result = reach_uwp_host_start_access(host);
    if (FAILED(access_result))
    {
        reach_uwp_host_log_error("window access refused", (unsigned long)access_result);
        return 1;
    }

    for (;;)
    {
        reach_uwp_host_process process = {};
        DWORD exit_code = 0;
        if (reach_uwp_host_launch(host, &process) == REACH_OK)
        {
            reach_uwp_host_serve(&host->access, &process);
            (void)TerminateProcess(process.process, 1);
            WaitForSingleObject(process.process, INFINITE);
            (void)GetExitCodeProcess(process.process, &exit_code);
        }
        reach_uwp_host_close(&process.requests);
        reach_uwp_host_close(&process.responses);
        reach_uwp_host_close(&process.process);

        {
            std::lock_guard<std::mutex> lock(host->mutex);
            if (host->stopping)
            {
                return 0;
            }
        }
        reach_uwp_host_log_error("ended", exit_code);
        if (!host->should_restart_on_worker(host->user))
        {
            return 1;
        }
    }
}

static void reach_uwp_host_stop(reach_uwp_host *host)
{
    if (host == nullptr || host->thread == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(host->mutex);
        host->stopping = 1;
        (void)TerminateJobObject(host->job, 0);
    }
    WaitForSingleObject(host->thread, INFINITE);
    reach_uwp_host_close(&host->thread);
}

static reach_result
reach_uwp_host_start(reach_uwp_host *host,
                     reach_uwp_host_restart_callback_on_worker should_restart_on_worker, void *user)
{
    if (host == nullptr || should_restart_on_worker == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_uwp_host_stop(host);
    host->stopping = 0;
    host->should_restart_on_worker = should_restart_on_worker;
    host->user = user;
    host->thread = CreateThread(nullptr, 0, reach_uwp_host_thread, host, 0, nullptr);
    return host->thread != nullptr ? REACH_OK : REACH_ERROR;
}

static void reach_uwp_host_destroy(reach_uwp_host *host)
{
    if (host != nullptr)
    {
        reach_uwp_host_stop(host);
        if (host->access_thread != nullptr)
        {
            (void)PostThreadMessageW(host->access_thread_id, WM_QUIT, 0, 0);
            WaitForSingleObject(host->access_thread, INFINITE);
            reach_uwp_host_close(&host->access_thread);
        }
        reach_uwp_host_close(&host->job);
        delete host;
    }
}

reach_result reach_windows_create_uwp_host(reach_uwp_host_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_uwp_host *host = new (std::nothrow) reach_uwp_host();
    if (host == nullptr)
    {
        return REACH_ERROR;
    }

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    host->job = CreateJobObjectW(nullptr, nullptr);
    if (host->job == nullptr ||
        !SetInformationJobObject(host->job, JobObjectExtendedLimitInformation, &limits,
                                 sizeof(limits)))
    {
        reach_uwp_host_destroy(host);
        return REACH_ERROR;
    }

    *out_port = {};
    out_port->host = host;
    out_port->ops.start = reach_uwp_host_start;
    out_port->ops.stop = reach_uwp_host_stop;
    out_port->ops.destroy = reach_uwp_host_destroy;
    return REACH_OK;
}
