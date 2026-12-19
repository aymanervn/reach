#ifndef REACH_WINDOW_ACTIONS_H
#define REACH_WINDOW_ACTIONS_H

#include "reach/support/layout.h"
#include "reach/support/util.h"

#include <windows.h>

reach_result reach_window_management_activate(HWND hwnd);
reach_result reach_window_management_activate_covered(HWND hwnd);
reach_result reach_window_management_activate_exact(HWND hwnd);
reach_result reach_window_management_activate_system_prompt(HWND hwnd);
reach_result reach_window_management_close_system_prompt(HWND hwnd);
void reach_window_management_prepare_minimize(HWND hwnd);
reach_result reach_window_management_minimize(HWND hwnd);
reach_result reach_window_management_leave_game_to_desktop(HWND game);
reach_result reach_window_management_lower_below(HWND reference_window, const HWND *windows,
                                                 size_t count);
reach_result reach_window_management_raise_batch(const HWND *windows, size_t count);
reach_result reach_window_management_snap(HWND hwnd, reach_split_mode mode);
reach_result reach_window_management_move(HWND hwnd, int32_t x, int32_t y);
reach_result reach_window_management_close(HWND hwnd);

void reach_window_management_note_window_event(HWND hwnd);
void reach_window_management_set_event_thread(DWORD thread_id);

#endif
