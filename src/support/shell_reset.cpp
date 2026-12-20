#include "reach/support/shell_reset.h"

reach_shell_reset_result reach_shell_reset_run(const reach_shell_reset_ops *ops, void *context)
{
    reach_shell_reset_result result = {};

    result.blocker = ops->find_blocker(context);
    if (result.blocker != REACH_SHELL_RESET_BLOCKER_NONE)
    {
        result.outcome = REACH_SHELL_RESET_REFUSED;
        return result;
    }
    if (ops->save_explorer_shell(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_SHELL_NOT_SAVED;
        return result;
    }

    result.context_menus_left = ops->remove_context_menus(context) != REACH_OK;
    if (ops->explorer_is_shell(context))
    {
        result.service_task_left = ops->remove_service_task(context) != REACH_OK;
        return result;
    }

    if (ops->close_explorer(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_EXPLORER_STILL_OPEN;
        result.service_task_left = ops->service_task_exists(context);
        return result;
    }
    if (ops->stop_reach(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_NEEDS_SIGN_OUT;
        result.service_task_left = ops->service_task_exists(context);
        return result;
    }
    if (ops->bring_up_taskbar(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_NO_TASKBAR;
        result.service_task_left = ops->service_task_exists(context);
        return result;
    }
    result.service_task_left = ops->remove_service_task(context) != REACH_OK;
    return result;
}
