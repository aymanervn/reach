#include "reach/adapters/windows/deploy.h"

#include "deploy_internal.h"

#include "reach/support/util.h"

#include <tlhelp32.h>
#include <sddl.h>
#include <taskschd.h>
#include <userenv.h>

#include <string>
#include <vector>

static const wchar_t REACH_DEPLOY_REACH_IMAGE[] = L"reach.exe";
static const wchar_t REACH_DEPLOY_ELEVATE_EXE_NAME[] = L"reachElevate.exe";
static const wchar_t REACH_DEPLOY_UNINSTALLER_EXE_NAME[] = L"uninstallReach.exe";
static const wchar_t *const REACH_DEPLOY_HELPER_IMAGES[] = {
    L"reachSettings.exe", L"reachService.exe", L"reachUwp.exe", L"reachMenu.exe"};
static const DWORD REACH_DEPLOY_PROCESS_POLL_MS = 100;
static const DWORD REACH_DEPLOY_TERMINATE_WAIT_MS = 5000;
static const size_t REACH_DEPLOY_PATH_CAPACITY = 1024;

struct reach_deploy_visit_context
{
    reach_deploy_process_visit visit;
    void *user;
};

void reach_deploy_visit_session_processes(const wchar_t *image_name,
                                          reach_deploy_process_visit visit, void *user)
{
    REACH_ASSERT(visit != nullptr);
    if (visit == nullptr)
    {
        return;
    }

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return;
    }

    DWORD current_session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &current_session))
    {
        CloseHandle(snapshot);
        return;
    }

    reach_deploy_visit_context context = {visit, user};
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry))
    {
        if (entry.th32ProcessID == GetCurrentProcessId())
        {
            continue;
        }

        if (image_name != nullptr && lstrcmpiW(entry.szExeFile, image_name) != 0)
        {
            continue;
        }

        DWORD session = 0;
        if (ProcessIdToSessionId(entry.th32ProcessID, &session) && session == current_session)
        {
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE,
                                         entry.th32ProcessID);
            if (process == nullptr)
            {
                continue;
            }

            wchar_t image[MAX_PATH] = {};
            DWORD length = MAX_PATH;
            int32_t ok = QueryFullProcessImageNameW(process, 0, image, &length) != 0;
            CloseHandle(process);
            if (!ok)
            {
                continue;
            }

            const wchar_t *slash = wcsrchr(image, L'\\');
            context.visit(entry.th32ProcessID, slash != nullptr ? slash + 1 : image, image,
                          context.user);
        }
    }
    CloseHandle(snapshot);
}

static void reach_deploy_filter_visit(DWORD process_id, const wchar_t *image_name,
                                      const wchar_t *exe_path, void *user)
{
    (void)process_id;
    (void)exe_path;
    int32_t *count = static_cast<int32_t *>(user);
    if (lstrcmpiW(image_name, REACH_DEPLOY_REACH_IMAGE) == 0)
    {
        ++*count;
    }
}

static int32_t reach_deploy_reach_process_count(void)
{
    int32_t count = 0;
    reach_deploy_visit_session_processes(nullptr, reach_deploy_filter_visit, &count);
    return count;
}

void reach_deploy_terminate_image(const wchar_t *image_name, DWORD exit_code)
{
    struct reach_deploy_terminate_context
    {
        const wchar_t *image_name;
        DWORD exit_code;
    } context = {image_name, exit_code};

    auto terminate_proc =
        [](DWORD process_id, const wchar_t *image_name, const wchar_t *exe_path, void *user)
    {
        (void)exe_path;
        reach_deploy_terminate_context *context_ptr =
            static_cast<reach_deploy_terminate_context *>(user);
        if (lstrcmpiW(image_name, context_ptr->image_name) != 0)
        {
            return;
        }

        HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, process_id);
        if (process == nullptr)
        {
            return;
        }

        TerminateProcess(process, context_ptr->exit_code);
        WaitForSingleObject(process, REACH_DEPLOY_TERMINATE_WAIT_MS);
        CloseHandle(process);
    };

    reach_deploy_visit_session_processes(image_name, terminate_proc, &context);
}

