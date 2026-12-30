#include "reachctl_common.h"
#include "reachctl_config_commands.h"
#include "reachctl_reset.h"
#include "reachctl_service.h"
#include "reachctl_session_commands.h"
#include "reach/adapters/windows/crash_dump.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/reach_service_task.h"
#include "reach/adapters/windows/shell_registration.h"
#include "reach/adapters/windows/watchdog_retirement.h"
#include <windows.h>
#include <shlwapi.h>
#include <cstdio>

static int32_t reachctl_install_dir(const uint16_t *reach_exe, wchar_t *install_dir)
{
    if (lstrcpynW(install_dir, reinterpret_cast<const wchar_t *>(reach_exe), MAX_PATH) == nullptr ||
        !PathRemoveFileSpecW(install_dir))
    {
        return 0;
    }
    return 1;
}

static const wchar_t *reachctl_provision_identity(const uint16_t *reach_exe, int32_t installing)
{
    wchar_t install_dir[MAX_PATH] = {};
    if (!reachctl_install_dir(reach_exe, install_dir))
    {
        return L"the install folder could not be read";
    }
    if (!reach_windows_identity_machine_ready(install_dir))
    {
        if (reach_windows_process_elevated())
        {
            if (reach_windows_identity_provision_machine(install_dir) != REACH_OK)
            {
                reach_log_error("identity: machine identity provisioning failed");
                return L"signing or trusting the identity package failed";
            }
        }
        else
        {
            uint32_t exit_code = 1;
            reach_elevate_outcome outcome =
                reach_windows_run_reach_elevate(install_dir, L"provision-identity", &exit_code);
            if (outcome == REACH_ELEVATE_DECLINED)
            {
                reach_log_error("identity: administrator approval declined");
                return L"administrator approval was declined";
            }
            if (outcome == REACH_ELEVATE_START_FAILED)
            {
                reach_log_error("identity: administrator helper did not start");
                return L"the administrator helper could not start";
            }
            if (exit_code != 0 || !reach_windows_identity_machine_ready(install_dir))
            {
                char line[96] = {};
                snprintf(line, sizeof(line), "identity: administrator helper failed code=%lu",
                         static_cast<unsigned long>(exit_code));
                reach_log_error(line);
                return L"signing or trusting the identity package failed";
            }
        }
    }
    int32_t move_deferred = 0;
    if (reach_windows_identity_register(install_dir, installing && reachctl_identity_can_move(),
                                        &move_deferred) != REACH_OK)
    {
        if (move_deferred)
        {
            reach_log_error("identity: another installation is registered");
            return L"run reachctl --install from this folder after closing the previous "
                   L"installation";
        }
        reach_log_error("identity: registration failed");
        return L"registering the identity package failed";
    }
    if (reach_windows_process_elevated())
    {
        (void)reach_windows_identity_cleanup(install_dir);
    }
    return nullptr;
}

