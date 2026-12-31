#include "reach/adapters/windows/deploy.h"

#include "deploy_internal.h"

#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/reach_service_task.h"
#include "reach/adapters/windows/shell_registration.h"
#include "reach/support/util.h"

#include <shlobj.h>
#include <shlwapi.h>
#include <windows.h>

#include <string>

static const wchar_t REACH_DEPLOY_APP_DIR_NAME[] = L"app";
static const wchar_t REACH_DEPLOY_APP_OLD_DIR_NAME[] = L"app.old";
static const wchar_t REACH_DEPLOY_RETRIEVER_DIR_NAME[] = L"retriever";
static const wchar_t REACH_DEPLOY_RETRIEVER_OLD_DIR_NAME[] = L"retriever.old";
static const wchar_t REACH_DEPLOY_RETRIEVER_EXE_NAME[] = L"retriever.exe";
static const wchar_t REACH_DEPLOY_UNINSTALLER_EXE_NAME[] = L"uninstallReach.exe";
static const wchar_t REACH_DEPLOY_IDENTITY_DIR_NAME[] = L"identity";
static const wchar_t REACH_DEPLOY_STAGING_DIR_NAME[] = L"staging";
static const wchar_t REACH_DEPLOY_UPDATE_ZIP_NAME[] = L"update.zip";
static const wchar_t REACH_DEPLOY_PAYLOAD_DIR_NAME[] = L"payload";
static const wchar_t REACH_DEPLOY_SERVICE_EXE_NAME[] = L"reachService.exe";
static const DWORD REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS = 3000;

static void reach_deploy_lifecycle_progress(reach_deploy_progress_fn progress, void *user,
                                            int32_t percent, const wchar_t *status)
{
    if (progress != nullptr)
    {
        progress(percent, status, user);
    }
}

static std::wstring reach_deploy_lifecycle_join(const std::wstring &left, const wchar_t *right)
{
    wchar_t joined[2048] = {};
    reach_deploy_join(joined, ARRAYSIZE(joined), left.c_str(), right);
    return std::wstring(joined);
}

