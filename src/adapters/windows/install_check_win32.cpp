#include "reach/adapters/windows/install_check.h"
#include "reach/adapters/windows/shell_registration.h"
#include <windows.h>

static int32_t reach_install_file_exists(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

int32_t reach_windows_reach_is_installed(void)
{
    wchar_t reach_exe[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, reach_exe, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !reach_install_file_exists(reach_exe))
    {
        return 0;
    }

    reach_shell_registration_status shell_status = {};
    if (reach_windows_shell_query_current_user(reinterpret_cast<const uint16_t *>(reach_exe),
                                               &shell_status) != REACH_OK ||
        !shell_status.reach_is_shell)
    {
        return 0;
    }

    return 1;
}
