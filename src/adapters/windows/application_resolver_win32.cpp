#include "reach/adapters/windows/shell_resolver.h"
#include "reach/adapters/windows/app_adapters.h"
#include "application_resolver_internal.h"
#include "shortcut_win32.h"
#include <windows.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <shlobj.h>

#include <mutex>
#include <new>
#include <string>
#include <vector>

struct reach_application_resolver
{
    int32_t active;
};

struct reach_windows_aumid_association
{
    std::wstring app_user_model_id;
    std::wstring executable_path;
};

static std::once_flag reach_windows_aumid_once;
static std::vector<reach_windows_aumid_association> reach_windows_aumid_associations;

static int32_t reach_windows_read_registry_text(HKEY key, const wchar_t *value_name,
                                                std::wstring *out_text)
{
    DWORD type = 0;
    DWORD bytes = 0;
    LONG result = RegQueryValueExW(key, value_name, nullptr, &type, nullptr, &bytes);
    if (result != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) ||
        bytes < sizeof(wchar_t))
    {
        return 0;
    }
    std::vector<wchar_t> value(bytes / sizeof(wchar_t) + 1);
    result = RegQueryValueExW(key, value_name, nullptr, &type,
                              reinterpret_cast<BYTE *>(value.data()), &bytes);
    if (result != ERROR_SUCCESS)
    {
        return 0;
    }
    value.back() = 0;
    if (type == REG_EXPAND_SZ)
    {
        DWORD required = ExpandEnvironmentStringsW(value.data(), nullptr, 0);
        if (required == 0)
        {
            return 0;
        }
        std::vector<wchar_t> expanded(required);
        if (ExpandEnvironmentStringsW(value.data(), expanded.data(), required) == 0)
        {
            return 0;
        }
        *out_text = expanded.data();
        return 1;
    }
    *out_text = value.data();
    return 1;
}

static int32_t reach_windows_command_executable(const std::wstring &command, std::wstring *out_path)
{
    if (command.empty())
    {
        return 0;
    }
    size_t begin = command.find_first_not_of(L" \t");
    if (begin == std::wstring::npos)
    {
        return 0;
    }
    size_t end = std::wstring::npos;
    if (command[begin] == L'"')
    {
        ++begin;
        end = command.find(L'"', begin);
    }
    else
    {
        size_t executable_end = command.find(L".exe", begin);
        if (executable_end != std::wstring::npos)
        {
            end = executable_end + 4;
        }
        else
        {
            end = command.find_first_of(L" \t", begin);
        }
    }
    if (end == std::wstring::npos)
    {
        end = command.size();
    }
    if (end <= begin)
    {
        return 0;
    }
    *out_path = command.substr(begin, end - begin);
    return !out_path->empty();
}

