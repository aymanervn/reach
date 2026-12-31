#include "reach/adapters/windows/config_adapters.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <wchar.h>

reach_result reach_windows_default_config_path(uint16_t *path, uint32_t path_count)
{
    if (path == nullptr || path_count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    PWSTR local_app_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr,
                                    &local_app_data)) ||
        local_app_data == nullptr)
    {
        return REACH_ERROR;
    }

    wchar_t candidate[MAX_PATH] = {};
    int ok = wcscpy_s(candidate, MAX_PATH, local_app_data) == 0;
    CoTaskMemFree(local_app_data);
    if (!ok || !PathAppendW(candidate, L"Reach"))
    {
        return REACH_ERROR;
    }

    (void)CreateDirectoryW(candidate, nullptr);
    if (!PathAppendW(candidate, L"reach.ini"))
    {
        return REACH_ERROR;
    }

    if (wcslen(candidate) + 1 > path_count)
    {
        return REACH_ERROR;
    }

    return wcscpy_s(reinterpret_cast<wchar_t *>(path), path_count, candidate) == 0 ? REACH_OK
                                                                                   : REACH_ERROR;
}
