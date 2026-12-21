#ifndef REACH_OPEN_WITH_DIALOG_WIN32_H
#define REACH_OPEN_WITH_DIALOG_WIN32_H

#include <windows.h>

#include <stdint.h>

int32_t reach_open_with_dialog_class_matches(const wchar_t *class_name);
int32_t reach_open_with_dialog_identity_matches(const wchar_t *class_name,
                                                const wchar_t *process_path);

int32_t reach_open_with_dialog_placement(const RECT *window, const RECT *visible_area,
                                         const RECT *target_area, RECT *out_window);

#endif
