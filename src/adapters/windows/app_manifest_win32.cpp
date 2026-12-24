#include "app_manifest_win32.h"

#include <windows.h>
#include <appmodel.h>
#include <appxpackaging.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <vector>
#include <wchar.h>

int32_t reach_app_manifest_value(const std::wstring &manifest_path,
                                 const wchar_t *app_user_model_id, const wchar_t *name,
                                 std::wstring *out_value)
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
        PWSTR value = nullptr;
        if (FAILED(apps->GetCurrent(&app)))
        {
            return 0;
        }
        int32_t matches = SUCCEEDED(app->GetAppUserModelId(&id)) && id != nullptr &&
                          _wcsicmp(id, app_user_model_id) == 0;
        if (matches && SUCCEEDED(app->GetStringValue(name, &value)) && value != nullptr)
        {
            *out_value = value;
        }
        CoTaskMemFree(id);
        CoTaskMemFree(value);
        if (matches)
        {
            return !out_value->empty();
        }
    }
    return 0;
}

int32_t reach_app_needs_window_host(const wchar_t *app_user_model_id)
{
    const wchar_t *separator =
        app_user_model_id != nullptr ? wcschr(app_user_model_id, L'!') : nullptr;
    if (separator == nullptr)
    {
        return 0;
    }
    const std::wstring family(app_user_model_id, separator);
    UINT32 count = 0;
    UINT32 length = 0;
    if (FindPackagesByPackageFamily(family.c_str(), PACKAGE_FILTER_HEAD, &count, nullptr, &length,
                                    nullptr, nullptr) != ERROR_INSUFFICIENT_BUFFER)
    {
        return 0;
    }
    std::vector<PWSTR> names(count);
    std::vector<wchar_t> text(length);
    if (FindPackagesByPackageFamily(family.c_str(), PACKAGE_FILTER_HEAD, &count, names.data(),
                                    &length, text.data(), nullptr) != ERROR_SUCCESS ||
        count == 0)
    {
        return 0;
    }
    wchar_t folder[MAX_PATH] = {};
    UINT32 folder_length = MAX_PATH;
    std::wstring entry_point;
    return GetPackagePathByFullName(names[0], &folder_length, folder) == ERROR_SUCCESS &&
           reach_app_manifest_value(std::wstring(folder) + L"\\AppxManifest.xml", app_user_model_id,
                                    L"EntryPoint", &entry_point) &&
           _wcsicmp(entry_point.c_str(), L"Windows.FullTrustApplication") != 0 &&
           _wcsicmp(entry_point.c_str(), L"Windows.PartialTrustApplication") != 0;
}
