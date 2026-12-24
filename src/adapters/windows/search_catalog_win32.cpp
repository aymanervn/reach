#include "windows_adapters_internal.h"
#include "search_tools_win32.h"

#include "reach/support/search_catalog.h"
#include "reach/support/search_types.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <new>
#include <memory>
#include <vector>

static const size_t REACH_CATALOG_ENTRY_CAP = 4096;

struct reach_windows_search_names
{
    std::vector<reach_search_name_entry> entries;
};

static uint16_t reach_catalog_lower(uint16_t ch)
{
    return ch >= 'A' && ch <= 'Z' ? (uint16_t)(ch - 'A' + 'a') : ch;
}

static int32_t reach_catalog_equals_ci(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }
    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        if (reach_catalog_lower(a[index]) != reach_catalog_lower(b[index]))
        {
            return 0;
        }
        ++index;
    }
    return a[index] == 0 && b[index] == 0;
}

static const uint16_t *reach_catalog_file_name(const uint16_t *path)
{
    const uint16_t *name = path;
    for (const uint16_t *scan = path; *scan != 0; ++scan)
    {
        if (*scan == '\\' || *scan == '/')
        {
            name = scan + 1;
        }
    }
    return name;
}

static int32_t reach_catalog_path_exists(const uint16_t *path)
{
    DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path));
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static int32_t reach_catalog_is_packaged_path(const uint16_t *path)
{
    static const wchar_t fragment[] = L"\\windowsapps\\";
    for (size_t start = 0; path[start] != 0; ++start)
    {
        size_t index = 0;
        while (fragment[index] != 0 && path[start + index] != 0 &&
               reach_catalog_lower(path[start + index]) == (uint16_t)fragment[index])
        {
            ++index;
        }
        if (fragment[index] == 0)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_catalog_append(reach_windows_search_names *names, const uint16_t *name,
                                 const uint16_t *path, const uint16_t *arguments,
                                 const uint16_t *app_user_model_id, const uint16_t *icon_ref,
                                 reach_search_name_kind kind,
                                 const reach_search_alias_entry *alias = nullptr,
                                 int32_t can_elevate = 0)
{
    if (names->entries.size() >= REACH_CATALOG_ENTRY_CAP)
    {
        return;
    }

    reach_search_name_entry entry = {};
    reach_copy_utf16(entry.name, REACH_SEARCH_RESULT_NAME_CAPACITY, name);
    reach_copy_utf16(entry.path, REACH_SEARCH_RESULT_PATH_CAPACITY, path);
    reach_copy_utf16(entry.arguments, REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY, arguments);
    reach_copy_utf16(entry.app_user_model_id, REACH_SEARCH_RESULT_PATH_CAPACITY, app_user_model_id);
    reach_copy_utf16(entry.icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY, icon_ref);
    entry.kind = kind;
    entry.alias = alias;
    entry.can_elevate = can_elevate;

    for (reach_search_name_entry &existing : names->entries)
    {
        if (reach_catalog_equals_ci(existing.path, entry.path) &&
            reach_catalog_equals_ci(existing.arguments, entry.arguments))
        {
            return;
        }
        if (existing.kind != kind && existing.kind != REACH_SEARCH_NAME_SYSTEM_FILE &&
            kind != REACH_SEARCH_NAME_SYSTEM_FILE &&
            reach_catalog_equals_ci(existing.name, entry.name))
        {
            if (existing.icon_ref[0] == 0)
            {
                reach_copy_utf16(existing.icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY,
                                 entry.icon_ref);
            }
            return;
        }
    }
    names->entries.push_back(entry);
}

static void reach_catalog_build_aliases(reach_windows_search_names *names,
                                        const wchar_t *system_directory)
{
    size_t count = reach_windows_tool_count();
    for (size_t index = 0; index < count; ++index)
    {
        const reach_search_alias_entry *alias = reach_windows_tool_at(index);
        if (alias == nullptr || alias->target == nullptr)
        {
            continue;
        }

        uint16_t target[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        reach_copy_ascii_to_utf16(target, REACH_SEARCH_RESULT_PATH_CAPACITY, alias->target);

        uint16_t path[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        wchar_t combined[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        if (_snwprintf_s(combined, REACH_SEARCH_RESULT_PATH_CAPACITY, _TRUNCATE, L"%s\\%s",
                         system_directory, reinterpret_cast<const wchar_t *>(target)) < 0)
        {
            continue;
        }
        reach_copy_utf16(path, REACH_SEARCH_RESULT_PATH_CAPACITY,
                         reinterpret_cast<const uint16_t *>(combined));
        if (!reach_catalog_path_exists(path))
        {
            wchar_t resolved[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
            DWORD length = SearchPathW(nullptr, reinterpret_cast<const wchar_t *>(target), nullptr,
                                       REACH_SEARCH_RESULT_PATH_CAPACITY, resolved, nullptr);
            if (length == 0 || length >= REACH_SEARCH_RESULT_PATH_CAPACITY)
            {
                continue;
            }
            reach_copy_utf16(path, REACH_SEARCH_RESULT_PATH_CAPACITY,
                             reinterpret_cast<const uint16_t *>(resolved));
            if (!reach_catalog_path_exists(path))
            {
                continue;
            }
        }

        uint16_t name[REACH_SEARCH_RESULT_NAME_CAPACITY] = {};
        uint16_t arguments[REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY] = {};
        reach_copy_ascii_to_utf16(name, REACH_SEARCH_RESULT_NAME_CAPACITY, alias->display);
        reach_copy_ascii_to_utf16(arguments, REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY,
                                  alias->arguments);
        reach_catalog_append(names, name, path, arguments, nullptr, nullptr, REACH_SEARCH_NAME_TOOL,
                             alias);
    }
}

static void reach_catalog_build_system_pattern(reach_windows_search_names *names,
                                               const wchar_t *system_directory,
                                               const wchar_t *pattern)
{
    wchar_t search[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
    if (_snwprintf_s(search, REACH_SEARCH_RESULT_PATH_CAPACITY, _TRUNCATE, L"%s\\%s",
                     system_directory, pattern) < 0)
    {
        return;
    }

    WIN32_FIND_DATAW found = {};
    HANDLE handle = FindFirstFileW(search, &found);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return;
    }

    do
    {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            continue;
        }

        wchar_t combined[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        if (_snwprintf_s(combined, REACH_SEARCH_RESULT_PATH_CAPACITY, _TRUNCATE, L"%s\\%s",
                         system_directory, found.cFileName) < 0)
        {
            continue;
        }
        reach_catalog_append(names, reinterpret_cast<const uint16_t *>(found.cFileName),
                             reinterpret_cast<const uint16_t *>(combined), nullptr, nullptr,
                             nullptr, REACH_SEARCH_NAME_SYSTEM_FILE);
    } while (FindNextFileW(handle, &found));

    FindClose(handle);
}

static void reach_catalog_build_app_paths(reach_windows_search_names *names, HKEY root)
{
    static const wchar_t key_path[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths";

    HKEY key = nullptr;
    if (RegOpenKeyExW(root, key_path, 0, KEY_READ, &key) != ERROR_SUCCESS)
    {
        return;
    }

    for (DWORD index = 0;; ++index)
    {
        wchar_t sub_name[REACH_SEARCH_RESULT_NAME_CAPACITY] = {};
        DWORD sub_length = REACH_SEARCH_RESULT_NAME_CAPACITY;
        if (RegEnumKeyExW(key, index, sub_name, &sub_length, nullptr, nullptr, nullptr, nullptr) !=
            ERROR_SUCCESS)
        {
            break;
        }

        HKEY sub_key = nullptr;
        if (RegOpenKeyExW(key, sub_name, 0, KEY_READ, &sub_key) != ERROR_SUCCESS)
        {
            continue;
        }

        wchar_t value[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        DWORD value_bytes = sizeof(value) - sizeof(wchar_t);
        DWORD value_type = 0;
        LSTATUS status = RegQueryValueExW(sub_key, nullptr, nullptr, &value_type,
                                          reinterpret_cast<LPBYTE>(value), &value_bytes);
        RegCloseKey(sub_key);
        if (status != ERROR_SUCCESS || (value_type != REG_SZ && value_type != REG_EXPAND_SZ))
        {
            continue;
        }

        wchar_t expanded[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        const wchar_t *source = value;
        if (value_type == REG_EXPAND_SZ)
        {
            if (ExpandEnvironmentStringsW(value, expanded, REACH_SEARCH_RESULT_PATH_CAPACITY) == 0)
            {
                continue;
            }
            source = expanded;
        }

        wchar_t unquoted[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
        size_t write = 0;
        for (size_t read = 0; source[read] != 0 && write + 1 < REACH_SEARCH_RESULT_PATH_CAPACITY;
             ++read)
        {
            if (source[read] == L'"')
            {
                continue;
            }
            unquoted[write++] = source[read];
        }
        unquoted[write] = 0;
        while (write > 0 && (unquoted[write - 1] == L' ' || unquoted[write - 1] == L';'))
        {
            unquoted[--write] = 0;
        }

        const uint16_t *path = reinterpret_cast<const uint16_t *>(unquoted);
        if (write == 0 || reach_catalog_is_packaged_path(path) || !reach_catalog_path_exists(path))
        {
            continue;
        }

        reach_catalog_append(names, reach_catalog_file_name(path), path, nullptr, nullptr, nullptr,
                             REACH_SEARCH_NAME_SYSTEM_FILE);
    }

    RegCloseKey(key);
}

static void reach_catalog_build_control_panel(reach_windows_search_names *names,
                                              const wchar_t *system_directory)
{
    HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com_result) && com_result != RPC_E_CHANGED_MODE)
    {
        return;
    }

    wchar_t control[REACH_SEARCH_RESULT_PATH_CAPACITY] = {};
    IShellItem *folder = nullptr;
    IEnumShellItems *items = nullptr;
    if (_snwprintf_s(control, REACH_SEARCH_RESULT_PATH_CAPACITY, _TRUNCATE, L"%s\\control.exe",
                     system_directory) >= 0 &&
        SUCCEEDED(SHCreateItemFromParsingName(L"shell:ControlPanelFolder", nullptr,
                                              IID_PPV_ARGS(&folder))) &&
        SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items))))
    {
        IShellItem *item = nullptr;
        while (items->Next(1, &item, nullptr) == S_OK)
        {
            PWSTR name = nullptr;
            PWSTR parsing_name = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) &&
                SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &parsing_name)) &&
                name[0] != 0)
            {
                const wchar_t *id = wcsrchr(parsing_name, L'{');
                wchar_t key[96] = {};
                wchar_t canonical[96] = {};
                wchar_t arguments[REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY] = {};
                DWORD bytes = sizeof(canonical);
                if (id != nullptr && _snwprintf_s(key, 96, _TRUNCATE, L"CLSID\\%s", id) >= 0 &&
                    RegGetValueW(HKEY_CLASSES_ROOT, key, L"System.ApplicationName", RRF_RT_REG_SZ,
                                 nullptr, canonical, &bytes) == ERROR_SUCCESS &&
                    _snwprintf_s(arguments, REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY, _TRUNCATE,
                                 L"/name %s", canonical) >= 0)
                {
                    reach_catalog_append(names, reinterpret_cast<const uint16_t *>(name),
                                         reinterpret_cast<const uint16_t *>(control),
                                         reinterpret_cast<const uint16_t *>(arguments), nullptr,
                                         reinterpret_cast<const uint16_t *>(parsing_name),
                                         REACH_SEARCH_NAME_PAGE);
                }
            }
            CoTaskMemFree(parsing_name);
            CoTaskMemFree(name);
            item->Release();
            item = nullptr;
        }
    }
    if (items != nullptr)
    {
        items->Release();
    }
    if (folder != nullptr)
    {
        folder->Release();
    }
    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }
}

