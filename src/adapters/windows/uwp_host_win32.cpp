#include "windows_adapters_internal.h"

#include "shell_access_win32.h"
#include "user_launch_win32.h"

#include "reach/protocol/uwp_host_protocol.h"

#include <windows.h>
#include <shlwapi.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <new>

static const wchar_t *REACH_UWP_HOST_EXECUTABLE = L"reachUwp.exe";
static const UINT REACH_UWP_HOST_VISIBILITY_EVENT = 0x270;
static const UINT REACH_UWP_HOST_CLOSED_EVENT = 0x273;

static std::atomic<int32_t> g_uwp_host_gave_up{0};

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
    int32_t has_access = 0;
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

struct reach_uwp_host_call
{
    DWORD process_id;
    const reach_uwp_host_request *request;
};

static HRESULT reach_uwp_host_run(const reach_shell_access *access, void *context)
{
    const reach_uwp_host_call *call = static_cast<const reach_uwp_host_call *>(context);
    const HWND window = reinterpret_cast<HWND>((uintptr_t)call->request->window);
    const BOOL enabled = call->request->enabled != 0;
    switch (call->request->command)
    {
    case REACH_UWP_HOST_COMMAND_CLOAK:
        return reach_shell_access_cloak(window, enabled);
    case REACH_UWP_HOST_COMMAND_VISIBILITY:
        return reach_uwp_host_last_error(
            access->send_event(window, REACH_UWP_HOST_VISIBILITY_EVENT, 0, enabled));
    case REACH_UWP_HOST_COMMAND_CLOSED:
        return reach_uwp_host_last_error(
            access->send_event(window, REACH_UWP_HOST_CLOSED_EVENT, 0, 0));
    case REACH_UWP_HOST_COMMAND_ALLOW_FOREGROUND:
        return reach_uwp_host_last_error(AllowSetForegroundWindow(call->process_id));
    default:
        return E_INVALIDARG;
    }
}

static void reach_uwp_host_serve(const reach_uwp_host_process *process)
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
        reach_uwp_host_call call = {process_id, &request};
        const reach_uwp_host_response response = {
            (int32_t)reach_shell_access_run_any_thread(reach_uwp_host_run, &call)};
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
    if (!host->has_access)
    {
        const HRESULT access_result = reach_shell_access_acquire_any_thread();
        if (FAILED(access_result))
        {
            reach_uwp_host_log_error("window access refused", (unsigned long)access_result);
            g_uwp_host_gave_up = 1;
            return 1;
        }
        host->has_access = 1;
    }

    for (;;)
    {
        reach_uwp_host_process process = {};
        DWORD exit_code = 0;
        if (reach_uwp_host_launch(host, &process) == REACH_OK)
        {
            reach_uwp_host_serve(&process);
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
            g_uwp_host_gave_up = 1;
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
    g_uwp_host_gave_up = 0;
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
        if (host->has_access)
        {
            reach_shell_access_release_any_thread();
        }
        reach_uwp_host_close(&host->job);
        delete host;
    }
}

int32_t reach_windows_uwp_host_gave_up_any_thread(void)
{
    return g_uwp_host_gave_up;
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
