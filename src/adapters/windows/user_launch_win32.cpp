#include "user_launch_win32.h"

#include "app_execution_alias_win32.h"
#include "app_manifest_win32.h"
#include "windows_adapters_internal.h"

#include "reach/adapters/windows/diagnostics_log.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl_core.h>
#include <shlwapi.h>

#include <cstdio>
#include <cwchar>
#include <string>

static reach_app_launch_failure reach_windows_app_launch_failure(HRESULT result)
{
    DWORD code = HRESULT_CODE(result);
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ||
        code == ERROR_BAD_PATHNAME || code == ERROR_NOT_FOUND)
    {
        return REACH_APP_LAUNCH_FAILURE_NOT_FOUND;
    }
#ifdef ERROR_PACKAGE_NOT_REGISTERED
    if (code == ERROR_PACKAGE_NOT_REGISTERED)
    {
        return REACH_APP_LAUNCH_FAILURE_NOT_FOUND;
    }
#endif
#ifdef APPMODEL_ERROR_NO_PACKAGE
    if (code == APPMODEL_ERROR_NO_PACKAGE)
    {
        return REACH_APP_LAUNCH_FAILURE_NOT_FOUND;
    }
#endif
#ifdef CO_E_APPNOTFOUND
    if (result == CO_E_APPNOTFOUND)
    {
        return REACH_APP_LAUNCH_FAILURE_NOT_FOUND;
    }
#endif
    if (code == ERROR_CANCELLED)
    {
        return REACH_APP_LAUNCH_FAILURE_CANCELLED;
    }
    if (code == ERROR_ACCESS_DENIED)
    {
        return REACH_APP_LAUNCH_FAILURE_ACCESS_DENIED;
    }
    return REACH_APP_LAUNCH_FAILURE_UNKNOWN;
}

static int32_t reach_windows_has_text(const wchar_t *text)
{
    return text != nullptr && text[0] != 0;
}

static int32_t reach_windows_is_shell_item(const wchar_t *path)
{
    return reach_windows_has_text(path) && _wcsnicmp(path, L"shell:", 6) == 0;
}

static int32_t reach_windows_is_packaged(const reach_windows_user_launch *launch)
{
    if (!reach_windows_has_text(launch->app_user_model_id) || launch->run_as_admin)
    {
        return 0;
    }
    return launch->packaged || !reach_windows_has_text(launch->path) ||
           (reach_windows_is_shell_item(launch->path) &&
            wcschr(launch->app_user_model_id, L'!') != nullptr);
}

static int32_t reach_windows_launch_directory(const reach_windows_user_launch *launch,
                                              wchar_t *out_directory)
{
    if (reach_windows_has_text(launch->directory))
    {
        return wcsncpy_s(out_directory, MAX_PATH, launch->directory, _TRUNCATE) == 0;
    }
    if (reach_windows_has_text(launch->path) && !PathIsRelativeW(launch->path) &&
        !PathIsURLW(launch->path) && !reach_windows_is_shell_item(launch->path) &&
        wcsncpy_s(out_directory, MAX_PATH, launch->path, _TRUNCATE) == 0 &&
        PathRemoveFileSpecW(out_directory))
    {
        return 1;
    }
    return SUCCEEDED(
        SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, SHGFP_TYPE_CURRENT, out_directory));
}

static HRESULT reach_windows_activate_package(const reach_windows_user_launch *launch)
{
    IApplicationActivationManager *manager = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                      CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&manager));
    if (FAILED(result))
    {
        return result;
    }
    if (FAILED(CoAllowSetForegroundWindow(manager, nullptr)))
    {
        reach_log_info("app launch: the activation manager could not be given the foreground");
    }
    DWORD process_id = 0;
    result = manager->ActivateApplication(
        launch->app_user_model_id,
        reach_windows_has_text(launch->arguments) ? launch->arguments : nullptr, AO_NONE,
        &process_id);
    manager->Release();
    return result;
}

