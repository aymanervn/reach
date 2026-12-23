#ifndef REACH_USER_LAUNCH_WIN32_H
#define REACH_USER_LAUNCH_WIN32_H

#include "reach/ports/app_launcher.h"

#include <windows.h>
#include <shobjidl_core.h>

struct reach_windows_user_launch
{
    const wchar_t *path;
    const wchar_t *arguments;
    const wchar_t *directory;
    const wchar_t *app_user_model_id;
    int32_t packaged;
    int32_t run_as_admin;
    int32_t show_errors;
    int32_t foreground_granted;
};

reach_result reach_windows_launch_for_user(const reach_windows_user_launch *launch,
                                           reach_app_launch_failure *out_failure);
reach_result reach_windows_open_with_handler_for_user(IAssocHandler *handler, const wchar_t *path,
                                                      reach_app_launch_failure *out_failure);
reach_result reach_windows_start_helper_in_job(const wchar_t *path, HANDLE input, HANDLE output,
                                               HANDLE job, HANDLE *out_process);

#endif