reach_result reach_deploy_signal_reach_shutdown(int32_t restart, uint32_t timeout_ms)
{
    const wchar_t *event_name =
        restart != 0 ? REACH_SHUTDOWN_RESTART_EVENT_NAME : REACH_SHUTDOWN_STOP_EVENT_NAME;

    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, event_name);
    if (event != nullptr)
    {
        (void)SetEvent(event);
        CloseHandle(event);
    }

    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    while (reach_deploy_reach_process_count() != 0 && GetTickCount64() < deadline)
    {
        Sleep(REACH_DEPLOY_PROCESS_POLL_MS);
    }

    if (reach_deploy_reach_process_count() != 0)
    {
        reach_log_info("shutdown signal timed out action=terminate");
        reach_deploy_terminate_image(REACH_DEPLOY_REACH_IMAGE, restart != 0 ? 0 : 1);
    }

    return reach_deploy_reach_process_count() == 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_deploy_stop_all_reach(int32_t restart, uint32_t timeout_ms)
{
    reach_result result = reach_deploy_signal_reach_shutdown(restart, timeout_ms);
    for (const wchar_t *image : REACH_DEPLOY_HELPER_IMAGES)
    {
        reach_deploy_terminate_image(image, 1);
    }
    return result;
}

static int32_t reach_deploy_candidate_file_usable(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static int32_t reach_deploy_module_directory(wchar_t *out_dir, DWORD capacity)
{
    REACH_ASSERT(out_dir != nullptr);
    wchar_t module_path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return 0;
    }

    wchar_t *slash = wcsrchr(module_path, L'\\');
    if (slash == nullptr)
    {
        return 0;
    }
    *slash = 0;
    return lstrcpynW(out_dir, module_path, capacity) != nullptr;
}

int32_t reach_deploy_locate_elevate_exe(wchar_t *out_path, size_t capacity)
{
    if (out_path == nullptr || capacity == 0)
    {
        return 0;
    }
    out_path[0] = 0;

    wchar_t module_dir[MAX_PATH] = {};
    if (!reach_deploy_module_directory(module_dir, MAX_PATH))
    {
        return 0;
    }

    wchar_t candidate[MAX_PATH] = {};
    if (swprintf_s(candidate, L"%ls\\%ls", module_dir, REACH_DEPLOY_ELEVATE_EXE_NAME) > 0 &&
        reach_deploy_candidate_file_usable(candidate))
    {
        wcsncpy_s(out_path, capacity, candidate, _TRUNCATE);
        return 1;
    }

    if (swprintf_s(candidate, L"%ls\\app\\%ls", module_dir, REACH_DEPLOY_ELEVATE_EXE_NAME) > 0 &&
        reach_deploy_candidate_file_usable(candidate))
    {
        wcsncpy_s(out_path, capacity, candidate, _TRUNCATE);
        return 1;
    }

    wchar_t root[MAX_PATH] = {};
    if (reach_deploy_default_root(root, MAX_PATH) == REACH_OK &&
        swprintf_s(candidate, L"%ls\\app\\%ls", root, REACH_DEPLOY_ELEVATE_EXE_NAME) > 0 &&
        reach_deploy_candidate_file_usable(candidate))
    {
        wcsncpy_s(out_path, capacity, candidate, _TRUNCATE);
        return 1;
    }

    return 0;
}

int32_t reach_deploy_locate_uninstaller_exe(wchar_t *out_path, size_t capacity)
{
    if (out_path == nullptr || capacity == 0)
    {
        return 0;
    }
    out_path[0] = 0;

    wchar_t root[REACH_DEPLOY_PATH_CAPACITY] = {};
    if (reach_deploy_query_installed(root, ARRAYSIZE(root), nullptr, 0) == 0 || root[0] == 0)
    {
        if (reach_deploy_default_root(root, ARRAYSIZE(root)) != REACH_OK || root[0] == 0)
        {
            return 0;
        }
    }

    wchar_t candidate[REACH_DEPLOY_PATH_CAPACITY] = {};
    if (swprintf_s(candidate, L"%ls\\%ls", root, REACH_DEPLOY_UNINSTALLER_EXE_NAME) <= 0 ||
        !reach_deploy_candidate_file_usable(candidate))
    {
        return 0;
    }

    wcsncpy_s(out_path, capacity, candidate, _TRUNCATE);
    return out_path[0] != 0 ? 1 : 0;
}