static HRESULT reach_windows_shell_execute(const reach_windows_user_launch *launch)
{
    wchar_t item_path[MAX_PATH + 32] = {};
    const wchar_t *path = launch->path;
    if (!reach_windows_has_text(path))
    {
        if (_snwprintf_s(item_path, _TRUNCATE, L"shell:AppsFolder\\%ls",
                         launch->app_user_model_id) < 0)
        {
            return E_INVALIDARG;
        }
        path = item_path;
    }

    wchar_t directory[MAX_PATH] = {};
    SHELLEXECUTEINFOW execute = {};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOASYNC | (launch->show_errors ? 0 : SEE_MASK_FLAG_NO_UI);
    execute.lpVerb = launch->run_as_admin ? L"runas" : nullptr;
    execute.lpFile = path;
    execute.lpParameters = reach_windows_has_text(launch->arguments) ? launch->arguments : nullptr;
    execute.lpDirectory = reach_windows_launch_directory(launch, directory) ? directory : nullptr;
    execute.nShow = SW_SHOWNORMAL;

    PIDLIST_ABSOLUTE item = nullptr;
    if (launch->run_as_admin && reach_windows_is_shell_item(path) &&
        SUCCEEDED(SHParseDisplayName(path, nullptr, &item, 0, nullptr)))
    {
        execute.fMask |= SEE_MASK_INVOKEIDLIST;
        execute.lpFile = nullptr;
        execute.lpIDList = item;
    }
    BOOL launched = ShellExecuteExW(&execute);
    DWORD error = launched ? ERROR_SUCCESS : GetLastError();
    CoTaskMemFree(item);
    if (launched)
    {
        return S_OK;
    }
    return HRESULT_FROM_WIN32(error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE);
}

static HRESULT reach_windows_launch_alias_as_admin(const reach_windows_user_launch *launch)
{
    PWSTR local_app_data = nullptr;
    wchar_t aliases[MAX_PATH] = {};
    wchar_t alias[MAX_PATH] = {};
    HRESULT result =
        SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local_app_data);
    int32_t found =
        SUCCEEDED(result) &&
        PathCombineW(aliases, local_app_data, L"Microsoft\\WindowsApps") != nullptr &&
        reach_app_execution_alias_find(aliases, launch->app_user_model_id, alias, MAX_PATH);
    CoTaskMemFree(local_app_data);
    if (!found)
    {
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }

    wchar_t directory[MAX_PATH] = {};
    reach_windows_user_launch direct = *launch;
    direct.path = alias;
    direct.directory = reach_windows_launch_directory(launch, directory) ? directory : nullptr;
    return reach_windows_shell_execute(&direct);
}

reach_result reach_windows_launch_for_user(const reach_windows_user_launch *launch,
                                           reach_app_launch_failure *out_failure)
{
    if (out_failure != nullptr)
    {
        *out_failure = REACH_APP_LAUNCH_FAILURE_NONE;
    }
    if (launch == nullptr || (!reach_windows_has_text(launch->path) &&
                              !reach_windows_has_text(launch->app_user_model_id)))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (!AllowSetForegroundWindow(ASFW_ANY) && !launch->foreground_granted)
    {
        reach_log_info("app launch: the foreground could not be handed over");
    }

    HRESULT com_result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int32_t packaged = reach_windows_is_packaged(launch);
    HRESULT result = E_FAIL;
    if (packaged && reach_windows_uwp_host_gave_up_any_thread() &&
        reach_app_needs_window_host(launch->app_user_model_id))
    {
        result = HRESULT_FROM_WIN32(ERROR_SERVICE_NOT_ACTIVE);
    }
    else if (packaged)
    {
        result = reach_windows_activate_package(launch);
    }
    if (!packaged || (FAILED(result) && !reach_app_needs_window_host(launch->app_user_model_id)))
    {
        result = reach_windows_shell_execute(launch);
    }
    const HRESULT cancelled = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    HRESULT alias_result = E_NOTIMPL;
    if (FAILED(result) && result != cancelled && launch->run_as_admin)
    {
        alias_result = reach_windows_launch_alias_as_admin(launch);
        if (SUCCEEDED(alias_result) || alias_result == cancelled)
        {
            result = alias_result;
        }
    }
    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }

    if (FAILED(result) && result != cancelled)
    {
        char line[128] = {};
        if (launch->run_as_admin)
        {
            (void)_snprintf_s(line, _TRUNCATE,
                              "app launch: failed hr=0x%08lX admin=1 alias=0x%08lX",
                              (unsigned long)result, (unsigned long)alias_result);
        }
        else
        {
            (void)_snprintf_s(line, _TRUNCATE, "app launch: failed hr=0x%08lX admin=0",
                              (unsigned long)result);
        }
        reach_log_error(line);
    }
    if (FAILED(result) && out_failure != nullptr)
    {
        *out_failure = reach_windows_app_launch_failure(result);
    }
    return SUCCEEDED(result) ? REACH_OK : REACH_ERROR;
}