static void reach_windows_collect_aumid_key(HKEY classes, const wchar_t *subkey)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(classes, subkey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        return;
    }
    std::wstring app_user_model_id;
    if (!reach_windows_read_registry_text(key, L"AppUserModelID", &app_user_model_id))
    {
        RegCloseKey(key);
        return;
    }
    RegCloseKey(key);

    std::wstring command_key(subkey);
    command_key.append(L"\\shell\\open\\command");
    if (RegOpenKeyExW(classes, command_key.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        command_key.assign(subkey);
        command_key.append(L"\\shell\\explore\\command");
        if (RegOpenKeyExW(classes, command_key.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        {
            return;
        }
    }
    std::wstring command;
    int32_t read = reach_windows_read_registry_text(key, nullptr, &command);
    RegCloseKey(key);
    std::wstring executable_path;
    if (read && reach_windows_command_executable(command, &executable_path))
    {
        reach_windows_aumid_associations.push_back(
            {std::move(app_user_model_id), std::move(executable_path)});
    }
}

static void reach_windows_collect_aumid_root(HKEY root)
{
    HKEY classes = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Classes", 0, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS,
                      &classes) != ERROR_SUCCESS)
    {
        return;
    }
    DWORD subkey_count = 0;
    DWORD longest_subkey = 0;
    if (RegQueryInfoKeyW(classes, nullptr, nullptr, nullptr, &subkey_count, &longest_subkey,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
    {
        std::vector<wchar_t> name(longest_subkey + 2);
        for (DWORD index = 0; index < subkey_count; ++index)
        {
            DWORD length = (DWORD)name.size();
            if (RegEnumKeyExW(classes, index, name.data(), &length, nullptr, nullptr, nullptr,
                              nullptr) == ERROR_SUCCESS)
            {
                name[length] = 0;
                reach_windows_collect_aumid_key(classes, name.data());
            }
        }
    }
    RegCloseKey(classes);
}

static void reach_windows_collect_aumid_associations()
{
    reach_windows_collect_aumid_root(HKEY_CURRENT_USER);
    reach_windows_collect_aumid_root(HKEY_LOCAL_MACHINE);
}

static int32_t reach_windows_aumid_executable(const uint16_t *app_user_model_id, uint16_t *out_path)
{
    if (app_user_model_id == nullptr || app_user_model_id[0] == 0 || out_path == nullptr)
    {
        return 0;
    }
    std::call_once(reach_windows_aumid_once, reach_windows_collect_aumid_associations);
    const wchar_t *wanted = reinterpret_cast<const wchar_t *>(app_user_model_id);
    for (const reach_windows_aumid_association &association : reach_windows_aumid_associations)
    {
        if (lstrcmpiW(association.app_user_model_id.c_str(), wanted) == 0)
        {
            (void)reach_copy_utf16(
                out_path, REACH_APPLICATION_TEXT_CAPACITY,
                reinterpret_cast<const uint16_t *>(association.executable_path.c_str()));
            return 1;
        }
    }
    return 0;
}

static int32_t reach_windows_is_frame_host_path(const uint16_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }
    const wchar_t *value = reinterpret_cast<const wchar_t *>(path);
    const wchar_t *filename = value;
    for (const wchar_t *cursor = value; *cursor != 0; ++cursor)
    {
        if (*cursor == L'\\' || *cursor == L'/')
        {
            filename = cursor + 1;
        }
    }
    return lstrcmpiW(filename, L"ApplicationFrameHost.exe") == 0;
}

static void reach_windows_strip_frame_host_paths(reach_application_identity *identity)
{
    if (identity == nullptr)
    {
        return;
    }
    size_t write = 0;
    for (size_t read = 0; read < identity->runtime_path_count; ++read)
    {
        if (reach_windows_is_frame_host_path(identity->runtime_paths[read]))
        {
            continue;
        }
        if (write != read)
        {
            (void)reach_copy_utf16(identity->runtime_paths[write], REACH_APPLICATION_TEXT_CAPACITY,
                                   identity->runtime_paths[read]);
        }
        ++write;
    }
    for (size_t index = write; index < identity->runtime_path_count; ++index)
    {
        identity->runtime_paths[index][0] = 0;
    }
    identity->runtime_path_count = write;
}

int32_t reach_windows_packaged_aumid(const uint16_t *app_user_model_id)
{
    if (app_user_model_id == nullptr)
    {
        return 0;
    }
    const wchar_t *value = reinterpret_cast<const wchar_t *>(app_user_model_id);
    if (wcspbrk(value, L"\\/"))
        return 0;
    const wchar_t *family = wcschr(value, L'_');
    const wchar_t *entry = wcschr(value, L'!');
    return family != nullptr && entry != nullptr && family < entry && entry[1] != 0;
}

static void reach_windows_resolve_packaged_display_name(const uint16_t *app_user_model_id,
                                                        uint16_t *out_name, size_t out_capacity)
{
    if (app_user_model_id == nullptr || app_user_model_id[0] == 0 || out_name == nullptr ||
        out_capacity == 0 || out_name[0] != 0)
    {
        return;
    }
    wchar_t parsing[REACH_APPLICATION_TEXT_CAPACITY] = {};
    if (swprintf_s(parsing, REACH_APPLICATION_TEXT_CAPACITY, L"shell:AppsFolder\\%ls",
                   reinterpret_cast<const wchar_t *>(app_user_model_id)) <= 0)
    {
        return;
    }
    IShellItem *item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(parsing, nullptr, IID_PPV_ARGS(&item))) ||
        item == nullptr)
    {
        return;
    }
    PWSTR name = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name != nullptr)
    {
        (void)reach_copy_utf16(out_name, out_capacity, reinterpret_cast<const uint16_t *>(name));
        CoTaskMemFree(name);
    }
    item->Release();
}

