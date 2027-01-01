#ifndef REACH_SLEEP_RESTORE_H
#define REACH_SLEEP_RESTORE_H

#include "reach/support/util.h"

#include <windows.h>

#include <vector>

struct reach_sleep_restore_callbacks
{
    void (*list_tracked_any_thread)(std::vector<HWND> &windows);
    HWND (*manipulated_any_thread)(void);
};

reach_result reach_sleep_restore_start(const reach_sleep_restore_callbacks *callbacks);
void reach_sleep_restore_stop(void);
void reach_sleep_restore_forget(HWND hwnd);

#endif