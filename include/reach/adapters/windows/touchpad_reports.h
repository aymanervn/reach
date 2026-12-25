#ifndef REACH_ADAPTERS_WINDOWS_TOUCHPAD_REPORTS_WIN32_H
#define REACH_ADAPTERS_WINDOWS_TOUCHPAD_REPORTS_WIN32_H

#include "reach/adapters/windows/touchpad_frame.h"

#include <stddef.h>
#include <stdint.h>

#include <windows.h>

typedef struct reach_touchpad_reports reach_touchpad_reports;

reach_touchpad_reports *reach_touchpad_reports_create(void);

void reach_touchpad_reports_destroy(reach_touchpad_reports *reports);

typedef void (*reach_touchpad_frame_callback)(const reach_touchpad_frame *frame, void *user);

size_t reach_touchpad_reports_feed(reach_touchpad_reports *reports, HRAWINPUT input,
                                   double time_seconds, reach_touchpad_frame_callback callback,
                                   void *user);

#endif
