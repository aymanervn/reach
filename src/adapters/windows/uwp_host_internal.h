#ifndef REACH_UWP_HOST_INTERNAL_H
#define REACH_UWP_HOST_INTERNAL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_uwp_host_gave_up_any_thread(void);
    void reach_windows_uwp_host_set_gave_up_any_thread(int32_t gave_up);

#ifdef __cplusplus
}
#endif

#endif
