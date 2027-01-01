#include "reach/adapters/windows/window_query.h"

#include "reach/support/util.h"

#include <appmodel.h>
#include <propvarutil.h>
#include <wchar.h>
#include <string>
#include <vector>

static const uint16_t *reach_window_path_filename(const uint16_t *path)
{
    if (path == nullptr)
    {
        return nullptr;
    }

    const uint16_t *filename = path;
    for (const uint16_t *cursor = path; *cursor != 0; ++cursor)
    {
        if (*cursor == '\\' || *cursor == '/')
        {
            filename = cursor + 1;
        }
    }
    return filename;
}

int32_t reach_window_identity_is_explorer_dialog(const uint16_t *process_path,
                                                 const uint16_t *class_name)
{
    if (process_path == nullptr || class_name == nullptr)
    {
        return 0;
    }

    const uint16_t *filename = reach_window_path_filename(process_path);
    int32_t explorer =
        filename != nullptr && reach_utf16_equal_ascii_case_insensitive(
                                   filename, reinterpret_cast<const uint16_t *>(u"explorer.exe"));
    int32_t rundll =
        filename != nullptr && reach_utf16_equal_ascii_case_insensitive(
                                   filename, reinterpret_cast<const uint16_t *>(u"rundll32.exe"));
    int32_t operation_status = reach_utf16_equal_ascii_case_insensitive(
        class_name, reinterpret_cast<const uint16_t *>(u"OperationStatusWindow"));
    int32_t standard_dialog = reach_utf16_equal_ascii_case_insensitive(
        class_name, reinterpret_cast<const uint16_t *>(u"#32770"));
    return (explorer && (operation_status || standard_dialog)) || (rundll && operation_status);
}

int32_t reach_window_explorer_dialog_in_switcher(HWND owner, const uint16_t *title,
                                                 LONG_PTR ex_style)
{
    return owner == nullptr && title != nullptr && title[0] != 0 &&
           (ex_style & WS_EX_TOOLWINDOW) == 0;
}

int32_t reach_window_is_store_frame(HWND hwnd)
{
    wchar_t class_name[64] = {};
    return GetClassNameW(hwnd, class_name, 64) > 0 &&
           lstrcmpiW(class_name, L"ApplicationFrameWindow") == 0;
}

int32_t reach_window_is_snapped(HWND hwnd)
{
    typedef BOOL(WINAPI * is_arranged)(HWND);
    static const is_arranged query = reinterpret_cast<is_arranged>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"));
    return query != nullptr && query(hwnd);
}

int32_t reach_window_is_explorer_dialog(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd) ||
        GetAncestor(hwnd, GA_ROOT) != hwnd)
    {
        return 0;
    }

    wchar_t class_name[128] = {};
    uint16_t process_path[260] = {};
    if (GetClassNameW(hwnd, class_name, 128) == 0 ||
        !reach_window_query_process_path(hwnd, process_path, 260))
    {
        return 0;
    }

    return reach_window_identity_is_explorer_dialog(process_path,
                                                    reinterpret_cast<const uint16_t *>(class_name));
}

int32_t reach_window_property_string(IPropertyStore *store, const PROPERTYKEY &key,
                                     uint16_t *out_value, size_t out_count)
{
    if (store == nullptr || out_value == nullptr || out_count == 0)
    {
        return 0;
    }

    out_value[0] = 0;

    PROPVARIANT value = {};
    PropVariantInit(&value);

    HRESULT hr = store->GetValue(key, &value);

    int32_t ok = 0;
    if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal != nullptr && value.pwszVal[0] != 0)
    {
        ok = reach_copy_utf16(out_value, out_count,
                              reinterpret_cast<const uint16_t *>(value.pwszVal)) == REACH_OK;
    }

    PropVariantClear(&value);
    return ok;
}

int32_t reach_window_property_string(HWND hwnd, const PROPERTYKEY &key, uint16_t *out_value,
                                     size_t out_count)
{
    if (hwnd == nullptr || out_value == nullptr || out_count == 0)
    {
        return 0;
    }

    out_value[0] = 0;

    IPropertyStore *store = nullptr;
    HRESULT hr = SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store));
    if (FAILED(hr) || store == nullptr)
    {
        return 0;
    }

    int32_t ok = reach_window_property_string(store, key, out_value, out_count);
    store->Release();
    return ok;
}

int32_t reach_window_app_user_model_id(HWND hwnd, uint16_t *out_id, size_t out_count)
{
    return reach_window_property_string(hwnd, PKEY_AppUserModel_ID, out_id, out_count);
}

int32_t reach_window_process_app_user_model_id_for_process(DWORD process_id, uint16_t *out_id,
                                                           size_t out_count)
{
    if (process_id == 0 || out_id == nullptr || out_count == 0)
    {
        return 0;
    }

    out_id[0] = 0;

    if (process_id == GetCurrentProcessId())
    {
        return 0;
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return 0;
    }

    UINT32 length = 0;
    LONG status = GetApplicationUserModelId(process, &length, nullptr);

    if (status != ERROR_INSUFFICIENT_BUFFER || length == 0)
    {
        CloseHandle(process);
        return 0;
    }

    wchar_t app_id[260] = {};
    UINT32 app_id_count = 260;

    status = GetApplicationUserModelId(process, &app_id_count, app_id);

    CloseHandle(process);

    if (status != ERROR_SUCCESS || app_id[0] == 0)
    {
        return 0;
    }

    return reach_copy_utf16(out_id, out_count, reinterpret_cast<const uint16_t *>(app_id)) ==
           REACH_OK;
}

