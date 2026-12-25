#include "reach/support/shell_reset.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;

static void expect(int condition, const char *message)
{
    if (!condition)
    {
        fprintf(stderr, "FAIL: %s\n", message);
        failed += 1;
    }
}

struct fake_pc
{
    char steps[16];
    char failing_step;
    reach_shell_reset_blocker blocker;
    int32_t explorer_is_shell;
    int32_t service_task_missing;
    int32_t touch_keyboard_blocked;
};

static reach_result step(void *context, char name)
{
    fake_pc *pc = static_cast<fake_pc *>(context);
    pc->steps[strlen(pc->steps)] = name;
    return pc->failing_step == name ? REACH_ERROR : REACH_OK;
}

static const reach_shell_reset_ops fake_ops = {
    [](void *context) { return static_cast<fake_pc *>(context)->blocker; },
    [](void *context) { return step(context, 'S'); },
    [](void *context) { return step(context, 'M'); },
    [](void *context) { return static_cast<fake_pc *>(context)->explorer_is_shell; },
    [](void *context) { return step(context, 'E'); },
    [](void *context) { return step(context, 'R'); },
    [](void *context) { return step(context, 'T'); },
    [](void *context)
    {
        fake_pc *pc = static_cast<fake_pc *>(context);
        reach_result result = step(context, 'K');
        if (result == REACH_OK)
        {
            pc->service_task_missing = 1;
            pc->touch_keyboard_blocked = 0;
        }
        return result;
    },
    [](void *context) -> int32_t { return !static_cast<fake_pc *>(context)->service_task_missing; },
    [](void *context) { return static_cast<fake_pc *>(context)->touch_keyboard_blocked; },
};

static void expect_run(fake_pc pc, reach_shell_reset_outcome outcome, const char *steps,
                       const char *message)
{
    reach_shell_reset_result result = reach_shell_reset_run(&fake_ops, &pc);
    expect(result.outcome == outcome && strcmp(pc.steps, steps) == 0, message);
}

static void test_shell_is_saved_before_reach_stops(void)
{
    expect_run({}, REACH_SHELL_RESET_DONE, "SMERTK",
               "the shell is saved first and the service task goes only after the taskbar");
}

static void test_a_blocker_leaves_everything_alone(void)
{
    const reach_shell_reset_blocker blockers[] = {REACH_SHELL_RESET_BLOCKER_ELEVATED,
                                                  REACH_SHELL_RESET_BLOCKER_UPDATE,
                                                  REACH_SHELL_RESET_BLOCKER_FILE_COPY};
    for (reach_shell_reset_blocker blocker : blockers)
    {
        fake_pc pc = {};
        pc.blocker = blocker;
        reach_shell_reset_result result = reach_shell_reset_run(&fake_ops, &pc);
        expect(result.outcome == REACH_SHELL_RESET_REFUSED && result.blocker == blocker,
               "the refusal names its blocker");
        expect(pc.steps[0] == 0, "a refused reset changes nothing");
    }
}

static void test_reach_keeps_running_when_an_earlier_step_fails(void)
{
    fake_pc pc = {};
    pc.failing_step = 'S';
    expect_run(pc, REACH_SHELL_RESET_SHELL_NOT_SAVED, "S",
               "an unsaved shell value leaves Reach running");
    pc.failing_step = 'E';
    expect_run(pc, REACH_SHELL_RESET_EXPLORER_STILL_OPEN, "SME",
               "an Explorer that stays open leaves Reach running");
}

static void test_a_reach_that_will_not_stop_gets_no_second_shell(void)
{
    fake_pc pc = {};
    pc.failing_step = 'R';
    expect_run(pc, REACH_SHELL_RESET_NEEDS_SIGN_OUT, "SMER",
               "Explorer does not start while Reach still runs");
}

static void test_missing_taskbar_is_reported(void)
{
    fake_pc pc = {};
    pc.failing_step = 'T';
    expect_run(pc, REACH_SHELL_RESET_NO_TASKBAR, "SMERT", "a missing taskbar is never a success");
}

