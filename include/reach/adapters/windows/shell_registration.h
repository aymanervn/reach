#ifndef REACH_ADAPTERS_WINDOWS_SHELL_REGISTRATION_H
#define REACH_ADAPTERS_WINDOWS_SHELL_REGISTRATION_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_shell_registration_status
    {
        uint16_t current_shell[260];
        uint16_t previous_shell[260];
        int32_t reach_is_shell;
    } reach_shell_registration_status;

    reach_result reach_windows_shell_install_current_user(const uint16_t *exe_path);
    reach_result reach_windows_shell_restore_current_user(void);
    reach_result reach_windows_snap_turn_off(void);
    reach_result reach_windows_window_animation_turn_off(void);
    reach_result reach_windows_touch_keyboard_turn_off(void);
    int32_t reach_windows_touch_keyboard_blocked(void);
    reach_result reach_windows_touch_keyboard_restore(void);
    reach_result
    reach_windows_shell_query_current_user(const uint16_t *exe_path,
                                           reach_shell_registration_status *out_status);
    int32_t reach_windows_shell_value_is_reach(const uint16_t *shell, const uint16_t *exe_path);
    reach_result reach_windows_shell_launch_explorer(void);
    reach_result reach_windows_shell_start_reset(void);
    reach_result reach_windows_shell_remove_service_elevated(void);
    int32_t reach_windows_other_shell_running(void);
    int32_t reach_windows_process_elevated(void);

#ifdef __cplusplus
}
#endif

#endif
