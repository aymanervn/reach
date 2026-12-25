#include "reach/adapters/windows/shell_registration.h"
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <cwchar>

static const wchar_t *REACH_WINLOGON_KEY =
    L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
static const wchar_t *REACH_SHELL_VALUE = L"Shell";
static const wchar_t *REACH_DEFAULT_SHELL = L"explorer.exe";
static const wchar_t *REACH_SETTING_BACKUP_KEY = L"Software\\Reach";
static const wchar_t *REACH_SNAP_BACKUP_VALUE = L"WindowsSnapWasOn";
static const wchar_t *REACH_ANIMATION_BACKUP_VALUE = L"WindowsAnimationWasOn";
static const wchar_t *REACH_TABTIP_BACKUP_VALUE = L"TabTipPreviousDebugger";
static const wchar_t *REACH_TABTIP_IFEO_KEY =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\TabTip.exe";
static const wchar_t *REACH_IFEO_DEBUGGER_VALUE = L"Debugger";
static const wchar_t *REACH_TABTIP_BLOCK_DEBUGGER = L"systray.exe";

static reach_result reach_read_string_value(HKEY root, const wchar_t *key, const wchar_t *value,
                                            wchar_t *buffer, DWORD buffer_count)
{
    REACH_ASSERT(key != nullptr);
    REACH_ASSERT(value != nullptr);
    REACH_ASSERT(buffer != nullptr);

    if (key == nullptr || value == nullptr || buffer == nullptr || buffer_count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    DWORD type = REG_SZ;
    DWORD bytes = buffer_count * sizeof(wchar_t);
    LONG status = RegGetValueW(root, key, value, RRF_RT_REG_SZ, &type, buffer, &bytes);
    if (status != ERROR_SUCCESS)
    {
        buffer[0] = 0;
        return REACH_ERROR;
    }

    buffer[buffer_count - 1] = 0;
    return REACH_OK;
}

static reach_result reach_write_string_value(HKEY root, const wchar_t *key, const wchar_t *value,
                                             const wchar_t *text)
{
    REACH_ASSERT(key != nullptr);
    REACH_ASSERT(value != nullptr);
    REACH_ASSERT(text != nullptr);

    if (key == nullptr || value == nullptr || text == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HKEY handle = nullptr;
    LONG status =
        RegCreateKeyExW(root, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr);

    if (status != ERROR_SUCCESS)
    {
        return REACH_ERROR;
    }

    DWORD bytes = static_cast<DWORD>((wcslen(text) + 1) * sizeof(wchar_t));
    status = RegSetValueExW(handle, value, 0, REG_SZ, reinterpret_cast<const BYTE *>(text), bytes);

    RegCloseKey(handle);
    return status == ERROR_SUCCESS ? REACH_OK : REACH_ERROR;
}

static int32_t reach_shell_equals(const wchar_t *a, const wchar_t *b)
{
    return a != nullptr && b != nullptr && CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

static void reach_shell_command_for_reach(const wchar_t *path, wchar_t *out_command,
                                          size_t out_count)
{
    if (out_command == nullptr || out_count == 0)
    {
        return;
    }

    out_command[0] = 0;

    if (path == nullptr || path[0] == 0)
    {
        return;
    }

    swprintf_s(out_command, out_count, L"\"%ls\" --launch", path);
}

static int32_t reach_shell_is_reach_command(const wchar_t *shell, const wchar_t *path)
{
    if (shell == nullptr || path == nullptr || shell[0] == 0 || path[0] == 0)
    {
        return 0;
    }

    if (reach_shell_equals(shell, path))
    {
        return 1;
    }

    wchar_t expected[640] = {};
    reach_shell_command_for_reach(path, expected, 640);
    return reach_shell_equals(shell, expected);
}

int32_t reach_windows_shell_value_is_reach(const uint16_t *shell, const uint16_t *exe_path)
{
    return reach_shell_is_reach_command(reinterpret_cast<const wchar_t *>(shell),
                                        reinterpret_cast<const wchar_t *>(exe_path));
}

reach_result reach_windows_shell_install_current_user(const uint16_t *exe_path)
{
    REACH_ASSERT(exe_path != nullptr);

    if (exe_path == nullptr || exe_path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const wchar_t *path = reinterpret_cast<const wchar_t *>(exe_path);

    wchar_t shell_command[640] = {};
    reach_shell_command_for_reach(path, shell_command, 640);
    if (shell_command[0] == 0)
    {
        return REACH_ERROR;
    }

    return reach_write_string_value(HKEY_CURRENT_USER, REACH_WINLOGON_KEY, REACH_SHELL_VALUE,
                                    shell_command);
}

static reach_result reach_shell_set_windows_snap(int32_t enabled)
{
    return SystemParametersInfoW(SPI_SETWINARRANGING, enabled ? TRUE : FALSE, nullptr,
                                 SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)
               ? REACH_OK
               : REACH_ERROR;
}

static reach_result reach_shell_set_window_animation(int32_t enabled)
{
    ANIMATIONINFO info = {};
    info.cbSize = sizeof(info);
    info.iMinAnimate = enabled ? 1 : 0;
    return SystemParametersInfoW(SPI_SETANIMATION, sizeof(info), &info,
                                 SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)
               ? REACH_OK
               : REACH_ERROR;
}

static reach_result reach_shell_turn_off_setting(const wchar_t *backup_value,
                                                 reach_result (*set)(int32_t enabled))
{
    DWORD was_on = 1;
    if (RegSetKeyValueW(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY, backup_value, REG_DWORD,
                        &was_on, sizeof(was_on)) != ERROR_SUCCESS)
    {
        return REACH_ERROR;
    }
    return set(0);
}

static void reach_shell_restore_setting(const wchar_t *backup_value,
                                        reach_result (*set)(int32_t enabled))
{
    DWORD was_on = 0;
    DWORD size = sizeof(was_on);
    if (RegGetValueW(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY, backup_value, RRF_RT_REG_DWORD,
                     nullptr, &was_on, &size) == ERROR_SUCCESS &&
        was_on != 0 && set(1) == REACH_OK)
    {
        (void)RegDeleteKeyValueW(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY, backup_value);
    }
}

reach_result reach_windows_snap_turn_off(void)
{
    BOOL enabled = FALSE;
    if (!SystemParametersInfoW(SPI_GETWINARRANGING, 0, &enabled, 0))
    {
        return REACH_ERROR;
    }
    return enabled
               ? reach_shell_turn_off_setting(REACH_SNAP_BACKUP_VALUE, reach_shell_set_windows_snap)
               : REACH_OK;
}

reach_result reach_windows_window_animation_turn_off(void)
{
    ANIMATIONINFO info = {};
    info.cbSize = sizeof(info);
    if (!SystemParametersInfoW(SPI_GETANIMATION, sizeof(info), &info, 0))
    {
        return REACH_ERROR;
    }
    return info.iMinAnimate != 0 ? reach_shell_turn_off_setting(REACH_ANIMATION_BACKUP_VALUE,
                                                                reach_shell_set_window_animation)
                                 : REACH_OK;
}

static void reach_shell_delete_key_if_empty(HKEY root, const wchar_t *path)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        return;
    }
    DWORD subkeys = 0;
    DWORD values = 0;
    const LSTATUS status = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeys, nullptr,
                                            nullptr, &values, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    if (status == ERROR_SUCCESS && subkeys == 0 && values == 0)
    {
        (void)RegDeleteKeyW(root, path);
    }
}

int32_t reach_windows_touch_keyboard_blocked(void)
{
    wchar_t debugger[128] = {};
    return reach_read_string_value(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY,
                                   REACH_IFEO_DEBUGGER_VALUE, debugger,
                                   ARRAYSIZE(debugger)) == REACH_OK &&
           reach_shell_equals(debugger, REACH_TABTIP_BLOCK_DEBUGGER);
}

reach_result reach_windows_touch_keyboard_restore(void)
{
    wchar_t saved[512] = {};
    if (reach_read_string_value(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY,
                                REACH_TABTIP_BACKUP_VALUE, saved, ARRAYSIZE(saved)) == REACH_OK &&
        saved[0] != 0)
    {
        if (reach_write_string_value(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY,
                                     REACH_IFEO_DEBUGGER_VALUE, saved) == REACH_OK)
        {
            (void)RegDeleteKeyValueW(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY,
                                     REACH_TABTIP_BACKUP_VALUE);
        }
    }
    else if (reach_windows_touch_keyboard_blocked())
    {
        (void)RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY,
                                 REACH_IFEO_DEBUGGER_VALUE);
        reach_shell_delete_key_if_empty(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY);
    }
    return reach_windows_touch_keyboard_blocked() ? REACH_ERROR : REACH_OK;
}

reach_result reach_windows_touch_keyboard_turn_off(void)
{
    wchar_t existing[512] = {};
    if (reach_read_string_value(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY,
                                REACH_IFEO_DEBUGGER_VALUE, existing,
                                ARRAYSIZE(existing)) == REACH_OK &&
        existing[0] != 0 && !reach_shell_equals(existing, REACH_TABTIP_BLOCK_DEBUGGER))
    {
        wchar_t saved[512] = {};
        if (reach_read_string_value(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY,
                                    REACH_TABTIP_BACKUP_VALUE, saved,
                                    ARRAYSIZE(saved)) != REACH_OK &&
            reach_write_string_value(HKEY_CURRENT_USER, REACH_SETTING_BACKUP_KEY,
                                     REACH_TABTIP_BACKUP_VALUE, existing) != REACH_OK)
        {
            return REACH_ERROR;
        }
    }

    return reach_write_string_value(HKEY_LOCAL_MACHINE, REACH_TABTIP_IFEO_KEY,
                                    REACH_IFEO_DEBUGGER_VALUE, REACH_TABTIP_BLOCK_DEBUGGER);
}

reach_result reach_windows_shell_restore_current_user(void)
{
    reach_shell_restore_setting(REACH_SNAP_BACKUP_VALUE, reach_shell_set_windows_snap);
    reach_shell_restore_setting(REACH_ANIMATION_BACKUP_VALUE, reach_shell_set_window_animation);
    (void)reach_windows_touch_keyboard_restore();
    return reach_write_string_value(HKEY_CURRENT_USER, REACH_WINLOGON_KEY, REACH_SHELL_VALUE,
                                    REACH_DEFAULT_SHELL);
}

reach_result reach_windows_shell_query_current_user(const uint16_t *exe_path,
                                                    reach_shell_registration_status *out_status)
{
    REACH_ASSERT(out_status != nullptr);

    if (out_status == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_status = {};

    wchar_t current[640] = {};
    if (reach_read_string_value(HKEY_CURRENT_USER, REACH_WINLOGON_KEY, REACH_SHELL_VALUE, current,
                                640) != REACH_OK)
    {
        wcscpy_s(current, REACH_DEFAULT_SHELL);
    }

    (void)reach_copy_utf16(out_status->current_shell, 260,
                           reinterpret_cast<const uint16_t *>(current));

    out_status->previous_shell[0] = 0;

    out_status->reach_is_shell =
        exe_path != nullptr &&
        reach_shell_is_reach_command(current, reinterpret_cast<const wchar_t *>(exe_path));

    return REACH_OK;
}

reach_result reach_windows_shell_launch_explorer(void)
{
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpFile = REACH_DEFAULT_SHELL;
    info.nShow = SW_SHOWNORMAL;

    return ShellExecuteExW(&info) ? REACH_OK : REACH_ERROR;
}

static int32_t reach_windows_sibling_reachctl(wchar_t (&path)[MAX_PATH])
{
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    return length > 0 && length < MAX_PATH && PathRemoveFileSpecW(path) &&
           PathAppendW(path, L"reachctl.exe");
}

reach_result reach_windows_shell_remove_service_elevated(void)
{
    wchar_t reachctl[MAX_PATH] = {};
    if (!reach_windows_sibling_reachctl(reachctl))
    {
        return REACH_ERROR;
    }

    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = reachctl;
    info.lpParameters = L"--remove-service";
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || info.hProcess == nullptr)
    {
        return REACH_ERROR;
    }
    DWORD code = 1;
    int32_t removed = WaitForSingleObject(info.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                      GetExitCodeProcess(info.hProcess, &code) && code == 0;
    CloseHandle(info.hProcess);
    return removed ? REACH_OK : REACH_ERROR;
}

reach_result reach_windows_shell_start_reset(void)
{
    wchar_t reachctl[MAX_PATH] = {};
    if (!reach_windows_sibling_reachctl(reachctl))
    {
        return REACH_ERROR;
    }

    wchar_t command_line[MAX_PATH + 32] = {};
    swprintf_s(command_line, L"\"%ls\" --reset --dialog", reachctl);
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(reachctl, command_line, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
    {
        reach_log_error("reset could not start reachctl");
        return REACH_ERROR;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return REACH_OK;
}

int32_t reach_windows_other_shell_running(void)
{
    HWND shell = GetShellWindow();
    if (shell == nullptr)
    {
        return 0;
    }

    DWORD process_id = 0;
    GetWindowThreadProcessId(shell, &process_id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return 1;
    }

    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok)
    {
        return 1;
    }

    const wchar_t *name = wcsrchr(path, L'\\');
    return !reach_shell_equals(name != nullptr ? name + 1 : path, L"reach.exe");
}

int32_t reach_windows_process_elevated(void)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return 0;
    }

    TOKEN_ELEVATION elevation = {};
    DWORD size = sizeof(elevation);
    BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}
