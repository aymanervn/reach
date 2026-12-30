#include "reachctl_reset.h"

#include "reachctl_common.h"
#include "reachctl_context_menu.h"

#include "../display_tint_release.h"

#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/reach_service_task.h"
#include "reach/adapters/windows/shell_registration.h"
#include "reach/protocol/reach_service_protocol.h"
#include "reach/support/shell_reset.h"

#include <windows.h>
#include <shlwapi.h>
#include <tlhelp32.h>

#include <stdio.h>

static const DWORD REACHCTL_RESET_FOLDERS_CLOSE_MS = 3000;
static const DWORD REACHCTL_RESET_REACH_EXIT_MS = 5000;
static const DWORD REACHCTL_RESET_TERMINATE_MS = 10000;
static const DWORD REACHCTL_RESET_SHELL_RESTART_MS = 2500;
static const DWORD REACHCTL_RESET_TASKBAR_MS = 15000;

struct reachctl_reset_context
{
    ULONGLONG started_ms;
};

struct reachctl_process_set
{
    HANDLE handles[MAXIMUM_WAIT_OBJECTS];
    DWORD count;
    int32_t complete;
};

static void reachctl_reset_log(const void *context, const char *step, int32_t ok)
{
    const reachctl_reset_context *reset = static_cast<const reachctl_reset_context *>(context);
    char line[128] = {};
    snprintf(line, sizeof(line), "reset step=%s ok=%d elapsed_ms=%llu", step, ok,
             GetTickCount64() - reset->started_ms);
    if (ok)
    {
        reach_log_info(line);
    }
    else
    {
        reach_log_error(line);
    }
}

static reach_result reachctl_reset_finish_step(const void *context, const char *step, int32_t ok)
{
    reachctl_reset_log(context, step, ok);
    return ok ? REACH_OK : REACH_ERROR;
}

static reachctl_process_set reachctl_open_processes(const wchar_t *name)
{
    reachctl_process_set set = {};
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return set;
    }

    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    set.complete = 1;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry))
    {
        DWORD process_session = 0;
        if (lstrcmpiW(entry.szExeFile, name) != 0 ||
            !ProcessIdToSessionId(entry.th32ProcessID, &process_session) ||
            process_session != session)
        {
            continue;
        }
        HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry.th32ProcessID);
        if (process != nullptr && set.count < ARRAYSIZE(set.handles))
        {
            set.handles[set.count++] = process;
            continue;
        }
        set.complete =
            process == nullptr && GetLastError() == ERROR_INVALID_PARAMETER ? set.complete : 0;
        if (process != nullptr)
        {
            CloseHandle(process);
        }
    }
    CloseHandle(snapshot);
    return set;
}

static void reachctl_close_processes(reachctl_process_set *set)
{
    for (DWORD index = 0; index < set->count; ++index)
    {
        CloseHandle(set->handles[index]);
    }
    *set = {};
}

static int32_t reachctl_wait_for_exit(const reachctl_process_set *set, DWORD timeout_ms)
{
    return set->count == 0 ||
           WaitForMultipleObjects(set->count, set->handles, TRUE, timeout_ms) < set->count;
}

static int32_t reachctl_terminate_processes(const reachctl_process_set *set)
{
    for (DWORD index = 0; index < set->count; ++index)
    {
        (void)TerminateProcess(set->handles[index], 1);
    }
    return reachctl_wait_for_exit(set, REACHCTL_RESET_TERMINATE_MS);
}

static int32_t reachctl_process_exists(const wchar_t *name)
{
    reachctl_process_set set = reachctl_open_processes(name);
    int32_t exists = set.count > 0 || !set.complete;
    reachctl_close_processes(&set);
    return exists;
}

static int32_t reachctl_window_is_explorer(HWND window)
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return 0;
    }
    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    return ok && lstrcmpiW(PathFindFileNameW(path), L"explorer.exe") == 0;
}