static void test_leftover_context_menus_do_not_stop_the_reset(void)
{
    fake_pc pc = {};
    pc.failing_step = 'M';
    reach_shell_reset_result result = reach_shell_reset_run(&fake_ops, &pc);
    expect(result.outcome == REACH_SHELL_RESET_DONE && result.context_menus_left &&
               strcmp(pc.steps, "SMERTK") == 0,
           "leftover context menus are only reported");
}

static void test_a_running_explorer_shell_is_left_alone(void)
{
    fake_pc pc = {};
    pc.explorer_is_shell = 1;
    expect_run(pc, REACH_SHELL_RESET_DONE, "SMRK",
               "an Explorer that is already the shell stays up and Reach still stops");
    pc.failing_step = 'R';
    expect_run(pc, REACH_SHELL_RESET_NEEDS_SIGN_OUT, "SMR",
               "a Reach that will not stop beside Explorer keeps its service task");
}

static void test_a_declined_task_removal_is_only_reported(void)
{
    fake_pc pc = {};
    pc.failing_step = 'K';
    reach_shell_reset_result result = reach_shell_reset_run(&fake_ops, &pc);
    expect(result.outcome == REACH_SHELL_RESET_DONE && result.service_task_left,
           "a declined prompt does not undo the reset");
}

static void test_a_blocked_touch_keyboard_is_restored_as_admin(void)
{
    fake_pc pc = {};
    pc.service_task_missing = 1;
    expect_run(pc, REACH_SHELL_RESET_DONE, "SMERT",
               "nothing asks for administrator approval when nothing needs it");
    pc.touch_keyboard_blocked = 1;
    expect_run(pc, REACH_SHELL_RESET_DONE, "SMERTK",
               "a blocked touch keyboard is restored even without a service task");
    expect(!reach_shell_reset_run(&fake_ops, &pc).touch_keyboard_left,
           "a restored touch keyboard is not reported");

    pc = {};
    pc.touch_keyboard_blocked = 1;
    pc.failing_step = 'K';
    reach_shell_reset_result result = reach_shell_reset_run(&fake_ops, &pc);
    expect(result.outcome == REACH_SHELL_RESET_DONE && result.touch_keyboard_left &&
               result.service_task_left,
           "a declined prompt reports the touch keyboard and the service task");
}

static void test_an_unfinished_reset_reports_the_touch_keyboard(void)
{
    const char failing_steps[] = {'E', 'R', 'T'};
    for (char failing_step : failing_steps)
    {
        fake_pc pc = {};
        pc.failing_step = failing_step;
        expect(!reach_shell_reset_run(&fake_ops, &pc).touch_keyboard_left,
               "a working touch keyboard is not reported");
        pc = {};
        pc.failing_step = failing_step;
        pc.touch_keyboard_blocked = 1;
        expect(reach_shell_reset_run(&fake_ops, &pc).touch_keyboard_left,
               "an unfinished reset reports the touch keyboard it left off");
    }
}

static void test_an_unfinished_reset_reports_the_service_task(void)
{
    const char failing_steps[] = {'E', 'R', 'T'};
    for (char failing_step : failing_steps)
    {
        fake_pc pc = {};
        pc.failing_step = failing_step;
        expect(reach_shell_reset_run(&fake_ops, &pc).service_task_left,
               "an unfinished reset reports the service task it left behind");
        pc = {};
        pc.failing_step = failing_step;
        pc.service_task_missing = 1;
        expect(!reach_shell_reset_run(&fake_ops, &pc).service_task_left,
               "a missing service task is not reported");
    }
}

int main(void)
{
    test_shell_is_saved_before_reach_stops();
    test_a_blocker_leaves_everything_alone();
    test_reach_keeps_running_when_an_earlier_step_fails();
    test_a_reach_that_will_not_stop_gets_no_second_shell();
    test_missing_taskbar_is_reported();
    test_leftover_context_menus_do_not_stop_the_reset();
    test_a_running_explorer_shell_is_left_alone();
    test_a_declined_task_removal_is_only_reported();
    test_a_blocked_touch_keyboard_is_restored_as_admin();
    test_an_unfinished_reset_reports_the_touch_keyboard();
    test_an_unfinished_reset_reports_the_service_task();
    return failed == 0 ? 0 : 1;
}