static bool reach_windows_cached_pin(const wchar_t *file)
{
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_UserPinned, KF_FLAG_DONT_VERIFY, nullptr, &folder)))
        return false;
    bool cached = PathIsPrefixW(folder, file) != FALSE;
    CoTaskMemFree(folder);
    return cached;
}

static void reach_windows_lookup_app_shortcut(reach_application *app, bool by_path)
{
    const auto *path = reinterpret_cast<const wchar_t *>(app->launch.path);
    const auto *id = reinterpret_cast<const wchar_t *>(app->identity.app_user_model_id);
    if (by_path ? (!path[0] || id[0] || app->launch.arguments[0] ||
                   app->launch.kind != REACH_APPLICATION_LAUNCH_EXECUTABLE)
                : !id[0])
        return;

    HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        return;
    reach_shell_resolver *shell = nullptr;
    if (SUCCEEDED(CoCreateInstance(reach_resolver_class, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&shell))))
    {
        IShellItem *item = nullptr;
        PWSTR resolved = nullptr;
        PWSTR file = nullptr;
        HRESULT result = by_path ? shell->best_for_path(path, &item, &resolved)
                                 : shell->best_shortcut(id, &item);
        reach_windows_shortcut_info link = {};
        if (SUCCEEDED(result) && item &&
            SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &file)) && file &&
            wcslen(file) < REACH_APPLICATION_TEXT_CAPACITY &&
            !lstrcmpiW(PathFindExtensionW(file), L".lnk") &&
            reach_windows_read_shortcut(file, &link) && link.app_user_model_id[0])
        {
            if (by_path)
            {
                if (resolved && !lstrcmpiW(resolved, link.app_user_model_id) &&
                    !link.arguments[0] && !lstrcmpiW(link.target_path, path))
                    reach_copy_utf16(app->identity.app_user_model_id,
                                     REACH_APPLICATION_TEXT_CAPACITY,
                                     reinterpret_cast<const uint16_t *>(link.app_user_model_id));
            }
            else if (!lstrcmpiW(id, link.app_user_model_id) && !reach_windows_cached_pin(file))
            {
                app->launch.kind = REACH_APPLICATION_LAUNCH_SHORTCUT;
                reach_copy_utf16(app->launch.path, REACH_APPLICATION_TEXT_CAPACITY,
                                 reinterpret_cast<const uint16_t *>(file));
                reach_copy_utf16(app->launch.arguments, REACH_APPLICATION_TEXT_CAPACITY,
                                 reinterpret_cast<const uint16_t *>(link.arguments));
                reach_copy_utf16(app->icon_ref, REACH_APPLICATION_TEXT_CAPACITY, app->launch.path);
                if (!app->identity.runtime_path_count)
                    reach_application_identity_add_runtime_path(
                        &app->identity, reinterpret_cast<const uint16_t *>(link.target_path));
            }
        }
        CoTaskMemFree(file);
        CoTaskMemFree(resolved);
        if (item)
            item->Release();
        shell->Release();
    }
    if (SUCCEEDED(initialized))
        CoUninitialize();
}

