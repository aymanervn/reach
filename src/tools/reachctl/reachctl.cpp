#include "reachctl_common.h"
#include "reachctl_config_commands.h"
#include "reachctl_service.h"
#include "reachctl_session_commands.h"
#include "reach/adapters/windows/package_identity.h"
#include "reach/adapters/windows/shell_registration.h"
#include <windows.h>
#include <shlwapi.h>

static const wchar_t *reachctl_install_identity(const uint16_t *reach_exe)
{
    wchar_t install_dir[MAX_PATH] = {};
    if (lstrcpynW(install_dir, reinterpret_cast<const wchar_t *>(reach_exe), MAX_PATH) == nullptr ||
        !PathRemoveFileSpecW(install_dir))
    {
        return L"the install folder could not be read";
    }
    if (reach_windows_identity_registered(install_dir))
    {
        return nullptr;
    }
    if (reach_windows_identity_sign_and_trust(install_dir) != REACH_OK)
    {
        return L"signing the identity package failed";
    }
    if (reachctl_reach_is_running() && reach_windows_identity_registered_elsewhere(install_dir))
    {
        reachctl_print(L"Notifications will turn on after Reach has been started twice from this "
                       L"folder.");
        return nullptr;
    }
    if (reach_windows_identity_register(install_dir) != REACH_OK)
    {
        return L"registering the identity package failed";
    }
    return nullptr;
}

int wmain(int argc, wchar_t **argv)
{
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
                const wchar_t *identity_failure = reachctl_install_identity(reach_exe);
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

        if (lstrcmpiW(argv[index], L"--reset") == 0)
        {
            if (!reach_windows_process_elevated())
            {
                reachctl_print(L"Reach reset requires Administrator privileges to "
                               L"remove the reach service scheduled task. "
                               L"Open PowerShell as Administrator and run reachctl "
                               L"--reset again.");
                return 1;
            }

            int shell_ok = reachctl_reset_to_windows_shell() == REACH_OK;
            int ok = reach_windows_identity_remove() == REACH_OK && shell_ok;
            reachctl_print(ok ? L"Reach reset complete. Windows shell restored."
                              : L"Reach reset attempted, but one or more steps failed.");
            return ok ? 0 : 1;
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
                   L"  --reset\n"
                   L"  --list-monitors\n"
                   L"  --pin <path>\n"
                   L"  --wallpaper-monitor <index> <path>\n");

    return 2;
}