static int32_t reach_deploy_lifecycle_file_usable(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static int32_t reach_deploy_lifecycle_create_root(const wchar_t *root_dir)
{
    return SHCreateDirectoryExW(nullptr, root_dir, nullptr) == ERROR_SUCCESS ||
           GetLastError() == ERROR_ALREADY_EXISTS;
}

reach_deploy_swap_status
reach_deploy_apply_machine_install(const wchar_t *root_dir, const wchar_t *payload_dir,
                                   int32_t enable_retriever, int32_t migrate_standalone,
                                   const wchar_t *user_sid, const wchar_t *version,
                                   reach_deploy_progress_fn progress, void *progress_user)
{
    if (root_dir == nullptr || root_dir[0] == 0 || payload_dir == nullptr || payload_dir[0] == 0)
    {
        return REACH_DEPLOY_SWAP_FAILED;
    }

    std::wstring root(root_dir);
    std::wstring payload(payload_dir);

    reach_deploy_lifecycle_progress(progress, progress_user, 10, L"Closing Reach...");
    (void)reach_deploy_stop_all_reach(0, REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS);

    reach_deploy_lifecycle_progress(progress, progress_user, 20, L"Preparing install folder...");
    if (!reach_deploy_lifecycle_create_root(root.c_str()))
    {
        reach_log_error("install failed reason=root_create");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    reach_deploy_lifecycle_progress(progress, progress_user, 35, L"Installing Reach files...");
    reach_deploy_swap_status swap = reach_deploy_swap_app_directory(
        root.c_str(), reach_deploy_lifecycle_join(payload, REACH_DEPLOY_APP_DIR_NAME).c_str());
    if (swap != REACH_DEPLOY_SWAP_OK)
    {
        return swap;
    }

    std::wstring uninstaller_source =
        reach_deploy_lifecycle_join(payload, REACH_DEPLOY_UNINSTALLER_EXE_NAME);
    std::wstring uninstaller_target =
        reach_deploy_lifecycle_join(root, REACH_DEPLOY_UNINSTALLER_EXE_NAME);
    if (!CopyFileW(uninstaller_source.c_str(), uninstaller_target.c_str(), FALSE))
    {
        reach_log_error("install failed reason=uninstaller_copy");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    if (migrate_standalone != 0)
    {
        reach_deploy_lifecycle_progress(progress, progress_user, 50,
                                        L"Retiring standalone file search...");
        reach_deploy_retriever_remove_standalone_task();
    }

    std::wstring retriever_source = reach_deploy_lifecycle_join(
        reach_deploy_lifecycle_join(payload, REACH_DEPLOY_RETRIEVER_DIR_NAME),
        REACH_DEPLOY_RETRIEVER_EXE_NAME);
    if (reach_deploy_lifecycle_file_usable(retriever_source.c_str()))
    {
        reach_deploy_lifecycle_progress(progress, progress_user, 60, L"Updating file search...");
        int32_t changed = 0;
        if (reach_deploy_swap_retriever_if_changed(root.c_str(), retriever_source.c_str(),
                                                   enable_retriever, user_sid,
                                                   &changed) != REACH_DEPLOY_SWAP_OK)
        {
            return REACH_DEPLOY_SWAP_FAILED;
        }
    }

    reach_deploy_lifecycle_progress(progress, progress_user, 75, L"Registering Reach service...");
    std::wstring app_dir = reach_deploy_lifecycle_join(root, REACH_DEPLOY_APP_DIR_NAME);
    std::wstring service_exe = reach_deploy_lifecycle_join(app_dir, REACH_DEPLOY_SERVICE_EXE_NAME);
    if (reach_service_task_register(service_exe.c_str(), user_sid) != REACH_OK)
    {
        reach_log_error("install failed reason=service_register");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    reach_deploy_lifecycle_progress(progress, progress_user, 90, L"Finishing setup...");
    (void)reach_windows_touch_keyboard_turn_off();
    (void)reach_windows_identity_provision_machine(app_dir.c_str());
    (void)reach_windows_identity_cleanup(app_dir.c_str());
    (void)reach_deploy_register_uninstall(root.c_str(), version);

    return REACH_DEPLOY_SWAP_OK;
}

static void reach_deploy_lifecycle_queue_or_delete(const wchar_t *path)
{
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
    {
        return;
    }
    if (!MoveFileExW(path, nullptr, MOVEFILE_DELAY_UNTIL_REBOOT))
    {
        reach_deploy_remove_tree(path);
    }
}

static void reach_deploy_lifecycle_remove_child(const std::wstring &parent, const wchar_t *name)
{
    std::wstring child = reach_deploy_lifecycle_join(parent, name);
    DWORD attributes = GetFileAttributesW(child.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return;
    }
    if (attributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        reach_deploy_remove_tree(child.c_str());
    }
    else
    {
        DeleteFileW(child.c_str());
    }
}

reach_result reach_deploy_apply_machine_uninstall(const wchar_t *root_dir, const wchar_t *self_exe,
                                                  reach_deploy_progress_fn progress,
                                                  void *progress_user)
{
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring root(root_dir);
    std::wstring staging = reach_deploy_lifecycle_join(root, REACH_DEPLOY_STAGING_DIR_NAME);
    std::wstring app_dir = reach_deploy_lifecycle_join(root, REACH_DEPLOY_APP_DIR_NAME);
    int32_t self_in_staging = self_exe != nullptr && self_exe[0] != 0 &&
                              reach_deploy_path_starts_with(self_exe, staging.c_str()) != 0;

    reach_deploy_lifecycle_progress(progress, progress_user, 15, L"Closing Reach...");
    (void)reach_deploy_stop_all_reach(0, REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS);

    reach_deploy_lifecycle_progress(progress, progress_user, 40, L"Removing Reach services...");
    (void)reach_service_task_unregister();
    (void)reach_deploy_retriever_remove_if_owned(root.c_str());
    (void)reach_deploy_unregister_uninstall();
    (void)reach_windows_identity_remove(app_dir.c_str());

    reach_deploy_lifecycle_progress(progress, progress_user, 75, L"Removing Reach files...");
    reach_deploy_lifecycle_remove_child(root, REACH_DEPLOY_APP_DIR_NAME);
    reach_deploy_lifecycle_remove_child(root, REACH_DEPLOY_APP_OLD_DIR_NAME);
    reach_deploy_lifecycle_remove_child(root, REACH_DEPLOY_RETRIEVER_DIR_NAME);
    reach_deploy_lifecycle_remove_child(root, REACH_DEPLOY_RETRIEVER_OLD_DIR_NAME);
    reach_deploy_lifecycle_remove_child(root, REACH_DEPLOY_IDENTITY_DIR_NAME);
    if (self_in_staging)
    {
        (void)reach_deploy_cleanup_staging(root.c_str(), self_exe);
    }
    else
    {
        reach_deploy_remove_tree(staging.c_str());
    }

    std::wstring uninstaller = reach_deploy_lifecycle_join(root, REACH_DEPLOY_UNINSTALLER_EXE_NAME);
    if (self_exe != nullptr && self_exe[0] != 0 && lstrcmpiW(self_exe, uninstaller.c_str()) == 0)
    {
        reach_deploy_lifecycle_queue_or_delete(uninstaller.c_str());
    }
    else if (GetFileAttributesW(uninstaller.c_str()) != INVALID_FILE_ATTRIBUTES &&
             !DeleteFileW(uninstaller.c_str()))
    {
        reach_deploy_lifecycle_queue_or_delete(uninstaller.c_str());
    }

    if (GetFileAttributesW(root.c_str()) != INVALID_FILE_ATTRIBUTES &&
        !RemoveDirectoryW(root.c_str()))
    {
        reach_deploy_lifecycle_queue_or_delete(root.c_str());
    }

    reach_deploy_lifecycle_progress(progress, progress_user, 100, L"Done.");
    return REACH_OK;
}

static reach_result reach_deploy_finish_remove_key(HKEY root, const wchar_t *key)
{
    LONG status = RegDeleteTreeW(root, key);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND ? REACH_OK : REACH_ERROR;
}

static void reach_deploy_finish_remove_context_menus(void)
{
    (void)reach_deploy_finish_remove_key(HKEY_CURRENT_USER,
                                         L"Software\\Classes\\exefile\\shell\\ReachPin");
    (void)reach_deploy_finish_remove_key(HKEY_CURRENT_USER,
                                         L"Software\\Classes\\lnkfile\\shell\\ReachPin");
    (void)reach_deploy_finish_remove_key(
        HKEY_CURRENT_USER,
        L"Software\\Classes\\SystemFileAssociations\\image\\shell\\ReachWallpaperMonitor");

    static const wchar_t *const extensions[] = {L".jpg", L".jpeg", L".png", L".bmp", L".webp"};
    for (const wchar_t *extension : extensions)
    {
        wchar_t key[512] = {};
        swprintf_s(key, L"Software\\Classes\\%ls\\shell\\ReachWallpaperMonitor", extension);
        (void)reach_deploy_finish_remove_key(HKEY_CURRENT_USER, key);
    }
}

static void reach_deploy_finish_start_shell(int32_t is_elevated)
{
    wchar_t system_dir[MAX_PATH] = {};
    UINT system_length = GetSystemDirectoryW(system_dir, MAX_PATH);
    if (system_length == 0 || system_length >= MAX_PATH)
    {
        (void)reach_windows_shell_launch_explorer();
        return;
    }

    std::wstring shell_exe = std::wstring(system_dir) + L"\\userinit.exe";
    std::wstring shell_dir = system_dir;
    if (GetFileAttributesW(shell_exe.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        wchar_t windows_dir[MAX_PATH] = {};
        UINT windows_length = GetWindowsDirectoryW(windows_dir, MAX_PATH);
        if (windows_length > 0 && windows_length < MAX_PATH)
        {
            shell_exe = std::wstring(windows_dir) + L"\\explorer.exe";
            shell_dir = windows_dir;
        }
    }

    if (is_elevated != 0)
    {
        if (reach_deploy_launch_as_linked_user(shell_exe.c_str(), nullptr, shell_dir.c_str(), 0,
                                               nullptr) == REACH_OK)
        {
            return;
        }
    }

    if (reach_deploy_run_process(shell_exe.c_str(), nullptr, shell_dir.c_str(), 0, 0, nullptr) ==
        REACH_OK)
    {
        return;
    }

    (void)reach_windows_shell_launch_explorer();
}

static void reach_deploy_finish_remove_user_data(void)
{
    PWSTR local_app_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr,
                                    &local_app_data)) ||
        local_app_data == nullptr)
    {
        return;
    }

    std::wstring user_dir = std::wstring(local_app_data) + L"\\Reach";
    CoTaskMemFree(local_app_data);
    reach_deploy_remove_tree(user_dir.c_str());
}

reach_result reach_deploy_finish_user_uninstall(const wchar_t *root_dir, int32_t is_elevated)
{
    (void)reach_windows_shell_restore_current_user();

    reach_deploy_finish_remove_context_menus();

    if (root_dir != nullptr && root_dir[0] != 0)
    {
        std::wstring app_dir = reach_deploy_lifecycle_join(root_dir, REACH_DEPLOY_APP_DIR_NAME);
        (void)reach_windows_identity_remove(app_dir.c_str());
    }

    reach_deploy_finish_remove_user_data();
    reach_deploy_finish_start_shell(is_elevated);
    return REACH_OK;
}

reach_result reach_deploy_apply_machine_rollback(const wchar_t *root_dir)
{
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring root(root_dir);
    (void)reach_deploy_stop_all_reach(0, REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS);

    if (reach_deploy_rollback_app(root.c_str()) != REACH_DEPLOY_SWAP_OK)
    {
        return REACH_ERROR;
    }

    std::wstring app_dir = reach_deploy_lifecycle_join(root, REACH_DEPLOY_APP_DIR_NAME);
    wchar_t user_sid[128] = {};
    const wchar_t *sid_arg =
        reach_deploy_linked_user_sid(user_sid, ARRAYSIZE(user_sid)) != 0 ? user_sid : nullptr;

    std::wstring service_exe = reach_deploy_lifecycle_join(app_dir, REACH_DEPLOY_SERVICE_EXE_NAME);
    if (reach_service_task_register(service_exe.c_str(), sid_arg) != REACH_OK)
    {
        reach_log_error("rollback failed reason=service_register");
        return REACH_ERROR;
    }

    (void)reach_windows_identity_provision_machine(app_dir.c_str());

    std::wstring reachctl = reach_deploy_lifecycle_join(app_dir, L"reachctl.exe");
    DWORD exit_code = 1;
    if (reach_deploy_launch_as_linked_user(reachctl.c_str(), L"--finish-user-install",
                                           app_dir.c_str(), 1, &exit_code) != REACH_OK)
    {
        return REACH_ERROR;
    }

    return exit_code == 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_deploy_cleanup_staging(const wchar_t *root_dir, const wchar_t *self_exe)
{
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring root(root_dir);
    std::wstring staging = reach_deploy_lifecycle_join(root, REACH_DEPLOY_STAGING_DIR_NAME);
    std::wstring update_zip = reach_deploy_lifecycle_join(staging, REACH_DEPLOY_UPDATE_ZIP_NAME);
    (void)DeleteFileW(update_zip.c_str());

    int32_t self_in_staging = self_exe != nullptr && self_exe[0] != 0 &&
                              reach_deploy_path_starts_with(self_exe, staging.c_str()) != 0;
    if (!self_in_staging)
    {
        reach_deploy_remove_tree(staging.c_str());
        return REACH_OK;
    }

    std::wstring payload = reach_deploy_lifecycle_join(staging, REACH_DEPLOY_PAYLOAD_DIR_NAME);

    std::wstring pattern = staging;
    pattern += L"\\*";
    WIN32_FIND_DATAW entry = {};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &entry);
    if (handle != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (lstrcmpW(entry.cFileName, L".") == 0 || lstrcmpW(entry.cFileName, L"..") == 0)
            {
                continue;
            }
            std::wstring child = reach_deploy_lifecycle_join(staging, entry.cFileName);
            if (lstrcmpiW(child.c_str(), payload.c_str()) == 0)
            {
                continue;
            }
            reach_deploy_lifecycle_remove_child(staging, entry.cFileName);
        } while (FindNextFileW(handle, &entry));
        FindClose(handle);
    }

    reach_deploy_lifecycle_queue_or_delete(self_exe);
    reach_deploy_lifecycle_queue_or_delete(payload.c_str());
    reach_deploy_lifecycle_queue_or_delete(staging.c_str());
    return REACH_OK;
}