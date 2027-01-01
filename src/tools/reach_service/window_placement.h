#ifndef REACH_WINDOW_PLACEMENT_H
#define REACH_WINDOW_PLACEMENT_H

#include "reach/protocol/reach_service_protocol.h"

#include <windows.h>
#include <vector>

struct reach_window_placement_callbacks
{
    int32_t (*tracked_any_thread)(HWND hwnd);
    void (*list_tracked_any_thread)(std::vector<HWND> &windows);
    HWND (*manipulated_any_thread)(void);
    void (*settled_any_thread)(void);
};

reach_result reach_window_placement_start(const reach_window_placement_callbacks *callbacks);
void reach_window_placement_stop(void);

int32_t reach_window_placement_note_event(HWND hwnd, DWORD event);
void reach_window_placement_keep_fronts(void);
void reach_window_placement_apply_pending(void);
reach_result reach_window_placement_place(const reach_service_window_placement *placements,
                                          uint32_t count, reach_service_placement_result *results);
void reach_window_placement_measure(HWND hwnd, reach_service_placement_result *result);

int32_t reach_window_placement_frame(HWND hwnd, RECT *out_frame);
int32_t reach_window_placement_refit_maximized(HWND hwnd, const RECT &frame);
int32_t reach_window_placement_in_spot(HWND hwnd);
int32_t reach_window_placement_needs_direct_call(HWND hwnd);
int32_t reach_window_placement_own_rect(HWND hwnd, RECT *out_rect);
void reach_window_placement_fit_own_to_monitor(HWND hwnd, RECT *own);
DPI_AWARENESS_CONTEXT reach_window_placement_enter_app_scale(HWND hwnd, RECT *rect);
void reach_window_placement_leave_app_scale(DPI_AWARENESS_CONTEXT own);
void reach_window_placement_unsnap(HWND hwnd, const RECT *target);
int32_t reach_window_placement_set_normal(HWND hwnd, WINDOWPLACEMENT *placement,
                                          const RECT *normal);
void reach_window_placement_clear(HWND hwnd);
void reach_window_placement_restore_own(HWND hwnd, const RECT *rect);
void reach_window_placement_note_dragged(HWND hwnd, const RECT *start, UINT dpi);

#endif
