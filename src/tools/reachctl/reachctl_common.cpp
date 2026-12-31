#include "reachctl_common.h"
#include "reach/adapters/windows/config_adapters.h"
#include "reach/core/app_update.h"
#include "reach/protocol/version.h"
#include <shlwapi.h>
#include <cwchar>
#include <memory>
#include <new>

void reachctl_print(const wchar_t *message)
{
    if (message == nullptr)
    {
        return;
    }

    DWORD written = 0;
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!WriteConsoleW(output, message, (DWORD)wcslen(message), &written, nullptr))
    {
        char utf8[1024] = {};
        int bytes = WideCharToMultiByte(CP_UTF8, 0, message, -1, utf8, (int)sizeof(utf8) - 3,
                                        nullptr, nullptr);
        if (bytes > 0)
        {
            utf8[bytes - 1] = '\r';
            utf8[bytes] = '\n';
            WriteFile(output, utf8, (DWORD)(bytes + 1), &written, nullptr);
        }
        return;
    }
    WriteConsoleW(output, L"\r\n", 2, &written, nullptr);
}

reach_result reachctl_target_exe(uint16_t *path, DWORD path_count)
{
    if (path == nullptr || path_count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    DWORD length = GetModuleFileNameW(nullptr, reinterpret_cast<wchar_t *>(path), path_count);
    if (length == 0 || length >= path_count)
    {
        return REACH_ERROR;
    }

    wchar_t *path_w = reinterpret_cast<wchar_t *>(path);
    if (!PathRemoveFileSpecW(path_w))
    {
        return REACH_ERROR;
    }
    if (!PathAppendW(path_w, L"reach.exe"))
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

int32_t reachctl_deploy_root(const uint16_t *exe_path, wchar_t *out_root, DWORD capacity)
{
    if (exe_path == nullptr || exe_path[0] == 0 || out_root == nullptr || capacity == 0)
    {
        return 0;
    }
    out_root[0] = 0;

    wchar_t directory[MAX_PATH] = {};
    if (wcscpy_s(directory, reinterpret_cast<const wchar_t *>(exe_path)) != 0 ||
        !PathRemoveFileSpecW(directory))
    {
        return 0;
    }

    wchar_t *leaf = wcsrchr(directory, L'\\');
    if (leaf == nullptr || lstrcmpiW(leaf + 1, L"app") != 0)
    {
        return 0;
    }
    *leaf = 0;

    wcsncpy_s(out_root, capacity, directory, _TRUNCATE);
    return out_root[0] != 0;
}

static int32_t reachctl_config_path_state(const uint16_t *path)
{
    DWORD attributes = GetFileAttributesW(reinterpret_cast<const wchar_t *>(path));
    if (attributes != INVALID_FILE_ATTRIBUTES)
    {
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ? 1 : -1;
    }
    DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? 0 : -1;
}

reach_result reachctl_initialize_config(void)
{
    uint16_t config_path[260] = {};
    reach_result result = reach_windows_default_config_path(config_path, 260);
    if (result != REACH_OK)
    {
        return result;
    }

    int32_t state = reachctl_config_path_state(config_path);
    if (state != 0)
    {
        return state > 0 ? REACH_OK : REACH_ERROR;
    }

    reach_config_store_port store = {};
    result = reach_windows_create_config_store(config_path, &store);
    if (result != REACH_OK)
    {
        return result;
    }

    result = store.ops.begin_transaction(store.store);
    if (result == REACH_OK)
    {
        state = reachctl_config_path_state(config_path);
        if (state > 0)
        {
            result = REACH_OK;
        }
        else if (state < 0)
        {
            result = REACH_ERROR;
        }
        else
        {
            std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow)
                                                                reach_config_snapshot{});
            result =
                snapshot != nullptr ? store.ops.load(store.store, snapshot.get()) : REACH_ERROR;
            if (result == REACH_OK && snapshot != nullptr)
            {
                result = reach_windows_collect_taskbar_pins(
                    snapshot->pinned_apps, REACH_MAX_PINNED_APPS, &snapshot->pinned_app_count);
            }
            if (result == REACH_OK && snapshot != nullptr)
            {
                result = store.ops.save(store.store, snapshot.get());
            }
        }
        store.ops.end_transaction(store.store);
    }

    store.ops.destroy(store.store);
    return result;
}

static int32_t reachctl_version_stamp_valid(const char *text)
{
    if (text == nullptr || text[0] == 0)
    {
        return 0;
    }
    int32_t components = 0;
    int32_t digits = 0;
    for (const char *cursor = text; *cursor != 0; ++cursor)
    {
        if (*cursor >= '0' && *cursor <= '9')
        {
            ++digits;
            if (digits > 9)
            {
                return 0;
            }
        }
        else if (*cursor == '.' && digits > 0 && components < 2)
        {
            ++components;
            digits = 0;
        }
        else
        {
            return 0;
        }
    }
    return components == 2 && digits > 0;
}

int32_t reachctl_update_pending(void)
{
    uint16_t config_path[260] = {};
    if (reach_windows_default_config_path(config_path, 260) != REACH_OK)
    {
        return 0;
    }
    if (GetFileAttributesW(reinterpret_cast<const wchar_t *>(config_path)) ==
        INVALID_FILE_ATTRIBUTES)
    {
        return 0;
    }
    reach_config_store_port store = {};
    if (reach_windows_create_config_store(config_path, &store) != REACH_OK)
    {
        return 0;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
    reach_result result =
        snapshot != nullptr ? store.ops.load(store.store, snapshot.get()) : REACH_ERROR;
    store.ops.destroy(store.store);
    if (result != REACH_OK || snapshot == nullptr)
    {
        return 0;
    }
    char previous[32] = {};
    for (size_t index = 0; index < sizeof(previous); ++index)
    {
        uint16_t character = snapshot->version[index];
        if (character == 0)
        {
            break;
        }
        if (character >= 0x80 || index + 1 == sizeof(previous))
        {
            return 0;
        }
        previous[index] = static_cast<char>(character);
    }
    if (!reachctl_version_stamp_valid(previous))
    {
        return 0;
    }
    return reach_app_version_compare(previous, REACH_VERSION_STRING) < 0;
}
