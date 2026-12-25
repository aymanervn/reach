#ifndef REACH_WINDOW_FOCUS_WIN32_H
#define REACH_WINDOW_FOCUS_WIN32_H

#include <windows.h>

#include <stdint.h>

enum reach_window_focus_flags
{
    REACH_WINDOW_FOCUS_RAISE = 1u,
    REACH_WINDOW_FOCUS_KEYBOARD = 2u,
};

DWORD reach_window_input_thread(HWND hwnd);

int32_t reach_window_take_foreground_any_thread(HWND target, uint32_t flags);

#endif