static HRESULT reach_windows_activate_package_for_file(const wchar_t *app_user_model_id,
                                                       IShellItem *item)
{
    IShellItemArray *items = nullptr;
    HRESULT result = SHCreateShellItemArrayFromShellItem(item, IID_PPV_ARGS(&items));
    if (FAILED(result))
    {
        return result;
    }
    IApplicationActivationManager *manager = nullptr;
    result = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER,
                              IID_PPV_ARGS(&manager));
    if (SUCCEEDED(result))
    {
        if (FAILED(CoAllowSetForegroundWindow(manager, nullptr)))
        {
            reach_log_info("app launch: the activation manager could not be given the foreground");
        }
        DWORD process_id = 0;
        result = manager->ActivateForFile(app_user_model_id, items, L"open", &process_id);
        manager->Release();
    }
    items->Release();
    return result;
}

static int32_t reach_windows_handler_packaged_id(IAssocHandler *handler, wchar_t *out_id,
                                                 size_t capacity)
{
    if (handler == nullptr || out_id == nullptr || capacity == 0)
    {
        return 0;
    }
    out_id[0] = 0;
    IObjectWithAppUserModelID *identity = nullptr;
    LPWSTR app_id = nullptr;
    int32_t found = 0;
    if (SUCCEEDED(handler->QueryInterface(IID_PPV_ARGS(&identity))) && identity != nullptr)
    {
        if (SUCCEEDED(identity->GetAppID(&app_id)) && app_id != nullptr &&
            wcschr(app_id, L'!') != nullptr && wcslen(app_id) < capacity)
        {
            wcscpy_s(out_id, capacity, app_id);
            found = 1;
        }
        CoTaskMemFree(app_id);
        identity->Release();
    }
    return found;
}

static int32_t reach_windows_handler_prog_id(IAssocHandler *handler, wchar_t *out_id,
                                             size_t capacity)
{
    if (handler == nullptr || out_id == nullptr || capacity == 0)
    {
        return 0;
    }
    out_id[0] = 0;
    IObjectWithProgID *identity = nullptr;
    LPWSTR prog_id = nullptr;
    int32_t found = 0;
    if (SUCCEEDED(handler->QueryInterface(IID_PPV_ARGS(&identity))) && identity != nullptr)
    {
        if (SUCCEEDED(identity->GetProgID(&prog_id)) && prog_id != nullptr && prog_id[0] != 0 &&
            wcslen(prog_id) < capacity)
        {
            wcscpy_s(out_id, capacity, prog_id);
            found = 1;
        }
        CoTaskMemFree(prog_id);
        identity->Release();
    }
    return found;
}

static int32_t reach_windows_handler_executable(IAssocHandler *handler, wchar_t *out_path,
                                                size_t capacity)
{
    if (handler == nullptr || out_path == nullptr || capacity == 0)
    {
        return 0;
    }
    out_path[0] = 0;
    LPWSTR name = nullptr;
    int32_t found = 0;
    if (SUCCEEDED(handler->GetName(&name)) && name != nullptr && !PathIsRelativeW(name) &&
        PathFileExistsW(name) && wcslen(name) < capacity)
    {
        wcscpy_s(out_path, capacity, name);
        found = 1;
    }
    CoTaskMemFree(name);
    return found;
}

static int32_t reach_windows_prog_id_has_verb(const wchar_t *prog_id, const wchar_t *verb)
{
    DWORD length = 0;
    return SUCCEEDED(
               AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_COMMAND, prog_id, verb, nullptr, &length)) ||
           SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_DELEGATEEXECUTE, prog_id, verb,
                                       nullptr, &length));
}

static HRESULT reach_windows_shell_execute_class(const wchar_t *prog_id, const wchar_t *verb,
                                                 const wchar_t *path)
{
    wchar_t directory[MAX_PATH] = {};
    reach_windows_user_launch directory_source = {};
    directory_source.path = path;
    SHELLEXECUTEINFOW execute = {};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_CLASSNAME | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    execute.lpVerb = verb;
    execute.lpFile = path;
    execute.lpClass = prog_id;
    execute.lpDirectory =
        reach_windows_launch_directory(&directory_source, directory) ? directory : nullptr;
    execute.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&execute))
    {
        return S_OK;
    }
    const DWORD error = GetLastError();
    return HRESULT_FROM_WIN32(error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE);
}

static HRESULT reach_windows_shell_execute_program_with_file(const wchar_t *program,
                                                             const wchar_t *path)
{
    wchar_t directory[MAX_PATH] = {};
    reach_windows_user_launch directory_source = {};
    directory_source.path = path;
    std::wstring arguments = L"\"" + std::wstring(path) + L"\"";
    reach_windows_user_launch launch = {};
    launch.path = program;
    launch.arguments = arguments.c_str();
    launch.directory =
        reach_windows_launch_directory(&directory_source, directory) ? directory : nullptr;
    return reach_windows_shell_execute(&launch);
}

