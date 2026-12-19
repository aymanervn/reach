#ifndef REACH_WINDOW_ACTIONS_H
#define REACH_WINDOW_ACTIONS_H

#include "reach/support/layout.h"
#include "reach/support/util.h"

#include <windows.h>

int32_t reach_window_management_is_fullscreen(HWND hwnd);
int32_t reach_window_management_is_fullscreen_game(HWND hwnd);
reach_result reach_window_management_activate(HWND hwnd);
reach_result reach_window_management_activate_exact(HWND hwnd);
reach_result reach_window_management_activate_system_prompt(HWND hwnd);
reach_result reach_window_management_close_system_prompt(HWND hwnd);
void reach_window_management_prepare_minimize(HWND hwnd);
reach_result reach_window_management_minimize(HWND hwnd);
reach_result reach_window_management_restack(HWND lower_reference, const HWND *lower_windows,
                                             size_t lower_count, const HWND *raise_windows,
                                             size_t raise_count, uint32_t flags);
reach_result reach_window_management_snap(HWND hwnd, reach_split_mode mode);
reach_result reach_window_management_move(HWND hwnd, int32_t x, int32_t y);
reach_result reach_window_management_close(HWND hwnd);

void reach_window_management_note_window_event(HWND hwnd);
void reach_window_management_set_event_thread(DWORD thread_id);

#endif