static std::wstring reach_deploy_build_command(const wchar_t *exe_path, const wchar_t *args)
{
    std::wstring command = L"\"";
    command += exe_path;
    command += L"\"";
    if (args != nullptr && args[0] != 0)
    {
        command += L" ";
        command += args;
    }
    return command;
}

reach_result reach_deploy_run_process(const wchar_t *exe_path, const wchar_t *args,
                                      const wchar_t *working_dir, int32_t hidden, int32_t wait,
                                      DWORD *out_exit_code)
{
    REACH_ASSERT(exe_path != nullptr);
    if (exe_path == nullptr || exe_path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring command = reach_deploy_build_command(exe_path, args);

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    if (hidden != 0)
    {
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
    }

    PROCESS_INFORMATION info = {};
    DWORD creation_flags = hidden != 0 ? CREATE_NO_WINDOW : 0;
    if (!CreateProcessW(exe_path, command.data(), nullptr, nullptr, FALSE, creation_flags, nullptr,
                        working_dir, &startup, &info))
    {
        return REACH_ERROR;
    }
    CloseHandle(info.hThread);

    if (wait != 0)
    {
        WaitForSingleObject(info.hProcess, INFINITE);
    }
    if (out_exit_code != nullptr)
    {
        DWORD code = STILL_ACTIVE;
        (void)GetExitCodeProcess(info.hProcess, &code);
        *out_exit_code = code;
    }
    CloseHandle(info.hProcess);
    return REACH_OK;
}

static void reach_deploy_reap_process(const PROCESS_INFORMATION *info, int32_t wait,
                                      DWORD *out_exit_code)
{
    CloseHandle(info->hThread);
    if (wait != 0)
    {
        WaitForSingleObject(info->hProcess, INFINITE);
    }
    if (out_exit_code != nullptr)
    {
        DWORD code = STILL_ACTIVE;
        (void)GetExitCodeProcess(info->hProcess, &code);
        *out_exit_code = code;
    }
    CloseHandle(info->hProcess);
}

static reach_result reach_deploy_launch_with_linked_token(const wchar_t *command,
                                                          const wchar_t *working_dir, int32_t wait,
                                                          DWORD *out_exit_code)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return REACH_ERROR;
    }

    TOKEN_LINKED_TOKEN linked = {};
    DWORD returned = 0;
    int32_t has_linked =
        GetTokenInformation(token, TokenLinkedToken, &linked, sizeof(linked), &returned) &&
        linked.LinkedToken != nullptr;
    CloseHandle(token);
    if (!has_linked)
    {
        return REACH_ERROR;
    }

    HANDLE primary_token = nullptr;
    int32_t duplicated =
        DuplicateTokenEx(linked.LinkedToken, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation,
                         TokenPrimary, &primary_token) != 0 &&
        primary_token != nullptr;
    CloseHandle(linked.LinkedToken);
    if (!duplicated)
    {
        reach_log_error("linked user launch refused reason=token_duplicate");
        return REACH_ERROR;
    }

    LPVOID environment = nullptr;
    if (!CreateEnvironmentBlock(&environment, primary_token, FALSE))
    {
        CloseHandle(primary_token);
        reach_log_error("linked user launch refused reason=environment");
        return REACH_ERROR;
    }

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info = {};
    DWORD creation_flags = CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW;
    reach_result result = REACH_ERROR;
    if (CreateProcessWithTokenW(primary_token, LOGON_WITH_PROFILE, nullptr,
                                const_cast<wchar_t *>(command), creation_flags, environment,
                                working_dir, &startup, &info))
    {
        reach_deploy_reap_process(&info, wait, out_exit_code);
        result = REACH_OK;
    }
    else if (CreateProcessAsUserW(primary_token, nullptr, const_cast<wchar_t *>(command), nullptr,
                                  nullptr, FALSE, creation_flags, environment, working_dir,
                                  &startup, &info))
    {
        reach_deploy_reap_process(&info, wait, out_exit_code);
        result = REACH_OK;
    }

    DestroyEnvironmentBlock(environment);
    CloseHandle(primary_token);
    return result;
}