reach_result reach_windows_open_with_handler_for_user(IAssocHandler *handler, const wchar_t *path,
                                                      reach_app_launch_failure *out_failure)
{
    if (out_failure != nullptr)
    {
        *out_failure = REACH_APP_LAUNCH_FAILURE_NONE;
    }
    if (handler == nullptr || !reach_windows_has_text(path))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!AllowSetForegroundWindow(ASFW_ANY))
    {
        reach_log_info("app launch: the foreground could not be handed over");
    }

    IShellItem *item = nullptr;
    HRESULT result = SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&item));
    wchar_t app_id[260] = {};
    wchar_t prog_id[260] = {};
    wchar_t executable[MAX_PATH] = {};
    const int32_t packaged =
        SUCCEEDED(result) && reach_windows_handler_packaged_id(handler, app_id, ARRAYSIZE(app_id));
    const int32_t has_prog_id =
        SUCCEEDED(result) && reach_windows_handler_prog_id(handler, prog_id, ARRAYSIZE(prog_id));
    const int32_t has_executable =
        SUCCEEDED(result) &&
        reach_windows_handler_executable(handler, executable, ARRAYSIZE(executable));
    const int32_t needs_host = packaged && reach_app_needs_window_host(app_id);
    const int32_t is_uwp = packaged && (needs_host || !has_executable);
    const HRESULT cancelled = HRESULT_FROM_WIN32(ERROR_CANCELLED);

    if (SUCCEEDED(result))
    {
        if (is_uwp)
        {
            if (reach_windows_uwp_host_gave_up_any_thread() && needs_host)
            {
                result = HRESULT_FROM_WIN32(ERROR_SERVICE_NOT_ACTIVE);
            }
            else
            {
                result = reach_windows_activate_package_for_file(app_id, item);
            }
        }
        else if (has_prog_id)
        {
            const wchar_t *verb = nullptr;
            if (reach_windows_prog_id_has_verb(prog_id, L"open"))
            {
                verb = L"open";
            }
            else if (reach_windows_prog_id_has_verb(prog_id, L"edit"))
            {
                verb = L"edit";
            }
            result = reach_windows_shell_execute_class(prog_id, verb, path);
            if (FAILED(result) && result != cancelled && packaged)
            {
                result = reach_windows_activate_package_for_file(app_id, item);
            }
        }
        else
        {
            IDataObject *data = nullptr;
            result = item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
            if (SUCCEEDED(result))
            {
                result = handler->Invoke(data);
                data->Release();
            }
        }
        if (FAILED(result) && result != cancelled && !is_uwp && has_executable)
        {
            result = reach_windows_shell_execute_program_with_file(executable, path);
        }
    }
    if (item != nullptr)
    {
        item->Release();
    }
    if (FAILED(result))
    {
        char line[128] = {};
        (void)_snprintf_s(line, _TRUNCATE,
                          "open with: launch failed hr=0x%08lX uwp=%d progid=%d exe=%d",
                          (unsigned long)result, is_uwp, has_prog_id, has_executable);
        reach_log_error(line);
        if (out_failure != nullptr)
        {
            *out_failure = reach_windows_app_launch_failure(result);
        }
    }
    return SUCCEEDED(result) ? REACH_OK : REACH_ERROR;
}

reach_result reach_windows_start_helper_in_job(const wchar_t *path, HANDLE input, HANDLE output,
                                               HANDLE job, HANDLE *out_process)
{
    if (!reach_windows_has_text(path) || job == nullptr || out_process == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HANDLE inherited[] = {input, output};
    alignas(void *) unsigned char storage[256] = {};
    SIZE_T size = sizeof(storage);
    STARTUPINFOEXW startup = {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input;
    startup.StartupInfo.hStdOutput = output;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage);
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 2, 0, &size))
    {
        return REACH_ERROR;
    }

    PROCESS_INFORMATION process = {};
    const BOOL started =
        UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  inherited, sizeof(inherited), nullptr, nullptr) &&
        UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job,
                                  sizeof(job), nullptr, nullptr) &&
        SetHandleInformation(input, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        SetHandleInformation(output, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        CreateProcessW(path, nullptr, nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr,
                       nullptr, &startup.StartupInfo, &process);
    (void)SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0);
    (void)SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (!started)
    {
        return REACH_ERROR;
    }
    CloseHandle(process.hThread);
    *out_process = process.hProcess;
    return REACH_OK;
}

int32_t reach_diagnostics_open_folder(void)
{
    wchar_t directory[MAX_PATH] = {};
    if (!reach_diagnostics_directory(directory, MAX_PATH))
    {
        return 0;
    }
    reach_windows_user_launch launch = {};
    launch.path = directory;
    launch.show_errors = 1;
    return reach_windows_launch_for_user(&launch, nullptr) == REACH_OK;
}
