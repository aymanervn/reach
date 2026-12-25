#ifndef REACH_ADAPTERS_WINDOWS_MOUSE_HOOK_THREAD_WIN32_H
#define REACH_ADAPTERS_WINDOWS_MOUSE_HOOK_THREAD_WIN32_H

#include "reach/support/util.h"

#include <windows.h>

typedef struct reach_mouse_hook reach_mouse_hook;

reach_result reach_windows_install_mouse_hook(HOOKPROC proc, reach_mouse_hook **out_hook);

void reach_windows_remove_mouse_hook(reach_mouse_hook *hook);

#endif
