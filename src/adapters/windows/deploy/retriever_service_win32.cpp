#include "reach/adapters/windows/deploy.h"

#include "deploy_internal.h"

#include "reach/support/util.h"

#include <windows.h>
#include <aclapi.h>
#include <accctrl.h>
#include <sddl.h>
#include <taskschd.h>

#include <string>
#include <vector>

static const wchar_t REACH_RETRIEVER_SERVICE_NAME[] = L"ReachRetriever";
static const wchar_t REACH_RETRIEVER_SERVICE_DISPLAY[] = L"Reach File Search (Retriever)";
static const wchar_t REACH_RETRIEVER_SERVICE_DESCRIPTION[] =
    L"Indexes file names for Reach search.";
static const wchar_t REACH_RETRIEVER_PIPE_NAME[] = L"\\\\.\\pipe\\retriever";
static const wchar_t REACH_RETRIEVER_STANDALONE_TASK_NAME[] = L"retriever";
static const wchar_t REACH_RETRIEVER_IMAGE_NAME[] = L"retriever.exe";
static const DWORD REACH_RETRIEVER_SERVICE_WAIT_MS = 5000;
static const DWORD REACH_RETRIEVER_STOP_TIMEOUT_MS = 5000;
static const DWORD REACH_RETRIEVER_PIPE_WAIT_MS = 500;
static const DWORD REACH_RETRIEVER_SERVICE_RESET_PERIOD_S = 86400;
static const DWORD REACH_RETRIEVER_USER_ACCESS =
    SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG;

static SC_HANDLE reach_retriever_open_manager(DWORD access)
{
    return OpenSCManagerW(nullptr, nullptr, access);
}

static int32_t reach_retriever_wait_state(SC_HANDLE service, DWORD wanted_state, DWORD timeout_ms)
{
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;)
    {
        SERVICE_STATUS_PROCESS status = {};
        DWORD bytes_needed = 0;
        if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                                  reinterpret_cast<LPBYTE>(&status), sizeof(status), &bytes_needed))
        {
            return 0;
        }
        if (status.dwCurrentState == wanted_state)
        {
            return 1;
        }
        if (GetTickCount64() >= deadline)
        {
            return 0;
        }
        Sleep(status.dwWaitHint != 0 && status.dwWaitHint < 250 ? status.dwWaitHint : 250);
    }
}

static std::wstring reach_retriever_unquote_binary(const std::wstring &binary)
{
    if (binary.empty())
    {
        return std::wstring();
    }
    if (binary[0] == L'\"')
    {
        size_t closing = binary.find(L'\"', 1);
        return closing != std::wstring::npos ? binary.substr(1, closing - 1) : binary.substr(1);
    }
    size_t space = binary.find(L' ');
    return space != std::wstring::npos ? binary.substr(0, space) : binary;
}

static int32_t reach_retriever_query_config(SC_HANDLE service, DWORD *out_start_type,
                                            std::wstring *out_binary)
{
    DWORD needed = 0;
    QueryServiceConfigW(service, nullptr, 0, &needed);
    if (needed == 0)
    {
        return 0;
    }

    std::vector<BYTE> buffer(needed);
    QUERY_SERVICE_CONFIGW *config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(buffer.data());
    if (!QueryServiceConfigW(service, config, needed, &needed))
    {
        return 0;
    }

    if (out_start_type != nullptr)
    {
        *out_start_type = config->dwStartType;
    }
    if (out_binary != nullptr && config->lpBinaryPathName != nullptr)
    {
        out_binary->assign(config->lpBinaryPathName);
    }
    return 1;
}

