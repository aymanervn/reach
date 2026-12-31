#include "reach/adapters/windows/deploy.h"
#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/watchdog_retirement.h"

#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <windows.h>

#include <stdint.h>
#include <string.h>

#include <string>

static const wchar_t REACH_ELEVATE_RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t REACH_ELEVATE_APPROVED_RUN_KEY[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
static const wchar_t REACH_ELEVATE_APPROVED_FOLDER_KEY[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder";
static const wchar_t REACH_ELEVATE_APP_DIR[] = L"app";

static int32_t reach_elevate_name_valid(const wchar_t *name)
{
    if (name == nullptr || name[0] == 0 || lstrlenW(name) > 255)
    {
        return 0;
    }
    return wcschr(name, L'\\') == nullptr && wcschr(name, L'/') == nullptr;
}

static int32_t reach_elevate_run_value_exists(const wchar_t *name)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, REACH_ELEVATE_RUN_KEY, 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
    {
        return 0;
    }
    LONG result = RegQueryValueExW(key, name, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

static int32_t reach_elevate_startup_file_exists(const wchar_t *name)
{
    PWSTR folder_path = nullptr;
    if (FAILED(
            SHGetKnownFolderPath(FOLDERID_CommonStartup, KF_FLAG_DEFAULT, nullptr, &folder_path)) ||
        folder_path == nullptr)
    {
        return 0;
    }

    wchar_t full_path[MAX_PATH] = {};
    int32_t exists = 0;
    if (SUCCEEDED(StringCchPrintfW(full_path, MAX_PATH, L"%ls\\%ls", folder_path, name)))
    {
        exists = GetFileAttributesW(full_path) != INVALID_FILE_ATTRIBUTES;
    }
    CoTaskMemFree(folder_path);
    return exists;
}

static int reach_elevate_startup_set_enabled(const wchar_t *scope, const wchar_t *state,
                                             const wchar_t *name)
{
    int32_t is_run = lstrcmpW(scope, L"machine-run") == 0;
    int32_t is_folder = lstrcmpW(scope, L"machine-folder") == 0;
    if ((!is_run && !is_folder) || !reach_elevate_name_valid(name))
    {
        return 2;
    }

    int32_t enabled = lstrcmpW(state, L"1") == 0;
    if (!enabled && lstrcmpW(state, L"0") != 0)
    {
        return 2;
    }

    if (is_run ? !reach_elevate_run_value_exists(name) : !reach_elevate_startup_file_exists(name))
    {
        return 4;
    }

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        is_run ? REACH_ELEVATE_APPROVED_RUN_KEY : REACH_ELEVATE_APPROVED_FOLDER_KEY,
                        0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
    {
        return 5;
    }

    BYTE data[12] = {};
    data[0] = enabled ? 0x02 : 0x03;
    if (!enabled)
    {
        FILETIME now = {};
        GetSystemTimeAsFileTime(&now);
        memcpy(&data[4], &now.dwLowDateTime, sizeof(now.dwLowDateTime));
        memcpy(&data[8], &now.dwHighDateTime, sizeof(now.dwHighDateTime));
    }

    LONG result = RegSetValueExW(key, name, 0, REG_BINARY, data, sizeof(data));
    RegCloseKey(key);
    return result == ERROR_SUCCESS ? 0 : 5;
}

static int reach_elevate_stage_update(const wchar_t *temp_zip)
{
    wchar_t root[MAX_PATH] = {};
    if (reach_deploy_default_root(root, MAX_PATH) != REACH_OK)
    {
        return 1;
    }

    wchar_t staged_installer[MAX_PATH] = {};
    if (reach_deploy_stage_update_from_zip(root, temp_zip, staged_installer, MAX_PATH) != REACH_OK)
    {
        return 1;
    }

    (void)DeleteFileW(temp_zip);
    return reach_deploy_run_process(staged_installer, L"--from-settings", nullptr, 0, 0, nullptr) ==
                   REACH_OK
               ? 0
               : 1;
}

static int reach_elevate_provision_identity(const wchar_t *install_dir)
{
    wchar_t directory[MAX_PATH] = {};
    if (install_dir != nullptr && install_dir[0] != 0)
    {
        wcsncpy_s(directory, MAX_PATH, install_dir, _TRUNCATE);
    }
    else
    {
        wchar_t root[MAX_PATH] = {};
        if (reach_deploy_default_root(root, MAX_PATH) != REACH_OK ||
            StringCchPrintfW(directory, MAX_PATH, L"%ls\\%ls", root, REACH_ELEVATE_APP_DIR) < 0)
        {
            return 1;
        }
    }

    return reach_windows_identity_provision_machine(directory) == REACH_OK ? 0 : 1;
}

static int reach_elevate_rollback()
{
    wchar_t root[MAX_PATH] = {};
    if (reach_deploy_default_root(root, MAX_PATH) != REACH_OK)
    {
        return 1;
    }

    return reach_deploy_apply_machine_rollback(root) == REACH_OK ? 0 : 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t *, int)
{
    (void)instance;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr || argc < 2)
    {
        if (argv != nullptr)
        {
            LocalFree(argv);
        }
        return 2;
    }

    int result = 2;
    if (argc == 3 && lstrcmpiW(argv[1], L"--stage-update") == 0)
    {
        result = reach_elevate_stage_update(argv[2]);
    }
    else if (argc == 5 && lstrcmpiW(argv[1], L"--startup-set-enabled") == 0)
    {
        result = reach_elevate_startup_set_enabled(argv[2], argv[3], argv[4]);
    }
    else if (argc == 2 && lstrcmpiW(argv[1], L"--retire-watchdog") == 0)
    {
        result = reach_windows_delete_watchdog_task_elevated() == REACH_OK ? 0 : 1;
    }
    else if ((argc == 2 || argc == 3) && lstrcmpiW(argv[1], L"--provision-identity") == 0)
    {
        result = reach_elevate_provision_identity(argc == 3 ? argv[2] : nullptr);
    }
    else if (argc == 2 && lstrcmpiW(argv[1], L"--rollback") == 0)
    {
        result = reach_elevate_rollback();
    }

    LocalFree(argv);
    return result;
}