static reach_result reach_deploy_launch_via_task_scheduler(const wchar_t *exe_path,
                                                           const wchar_t *args,
                                                           const wchar_t *working_dir, int32_t wait,
                                                           DWORD *out_exit_code)
{
    REACH_ASSERT(exe_path != nullptr);
    int32_t com_initialized = 0;
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(com))
    {
        com_initialized = 1;
    }
    else if (com != RPC_E_CHANGED_MODE)
    {
        reach_log_error("linked user launch refused reason=com_init");
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    ITaskService *service = nullptr;
    ITaskFolder *folder = nullptr;
    ITaskDefinition *definition = nullptr;
    IRegisteredTask *registered = nullptr;
    IRunningTask *running = nullptr;
    wchar_t task_name[128] = {};

    VARIANT empty = {};
    VariantInit(&empty);

    do
    {
        if (swprintf_s(task_name, L"ReachUserLaunch_%lu_%llu", GetCurrentProcessId(),
                       (unsigned long long)GetTickCount64()) <= 0)
        {
            break;
        }

        HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_ITaskService, reinterpret_cast<void **>(&service));
        if (SUCCEEDED(hr))
        {
            hr = service->Connect(empty, empty, empty, empty);
        }

        BSTR root_path = nullptr;
        if (SUCCEEDED(hr))
        {
            root_path = SysAllocString(L"\\");
            hr = root_path != nullptr ? service->GetFolder(root_path, &folder) : E_OUTOFMEMORY;
            SysFreeString(root_path);
        }

        if (SUCCEEDED(hr))
        {
            hr = service->NewTask(0, &definition);
        }
        if (FAILED(hr))
        {
            reach_log_error("linked user launch refused reason=task_service");
            break;
        }

        IPrincipal *principal = nullptr;
        IActionCollection *actions = nullptr;
        IAction *action = nullptr;
        IExecAction *exec = nullptr;
        BSTR value = nullptr;

        hr = definition->get_Principal(&principal);
        if (SUCCEEDED(hr))
        {
            hr = principal->put_RunLevel(TASK_RUNLEVEL_LUA);
        }
        if (SUCCEEDED(hr))
        {
            hr = principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
        }
        if (SUCCEEDED(hr))
        {
            hr = definition->get_Actions(&actions);
        }
        if (SUCCEEDED(hr))
        {
            hr = actions->Create(TASK_ACTION_EXEC, &action);
        }
        if (SUCCEEDED(hr))
        {
            hr = action->QueryInterface(IID_IExecAction, reinterpret_cast<void **>(&exec));
        }
        if (SUCCEEDED(hr))
        {
            value = SysAllocString(exe_path);
            hr = value != nullptr ? exec->put_Path(value) : E_OUTOFMEMORY;
            SysFreeString(value);
        }
        if (SUCCEEDED(hr) && args != nullptr && args[0] != 0)
        {
            value = SysAllocString(args);
            hr = value != nullptr ? exec->put_Arguments(value) : E_OUTOFMEMORY;
            SysFreeString(value);
        }
        if (SUCCEEDED(hr) && working_dir != nullptr && working_dir[0] != 0)
        {
            value = SysAllocString(working_dir);
            hr = value != nullptr ? exec->put_WorkingDirectory(value) : E_OUTOFMEMORY;
            SysFreeString(value);
        }

        if (exec != nullptr)
        {
            exec->Release();
        }
        if (action != nullptr)
        {
            action->Release();
        }
        if (actions != nullptr)
        {
            actions->Release();
        }
        if (principal != nullptr)
        {
            principal->Release();
        }
        if (FAILED(hr))
        {
            reach_log_error("linked user launch refused reason=task_config");
            break;
        }

        BSTR name = SysAllocString(task_name);
        if (name == nullptr)
        {
            hr = E_OUTOFMEMORY;
        }
        else
        {
            hr = folder->RegisterTaskDefinition(name, definition, TASK_CREATE_OR_UPDATE, empty,
                                                empty, TASK_LOGON_INTERACTIVE_TOKEN, empty,
                                                &registered);
            SysFreeString(name);
        }
        if (FAILED(hr))
        {
            reach_log_error("linked user launch refused reason=task_register");
            break;
        }

        hr = registered->Run(empty, &running);
        if (FAILED(hr))
        {
            reach_log_error("linked user launch refused reason=task_run");
            break;
        }

        if (wait != 0)
        {
            ULONGLONG deadline = GetTickCount64() + 60000;
            for (;;)
            {
                if (FAILED(running->Refresh()))
                {
                    break;
                }
                TASK_STATE state = TASK_STATE_UNKNOWN;
                if (FAILED(running->get_State(&state)))
                {
                    break;
                }
                if (state != TASK_STATE_QUEUED && state != TASK_STATE_RUNNING)
                {
                    break;
                }
                if (GetTickCount64() >= deadline)
                {
                    break;
                }
                Sleep(100);
            }
        }

        if (out_exit_code != nullptr)
        {
            LONG task_result = 1;
            if (SUCCEEDED(registered->get_LastTaskResult(&task_result)))
            {
                *out_exit_code = (DWORD)task_result;
            }
        }
        result = REACH_OK;
    } while (false);

    if (running != nullptr)
    {
        running->Release();
    }
    if (registered != nullptr)
    {
        registered->Release();
    }
    if (folder != nullptr)
    {
        BSTR name = SysAllocString(task_name);
        if (name != nullptr)
        {
            (void)folder->DeleteTask(name, 0);
            SysFreeString(name);
        }
        folder->Release();
    }
    if (definition != nullptr)
    {
        definition->Release();
    }
    if (service != nullptr)
    {
        service->Release();
    }
    if (com_initialized)
    {
        CoUninitialize();
    }
    return result;
}