reach_result reach_deploy_retriever_install(const wchar_t *retriever_exe, int32_t auto_start,
                                            const wchar_t *user_sid)
{
    REACH_ASSERT(retriever_exe != nullptr);
    if (retriever_exe == nullptr || retriever_exe[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    SC_HANDLE manager = reach_retriever_open_manager(SC_MANAGER_CREATE_SERVICE);
    if (manager == nullptr)
    {
        reach_log_error("retriever service manager open failed");
        return REACH_ERROR;
    }

    std::wstring binary = L"\"";
    binary += retriever_exe;
    binary += L"\" --service";

    DWORD start_type = auto_start != 0 ? SERVICE_AUTO_START : SERVICE_DEMAND_START;

    SC_HANDLE service = CreateServiceW(manager, REACH_RETRIEVER_SERVICE_NAME,
                                       REACH_RETRIEVER_SERVICE_DISPLAY, SERVICE_ALL_ACCESS,
                                       SERVICE_WIN32_OWN_PROCESS, start_type, SERVICE_ERROR_NORMAL,
                                       binary.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
    DWORD created_error = GetLastError();
    if (service == nullptr && created_error == ERROR_SERVICE_EXISTS)
    {
        service = OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME, SERVICE_ALL_ACCESS);
    }
    if (service == nullptr)
    {
        reach_log_error("retriever service create failed");
        CloseServiceHandle(manager);
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    if (ChangeServiceConfigW(service, SERVICE_NO_CHANGE, start_type, SERVICE_NO_CHANGE,
                             binary.c_str(), nullptr, 0, nullptr, nullptr, nullptr, nullptr))
    {
        SC_ACTION actions[3] = {
            {SC_ACTION_RESTART, 5000},
            {SC_ACTION_RESTART, 10000},
            {SC_ACTION_RESTART, 30000},
        };
        SERVICE_FAILURE_ACTIONS failure = {};
        failure.dwResetPeriod = REACH_RETRIEVER_SERVICE_RESET_PERIOD_S;
        failure.cActions = 3;
        failure.lpsaActions = actions;
        (void)ChangeServiceConfig2(service, SERVICE_CONFIG_FAILURE_ACTIONS, &failure);

        SERVICE_DESCRIPTIONW description = {
            const_cast<wchar_t *>(REACH_RETRIEVER_SERVICE_DESCRIPTION)};
        (void)ChangeServiceConfig2(service, SERVICE_CONFIG_DESCRIPTION, &description);

        result = REACH_OK;
        if (user_sid != nullptr && user_sid[0] != 0)
        {
            PSID sid = nullptr;
            if (!ConvertStringSidToSidW(user_sid, &sid))
            {
                reach_log_error("retriever service acl sid parse failed");
                result = REACH_ERROR;
            }
            else
            {
                EXPLICIT_ACCESSW access = {};
                access.grfAccessPermissions = REACH_RETRIEVER_USER_ACCESS;
                access.grfAccessMode = GRANT_ACCESS;
                access.grfInheritance = NO_INHERITANCE;
                access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
                access.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
                access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);

                DWORD sd_size = 0;
                (void)QueryServiceObjectSecurity(service, DACL_SECURITY_INFORMATION, nullptr, 0,
                                                 &sd_size);
                PSECURITY_DESCRIPTOR current_sd = nullptr;
                PACL existing_dacl = nullptr;
                if (sd_size != 0)
                {
                    current_sd = static_cast<PSECURITY_DESCRIPTOR>(LocalAlloc(LPTR, sd_size));
                    BOOL dacl_present = FALSE;
                    BOOL dacl_defaulted = FALSE;
                    if (current_sd == nullptr ||
                        !QueryServiceObjectSecurity(service, DACL_SECURITY_INFORMATION, current_sd,
                                                    sd_size, &sd_size) ||
                        !GetSecurityDescriptorDacl(current_sd, &dacl_present, &existing_dacl,
                                                   &dacl_defaulted))
                    {
                        if (current_sd != nullptr)
                        {
                            LocalFree(current_sd);
                        }
                        LocalFree(sid);
                        CloseServiceHandle(service);
                        CloseServiceHandle(manager);
                        reach_log_error("retriever service acl query failed");
                        return REACH_ERROR;
                    }
                    if (!dacl_present)
                    {
                        existing_dacl = nullptr;
                    }
                }

                PACL merged = nullptr;
                if (SetEntriesInAclW(1, &access, existing_dacl, &merged) != ERROR_SUCCESS)
                {
                    merged = nullptr;
                }
                if (current_sd != nullptr)
                {
                    LocalFree(current_sd);
                }

                SECURITY_DESCRIPTOR updated_sd = {};
                if (merged == nullptr ||
                    !InitializeSecurityDescriptor(&updated_sd, SECURITY_DESCRIPTOR_REVISION) ||
                    !SetSecurityDescriptorDacl(&updated_sd, TRUE, merged, FALSE) ||
                    !SetServiceObjectSecurity(service, DACL_SECURITY_INFORMATION, &updated_sd))
                {
                    reach_log_error("retriever service acl apply failed");
                    result = REACH_ERROR;
                }
                if (merged != nullptr)
                {
                    LocalFree(merged);
                }
                LocalFree(sid);
            }
        }
    }
    else
    {
        reach_log_error("retriever service config failed");
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return result;
}

reach_result reach_deploy_retriever_start(void)
{
    SC_HANDLE manager = reach_retriever_open_manager(SC_MANAGER_CONNECT);
    if (manager == nullptr)
    {
        return REACH_ERROR;
    }

    SC_HANDLE service =
        OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME, SERVICE_START | SERVICE_QUERY_STATUS);
    if (service == nullptr)
    {
        CloseServiceHandle(manager);
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    if (StartServiceW(service, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING)
    {
        ULONGLONG deadline = GetTickCount64() + 1500;
        for (;;)
        {
            SERVICE_STATUS_PROCESS status = {};
            DWORD bytes_needed = 0;
            if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                                      reinterpret_cast<LPBYTE>(&status), sizeof(status),
                                      &bytes_needed))
            {
                break;
            }
            if (status.dwCurrentState == SERVICE_RUNNING)
            {
                result = REACH_OK;
                break;
            }
            if (status.dwCurrentState == SERVICE_STOPPED ||
                status.dwCurrentState == SERVICE_STOP_PENDING)
            {
                result = REACH_ERROR;
                break;
            }
            if (GetTickCount64() >= deadline)
            {
                result = status.dwCurrentState == SERVICE_START_PENDING ? REACH_OK : REACH_ERROR;
                break;
            }
            Sleep(150);
        }
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return result;
}

reach_result reach_deploy_retriever_stop(uint32_t timeout_ms)
{
    SC_HANDLE manager = reach_retriever_open_manager(SC_MANAGER_CONNECT);
    if (manager == nullptr)
    {
        return REACH_ERROR;
    }

    SC_HANDLE service =
        OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME, SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (service == nullptr)
    {
        CloseServiceHandle(manager);
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    SERVICE_STATUS_PROCESS status = {};
    DWORD bytes_needed = 0;
    if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&status),
                             sizeof(status), &bytes_needed))
    {
        if (status.dwCurrentState == SERVICE_STOPPED)
        {
            result = REACH_OK;
        }
        else
        {
            SERVICE_STATUS control_status = {};
            if (ControlService(service, SERVICE_CONTROL_STOP, &control_status) ||
                GetLastError() == ERROR_SERVICE_NOT_ACTIVE)
            {
                result = reach_retriever_wait_state(service, SERVICE_STOPPED, timeout_ms)
                             ? REACH_OK
                             : REACH_ERROR;
            }
        }
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return result;
}

reach_result reach_deploy_retriever_query_state(int32_t *out_installed, int32_t *out_running,
                                                int32_t *out_auto_start, int32_t *out_owned_by_root,
                                                const wchar_t *root_dir)
{
    if (out_installed == nullptr || out_running == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_installed = 0;
    *out_running = 0;
    if (out_auto_start != nullptr)
    {
        *out_auto_start = 0;
    }
    if (out_owned_by_root != nullptr)
    {
        *out_owned_by_root = 0;
    }

    SC_HANDLE manager = reach_retriever_open_manager(SC_MANAGER_CONNECT);
    if (manager == nullptr)
    {
        return REACH_ERROR;
    }

    DWORD desired_access = SERVICE_QUERY_STATUS;
    if (out_auto_start != nullptr || out_owned_by_root != nullptr)
    {
        desired_access |= SERVICE_QUERY_CONFIG;
    }

    SC_HANDLE service = OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME, desired_access);
    if (service == nullptr)
    {
        CloseServiceHandle(manager);
        return REACH_OK;
    }

    *out_installed = 1;

    if (out_auto_start != nullptr || out_owned_by_root != nullptr)
    {
        DWORD start_type = SERVICE_NO_CHANGE;
        std::wstring binary;
        if (reach_retriever_query_config(service, &start_type, &binary))
        {
            std::wstring unquoted = reach_retriever_unquote_binary(binary);
            if (out_auto_start != nullptr)
            {
                *out_auto_start = start_type == SERVICE_AUTO_START;
            }
            if (out_owned_by_root != nullptr)
            {
                *out_owned_by_root = root_dir != nullptr &&
                                     reach_deploy_path_starts_with(unquoted.c_str(), root_dir);
            }
        }
    }

    SERVICE_STATUS_PROCESS status = {};
    DWORD bytes_needed = 0;
    if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&status),
                             sizeof(status), &bytes_needed))
    {
        *out_running = status.dwCurrentState == SERVICE_RUNNING ||
                       status.dwCurrentState == SERVICE_START_PENDING;
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return REACH_OK;
}

