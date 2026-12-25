#include "reach/support/shell_reset.h"

static void find_leftovers(const reach_shell_reset_ops *ops, void *context,
                           reach_shell_reset_result *result)
{
    result->service_task_left = ops->service_task_exists(context);
    result->touch_keyboard_left = ops->touch_keyboard_blocked(context);
}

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
    int32_t explorer_is_shell = ops->explorer_is_shell(context);
    if (!explorer_is_shell && ops->close_explorer(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_EXPLORER_STILL_OPEN;
        find_leftovers(ops, context, &result);
        return result;
    }
    if (ops->stop_reach(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_NEEDS_SIGN_OUT;
        find_leftovers(ops, context, &result);
        return result;
    }
    if (!explorer_is_shell && ops->bring_up_taskbar(context) != REACH_OK)
    {
        result.outcome = REACH_SHELL_RESET_NO_TASKBAR;
        find_leftovers(ops, context, &result);
        return result;
    }
    find_leftovers(ops, context, &result);
    if (result.service_task_left || result.touch_keyboard_left)
    {
        (void)ops->clean_up_as_admin(context);
        find_leftovers(ops, context, &result);
    }
    return result;
}
