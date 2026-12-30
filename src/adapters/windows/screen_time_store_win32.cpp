#include "reach/adapters/windows/system_adapters.h"

#include "application_resolver_internal.h"
#include "utf16_file_internal.h"

#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <memory>
#include <new>
#include <string>
#include <vector>

static const wchar_t REACH_SCREEN_TIME_HEADER[] = L"reach-screen-time 1";
static const LONGLONG REACH_SCREEN_TIME_FILE_LIMIT = 16 * 1024 * 1024;

struct reach_screen_time_store
{
    std::wstring path;
    bool unrecognized = false;
};

reach_result reach_windows_screen_time_path(uint16_t *path, size_t path_count)
{
    PWSTR local_app_data = nullptr;
    if (path == nullptr || path_count < MAX_PATH ||
        FAILED(
            SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local_app_data)))
    {
        return REACH_ERROR;
    }
    wchar_t *out = reinterpret_cast<wchar_t *>(path);
    const int32_t copied = wcscpy_s(out, path_count, local_app_data) == 0;
    CoTaskMemFree(local_app_data);
    if (!copied || !PathAppendW(out, L"Reach"))
    {
        return REACH_ERROR;
    }
    if (!CreateDirectoryW(out, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return REACH_ERROR;
    }
    return PathAppendW(out, L"screen_time.txt") ? REACH_OK : REACH_ERROR;
}

static std::vector<std::wstring> reach_screen_time_split(const std::wstring &text,
                                                         wchar_t separator)
{
    std::vector<std::wstring> parts;
    size_t start = 0;
    for (;;)
    {
        const size_t end = text.find(separator, start);
        parts.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
        if (end == std::wstring::npos)
        {
            return parts;
        }
        start = end + 1;
    }
}

static int32_t reach_screen_time_parse_number(const std::wstring &text, uint32_t limit,
                                              uint32_t *out_value)
{
    if (text.empty() || text.size() > 9)
    {
        return 0;
    }
    uint32_t value = 0;
    for (const wchar_t character : text)
    {
        if (character < L'0' || character > L'9')
        {
            return 0;
        }
        value = value * 10 + (uint32_t)(character - L'0');
    }
    *out_value = value;
    return value <= limit;
}

static const uint16_t *reach_screen_time_utf16(const std::wstring &text)
{
    return reinterpret_cast<const uint16_t *>(text.c_str());
}

static bool reach_screen_time_parse(const std::wstring &text, reach_screen_time_history *history)
{
    size_t apps[REACH_SCREEN_TIME_APP_CAPACITY];
    for (size_t &app : apps)
    {
        app = REACH_SCREEN_TIME_APP_CAPACITY;
    }
    bool header = true;
    for (std::wstring line : reach_screen_time_split(text, L'\n'))
    {
        if (!line.empty() && line.back() == L'\r')
        {
            line.pop_back();
        }
        if (header)
        {
            if (line != REACH_SCREEN_TIME_HEADER)
            {
                return false;
            }
            header = false;
            continue;
        }
        const std::vector<std::wstring> fields = reach_screen_time_split(line, L'\t');
        uint32_t id = 0;
        if (fields.size() == 5 && fields[0] == L"app" &&
            reach_screen_time_parse_number(fields[1], REACH_SCREEN_TIME_APP_CAPACITY - 1, &id) &&
            !fields[2].empty() && fields[2].size() < 260 && fields[3].size() < 260 &&
            fields[4].size() < REACH_SCREEN_TIME_NAME_CAPACITY)
        {
            apps[id] = reach_screen_time_find_or_add_app(
                history, reach_screen_time_utf16(fields[2]), reach_screen_time_utf16(fields[3]));
            (void)reach_copy_utf16(history->apps[apps[id]].name, REACH_SCREEN_TIME_NAME_CAPACITY,
                                   reach_screen_time_utf16(fields[4]));
            continue;
        }
        uint32_t day = 0;
        uint32_t milliseconds = 0;
        if (fields.size() == 4 && fields[0] == L"use" &&
            reach_screen_time_parse_number(fields[1], 1000000, &day) &&
            reach_screen_time_parse_number(fields[2], REACH_SCREEN_TIME_APP_CAPACITY - 1, &id) &&
            reach_screen_time_parse_number(fields[3], REACH_SCREEN_TIME_MILLISECONDS_PER_DAY,
                                           &milliseconds))
        {
            reach_screen_time_add(history, apps[id], (int32_t)day,
                                  REACH_SCREEN_TIME_MILLISECONDS_PER_DAY, milliseconds, 0);
        }
    }
    return true;
}

static reach_result reach_screen_time_store_load(reach_screen_time_store *store,
                                                 reach_screen_time_history *out_history)
{
    if (store == nullptr || out_history == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_history = {};
    HANDLE file = CreateFileW(store->path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? REACH_OK
                                                                              : REACH_ERROR;
    }
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > REACH_SCREEN_TIME_FILE_LIMIT)
    {
        CloseHandle(file);
        return REACH_ERROR;
    }
    std::wstring text((size_t)size.QuadPart / sizeof(wchar_t), L'\0');
    DWORD read = 0;
    const DWORD byte_count = (DWORD)(text.size() * sizeof(wchar_t));
    const BOOL ok = ReadFile(file, text.data(), byte_count, &read, nullptr);
    CloseHandle(file);
    if (!ok || read != byte_count)
    {
        return REACH_ERROR;
    }
    if (!text.empty() && text[0] == 0xFEFF)
    {
        text.erase(0, 1);
    }
    store->unrecognized = !reach_screen_time_parse(text, out_history) && !text.empty();
    return REACH_OK;
}

