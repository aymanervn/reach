#include "app_execution_alias_win32.h"
#include "package_store_path.h"

#include <windows.h>
#include <appxpackaging.h>
#include <shlwapi.h>
#include <winioctl.h>
#include <wrl/client.h>

#include <string.h>
#include <wchar.h>

#include <string>

static const size_t REACH_ALIAS_HEADER_BYTES = 8;
static const size_t REACH_ALIAS_VERSION_BYTES = 4;
static const wchar_t *REACH_ALIAS_DESKTOP_PROGRAM = L"0";

enum reach_alias_string
{
    REACH_ALIAS_PACKAGE_FAMILY = 0,
    REACH_ALIAS_APP_USER_MODEL_ID = 1,
    REACH_ALIAS_TARGET_PROGRAM = 2,
    REACH_ALIAS_PROGRAM_TYPE = 3,
    REACH_ALIAS_STRING_COUNT = 4
};

static const wchar_t *REACH_ALIAS_TERMINAL_PROGRAM = L"WindowsTerminal.exe";
static const wchar_t *REACH_ALIAS_TERMINAL_STARTER = L"wt.exe";

static int32_t reach_app_manifest_program(const std::wstring &manifest_path,
                                          const wchar_t *app_user_model_id,
                                          std::wstring *out_program)
{
    Microsoft::WRL::ComPtr<IStream> stream;
    Microsoft::WRL::ComPtr<IAppxFactory> factory;
    Microsoft::WRL::ComPtr<IAppxManifestReader> reader;
    Microsoft::WRL::ComPtr<IAppxManifestApplicationsEnumerator> apps;
    if (FAILED(SHCreateStreamOnFileEx(manifest_path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0,
                                      FALSE, nullptr, &stream)) ||
        FAILED(CoCreateInstance(__uuidof(AppxFactory), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateManifestReader(stream.Get(), &reader)) ||
        FAILED(reader->GetApplications(&apps)))
    {
        return 0;
    }

    BOOL has_app = FALSE;
    for (HRESULT hr = apps->GetHasCurrent(&has_app); SUCCEEDED(hr) && has_app;
         hr = apps->MoveNext(&has_app))
    {
        Microsoft::WRL::ComPtr<IAppxManifestApplication> app;
        PWSTR id = nullptr;
        PWSTR program = nullptr;
        if (FAILED(apps->GetCurrent(&app)))
        {
            return 0;
        }
        int32_t matches = SUCCEEDED(app->GetAppUserModelId(&id)) && id != nullptr &&
                          _wcsicmp(id, app_user_model_id) == 0;
        if (matches && SUCCEEDED(app->GetStringValue(L"Executable", &program)) &&
            program != nullptr)
        {
            *out_program = program;
        }
        CoTaskMemFree(id);
        CoTaskMemFree(program);
        if (matches)
        {
            return !out_program->empty();
        }
    }
    return 0;
}

static int32_t reach_app_execution_alias_target_is_app(const wchar_t *target,
                                                       const wchar_t *app_user_model_id)
{
    wchar_t family[128] = {};
    const wchar_t *relative = nullptr;
    std::wstring program;
    if (!reach_package_store_path_split(target, family, ARRAYSIZE(family), &relative) ||
        !reach_app_manifest_program(std::wstring(target, relative) + L"AppxManifest.xml",
                                    app_user_model_id, &program))
    {
        return 0;
    }
    return _wcsicmp(program.c_str(), relative) == 0 ||
           (_wcsicmp(program.c_str(), REACH_ALIAS_TERMINAL_PROGRAM) == 0 &&
            _wcsicmp(relative, REACH_ALIAS_TERMINAL_STARTER) == 0);
}

static int32_t reach_app_execution_alias_starts(const std::wstring &path,
                                                const wchar_t *app_user_model_id)
{
    HANDLE file = CreateFileW(
        path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    alignas(8) BYTE buffer[MAXIMUM_REPARSE_DATA_BUFFER_SIZE] = {};
    DWORD size = 0;
    BOOL read = DeviceIoControl(file, FSCTL_GET_REPARSE_POINT, nullptr, 0, buffer, sizeof(buffer),
                                &size, nullptr);
    CloseHandle(file);

    DWORD tag = 0;
    memcpy(&tag, buffer, sizeof(tag));
    if (!read || tag != IO_REPARSE_TAG_APPEXECLINK ||
        size < REACH_ALIAS_HEADER_BYTES + REACH_ALIAS_VERSION_BYTES)
    {
        return 0;
    }

    const wchar_t *cursor = reinterpret_cast<const wchar_t *>(buffer + REACH_ALIAS_HEADER_BYTES +
                                                              REACH_ALIAS_VERSION_BYTES);
    const wchar_t *end = reinterpret_cast<const wchar_t *>(buffer) + size / sizeof(wchar_t);
    const wchar_t *strings[REACH_ALIAS_STRING_COUNT] = {};
    for (const wchar_t *&text : strings)
    {
        text = cursor;
        cursor = wmemchr(cursor, 0, (size_t)(end - cursor));
        if (cursor == nullptr)
        {
            return 0;
        }
        ++cursor;
    }
    return _wcsicmp(strings[REACH_ALIAS_APP_USER_MODEL_ID], app_user_model_id) == 0 &&
           wcscmp(strings[REACH_ALIAS_PROGRAM_TYPE], REACH_ALIAS_DESKTOP_PROGRAM) == 0 &&
           reach_app_execution_alias_target_is_app(strings[REACH_ALIAS_TARGET_PROGRAM],
                                                   app_user_model_id);
}

int32_t reach_app_execution_alias_find(const wchar_t *aliases_directory,
                                       const wchar_t *app_user_model_id, wchar_t *out_path,
                                       size_t path_count)
{
    if (aliases_directory == nullptr || app_user_model_id == nullptr || out_path == nullptr ||
        path_count == 0)
    {
        return 0;
    }
    out_path[0] = 0;

    const wchar_t *separator = wcschr(app_user_model_id, L'!');
    if (separator == nullptr || separator == app_user_model_id ||
        wcspbrk(app_user_model_id, L"\\/:") != nullptr)
    {
        return 0;
    }

    std::wstring folder = std::wstring(aliases_directory) + L"\\" +
                          std::wstring(app_user_model_id, separator) + L"\\";
    WIN32_FIND_DATAW entry = {};
    HANDLE search = FindFirstFileW((folder + L"*.exe").c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    int32_t found = 0;
    do
    {
        std::wstring path = folder + entry.cFileName;
        found = path.size() < path_count &&
                reach_app_execution_alias_starts(path, app_user_model_id) &&
                wcscpy_s(out_path, path_count, path.c_str()) == 0;
    } while (!found && FindNextFileW(search, &entry));
    FindClose(search);
    return found;
}