static int32_t reach_catalog_under_root(const uint16_t *path, const wchar_t *root)
{
    if (path == nullptr || root == nullptr || root[0] == 0)
    {
        return 0;
    }
    size_t index = 0;
    while (root[index] != 0)
    {
        uint16_t a = reach_catalog_lower(path[index]);
        uint16_t b = reach_catalog_lower((uint16_t)root[index]);
        if (a == '/')
            a = '\\';
        if (b == '/')
            b = '\\';
        if (a != b)
        {
            return 0;
        }
        ++index;
    }
    return path[index] == 0 || path[index] == '\\' || path[index] == '/';
}

reach_result reach_windows_list_search_names(reach_search_name_visit visit, void *user)
{
    wchar_t system_directory[MAX_PATH] = {};
    wchar_t windows_directory[MAX_PATH] = {};
    if (visit == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (GetSystemDirectoryW(system_directory, MAX_PATH) == 0)
    {
        return REACH_ERROR;
    }
    (void)GetWindowsDirectoryW(windows_directory, MAX_PATH);

    reach_windows_search_names names = {};
    reach_catalog_build_aliases(&names, system_directory);
    reach_catalog_build_control_panel(&names, system_directory);
    reach_catalog_build_system_pattern(&names, system_directory, L"*.msc");
    reach_catalog_build_system_pattern(&names, system_directory, L"*.cpl");
    reach_catalog_build_app_paths(&names, HKEY_LOCAL_MACHINE);
    reach_catalog_build_app_paths(&names, HKEY_CURRENT_USER);

    std::unique_ptr<reach_installed_app_list> apps(new (std::nothrow) reach_installed_app_list());
    if (apps != nullptr && reach_windows_collect_installed_apps(apps.get(), 0) == REACH_OK)
    {
        for (size_t index = 0; index < apps->count; ++index)
        {
            const reach_installed_app *app = &apps->entries[index];
            size_t before = names.entries.size();
            reach_catalog_append(&names, app->display_name, app->launch_path, nullptr,
                                 app->app_user_model_id, app->icon_ref, REACH_SEARCH_NAME_APP,
                                 nullptr, app->can_elevate);
            if (names.entries.size() > before)
            {
                reach_search_name_entry &added = names.entries.back();
                added.packaged = app->kind == REACH_INSTALLED_APP_PACKAGED ? 1 : 0;
                reach_copy_utf16(added.publisher, REACH_SEARCH_RESULT_NAME_CAPACITY,
                                 app->publisher);
            }
        }
    }
    for (reach_search_name_entry &entry : names.entries)
    {
        if (!entry.packaged && reach_catalog_under_root(entry.path, windows_directory))
        {
            entry.system_app = 1;
        }
        visit(user, &entry);
    }
    return REACH_OK;
}
