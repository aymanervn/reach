#include "reach_service_client_win32.h"
#include "reach/adapters/windows/reach_service_shared_state.h"
#include "reach/adapters/windows/window_query.h"

#include <windows.h>
#include <shlwapi.h>
#include <wchar.h>

static const DWORD REACH_SERVICE_IO_TIMEOUT_MS = 750;

static int32_t reach_service_verify_server_process(ULONG service_process)
{
    if (service_process == 0 || service_process == GetCurrentProcessId())
    {
        return 0;
    }

    uint32_t writer_pid = reach_service_shared_reader_writer_pid();
    if (writer_pid != 0 && writer_pid != static_cast<uint32_t>(service_process))
    {
        return 0;
    }

    wchar_t expected_path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, expected_path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathRemoveFileSpecW(expected_path) ||
        !PathAppendW(expected_path, L"reachService.exe"))
    {
        return 0;
    }

    uint16_t actual_path[MAX_PATH] = {};
    if (!reach_window_query_process_image_path(service_process, actual_path, MAX_PATH))
    {
        return 0;
    }

    return _wcsicmp(expected_path, reinterpret_cast<const wchar_t *>(actual_path)) == 0;
}

static BOOL reach_service_wait_for_overlapped(HANDLE pipe, OVERLAPPED *overlapped,
                                              DWORD *out_transferred)
{
    if (pipe == INVALID_HANDLE_VALUE || overlapped == nullptr || out_transferred == nullptr)
    {
        return FALSE;
    }

    DWORD transferred = 0;
    DWORD wait = WaitForSingleObject(overlapped->hEvent, REACH_SERVICE_IO_TIMEOUT_MS);
    if (wait == WAIT_OBJECT_0)
    {
        BOOL ok = GetOverlappedResult(pipe, overlapped, &transferred, FALSE);
        if (ok)
        {
            *out_transferred = transferred;
        }
        return ok;
    }

    CancelIoEx(pipe, overlapped);
    (void)GetOverlappedResult(pipe, overlapped, &transferred, TRUE);
    return FALSE;
}

static BOOL reach_service_write_request(HANDLE pipe, const void *request, DWORD bytes,
                                        DWORD *out_written)
{
    if (pipe == INVALID_HANDLE_VALUE || request == nullptr || out_written == nullptr)
    {
        return FALSE;
    }

    *out_written = 0;
    OVERLAPPED overlapped = {};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr)
    {
        return FALSE;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(pipe, request, bytes, nullptr, &overlapped);
    if (ok)
    {
        ok = GetOverlappedResult(pipe, &overlapped, &written, FALSE);
    }
    else if (GetLastError() == ERROR_IO_PENDING)
    {
        ok = reach_service_wait_for_overlapped(pipe, &overlapped, &written);
    }

    CloseHandle(overlapped.hEvent);
    if (ok)
    {
        *out_written = written;
    }
    return ok;
}

static BOOL reach_service_read_response(HANDLE pipe, reach_service_response *response,
                                        DWORD *out_read)
{
    if (pipe == INVALID_HANDLE_VALUE || response == nullptr || out_read == nullptr)
    {
        return FALSE;
    }

    *out_read = 0;
    OVERLAPPED overlapped = {};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (overlapped.hEvent == nullptr)
    {
        return FALSE;
    }

    DWORD read = 0;
    BOOL ok = ReadFile(pipe, response, sizeof(*response), nullptr, &overlapped);
    if (ok)
    {
        ok = GetOverlappedResult(pipe, &overlapped, &read, FALSE);
    }
    else if (GetLastError() == ERROR_IO_PENDING)
    {
        ok = reach_service_wait_for_overlapped(pipe, &overlapped, &read);
    }

    CloseHandle(overlapped.hEvent);
    if (ok)
    {
        *out_read = read;
    }
    return ok;
}

reach_result reach_service_send_request(const reach_service_request *request,
                                        reach_service_response *out_response,
                                        const uint64_t *targets)
{
    if (!reach_service_request_valid(request) ||
        (request->command == REACH_SERVICE_COMMAND_RESTACK && !targets))
    {
        return REACH_INVALID_ARGUMENT;
    }
    auto open_pipe = []
    {
        return CreateFileW(REACH_SERVICE_PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    };
    HANDLE pipe = open_pipe();
    if (pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY &&
        WaitNamedPipeW(REACH_SERVICE_PIPE_NAME, 50))
        pipe = open_pipe();
    if (pipe == INVALID_HANDLE_VALUE)
    {
        return REACH_ERROR;
    }

    DWORD mode_bytes = PIPE_READMODE_MESSAGE;
    (void)SetNamedPipeHandleState(pipe, &mode_bytes, nullptr, nullptr);

    ULONG service_process = 0;
    if (!GetNamedPipeServerProcessId(pipe, &service_process) ||
        !reach_service_verify_server_process(service_process))
    {
        CloseHandle(pipe);
        return REACH_ERROR;
    }

    if (request->command == REACH_SERVICE_COMMAND_ACTIVATE ||
        request->command == REACH_SERVICE_COMMAND_RESTACK)
    {
        (void)AllowSetForegroundWindow(service_process);
    }

    DWORD written = 0;
    BOOL ok = reach_service_write_request(pipe, request, sizeof(*request), &written);
    if (!ok || written != sizeof(*request))
    {
        CloseHandle(pipe);
        return REACH_ERROR;
    }

    uint32_t remaining = request->lower_count + request->raise_count;
    while (remaining != 0)
    {
        const uint32_t count =
            remaining < REACH_SERVICE_RESTACK_CHUNK ? remaining : REACH_SERVICE_RESTACK_CHUNK;
        const DWORD bytes = count * sizeof(*targets);
        if (!reach_service_write_request(pipe, targets, bytes, &written) || written != bytes)
        {
            CloseHandle(pipe);
            return REACH_ERROR;
        }
        remaining -= count;
        targets += count;
    }
    reach_service_response response = {};
    DWORD read = 0;
    ok = reach_service_read_response(pipe, &response, &read);
    CloseHandle(pipe);

    if (!ok || read != sizeof(response) || response.version != reach_service_protocol_version())
    {
        return REACH_ERROR;
    }

    if (out_response != nullptr)
    {
        *out_response = response;
    }
    return static_cast<reach_result>(response.result);
}