int wmain(int argc, wchar_t **argv)
{
    reach_diagnostics_log_install("reachctl");
    uint16_t reach_exe[260] = {};
    if (reachctl_target_exe(reach_exe, 260) != REACH_OK)
    {
        reachctl_print(L"Could not locate sibling reach.exe.");
        return 1;
    }

    for (int index = 1; index < argc; ++index)
    {
        if (lstrcmpiW(argv[index], L"--install") == 0)
        {
            if (!reach_windows_process_elevated())
            {
                reachctl_print(L"Reach install requires Administrator privileges to "
                               L"create the reach service scheduled task. "
                               L"Open PowerShell as Administrator and run reachctl "
                               L"--install again.");
                return 1;
            }

            reach_result shell_result = reachctl_install_reach_shell(reach_exe);
            reach_result helper_result = reachctl_install_service(nullptr);
            int ok = shell_result == REACH_OK && helper_result == REACH_OK;
            reachctl_print(!ok ? L"Reach install failed."
                           : reach_windows_other_shell_running()
                               ? L"Reach installed. Sign out and back in to start it."
                               : L"Reach installed. Open reach.exe to start it.");
            if (ok)
            {
                const wchar_t *identity_failure = reachctl_provision_identity(reach_exe, 1);
                if (identity_failure != nullptr)
                {
                    wchar_t message[256] = {};
                    wsprintfW(message, L"Notifications are unavailable: %ls.", identity_failure);
                    reachctl_print(message);
                }
            }
            return ok ? 0 : 1;
        }

        if (lstrcmpiW(argv[index], L"--start") == 0)
        {
            if (!reachctl_is_reach_installed())
            {
                reachctl_print(L"Reach is not installed. Run reachctl --install from "
                               L"an elevated PowerShell first.");
                return 1;
            }

            if (reach_windows_other_shell_running())
            {
                reachctl_print(L"Another shell is running in this session. Sign out and back in "
                               L"to start Reach.");
                return 1;
            }

            if (!reachctl_reach_is_running() && reach_windows_process_elevated())
            {
                reachctl_print(L"Run reachctl --start from a terminal without administrator "
                               L"rights so Reach does not run elevated.");
                return 1;
            }

            if (reachctl_update_pending())
            {
                const wchar_t *identity_failure = reachctl_provision_identity(reach_exe, 0);
                if (identity_failure != nullptr)
                {
                    reach_log_error("identity: update provisioning failed, continuing startup");
                }
            }

            int32_t was_running = reachctl_reach_is_running();
            int ok = reachctl_start_reach_session(reach_exe) == REACH_OK;
            reachctl_print(!ok           ? L"Reach start failed."
                           : was_running ? L"Reach restarted."
                                         : L"Reach started.");
            return ok ? 0 : 1;
        }

        if (lstrcmpiW(argv[index], L"--install-service") == 0)
        {
            if (!reach_windows_process_elevated())
            {
                reachctl_print(L"Reach service repair requires Administrator privileges.");
                return 1;
            }

            const wchar_t *user_id = nullptr;
            if (index + 2 < argc && lstrcmpiW(argv[index + 1], L"--user-id") == 0)
            {
                user_id = argv[index + 2];
            }
            int ok = reachctl_install_service(user_id) == REACH_OK;
            reachctl_print(ok ? L"Reach service repaired." : L"Reach service repair failed.");
            return ok ? 0 : 1;
        }

        if (lstrcmpiW(argv[index], L"--remove-service") == 0)
        {
            if (!reach_windows_process_elevated())
            {
                reachctl_print(L"Removing the reach service task requires Administrator "
                               L"privileges.");
                return 1;
            }
            int ok = reach_service_task_unregister() == REACH_OK;
            if (reach_crash_dump_unregister_local_dumps() != REACH_OK)
            {
                reachctl_print(L"Reach's crash dump settings could not be removed.");
            }
            if (reach_windows_touch_keyboard_restore() != REACH_OK)
            {
                reachctl_print(L"The touch keyboard could not be turned back on.");
            }
            wchar_t install_dir[MAX_PATH] = {};
            if (!reachctl_install_dir(reach_exe, install_dir) ||
                reach_windows_identity_remove(install_dir) != REACH_OK)
            {
                reachctl_print(L"Reach's notification identity could not be removed.");
            }
            reachctl_print(ok ? L"Reach service task removed."
                              : L"Could not remove the reach service task.");
            return ok ? 0 : 1;
        }

        if (lstrcmpiW(argv[index], L"--reset") == 0)
        {
            return reachctl_reset_command(index + 1 < argc &&
                                          lstrcmpiW(argv[index + 1], L"--dialog") == 0);
        }

        if (lstrcmpiW(argv[index], L"--list-monitors") == 0)
        {
            int ok = reachctl_list_monitors() == REACH_OK;
            if (!ok)
            {
                reachctl_print(L"Monitor query failed.");
            }
            return ok ? 0 : 1;
        }

        if (lstrcmpiW(argv[index], L"--pin") == 0)
        {
            if (index + 1 >= argc)
            {
                reachctl_print(L"--pin requires a path.");
                return 2;
            }

            return reachctl_pin_command(argv[index + 1]);
        }

        if (lstrcmpiW(argv[index], L"--wallpaper-monitor") == 0)
        {
            if (index + 2 >= argc)
            {
                reachctl_print(L"--wallpaper-monitor requires an index and a path.");
                return 2;
            }

            return reachctl_wallpaper_monitor_command(argv[index + 1], argv[index + 2]);
        }
    }

    reachctl_print(L"Usage: reachctl.exe\n"
                   L"  --install\n"
                   L"  --install-service\n"
                   L"  --start\n"
                   L"  --reset [--dialog]\n"
                   L"  --list-monitors\n"
                   L"  --pin <path>\n"
                   L"  --wallpaper-monitor <index> <path>\n");

    return 2;
}
