#include "user_launch_win32.h"
#include "reach/adapters/windows/app_adapters.h"
#include "reach/ports/file_browser.h"

#include <windows.h>

#include <cwchar>
#include <new>

struct reach_file_browser
{
};

static reach_result reach_file_browser_execute(const wchar_t *target,
                                               const wchar_t *arguments = nullptr)
{
    if (target == nullptr || target[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_windows_user_launch launch = {};
    launch.path = target;
    launch.arguments = arguments;
    launch.show_errors = 1;
    return reach_windows_launch_for_user(&launch, nullptr);
}

static reach_result reach_file_browser_open_default(reach_file_browser *service)
{
    REACH_ASSERT(service != nullptr);
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    return reach_file_browser_execute(L"shell:MyComputerFolder");
}

static reach_result reach_file_browser_open_path(reach_file_browser *service, const uint16_t *path)
{
    REACH_ASSERT(service != nullptr);
    REACH_ASSERT(path != nullptr);
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    return reach_file_browser_execute(reinterpret_cast<const wchar_t *>(path));
}

static reach_result reach_file_browser_reveal_path(reach_file_browser *service,
                                                   const uint16_t *path)
{
    REACH_ASSERT(service != nullptr);
    REACH_ASSERT(path != nullptr);
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    wchar_t arguments[MAX_PATH + 16] = {};
    if (swprintf_s(arguments, L"/select,\"%ls\"", reinterpret_cast<const wchar_t *>(path)) < 0)
    {
        return REACH_ERROR;
    }

    return reach_file_browser_execute(L"explorer.exe", arguments);
}

static reach_result reach_file_browser_open_shell_location(reach_file_browser *service,
                                                           const uint16_t *shell_location)
{
    REACH_ASSERT(service != nullptr);
    REACH_ASSERT(shell_location != nullptr);
    if (service == nullptr || shell_location == nullptr || shell_location[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    return reach_file_browser_execute(reinterpret_cast<const wchar_t *>(shell_location));
}

static reach_result reach_file_browser_open_recycle_bin(reach_file_browser *service)
{
    return reach_file_browser_open_shell_location(
        service, reinterpret_cast<const uint16_t *>(L"shell:RecycleBinFolder"));
}

static int32_t reach_file_browser_path_exists(reach_file_browser *service, const uint16_t *path)
{
    if (service == nullptr || path == nullptr || path[0] == 0)
    {
        return 0;
    }

    DWORD attributes = GetFileAttributesW(reinterpret_cast<const wchar_t *>(path));
    return attributes != INVALID_FILE_ATTRIBUTES;
}

static void reach_file_browser_destroy(reach_file_browser *service)
{
    delete service;
}

reach_result reach_windows_create_file_browser(reach_file_browser_port *out_port)
{
    REACH_ASSERT(out_port != nullptr);
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_file_browser *service = new (std::nothrow) reach_file_browser();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->browser = service;
    out_port->ops.open_default = reach_file_browser_open_default;
    out_port->ops.open_path = reach_file_browser_open_path;
    out_port->ops.reveal_path = reach_file_browser_reveal_path;
    out_port->ops.open_shell_location = reach_file_browser_open_shell_location;
    out_port->ops.open_recycle_bin = reach_file_browser_open_recycle_bin;
    out_port->ops.path_exists = reach_file_browser_path_exists;
    out_port->ops.destroy = reach_file_browser_destroy;
    return REACH_OK;
}
