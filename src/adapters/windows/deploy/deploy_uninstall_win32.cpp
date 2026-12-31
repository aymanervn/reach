#include "reach/adapters/windows/deploy.h"

#include "reach/support/util.h"

#include <windows.h>

#include <string>
#include <vector>

static const wchar_t REACH_DEPLOY_UNINSTALL_KEY[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ReachDesktop";
static const wchar_t REACH_DEPLOY_UNINSTALL_DISPLAY_NAME[] = L"Reach";
static const wchar_t REACH_DEPLOY_UNINSTALL_PUBLISHER[] = L"Reach";

static int32_t reach_deploy_uninstall_set_string(HKEY key, const wchar_t *name,
                                                 const std::wstring &value)
{
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                          (DWORD)((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

reach_result reach_deploy_register_uninstall(const wchar_t *root_dir, const wchar_t *version)
{
    REACH_ASSERT(root_dir != nullptr);
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REACH_DEPLOY_UNINSTALL_KEY, 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    {
        return REACH_ERROR;
    }

    std::wstring display_icon = root_dir;
    display_icon += L"\\app\\reach.exe";

    std::wstring uninstall_string = L"\"";
    uninstall_string += root_dir;
    uninstall_string += L"\\uninstallReach.exe\"";

    std::wstring quiet_uninstall_string = uninstall_string;
    quiet_uninstall_string += L" --silent";

    DWORD no_modify = 1;
    int32_t ok =
        reach_deploy_uninstall_set_string(key, L"DisplayName",
                                          REACH_DEPLOY_UNINSTALL_DISPLAY_NAME) &&
        reach_deploy_uninstall_set_string(key, L"DisplayVersion",
                                          version != nullptr ? version : L"") &&
        reach_deploy_uninstall_set_string(key, L"Publisher", REACH_DEPLOY_UNINSTALL_PUBLISHER) &&
        reach_deploy_uninstall_set_string(key, L"InstallLocation", root_dir) &&
        reach_deploy_uninstall_set_string(key, L"DisplayIcon", display_icon) &&
        reach_deploy_uninstall_set_string(key, L"UninstallString", uninstall_string) &&
        reach_deploy_uninstall_set_string(key, L"QuietUninstallString", quiet_uninstall_string) &&
        RegSetValueExW(key, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&no_modify),
                       sizeof(no_modify)) == ERROR_SUCCESS;

    RegCloseKey(key);
    return ok ? REACH_OK : REACH_ERROR;
}

reach_result reach_deploy_unregister_uninstall(void)
{
    LSTATUS status = RegDeleteTreeW(HKEY_LOCAL_MACHINE, REACH_DEPLOY_UNINSTALL_KEY);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND ? REACH_OK : REACH_ERROR;
}

static int32_t reach_deploy_uninstall_file_usable(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static int32_t reach_deploy_uninstall_read_string(HKEY key, const wchar_t *name, wchar_t *out,
                                                  size_t capacity)
{
    if (out == nullptr)
    {
        return 1;
    }
    out[0] = 0;

    DWORD type = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t) ||
        bytes % sizeof(wchar_t) != 0)
    {
        return 0;
    }

    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, 0);
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(buffer.data()),
                         &bytes) != ERROR_SUCCESS)
    {
        return 0;
    }
    wcsncpy_s(out, capacity, buffer.data(), _TRUNCATE);
    return 1;
}

int32_t reach_deploy_query_installed(wchar_t *out_root, size_t root_capacity, wchar_t *out_version,
                                     size_t version_capacity)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, REACH_DEPLOY_UNINSTALL_KEY, 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
    {
        wchar_t fallback_root[1024] = {};
        if (reach_deploy_default_root(fallback_root, ARRAYSIZE(fallback_root)) != REACH_OK)
        {
            return 0;
        }

        wchar_t app_exe[1024] = {};
        std::wstring candidate = fallback_root;
        candidate += L"\\app\\reach.exe";
        wcsncpy_s(app_exe, candidate.c_str(), _TRUNCATE);
        if (!reach_deploy_uninstall_file_usable(app_exe))
        {
            return 0;
        }

        if (out_root != nullptr && root_capacity > 0)
        {
            wcsncpy_s(out_root, root_capacity, fallback_root, _TRUNCATE);
        }
        if (out_version != nullptr && version_capacity > 0)
        {
            out_version[0] = 0;
        }
        return 1;
    }

    wchar_t install_location[1024] = {};
    wchar_t version[128] = {};
    (void)reach_deploy_uninstall_read_string(key, L"InstallLocation", install_location,
                                             ARRAYSIZE(install_location));
    (void)reach_deploy_uninstall_read_string(key, L"DisplayVersion", version, ARRAYSIZE(version));
    RegCloseKey(key);

    if (install_location[0] == 0)
    {
        wchar_t fallback_root[1024] = {};
        if (reach_deploy_default_root(fallback_root, ARRAYSIZE(fallback_root)) != REACH_OK)
        {
            return 0;
        }
        wcsncpy_s(install_location, fallback_root, _TRUNCATE);
    }

    wchar_t app_exe[1024] = {};
    std::wstring candidate = install_location;
    candidate += L"\\app\\reach.exe";
    wcsncpy_s(app_exe, candidate.c_str(), _TRUNCATE);
    if (!reach_deploy_uninstall_file_usable(app_exe))
    {
        return 0;
    }

    if (out_root != nullptr && root_capacity > 0)
    {
        wcsncpy_s(out_root, root_capacity, install_location, _TRUNCATE);
    }
    if (out_version != nullptr && version_capacity > 0)
    {
        wcsncpy_s(out_version, version_capacity, version, _TRUNCATE);
    }
    return 1;
}