#include "reachctl_session_commands.h"

#include "reachctl_common.h"
#include "reachctl_context_menu.h"

#include "../display_tint_release.h"

#include "reach/adapters/windows/shell_registration.h"
#include <windows.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <appmodel.h>
#include <shellapi.h>
#include <cwchar>

static const DWORD REACHCTL_RESTART_GRACE_MS = 2500;

struct reachctl_monitor_list_state
{
    size_t index;
};

reach_result reachctl_start_process(const wchar_t *path, const wchar_t *arguments,
                                    const wchar_t *working_directory)
{
    if (path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    wchar_t command_line[1024] = {};
    if (arguments != nullptr && arguments[0] != 0)
    {
        swprintf_s(command_line, L"\"%ls\" %ls", path, arguments);
    }
    else
    {
        swprintf_s(command_line, L"\"%ls\"", path);
    }

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);

    PROCESS_INFORMATION process = {};
    BOOL ok = CreateProcessW(nullptr, command_line, nullptr, nullptr, FALSE, 0, nullptr,
                             working_directory, &startup, &process);

    if (!ok)
    {
        return REACH_ERROR;
    }

    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return REACH_OK;
}

static reach_result reachctl_terminate_processes_by_name(const wchar_t *process_name)
{
    if (process_name == nullptr || process_name[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return REACH_ERROR;
    }

    DWORD current_process_id = GetCurrentProcessId();
    reach_result result = REACH_OK;

    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);

    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (entry.th32ProcessID == current_process_id)
            {
                continue;
            }

            if (lstrcmpiW(entry.szExeFile, process_name) != 0)
            {
                continue;
            }

            HANDLE process =
                OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry.th32ProcessID);

            if (process == nullptr)
            {
                result = REACH_ERROR;
                continue;
            }

            if (!TerminateProcess(process, 0))
            {
                result = REACH_ERROR;
            }
            else
            {
                (void)WaitForSingleObject(process, 3000);
            }

            CloseHandle(process);
        } while (Process32NextW(snapshot, &entry));
    }
    else
    {
        result = REACH_ERROR;
    }

    CloseHandle(snapshot);
    return result;
}

static int32_t reachctl_find_reach(int32_t packaged_only)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return packaged_only;
    }
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    int32_t found = 0;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry))
    {
        if (lstrcmpiW(entry.szExeFile, L"reach.exe") != 0)
        {
            continue;
        }
        found = 1;
        if (!packaged_only)
        {
            break;
        }
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (process == nullptr)
        {
            break;
        }
        UINT32 length = 0;
        LONG status = GetPackageFullName(process, &length, nullptr);
        CloseHandle(process);
        if (status != APPMODEL_ERROR_NO_PACKAGE)
        {
            break;
        }
        found = 0;
    }
    if (!found && packaged_only && GetLastError() != ERROR_NO_MORE_FILES)
    {
        found = 1;
    }
    CloseHandle(snapshot);
    return found;
}

int32_t reachctl_reach_is_running(void)
{
    return reachctl_find_reach(0);
}

int32_t reachctl_identity_can_move(void)
{
    return !reachctl_find_reach(1);
}

static reach_result reachctl_launch_reach(const uint16_t *reach_exe)
{
    wchar_t install_dir[MAX_PATH] = {};
    if (wcscpy_s(install_dir, reinterpret_cast<const wchar_t *>(reach_exe)) != 0 ||
        !PathRemoveFileSpecW(install_dir))
    {
        return REACH_ERROR;
    }
    return reachctl_start_process(reinterpret_cast<const wchar_t *>(reach_exe), L"--launch",
                                  install_dir);
}

reach_result reachctl_start_reach_session(const uint16_t *reach_exe)
{
    reach_result start_result = REACH_OK;
    if (reachctl_reach_is_running())
    {
        start_result = reachctl_terminate_processes_by_name(L"reach.exe");
        Sleep(REACHCTL_RESTART_GRACE_MS);
    }
    if (start_result == REACH_OK && !reachctl_reach_is_running())
    {
        start_result =
            reach_windows_process_elevated() ? REACH_ERROR : reachctl_launch_reach(reach_exe);
    }
    if (start_result != REACH_OK && !reachctl_reach_is_running())
    {
        reach_tool_release_display_tint();
    }
    return start_result;
}

static BOOL CALLBACK reachctl_print_monitor_proc(HMONITOR monitor, HDC dc, LPRECT rect,
                                                 LPARAM param)
{
    (void)monitor;
    (void)dc;

    reachctl_monitor_list_state *state = reinterpret_cast<reachctl_monitor_list_state *>(param);
    if (state == nullptr || rect == nullptr)
    {
        return TRUE;
    }

    wchar_t line[256] = {};
    swprintf_s(line, L"%u: x=%ld y=%ld width=%ld height=%ld", (unsigned)(state->index + 1),
               rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top);

    reachctl_print(line);
    state->index += 1;
    return TRUE;
}

reach_result reachctl_list_monitors(void)
{
    reachctl_monitor_list_state state = {};
    BOOL ok = EnumDisplayMonitors(nullptr, nullptr, reachctl_print_monitor_proc,
                                  reinterpret_cast<LPARAM>(&state));
    return ok && state.index > 0 ? REACH_OK : REACH_ERROR;
}

int32_t reachctl_is_reach_installed(void)
{
    uint16_t reach_exe[260] = {};
    if (reachctl_target_exe(reach_exe, 260) != REACH_OK)
    {
        return 0;
    }

    const wchar_t *reach_exe_w = reinterpret_cast<const wchar_t *>(reach_exe);
    DWORD attributes = GetFileAttributesW(reach_exe_w);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        return 0;
    }

    reach_shell_registration_status shell_status = {};
    if (reach_windows_shell_query_current_user(reach_exe, &shell_status) != REACH_OK ||
        !shell_status.reach_is_shell)
    {
        return 0;
    }

    return 1;
}

reach_result reachctl_install_reach_shell(const uint16_t *reach_exe)
{
    if (reach_exe == nullptr || reach_exe[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (!reach_windows_process_elevated())
    {
        return REACH_ERROR;
    }

    reach_result config_result = reachctl_initialize_config();
    if (config_result != REACH_OK)
    {
        return config_result;
    }

    reach_result context_result = reachctl_install_context_menus(reach_exe);

    if (context_result != REACH_OK)
    {
        return context_result;
    }

    reach_result touch_keyboard_result = reach_windows_touch_keyboard_turn_off();
    if (touch_keyboard_result != REACH_OK)
    {
        return touch_keyboard_result;
    }
    (void)reachctl_terminate_processes_by_name(L"TabTip.exe");
    (void)reachctl_terminate_processes_by_name(L"TabTip32.exe");

    return reach_windows_shell_install_current_user(reach_exe);
}
