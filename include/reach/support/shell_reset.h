#ifndef REACH_SHELL_RESET_H
#define REACH_SHELL_RESET_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_shell_reset_blocker
    {
        REACH_SHELL_RESET_BLOCKER_NONE = 0,
        REACH_SHELL_RESET_BLOCKER_ELEVATED = 1,
        REACH_SHELL_RESET_BLOCKER_UPDATE = 2,
        REACH_SHELL_RESET_BLOCKER_FILE_COPY = 3,
    } reach_shell_reset_blocker;

    typedef enum reach_shell_reset_outcome
    {
        REACH_SHELL_RESET_DONE = 0,
        REACH_SHELL_RESET_REFUSED = 1,
        REACH_SHELL_RESET_SHELL_NOT_SAVED = 2,
        REACH_SHELL_RESET_NEEDS_SIGN_OUT = 3,
        REACH_SHELL_RESET_NO_TASKBAR = 4,
        REACH_SHELL_RESET_EXPLORER_STILL_OPEN = 5,
    } reach_shell_reset_outcome;

    typedef struct reach_shell_reset_ops
    {
        reach_shell_reset_blocker (*find_blocker)(void *context);
        reach_result (*save_explorer_shell)(void *context);
        reach_result (*remove_context_menus)(void *context);
        int32_t (*explorer_is_shell)(void *context);
        reach_result (*close_explorer)(void *context);
        reach_result (*stop_reach)(void *context);
        reach_result (*bring_up_taskbar)(void *context);
        reach_result (*clean_up_as_admin)(void *context);
        int32_t (*service_task_exists)(void *context);
        int32_t (*touch_keyboard_blocked)(void *context);
    } reach_shell_reset_ops;

    typedef struct reach_shell_reset_result
    {
        reach_shell_reset_outcome outcome;
        reach_shell_reset_blocker blocker;
        int32_t context_menus_left;
        int32_t service_task_left;
        int32_t touch_keyboard_left;
    } reach_shell_reset_result;

    reach_shell_reset_result reach_shell_reset_run(const reach_shell_reset_ops *ops, void *context);

#ifdef __cplusplus
}
#endif

#endif
