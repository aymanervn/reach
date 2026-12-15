#ifndef REACH_ADAPTERS_WINDOWS_HANG_GUARD_H
#define REACH_ADAPTERS_WINDOWS_HANG_GUARD_H

#ifdef __cplusplus
extern "C"
{
#endif

    void reach_hang_guard_start(void);
    void reach_hang_guard_busy(void);
    void reach_hang_guard_idle(void);
    void reach_hang_guard_stop(void);

#ifdef __cplusplus
}
#endif

#endif