reach_result reach_deploy_launch_as_linked_user(const wchar_t *exe_path, const wchar_t *args,
                                                const wchar_t *working_dir, int32_t wait,
                                                DWORD *out_exit_code)
{
    REACH_ASSERT(exe_path != nullptr);
    if (exe_path == nullptr || exe_path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring command = reach_deploy_build_command(exe_path, args);
    if (reach_deploy_launch_with_linked_token(command.c_str(), working_dir, wait, out_exit_code) ==
        REACH_OK)
    {
        return REACH_OK;
    }

    reach_log_error("linked user launch falling back to task scheduler");
    return reach_deploy_launch_via_task_scheduler(exe_path, args, working_dir, wait, out_exit_code);
}

static int32_t reach_deploy_token_user_sid(HANDLE token, wchar_t *out_sid, size_t capacity)
{
    DWORD needed = 0;
    (void)GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    int32_t ok = needed > 0;
    std::vector<BYTE> buffer;
    if (ok)
    {
        buffer.resize(needed);
        ok = GetTokenInformation(token, TokenUser, buffer.data(), needed, &needed);
    }

    if (!ok)
    {
        return 0;
    }

    TOKEN_USER *token_user = reinterpret_cast<TOKEN_USER *>(buffer.data());
    wchar_t *sid = nullptr;
    if (token_user == nullptr || token_user->User.Sid == nullptr ||
        !ConvertSidToStringSidW(token_user->User.Sid, &sid))
    {
        return 0;
    }

    wcsncpy_s(out_sid, capacity, sid, _TRUNCATE);
    LocalFree(sid);
    return out_sid[0] != 0 ? 1 : 0;
}

int32_t reach_deploy_current_user_sid(wchar_t *out_sid, size_t capacity)
{
    if (out_sid == nullptr || capacity == 0)
    {
        return 0;
    }
    out_sid[0] = 0;

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return 0;
    }
    int32_t ok = reach_deploy_token_user_sid(token, out_sid, capacity);
    CloseHandle(token);
    return ok;
}

int32_t reach_deploy_linked_user_sid(wchar_t *out_sid, size_t capacity)
{
    if (out_sid == nullptr || capacity == 0)
    {
        return 0;
    }
    out_sid[0] = 0;

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return 0;
    }

    TOKEN_LINKED_TOKEN linked = {};
    DWORD returned = 0;
    HANDLE target = token;
    int32_t linked_opened = 0;
    if (GetTokenInformation(token, TokenLinkedToken, &linked, sizeof(linked), &returned) &&
        linked.LinkedToken != nullptr)
    {
        target = linked.LinkedToken;
        linked_opened = 1;
    }

    int32_t ok = reach_deploy_token_user_sid(target, out_sid, capacity);

    if (linked_opened)
    {
        CloseHandle(target);
    }
    CloseHandle(token);
    return ok;
}