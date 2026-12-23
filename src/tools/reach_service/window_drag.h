#ifndef REACH_WINDOW_DRAG_H
#define REACH_WINDOW_DRAG_H

#include "reach/protocol/reach_service_protocol.h"

#include <windows.h>

struct reach_window_drag_callbacks
{
    int32_t (*relevant)(HWND hwnd);
    void (*publish)(const reach_service_window_manipulation *manipulation);
    void (*finish)(const reach_service_window_manipulation *manipulation);
    void (*abandon)(void);
};

void reach_window_drag_attach(const reach_window_drag_callbacks *callbacks);
void reach_window_drag_detach(void);

int32_t reach_window_drag_handle_event(HWND hwnd, DWORD event);
void reach_window_drag_sync_foreground(void);
int32_t reach_window_drag_handle_message(const MSG *message);

void reach_window_drag_escape_any_thread(void);

#endif