static int32_t reachctl_explorer_taskbar_exists(void)
{
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"Shell_TrayWnd", nullptr)) != nullptr)
    {
        if (reachctl_window_is_explorer(window))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reachctl_wait_for_taskbar(DWORD timeout_ms)
{
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;)
    {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            DispatchMessageW(&message);
        }
        if (reachctl_explorer_taskbar_exists())
        {
            return 1;
        }
        ULONGLONG now = GetTickCount64();
        if (now >= deadline)
        {
            return 0;
        }
        (void)MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(deadline - now), QS_ALLINPUT,
                                          MWMO_INPUTAVAILABLE);
    }
}

static int32_t reachctl_file_copy_running(void)
{
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"OperationStatusWindow", nullptr)) != nullptr)
    {
        if (IsWindowVisible(window))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reachctl_elevated_by_choice(void)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return 0;
    }
    TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
    DWORD size = 0;
    BOOL ok = GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &size);
    CloseHandle(token);
    return ok && type == TokenElevationTypeFull;
}

static reach_shell_reset_blocker reachctl_reset_find_blocker(void *context)
{
    reach_shell_reset_blocker blocker =
        reachctl_elevated_by_choice()                  ? REACH_SHELL_RESET_BLOCKER_ELEVATED
        : reachctl_process_exists(L"reachUpdater.exe") ? REACH_SHELL_RESET_BLOCKER_UPDATE
        : reachctl_file_copy_running()                 ? REACH_SHELL_RESET_BLOCKER_FILE_COPY
                                                       : REACH_SHELL_RESET_BLOCKER_NONE;
    reachctl_reset_log(context, "find_blocker", blocker == REACH_SHELL_RESET_BLOCKER_NONE);
    return blocker;
}

static reach_result reachctl_reset_save_explorer_shell(void *context)
{
    return reachctl_reset_finish_step(context, "save_explorer_shell",
                                      reach_windows_shell_restore_current_user() == REACH_OK);
}

static reach_result reachctl_reset_remove_context_menus(void *context)
{
    return reachctl_reset_finish_step(context, "remove_context_menus",
                                      reachctl_remove_context_menus() == REACH_OK);
}

static int32_t reachctl_reset_explorer_is_shell(void *)
{
    return reachctl_explorer_taskbar_exists();
}

