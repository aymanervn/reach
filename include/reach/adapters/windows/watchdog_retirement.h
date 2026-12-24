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

#ifdef __cplusplus
}
#endif

#endif
