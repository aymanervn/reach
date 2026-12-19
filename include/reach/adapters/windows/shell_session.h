#ifndef REACH_ADAPTERS_WINDOWS_SHELL_SESSION_H
#define REACH_ADAPTERS_WINDOWS_SHELL_SESSION_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_shell_session_record_start(void);

    void reach_windows_shell_session_start_health_timer(void);

    reach_result reach_windows_shell_session_claim(void);

    reach_result reach_windows_shell_session_register_any_thread(void *hwnd);

    void reach_windows_shell_session_fall_back(void);

    [[noreturn]] void reach_windows_shell_session_end_for_restart(void);

    void reach_windows_shell_session_leave_to_explorer(void);

    void reach_windows_shell_session_watch_exit_request(void);

#ifdef __cplusplus
}
#endif

#endif