static reach_result reach_screen_time_store_save(reach_screen_time_store *store,
                                                 const reach_screen_time_history *history)
{
    if (store == nullptr || history == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (store->unrecognized)
    {
        if (!MoveFileExW(store->path.c_str(), (store->path + L".bak").c_str(),
                         MOVEFILE_REPLACE_EXISTING))
        {
            return REACH_ERROR;
        }
        store->unrecognized = false;
    }
    std::wstring apps;
    std::wstring usage;
    for (size_t app = 0; app < history->app_count; ++app)
    {
        const size_t usage_before = usage.size();
        for (const reach_screen_time_day &day : history->days)
        {
            if (day.milliseconds[app] != 0)
            {
                usage += L"use\t" + std::to_wstring(day.day) + L"\t" + std::to_wstring(app) +
                         L"\t" + std::to_wstring(day.milliseconds[app]) + L"\r\n";
            }
        }
        if (usage.size() != usage_before)
        {
            const reach_screen_time_app &entry = history->apps[app];
            apps += L"app\t" + std::to_wstring(app) + L"\t" +
                    reinterpret_cast<const wchar_t *>(entry.key) + L"\t" +
                    reinterpret_cast<const wchar_t *>(entry.icon_ref) + L"\t" +
                    reinterpret_cast<const wchar_t *>(entry.name) + L"\r\n";
        }
    }
    return reach_utf16_file_write_atomic(
        store->path.c_str(), REACH_SCREEN_TIME_HEADER + std::wstring(L"\r\n") + apps + usage);
}

static std::wstring reach_screen_time_file_description(const wchar_t *path)
{
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path, &ignored);
    std::vector<BYTE> data(size);
    if (size == 0 || !GetFileVersionInfoW(path, 0, size, data.data()))
    {
        return {};
    }
    struct translation
    {
        WORD language;
        WORD code_page;
    } *translations = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<void **>(&translations), &bytes) ||
        bytes < sizeof(translation))
    {
        return {};
    }
    wchar_t query[64] = {};
    swprintf_s(query, L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[0].language,
               translations[0].code_page);
    wchar_t *description = nullptr;
    if (!VerQueryValueW(data.data(), query, reinterpret_cast<void **>(&description), &bytes) ||
        bytes == 0)
    {
        return {};
    }
    std::wstring name(description, wcsnlen(description, bytes));
    const size_t first = name.find_first_not_of(L" ");
    if (first == std::wstring::npos)
    {
        return {};
    }
    return name.substr(first, name.find_last_not_of(L" ") - first + 1);
}

static std::wstring reach_screen_time_packaged_name(const uint16_t *key)
{
    std::unique_ptr<reach_application> application(new (std::nothrow) reach_application());
    if (application == nullptr)
    {
        return {};
    }
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    (void)reach_copy_utf16(application->identity.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                           key);
    (void)reach_windows_enrich_application(application.get());
    if (SUCCEEDED(initialized))
    {
        CoUninitialize();
    }
    return reinterpret_cast<const wchar_t *>(application->display_name);
}

static void reach_screen_time_store_app_name(reach_screen_time_store *store, const uint16_t *key,
                                             uint16_t *out_name, size_t capacity)
{
    (void)store;
    const std::wstring identity(reinterpret_cast<const wchar_t *>(key));
    const bool is_path = identity.find(L'\\') != std::wstring::npos;
    std::wstring name = is_path ? reach_screen_time_file_description(identity.c_str())
                                : reach_screen_time_packaged_name(key);
    if (name.empty())
    {
        name = PathFindFileNameW(identity.c_str());
        if (is_path && name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0)
        {
            name.resize(name.size() - 4);
        }
    }
    for (wchar_t &character : name)
    {
        if (character < L' ')
        {
            character = L' ';
        }
    }
    if (name.size() >= capacity)
    {
        name.resize(capacity - 1);
    }
    (void)reach_copy_utf16(out_name, capacity, reach_screen_time_utf16(name));
}

static void reach_screen_time_store_destroy(reach_screen_time_store *store)
{
    delete store;
}

reach_result reach_windows_create_screen_time_store(const uint16_t *path,
                                                    reach_screen_time_store_port *out_port)
{
    if (path == nullptr || out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_screen_time_store *store = new (std::nothrow) reach_screen_time_store();
    if (store == nullptr)
    {
        return REACH_ERROR;
    }
    store->path = reinterpret_cast<const wchar_t *>(path);
    out_port->store = store;
    out_port->ops.load = reach_screen_time_store_load;
    out_port->ops.save_on_worker = reach_screen_time_store_save;
    out_port->ops.app_name_on_worker = reach_screen_time_store_app_name;
    out_port->ops.destroy = reach_screen_time_store_destroy;
    return REACH_OK;
}