reach_result reach_deploy_retriever_remove_if_owned(const wchar_t *root_dir)
{
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    SC_HANDLE manager = reach_retriever_open_manager(SC_MANAGER_CONNECT);
    if (manager == nullptr)
    {
        return REACH_ERROR;
    }

    SC_HANDLE service =
        OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME,
                     SERVICE_QUERY_CONFIG | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
    if (service == nullptr)
    {
        CloseServiceHandle(manager);
        return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST ? REACH_OK : REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    DWORD start_type = SERVICE_NO_CHANGE;
    std::wstring binary;
    if (reach_retriever_query_config(service, &start_type, &binary))
    {
        std::wstring unquoted = reach_retriever_unquote_binary(binary);
        if (reach_deploy_path_starts_with(unquoted.c_str(), root_dir))
        {
            (void)reach_deploy_retriever_stop(REACH_RETRIEVER_STOP_TIMEOUT_MS);
            result = DeleteService(service) ? REACH_OK : REACH_ERROR;
        }
        else
        {
            result = REACH_OK;
        }
    }
    else
    {
        result = REACH_OK;
    }

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return result;
}

int32_t reach_deploy_retriever_ping(char *out_version, size_t capacity)
{
    if (out_version == nullptr || capacity == 0)
    {
        return 0;
    }
    out_version[0] = 0;

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        HANDLE pipe = CreateFileW(REACH_RETRIEVER_PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0,
                                  nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
        {
            if (GetLastError() != ERROR_PIPE_BUSY ||
                !WaitNamedPipeW(REACH_RETRIEVER_PIPE_NAME, REACH_RETRIEVER_PIPE_WAIT_MS))
            {
                return 0;
            }
            continue;
        }

        char request[] = "PING\n";
        DWORD written = 0;
        int32_t ok = WriteFile(pipe, request, sizeof(request) - 1, &written, nullptr) &&
                     written == sizeof(request) - 1;

        if (ok)
        {
            char response[512] = {};
            DWORD read = 0;
            ok = ReadFile(pipe, response, sizeof(response) - 1, &read, nullptr) && read > 0;
            if (ok)
            {
                static const char pong_prefix[] = "* pong ";
                size_t prefix_length = sizeof(pong_prefix) - 1;
                if (read >= prefix_length && memcmp(response, pong_prefix, prefix_length) == 0)
                {
                    size_t length = 0;
                    while (prefix_length + length < read &&
                           response[prefix_length + length] != '\n' &&
                           response[prefix_length + length] != '\r')
                    {
                        ++length;
                    }
                    if (length + 1 > capacity)
                    {
                        length = capacity - 1;
                    }
                    memcpy(out_version, response + prefix_length, length);
                    out_version[length] = 0;
                    ok = out_version[0] != 0;
                }
                else
                {
                    ok = 0;
                }
            }
        }

        CloseHandle(pipe);
        return ok;
    }

    return 0;
}

struct reach_retriever_standalone_context
{
    const wchar_t *service_binary;
};

static void reach_retriever_standalone_visit(DWORD process_id, const wchar_t *image_name,
                                             const wchar_t *exe_path, void *user)
{
    (void)image_name;
    reach_retriever_standalone_context *context =
        static_cast<reach_retriever_standalone_context *>(user);
    if (context->service_binary != nullptr && lstrcmpiW(exe_path, context->service_binary) == 0)
    {
        return;
    }

    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, process_id);
    if (process != nullptr)
    {
        (void)TerminateProcess(process, 1);
        CloseHandle(process);
    }
}