int32_t reach_window_query_process_path(HWND hwnd, uint16_t *out_path, size_t out_path_count)
{
    if (out_path == nullptr || out_path_count == 0)
    {
        return 0;
    }
    out_path[0] = 0;
    DWORD process_id = 0;
    GetWindowThreadProcessId(hwnd, &process_id);
    return reach_window_query_process_path_for_process(process_id, out_path, out_path_count);
}

int32_t reach_window_query_process_path_for_process(DWORD process_id, uint16_t *out_path,
                                                    size_t out_path_count)
{
    if (out_path == nullptr || out_path_count == 0)
    {
        return 0;
    }
    out_path[0] = 0;
    if (process_id == GetCurrentProcessId())
    {
        return 0;
    }
    return reach_window_query_process_image_path(process_id, out_path, out_path_count);
}

struct reach_window_counted_string
{
    USHORT length;
    USHORT maximum_length;
    PWSTR buffer;
};

struct reach_window_process_id_information
{
    HANDLE process_id;
    reach_window_counted_string image_name;
};

typedef LONG(WINAPI *reach_window_query_system_information_fn)(ULONG, PVOID, ULONG, PULONG);

static const ULONG REACH_WINDOW_SYSTEM_PROCESS_ID_INFORMATION = 88;

static int32_t reach_window_device_path_to_dos(const wchar_t *device_path, wchar_t *out_path,
                                               size_t out_path_count)
{
    wchar_t drive[3] = L"A:";
    wchar_t target[MAX_PATH] = {};
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
    {
        drive[0] = letter;
        if (QueryDosDeviceW(drive, target, MAX_PATH) == 0)
        {
            continue;
        }
        size_t target_length = wcslen(target);
        if (target_length == 0 || _wcsnicmp(device_path, target, target_length) != 0 ||
            device_path[target_length] != L'\\')
        {
            continue;
        }
        return _snwprintf_s(out_path, out_path_count, _TRUNCATE, L"%ls%ls", drive,
                            device_path + target_length) > 0;
    }
    return 0;
}

static int32_t reach_window_query_process_image_path_unopened(DWORD process_id, wchar_t *out_path,
                                                              size_t out_path_count)
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    reach_window_query_system_information_fn query =
        ntdll != nullptr ? reinterpret_cast<reach_window_query_system_information_fn>(
                               GetProcAddress(ntdll, "NtQuerySystemInformation"))
                         : nullptr;
    if (query == nullptr)
    {
        return 0;
    }

    wchar_t device_path[1024] = {};
    reach_window_process_id_information information = {};
    information.process_id = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(process_id));
    information.image_name.maximum_length = static_cast<USHORT>(sizeof(device_path));
    information.image_name.buffer = device_path;
    if (query(REACH_WINDOW_SYSTEM_PROCESS_ID_INFORMATION, &information, sizeof(information),
              nullptr) < 0 ||
        information.image_name.length == 0 || information.image_name.length >= sizeof(device_path))
    {
        return 0;
    }
    device_path[information.image_name.length / sizeof(wchar_t)] = 0;
    return reach_window_device_path_to_dos(device_path, out_path, out_path_count);
}

int32_t reach_window_query_process_image_path(DWORD process_id, uint16_t *out_path,
                                              size_t out_path_count)
{
    if (out_path == nullptr || out_path_count == 0)
    {
        return 0;
    }
    out_path[0] = 0;
    if (process_id == 0)
    {
        return 0;
    }
    wchar_t path[260] = {};
    DWORD path_count = 260;
    BOOL ok = FALSE;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process != nullptr)
    {
        ok = QueryFullProcessImageNameW(process, 0, path, &path_count);
        if (!ok && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
        {
            std::vector<wchar_t> full(32768);
            DWORD length = static_cast<DWORD>(full.size());
            if (QueryFullProcessImageNameW(process, 0, full.data(), &length))
            {
                std::wstring extended = full.data();
                if (extended.compare(0, 2, L"\\\\") == 0 && extended.compare(0, 4, L"\\\\?\\") != 0)
                    extended = L"\\\\?\\UNC\\" + extended.substr(2);
                else if (extended.compare(0, 4, L"\\\\?\\") != 0)
                    extended = L"\\\\?\\" + extended;
                DWORD n = GetShortPathNameW(extended.c_str(), path, 260);
                if (n && n < 260 && wcsncmp(path, L"\\\\?\\", 4) == 0 && path[5] == L':')
                {
                    memmove(path, path + 4, (n - 3) * sizeof(wchar_t));
                    ok = TRUE;
                }
            }
        }
        CloseHandle(process);
    }
    if (!ok || path[0] == 0)
    {
        path[0] = 0;
        if (!reach_window_query_process_image_path_unopened(process_id, path, 260))
        {
            return 0;
        }
    }
    return reach_copy_utf16(out_path, out_path_count, reinterpret_cast<const uint16_t *>(path)) ==
           REACH_OK;
}

int32_t reach_window_identity_is_system_prompt(const uint16_t *class_name)
{
    return class_name != nullptr &&
           reach_utf16_equal_ascii_case_insensitive(
               class_name, reinterpret_cast<const uint16_t *>(
                               u"$$$Secure UAP Dummy Window Class For Interim Dialog"));
}