static BOOL CALLBACK reachctl_close_folder_window(HWND window, LPARAM)
{
    wchar_t class_name[64] = {};
    GetClassNameW(window, class_name, ARRAYSIZE(class_name));
    if (lstrcmpW(class_name, L"CabinetWClass") == 0 && reachctl_window_is_explorer(window))
    {
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

static int32_t reachctl_close_explorer_processes(void)
{
    EnumWindows(reachctl_close_folder_window, 0);
    reachctl_process_set set = reachctl_open_processes(L"explorer.exe");
    int32_t closed =
        set.complete && (reachctl_wait_for_exit(&set, REACHCTL_RESET_FOLDERS_CLOSE_MS) ||
                         (!reachctl_file_copy_running() && reachctl_terminate_processes(&set)));
    reachctl_close_processes(&set);
    return closed;
}

static reach_result reachctl_reset_close_explorer(void *context)
{
    return reachctl_reset_finish_step(context, "close_explorer",
                                      reachctl_close_explorer_processes());
}

static reach_result reachctl_reset_stop_reach(void *context)
{
    reachctl_process_set set = reachctl_open_processes(L"reach.exe");
    HANDLE exit_request = OpenEventW(EVENT_MODIFY_STATE, FALSE, REACH_SHELL_EXIT_EVENT_NAME);
    int32_t exited = 0;
    if (exit_request != nullptr)
    {
        exited =
            SetEvent(exit_request) && reachctl_wait_for_exit(&set, REACHCTL_RESET_REACH_EXIT_MS);
        CloseHandle(exit_request);
        reachctl_reset_log(context, "ask_reach_to_exit", exited);
    }
    exited = exited || reachctl_terminate_processes(&set);
    int32_t stopped = (exited && set.complete) || GetShellWindow() == nullptr;
    reachctl_close_processes(&set);
    if (stopped)
    {
        reach_tool_release_display_tint();
    }
    return reachctl_reset_finish_step(context, "stop_reach", stopped);
}

static reach_result reachctl_reset_bring_up_taskbar(void *context)
{
    HWND listener = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
    int32_t shown = reachctl_wait_for_taskbar(REACHCTL_RESET_SHELL_RESTART_MS);
    if (!shown && reachctl_process_exists(L"explorer.exe"))
    {
        shown = reachctl_wait_for_taskbar(REACHCTL_RESET_TASKBAR_MS);
    }
    if (!shown && GetShellWindow() == nullptr)
    {
        reachctl_reset_log(context, "close_stray_explorer", reachctl_close_explorer_processes());
        reachctl_reset_log(context, "start_explorer",
                           reach_windows_shell_launch_explorer() == REACH_OK);
        shown = reachctl_wait_for_taskbar(REACHCTL_RESET_TASKBAR_MS);
    }
    if (listener != nullptr)
    {
        DestroyWindow(listener);
    }
    return reachctl_reset_finish_step(context, "bring_up_taskbar", shown);
}

static reach_result reachctl_reset_clean_up_as_admin(void *context)
{
    return reachctl_reset_finish_step(context, "clean_up_as_admin",
                                      reach_windows_shell_remove_service_elevated() == REACH_OK);
}

static int32_t reachctl_reset_remove_identity(const void *context)
{
    wchar_t install_dir[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, install_dir, MAX_PATH);
    int32_t removed = length != 0 && length < MAX_PATH && PathRemoveFileSpecW(install_dir) &&
                      reach_windows_identity_remove(install_dir) == REACH_OK;
    reachctl_reset_log(context, "remove_identity", removed);
    return removed;
}

static int32_t reachctl_reset_service_task_exists(void *)
{
    return reach_service_task_exists();
}

static int32_t reachctl_reset_touch_keyboard_blocked(void *)
{
    return reach_windows_touch_keyboard_blocked();
}

static const wchar_t *reachctl_reset_leftovers(const reach_shell_reset_result *result)
{
    if (result->service_task_left && result->touch_keyboard_left)
    {
        return L"\n\nReach's service task is still installed and the touch keyboard is still "
               L"turned off.";
    }
    if (result->touch_keyboard_left)
    {
        return L"\n\nThe touch keyboard is still turned off.";
    }
    return result->service_task_left ? L"\n\nReach's service task is still installed." : L"";
}

static const wchar_t *reachctl_reset_done_message(const reach_shell_reset_result *result)
{
    static wchar_t message[512];
    swprintf_s(message,
               L"Windows Explorer is your shell again, now and every time you sign in.%ls%ls%ls",
               result->context_menus_left
                   ? L"\n\nSome Reach entries could not be removed from the right-click menus."
                   : L"",
               reachctl_reset_leftovers(result),
               result->service_task_left || result->touch_keyboard_left
                   ? L" To undo that, run reachctl --remove-service from an administrator terminal."
                   : L"");
    return message;
}

static const wchar_t *reachctl_reset_unfinished_message(const reach_shell_reset_result *result,
                                                        const wchar_t *text)
{
    static wchar_t message[512];
    swprintf_s(message, L"%ls%ls%ls", text, reachctl_reset_leftovers(result),
               result->service_task_left || result->touch_keyboard_left
                   ? L" Once Explorer is back, run reachctl --remove-service from an "
                     L"administrator terminal to undo that."
                   : L"");
    return message;
}

static const wchar_t *reachctl_reset_message(const reach_shell_reset_result *result)
{
    switch (result->outcome)
    {
    case REACH_SHELL_RESET_DONE:
        return reachctl_reset_done_message(result);
    case REACH_SHELL_RESET_REFUSED:
        switch (result->blocker)
        {
        case REACH_SHELL_RESET_BLOCKER_ELEVATED:
            return L"Nothing was changed. Run reachctl --reset from a terminal without "
                   L"administrator rights, so Explorer does not run as administrator.";
        case REACH_SHELL_RESET_BLOCKER_UPDATE:
            return L"Nothing was changed because a Reach update is running. Try again when it is "
                   L"finished.";
        default:
            return L"Nothing was changed because files are being copied or moved. Try again when "
                   L"that is finished.";
        }
    case REACH_SHELL_RESET_SHELL_NOT_SAVED:
        return L"Windows did not allow the shell to be changed. Nothing was changed.";
    case REACH_SHELL_RESET_EXPLORER_STILL_OPEN:
        return reachctl_reset_unfinished_message(
            result, L"Reach is still running because File Explorer could not be closed. Windows "
                    L"Explorer is set as your shell for the next sign-in. Wait for any file "
                    L"copies to finish, then sign out and back in.");
    case REACH_SHELL_RESET_NEEDS_SIGN_OUT:
        return reachctl_reset_unfinished_message(
            result, L"Windows Explorer is set as your shell, but Reach did not stop. Sign out and "
                    L"back in to finish.");
    case REACH_SHELL_RESET_NO_TASKBAR:
        return reachctl_reset_unfinished_message(
            result, L"Windows Explorer is set as your shell, but its taskbar did not appear. "
                    L"Press Ctrl+Shift+Esc, choose Run new task and enter explorer.exe, or sign "
                    L"out and back in.");
    }
    return L"";
}

int reachctl_reset_command(int32_t show_dialog)
{
    HANDLE running = CreateMutexW(nullptr, TRUE, REACH_SHELL_RESET_MUTEX_NAME);
    if (running == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        reachctl_print(L"A reset is already running.");
        if (running != nullptr)
        {
            CloseHandle(running);
        }
        return 1;
    }

    reach_diagnostics_log_install("reachctl");
    wchar_t windows_directory[MAX_PATH] = {};
    if (GetWindowsDirectoryW(windows_directory, MAX_PATH) != 0)
    {
        SetCurrentDirectoryW(windows_directory);
    }

    static const reach_shell_reset_ops ops = {
        reachctl_reset_find_blocker,         reachctl_reset_save_explorer_shell,
        reachctl_reset_remove_context_menus, reachctl_reset_explorer_is_shell,
        reachctl_reset_close_explorer,       reachctl_reset_stop_reach,
        reachctl_reset_bring_up_taskbar,     reachctl_reset_clean_up_as_admin,
        reachctl_reset_service_task_exists,  reachctl_reset_touch_keyboard_blocked,
    };
    reachctl_reset_context context = {GetTickCount64()};
    reach_shell_reset_result result = reach_shell_reset_run(&ops, &context);
    int32_t ok = result.outcome == REACH_SHELL_RESET_DONE;
    int32_t identity_left = ok && !reachctl_reset_remove_identity(&context);
    char line[96] = {};
    snprintf(line, sizeof(line), "reset end outcome=%d blocker=%d", (int)result.outcome,
             (int)result.blocker);
    reach_log_info(line);
    ReleaseMutex(running);
    CloseHandle(running);

    const wchar_t *message = reachctl_reset_message(&result);
    reachctl_print(message);
    if (identity_left)
    {
        reachctl_print(L"Reach's notification identity could not be removed.");
    }
    if (show_dialog)
    {
        MessageBoxW(nullptr, message, L"Reset to Explorer",
                    MB_OK | MB_SETFOREGROUND | MB_TOPMOST |
                        (ok ? MB_ICONINFORMATION : MB_ICONWARNING));
    }
    return ok ? 0 : 1;
}