reach_result reach_windows_enrich_application(reach_application *application)
{
    if (application == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_windows_lookup_app_shortcut(application, true);
    if (reach_windows_packaged_aumid(application->identity.app_user_model_id))
    {
        reach_windows_strip_frame_host_paths(&application->identity);
        if (application->launch.path[0] == 0)
        {
            application->launch.kind = REACH_APPLICATION_LAUNCH_PACKAGED;
            if (swprintf_s(reinterpret_cast<wchar_t *>(application->launch.path),
                           REACH_APPLICATION_TEXT_CAPACITY, L"shell:AppsFolder\\%ls",
                           reinterpret_cast<const wchar_t *>(
                               application->identity.app_user_model_id)) <= 0)
            {
                application->launch = {};
                return REACH_ERROR;
            }
        }
        if (application->icon_ref[0] == 0 ||
            reach_windows_is_frame_host_path(application->icon_ref))
        {
            (void)reach_copy_utf16(application->icon_ref, REACH_APPLICATION_TEXT_CAPACITY,
                                   application->launch.path);
        }
        reach_windows_resolve_packaged_display_name(application->identity.app_user_model_id,
                                                    application->display_name,
                                                    REACH_APPLICATION_TEXT_CAPACITY);
        return REACH_OK;
    }

    uint16_t associated_path[REACH_APPLICATION_TEXT_CAPACITY] = {};
    if (!application->identity.runtime_path_count && !application->launch.path[0] &&
        reach_windows_aumid_executable(application->identity.app_user_model_id, associated_path))
    {
        (void)reach_application_identity_add_runtime_path(&application->identity, associated_path);
        application->launch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
        (void)reach_copy_utf16(application->launch.path, REACH_APPLICATION_TEXT_CAPACITY,
                               associated_path);
    }
    return REACH_OK;
}

static reach_result
reach_windows_application_resolve(reach_application_resolver *resolver,
                                  const reach_application_observation *observation,
                                  reach_application *out_application)
{
    if (resolver == nullptr || observation == nullptr || out_application == nullptr ||
        (observation->runtime_path[0] == 0 && observation->app_user_model_id[0] == 0))
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_application = {};
    (void)reach_copy_utf16(out_application->identity.app_user_model_id,
                           REACH_APPLICATION_TEXT_CAPACITY, observation->app_user_model_id);
    if (!reach_windows_is_frame_host_path(observation->runtime_path))
    {
        (void)reach_application_identity_add_runtime_path(&out_application->identity,
                                                          observation->runtime_path);
    }
    if (!reach_windows_is_frame_host_path(observation->icon_ref))
    {
        (void)reach_copy_utf16(out_application->icon_ref, REACH_APPLICATION_TEXT_CAPACITY,
                               observation->icon_ref);
    }
    out_application->launch = observation->relaunch;
    if (reach_windows_packaged_aumid(observation->app_user_model_id))
    {
        out_application->launch = {};
        return reach_windows_enrich_application(out_application);
    }
    reach_windows_lookup_app_shortcut(out_application, false);
    if (!out_application->launch.path[0] && !observation->runtime_path[0])
        (void)reach_windows_enrich_application(out_application);
    if (out_application->launch.kind == REACH_APPLICATION_LAUNCH_EXECUTABLE &&
        (!out_application->icon_ref[0] ||
         reach_path_equals(out_application->icon_ref, observation->runtime_path)))
        reach_copy_utf16(out_application->icon_ref, REACH_APPLICATION_TEXT_CAPACITY,
                         out_application->launch.path);

    if (out_application->launch.path[0] == 0 && observation->runtime_path[0] != 0 &&
        !reach_windows_is_frame_host_path(observation->runtime_path))
    {
        out_application->launch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
        (void)reach_copy_utf16(out_application->launch.path, REACH_APPLICATION_TEXT_CAPACITY,
                               observation->runtime_path);
    }
    return out_application->launch.path[0] != 0 ? REACH_OK : REACH_ERROR;
}

static void reach_windows_application_resolver_destroy(reach_application_resolver *resolver)
{
    delete resolver;
}

reach_result reach_windows_create_application_resolver(reach_application_resolver_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_application_resolver *resolver = new (std::nothrow) reach_application_resolver();
    if (resolver == nullptr)
    {
        return REACH_ERROR;
    }
    resolver->active = 1;
    out_port->resolver = resolver;
    out_port->ops.resolve = reach_windows_application_resolve;
    out_port->ops.destroy = reach_windows_application_resolver_destroy;
    return REACH_OK;
}
