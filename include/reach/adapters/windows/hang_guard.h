#ifndef REACH_ADAPTERS_WINDOWS_HANG_GUARD_H
#define REACH_ADAPTERS_WINDOWS_HANG_GUARD_H

#include "reach/support/hang_history.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef int32_t (*reach_hang_guard_allow_restart_on_worker)(reach_hang_history *history,
                                                                uint64_t now_ms);

    void reach_hang_guard_start(reach_hang_guard_allow_restart_on_worker allow_restart);
    void reach_hang_guard_busy(void);
    void reach_hang_guard_idle(void);
    void reach_hang_guard_stop(void);

#ifdef __cplusplus
}
#endif

#endif
