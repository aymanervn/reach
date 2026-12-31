#ifndef REACH_ADAPTERS_WINDOWS_DEPLOY_H
#define REACH_ADAPTERS_WINDOWS_DEPLOY_H

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SHUTDOWN_STOP_EVENT_NAME L"Local\\ReachShutdownStop"
#define REACH_SHUTDOWN_RESTART_EVENT_NAME L"Local\\ReachShutdownRestart"

    typedef enum reach_deploy_swap_status
    {
        REACH_DEPLOY_SWAP_OK = 0,
        REACH_DEPLOY_SWAP_LOCKED = 1,
        REACH_DEPLOY_SWAP_NO_SPACE = 2,
        REACH_DEPLOY_SWAP_FAILED = 3
    } reach_deploy_swap_status;

    typedef void (*reach_deploy_progress_fn)(int32_t percent, const wchar_t *status, void *user);

    reach_result reach_deploy_signal_reach_shutdown(int32_t restart, uint32_t timeout_ms);

    reach_result reach_deploy_stop_all_reach(int32_t restart, uint32_t timeout_ms);

    int32_t reach_deploy_locate_elevate_exe(wchar_t *out_path, size_t capacity);

    int32_t reach_deploy_locate_uninstaller_exe(wchar_t *out_path, size_t capacity);

    reach_result reach_deploy_run_process(const wchar_t *exe_path, const wchar_t *args,
                                          const wchar_t *working_dir, int32_t hidden, int32_t wait,
                                          DWORD *out_exit_code);

    reach_result reach_deploy_launch_as_linked_user(const wchar_t *exe_path, const wchar_t *args,
                                                    const wchar_t *working_dir, int32_t wait,
                                                    DWORD *out_exit_code);

    int32_t reach_deploy_linked_user_sid(wchar_t *out_sid, size_t capacity);

    int32_t reach_deploy_current_user_sid(wchar_t *out_sid, size_t capacity);

    reach_result reach_deploy_default_root(wchar_t *out_root, size_t capacity);

    reach_result reach_deploy_create_admin_staging(const wchar_t *root_dir, wchar_t *out_staging,
                                                   size_t capacity);

    reach_result reach_deploy_extract_zip_safe(const wchar_t *zip_path, const wchar_t *dest_dir);

    reach_result reach_deploy_stage_update_from_zip(const wchar_t *root_dir,
                                                    const wchar_t *temp_zip,
                                                    wchar_t *out_installer_exe, size_t capacity);

    reach_result reach_deploy_extract_embedded_payload(HMODULE module, uint16_t resource_id,
                                                       const wchar_t *dest_dir);

    reach_deploy_swap_status reach_deploy_swap_app_directory(const wchar_t *root_dir,
                                                             const wchar_t *source_app_dir);

    reach_deploy_swap_status reach_deploy_swap_retriever_if_changed(
        const wchar_t *root_dir, const wchar_t *source_retriever_exe, int32_t enable_service,
        const wchar_t *user_sid, int32_t *out_changed);

    reach_deploy_swap_status reach_deploy_rollback_app(const wchar_t *root_dir);

    void reach_deploy_remove_tree(const wchar_t *path);

    reach_result reach_deploy_retriever_install(const wchar_t *retriever_exe, int32_t auto_start,
                                                const wchar_t *user_sid);

    reach_result reach_deploy_retriever_start(void);

    reach_result reach_deploy_retriever_stop(uint32_t timeout_ms);

    reach_result reach_deploy_retriever_query_state(int32_t *out_installed, int32_t *out_running,
                                                    int32_t *out_auto_start,
                                                    int32_t *out_owned_by_root,
                                                    const wchar_t *root_dir);

    reach_result reach_deploy_retriever_remove_if_owned(const wchar_t *root_dir);

    int32_t reach_deploy_retriever_ping(char *out_version, size_t capacity);

    void reach_deploy_retriever_detect_standalone(const wchar_t *root_dir, int32_t *out_has_task,
                                                  int32_t *out_external_pipe);

    void reach_deploy_retriever_remove_standalone_task(void);

    reach_result reach_deploy_register_uninstall(const wchar_t *root_dir, const wchar_t *version);

    reach_result reach_deploy_unregister_uninstall(void);

    int32_t reach_deploy_query_installed(wchar_t *out_root, size_t root_capacity,
                                         wchar_t *out_version, size_t version_capacity);

    reach_deploy_swap_status
    reach_deploy_apply_machine_install(const wchar_t *root_dir, const wchar_t *payload_dir,
                                       int32_t enable_retriever, int32_t migrate_standalone,
                                       const wchar_t *user_sid, const wchar_t *version,
                                       reach_deploy_progress_fn progress, void *progress_user);

    reach_result reach_deploy_apply_machine_uninstall(const wchar_t *root_dir,
                                                      const wchar_t *self_exe,
                                                      reach_deploy_progress_fn progress,
                                                      void *progress_user);

    reach_result reach_deploy_apply_machine_rollback(const wchar_t *root_dir);

    reach_result reach_deploy_finish_user_uninstall(const wchar_t *root_dir, int32_t is_elevated);

    reach_result reach_deploy_cleanup_staging(const wchar_t *root_dir, const wchar_t *self_exe);

#ifdef __cplusplus
}
#endif

#endif