void reach_deploy_retriever_detect_standalone(const wchar_t *root_dir, int32_t *out_has_task,
                                              int32_t *out_external_pipe)
{
    if (out_has_task == nullptr || out_external_pipe == nullptr)
    {
        return;
    }
    *out_has_task = 0;
    *out_external_pipe = 0;

    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int32_t com_initialized = SUCCEEDED(com);
    if (com_initialized || com == RPC_E_CHANGED_MODE)
    {
        ITaskService *service = nullptr;
        ITaskFolder *root = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_ITaskService, reinterpret_cast<void **>(&service));
        if (SUCCEEDED(hr) && service != nullptr)
        {
            VARIANT empty = {};
            VariantInit(&empty);
            hr = service->Connect(empty, empty, empty, empty);
            if (SUCCEEDED(hr))
            {
                BSTR root_path = SysAllocString(L"\\");
                if (root_path != nullptr)
                {
                    hr = service->GetFolder(root_path, &root);
                    SysFreeString(root_path);
                }
            }
            if (SUCCEEDED(hr) && root != nullptr)
            {
                BSTR task_name = SysAllocString(REACH_RETRIEVER_STANDALONE_TASK_NAME);
                IRegisteredTask *task = nullptr;
                if (task_name != nullptr)
                {
                    hr = root->GetTask(task_name, &task);
                    SysFreeString(task_name);
                }
                if (SUCCEEDED(hr) && task != nullptr)
                {
                    *out_has_task = 1;
                    task->Release();
                }
                root->Release();
            }
            service->Release();
        }
    }
    if (com_initialized)
    {
        CoUninitialize();
    }

    int32_t installed = 0;
    int32_t running = 0;
    int32_t auto_start = 0;
    int32_t owned = 0;
    (void)reach_deploy_retriever_query_state(&installed, &running, &auto_start, &owned, root_dir);

    char version[64] = {};
    if (!running && reach_deploy_retriever_ping(version, sizeof(version)) != 0)
    {
        *out_external_pipe = 1;
    }
}

