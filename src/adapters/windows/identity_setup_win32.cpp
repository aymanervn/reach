#include "reach/adapters/windows/identity_setup.h"

#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/watchdog_retirement.h"
#include "reach/support/util.h"

#include <windows.h>
#include <appmodel.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <cstdio>
#include <cwchar>

static const wchar_t *REACH_IDENTITY_ANSWERED_FILE = L"Reach\\identity_setup_answered";
static const wchar_t *REACH_IDENTITY_DECLINED_FILE = L"Reach\\identity_setup_declined";

static int32_t reach_identity_setup_marker_path(const wchar_t *file, wchar_t *path, size_t count)
{
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local)))
    {
        return 0;
    }
    int written = swprintf_s(path, count, L"%ls\\%ls", local, file);
    CoTaskMemFree(local);
    return written > 0;
}

static int32_t reach_identity_setup_marker_exists(const wchar_t *file)
{
    wchar_t marker[MAX_PATH] = {};
    return reach_identity_setup_marker_path(file, marker, MAX_PATH) &&
           GetFileAttributesW(marker) != INVALID_FILE_ATTRIBUTES;
}

static int32_t reach_identity_setup_answered_before(void)
{
    return reach_identity_setup_marker_exists(REACH_IDENTITY_ANSWERED_FILE) ||
           reach_identity_setup_marker_exists(REACH_IDENTITY_DECLINED_FILE);
}

static void reach_identity_setup_remember_answered(void)
{
    wchar_t marker[MAX_PATH] = {};
    if (!reach_identity_setup_marker_path(REACH_IDENTITY_ANSWERED_FILE, marker, MAX_PATH))
    {
        return;
    }
    HANDLE file = CreateFileW(marker, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        CloseHandle(file);
    }
}

static reach_result reach_identity_setup_register(const wchar_t *install_dir)
{
    reach_result result = reach_windows_identity_register(install_dir);
    UINT32 length = 0;
    if (result == REACH_OK &&
        GetCurrentPackageFullName(&length, nullptr) == APPMODEL_ERROR_NO_PACKAGE)
    {
        reach_log_info("identity: active from the next start");
    }
    return result;
}

static DWORD WINAPI reach_identity_setup_proc(void *)
{
    wchar_t install_dir[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, install_dir, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathRemoveFileSpecW(install_dir))
    {
        return 1;
    }

    if (reach_windows_identity_registered(install_dir))
    {
        return 0;
    }
    if (reach_windows_identity_signed(install_dir) &&
        reach_identity_setup_register(install_dir) == REACH_OK)
    {
        return 0;
    }
    if (reach_identity_setup_answered_before())
    {
        return 0;
    }

    MessageBoxW(nullptr,
                L"Reach can now show your notifications. Approve the next Windows prompt to turn "
                L"this on.",
                L"Reach", MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND);

    uint32_t exit_code = 1;
    reach_elevate_outcome outcome =
        reach_windows_run_reach_elevate(install_dir, L"identity-setup", &exit_code);
    if (outcome == REACH_ELEVATE_DECLINED)
    {
        reach_log_info("identity setup declined");
        reach_identity_setup_remember_answered();
        return 0;
    }
    if (outcome == REACH_ELEVATE_START_FAILED || exit_code != 0)
    {
        if (outcome == REACH_ELEVATE_RAN)
        {
            reach_identity_setup_remember_answered();
        }
        char line[96] = {};
        snprintf(line, sizeof(line), "identity setup failed code=%u",
                 outcome == REACH_ELEVATE_START_FAILED ? 0xFFFFFFFFu : exit_code);
        reach_log_error(line);
        return 1;
    }
    if (reach_identity_setup_register(install_dir) != REACH_OK)
    {
        reach_identity_setup_remember_answered();
        return 1;
    }
    return 0;
}

void reach_windows_start_identity_setup(void)
{
    HANDLE thread = CreateThread(nullptr, 0, reach_identity_setup_proc, nullptr, 0, nullptr);
    if (thread != nullptr)
    {
        CloseHandle(thread);
    }
}
