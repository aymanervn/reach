#include "uwp_host_internal.h"

#include <atomic>

static std::atomic<int32_t> g_uwp_host_gave_up{0};

int32_t reach_windows_uwp_host_gave_up_any_thread(void)
{
    return g_uwp_host_gave_up.load();
}

void reach_windows_uwp_host_set_gave_up_any_thread(int32_t gave_up)
{
    g_uwp_host_gave_up.store(gave_up);
}
