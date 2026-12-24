#ifndef REACH_ADAPTERS_WINDOWS_WATCHDOG_RETIREMENT_H
#define REACH_ADAPTERS_WINDOWS_WATCHDOG_RETIREMENT_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_watchdog_task_present(void);

    reach_result reach_windows_delete_watchdog_task_elevated(void);

    void reach_windows_start_install_cleanup(void);

    typedef enum reach_elevate_outcome
    {
        REACH_ELEVATE_RAN = 0,
        REACH_ELEVATE_DECLINED = 1,
        REACH_ELEVATE_START_FAILED = 2
    } reach_elevate_outcome;

    reach_elevate_outcome reach_windows_run_reach_elevate(const wchar_t *install_dir,
                                                          const wchar_t *arguments,
                                                          uint32_t *exit_code);

#ifdef __cplusplus
}
#endif

#endif