void reach_deploy_retriever_remove_standalone_task(void)
{
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int32_t com_initialized = SUCCEEDED(com);
    if (com_initialized || com == RPC_E_CHANGED_MODE)
    {
        ITaskService *service = nullptr;
        ITaskFolder *root = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_ITaskService, reinterpret_cast<void **>(&service));
        if (SUCCEEDED(hr) && service != nullptr)
        {
            VARIANT empty = {};
            VariantInit(&empty);
            hr = service->Connect(empty, empty, empty, empty);
            if (SUCCEEDED(hr))
            {
                BSTR root_path = SysAllocString(L"\\");
                if (root_path != nullptr)
                {
                    hr = service->GetFolder(root_path, &root);
                    SysFreeString(root_path);
                }
            }
            if (SUCCEEDED(hr) && root != nullptr)
            {
                BSTR task_name = SysAllocString(REACH_RETRIEVER_STANDALONE_TASK_NAME);
                if (task_name != nullptr)
                {
                    (void)root->DeleteTask(task_name, 0);
                    SysFreeString(task_name);
                }
                root->Release();
            }
            service->Release();
        }
    }
    if (com_initialized)
    {
        CoUninitialize();
    }

    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    std::wstring service_binary;
    if (manager != nullptr)
    {
        SC_HANDLE service =
            OpenServiceW(manager, REACH_RETRIEVER_SERVICE_NAME, SERVICE_QUERY_CONFIG);
        if (service != nullptr)
        {
            (void)reach_retriever_query_config(service, nullptr, &service_binary);
            CloseServiceHandle(service);
        }
        CloseServiceHandle(manager);
    }

    if (!service_binary.empty() && service_binary[0] == L'\"')
    {
        size_t closing = service_binary.find(L'\"', 1);
        service_binary = closing != std::wstring::npos ? service_binary.substr(1, closing - 1)
                                                       : service_binary.substr(1);
    }

    reach_retriever_standalone_context context = {service_binary.empty() ? nullptr
                                                                         : service_binary.c_str()};
    reach_deploy_visit_session_processes(REACH_RETRIEVER_IMAGE_NAME,
                                         reach_retriever_standalone_visit, &context);
}