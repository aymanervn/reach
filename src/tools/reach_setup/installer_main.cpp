#include "setup_resources.h"
#include "setup_ui.h"

#include "reach/adapters/windows/deploy.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/shell_registration.h"
#include "reach/protocol/version.h"

#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <windows.h>

#include <new>
#include <stdint.h>

#include <string>

static const wchar_t REACH_INSTALLER_MUTEX[] = L"Global\\ReachInstallerInstance";
static const wchar_t REACH_INSTALLER_APP_DIR[] = L"app";

enum
{
    REACH_INSTALLER_PHASE_FRESH_COMPONENTS = 0,
    REACH_INSTALLER_PHASE_FRESH_PERMISSIONS,
    REACH_INSTALLER_PHASE_BUSY,
    REACH_INSTALLER_PHASE_DONE,
    REACH_INSTALLER_PHASE_FAILED,
    REACH_INSTALLER_PHASE_UPDATE,
    REACH_INSTALLER_PHASE_UPDATE_FAILED
};

struct installer_work
{
    reach_setup_ui *ui;
    int32_t update;
    int32_t elevated;
    HANDLE wait_process;
    std::wstring root;
    std::wstring installed_version;
    int32_t retriever;
    int32_t migrate;
    std::wstring user_sid;
};

struct installer_gui
{
    reach_setup_ui ui;
    int32_t is_elevated;
    int32_t installed;
    int32_t page;
    int32_t phase;
    int32_t retriever_checked;
    int32_t migrate_visible;
    int32_t migrate_checked;
    std::wstring root;
    std::wstring installed_version;
    std::wstring self;
    std::wstring user_sid;
};

static std::wstring installer_wide(const wchar_t *text)
{
    return std::wstring(text != nullptr ? text : L"");
}

static std::wstring installer_version_subtitle(const std::wstring &installed_version)
{
    std::wstring subtitle = L"v" REACH_VERSION_STRING;
    if (!installed_version.empty())
    {
        subtitle = L"v" + installed_version + L" \u2192 v" REACH_VERSION_STRING;
    }
    return subtitle;
}

static int32_t installer_spawn_elevated(const std::wstring &arguments, HANDLE *out_process)
{
    *out_process = nullptr;

    wchar_t self[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return 0;
    }

    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = self;
    info.lpParameters = arguments.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info))
    {
        return GetLastError() == ERROR_CANCELLED ? 1 : 0;
    }
    *out_process = info.hProcess;
    return 2;
}

static int32_t installer_apply(installer_work *work)
{
    PWSTR program_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &program_data)))
    {
        return 1;
    }

    std::wstring extract = std::wstring(program_data) + L"\\ReachDesktop\\extract_";
    extract += std::to_wstring(GetCurrentProcessId());
    extract += L"_";
    extract += std::to_wstring(GetTickCount64());
    CoTaskMemFree(program_data);

    if (SHCreateDirectoryExW(nullptr, extract.c_str(), nullptr) != ERROR_SUCCESS)
    {
        return 1;
    }

    if (reach_deploy_extract_embedded_payload(GetModuleHandleW(nullptr), REACH_SETUP_IDR_PAYLOAD,
                                              extract.c_str()) != REACH_OK)
    {
        reach_deploy_remove_tree(extract.c_str());
        return 1;
    }

    int32_t enable_retriever = work->retriever;
    if (work->update != 0)
    {
        int32_t installed = 0;
        int32_t running = 0;
        int32_t auto_start = 0;
        int32_t owned = 0;
        (void)reach_deploy_retriever_query_state(&installed, &running, &auto_start, &owned,
                                                 work->root.c_str());
        enable_retriever = installed != 0 ? auto_start : 1;
    }

    wchar_t version[64] = {};
    swprintf_s(version, L"%hs", REACH_VERSION_STRING);

    struct installer_progress_context
    {
        reach_setup_ui *ui;
    };
    installer_progress_context progress_context = {work->ui};
    auto progress = [](int32_t percent, const wchar_t *status, void *user)
    {
        installer_progress_context *context = reinterpret_cast<installer_progress_context *>(user);
        reach_setup_ui_post_progress(context->ui, percent, status);
    };

    reach_deploy_swap_status result = reach_deploy_apply_machine_install(
        work->root.c_str(), extract.c_str(), enable_retriever, work->migrate,
        work->user_sid.empty() ? nullptr : work->user_sid.c_str(), version, progress,
        &progress_context);

    reach_deploy_remove_tree(extract.c_str());

    wchar_t self[MAX_PATH] = {};
    DWORD self_length = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (self_length > 0 && self_length < MAX_PATH)
    {
        std::wstring staging = work->root + L"\\staging";
        if (_wcsnicmp(self, staging.c_str(), staging.size()) == 0)
        {
            (void)reach_deploy_cleanup_staging(work->root.c_str(), self);
        }
    }

    if (result == REACH_DEPLOY_SWAP_OK)
    {
        return 0;
    }
    if (result == REACH_DEPLOY_SWAP_LOCKED)
    {
        return 10;
    }
    if (result == REACH_DEPLOY_SWAP_NO_SPACE)
    {
        return 11;
    }
    return 1;
}

static int32_t installer_finish_user(installer_work *work, int32_t launch_now)
{
    std::wstring app_dir = work->root + L"\\" + REACH_INSTALLER_APP_DIR;
    std::wstring reachctl = app_dir + L"\\reachctl.exe";
    std::wstring arguments = launch_now != 0 ? std::wstring(L"--finish-user-install")
                                             : std::wstring(L"--finish-user-install --no-launch");
    DWORD exit_code = 1;
    reach_result result =
        work->elevated != 0
            ? reach_deploy_launch_as_linked_user(reachctl.c_str(), arguments.c_str(),
                                                 app_dir.c_str(), 1, &exit_code)
            : reach_deploy_run_process(reachctl.c_str(), arguments.c_str(), app_dir.c_str(), 1, 1,
                                       &exit_code);
    return result == REACH_OK && exit_code == 0 ? 0 : 1;
}

static reach_setup_ui_state
installer_busy_state(const std::wstring &title, const std::wstring &subtitle, const wchar_t *status)
{
    reach_setup_ui_state state = {};
    state.title = title;
    state.subtitle = subtitle;
    state.status = status;
    state.progress_visible = 1;
    state.progress = -1;
    state.busy = 1;
    state.phase = REACH_INSTALLER_PHASE_BUSY;
    return state;
}

static reach_setup_ui_state installer_failure_state(const std::wstring &title,
                                                    const std::wstring &subtitle, int32_t exit_code,
                                                    int32_t update)
{
    reach_setup_ui_state state = {};
    state.title = title;
    state.subtitle = subtitle;
    state.primary_text = L"Retry";
    state.primary_enabled = 1;
    state.primary_shield = 0;
    state.status_error = 1;
    state.phase = update != 0 ? REACH_INSTALLER_PHASE_UPDATE_FAILED : REACH_INSTALLER_PHASE_FAILED;
    if (update == 0)
    {
        state.secondary_text = L"Back";
        state.secondary_enabled = 1;
    }
    if (exit_code == 10)
    {
        state.status =
            L"Reach could not finish because files are in use. Close the apps using the Reach "
            L"folder and click Retry.";
    }
    else if (exit_code == 11)
    {
        state.status = L"There is not enough disk space to install Reach.";
    }
    else
    {
        state.status = update != 0 ? L"Reach could not be updated. Click Retry to try again."
                                   : L"Reach could not be installed. Click Retry to try again.";
    }
    return state;
}

static void installer_run_worker(installer_work *work)
{
    int32_t exit_code = 0;
    if (work->wait_process != nullptr)
    {
        WaitForSingleObject(work->wait_process, INFINITE);
        DWORD code = 1;
        (void)GetExitCodeProcess(work->wait_process, &code);
        CloseHandle(work->wait_process);
        exit_code = (int32_t)code;
    }
    else
    {
        exit_code = installer_apply(work);
    }

    std::wstring title = work->update != 0 ? L"Update Reach" : L"Install Reach";
    std::wstring subtitle = installer_version_subtitle(work->installed_version);
    reach_setup_ui *ui = work->ui;

    if (exit_code == 0)
    {
        int32_t launch_now = work->update != 0 || !reach_windows_other_shell_running();
        (void)installer_finish_user(work, launch_now);
        if (launch_now != 0)
        {
            reach_setup_ui_state state = installer_busy_state(title, subtitle, L"");
            state.close_when_set = 1;
            reach_setup_ui_post_state(ui, new (std::nothrow) reach_setup_ui_state(state));
        }
        else
        {
            reach_setup_ui_state state = {};
            state.title = title;
            state.subtitle = subtitle;
            state.status = L"Reach is installed. Sign out and sign back in to start Reach.";
            state.primary_text = L"Sign out now";
            state.primary_enabled = 1;
            state.secondary_text = L"Close";
            state.secondary_enabled = 1;
            state.phase = REACH_INSTALLER_PHASE_DONE;
            reach_setup_ui_post_state(ui, new (std::nothrow) reach_setup_ui_state(state));
        }
    }
    else
    {
        reach_setup_ui_state state =
            installer_failure_state(title, subtitle, exit_code, work->update);
        state.primary_shield = work->elevated != 0 ? 0 : 1;
        reach_setup_ui_post_state(ui, new (std::nothrow) reach_setup_ui_state(state));
    }

    delete work;
}

static reach_setup_ui_state installer_components_state(installer_gui *gui)
{
    reach_setup_ui_state state = {};
    state.title = L"Install Reach";
    state.subtitle = installer_version_subtitle(L"");
    state.primary_text = L"Continue";
    state.primary_enabled = 1;
    state.phase = REACH_INSTALLER_PHASE_FRESH_COMPONENTS;

    reach_setup_component retriever = {};
    retriever.heading = L"Retriever";
    retriever.description =
        L"Built-in file indexing and search. Disable it if you want to bring your own.";
    retriever.icon = REACH_SETUP_IDI_RETRIEVER;
    retriever.checked = gui->retriever_checked;
    state.components.push_back(retriever);

    if (gui->migrate_visible != 0)
    {
        reach_setup_component migrate = {};
        migrate.heading = L"Replace existing standalone Retriever task";
        migrate.icon = 0;
        migrate.checked = gui->migrate_checked;
        state.components.push_back(migrate);
    }
    return state;
}

static reach_setup_ui_state installer_permissions_state(installer_gui *gui)
{
    reach_setup_ui_state state = {};
    state.title = L"Permissions & Setup";
    state.subtitle = installer_version_subtitle(L"");
    state.primary_text = L"Install";
    state.primary_enabled = 1;
    state.primary_shield = gui->is_elevated != 0 ? 0 : 1;
    state.phase = REACH_INSTALLER_PHASE_UPDATE;
    state.secondary_text = L"Back";
    state.secondary_enabled = 1;
    state.phase = REACH_INSTALLER_PHASE_FRESH_PERMISSIONS;

    reach_setup_card privacy = {};
    privacy.heading = L"Privacy permissions";
    privacy.body =
        L"After Reach is installed, Windows will ask you for privacy permissions so it can use "
        L"Wi-Fi, receive notifications, and react to live wallpaper changes to adjust the top "
        L"bar colors. You can refuse them \u2014 Reach will work fine, but you won't be able to "
        L"control Wi-Fi, receive notifications, or adapt the top bar contrast to live wallpaper "
        L"software like Wallpaper Engine.";
    state.cards.push_back(privacy);

    reach_setup_card admin = {};
    admin.heading = L"Administrator access";
    admin.body =
        L"Reach needs administrator permission to install files, update the shell registry key, "
        L"and create the ReachService task so Reach can manage windows.";
    state.cards.push_back(admin);
    return state;
}

static reach_setup_ui_state installer_update_state(installer_gui *gui)
{
    reach_setup_ui_state state = {};
    state.title = L"Update Reach";
    state.subtitle = installer_version_subtitle(gui->installed_version);
    state.primary_text = L"Update";
    state.primary_enabled = 1;
    state.primary_shield = gui->is_elevated != 0 ? 0 : 1;
    state.phase = REACH_INSTALLER_PHASE_UPDATE;

    reach_setup_card card = {};
    card.heading = L"Updating Reach";
    card.body = L"Reach will briefly close while updating and restart automatically.";
    state.cards.push_back(card);
    return state;
}

static DWORD WINAPI installer_work_proc(void *parameter)
{
    installer_run_worker(reinterpret_cast<installer_work *>(parameter));
    return 0;
}

static void installer_begin_work(reach_setup_ui *ui, installer_gui *gui, int32_t update)
{
    installer_work *work = new (std::nothrow) installer_work();
    if (work == nullptr)
    {
        return;
    }
    work->ui = ui;
    work->update = update;
    work->elevated = gui->is_elevated;
    work->root = gui->root;
    work->installed_version = update != 0 ? gui->installed_version : std::wstring();
    work->retriever = gui->retriever_checked;
    work->migrate = gui->migrate_checked;
    work->user_sid = gui->user_sid;
    work->wait_process = nullptr;

    if (gui->is_elevated == 0)
    {
        std::wstring arguments = update != 0
                                     ? std::wstring(L"--elevated-update")
                                     : std::wstring(L"--elevated-install --retriever=") +
                                           std::to_wstring(gui->retriever_checked) +
                                           L" --migrate=" + std::to_wstring(gui->migrate_checked);
        if (!gui->user_sid.empty())
        {
            arguments += L" --user-sid=" + gui->user_sid;
        }

        HANDLE process = nullptr;
        int32_t spawn = installer_spawn_elevated(arguments, &process);
        if (spawn == 1)
        {
            delete work;
            return;
        }
        if (spawn == 0)
        {
            delete work;
            reach_setup_ui_state fail = installer_failure_state(
                update != 0 ? L"Update Reach" : L"Install Reach",
                installer_version_subtitle(update != 0 ? gui->installed_version : L""), 1, update);
            fail.primary_shield = gui->is_elevated != 0 ? 0 : 1;
            reach_setup_ui_set_state(ui, &fail);
            return;
        }
        work->wait_process = process;
    }

    reach_setup_ui_state busy =
        installer_busy_state(update != 0 ? L"Update Reach" : L"Install Reach",
                             installer_version_subtitle(update != 0 ? gui->installed_version : L""),
                             update != 0 ? L"Updating Reach..." : L"Installing Reach...");
    reach_setup_ui_set_state(ui, &busy);

    HANDLE thread = CreateThread(nullptr, 0, installer_work_proc, work, 0, nullptr);
    if (thread == nullptr)
    {
        if (work->wait_process != nullptr)
        {
            CloseHandle(work->wait_process);
        }
        delete work;
        reach_setup_ui_state fail = installer_failure_state(
            update != 0 ? L"Update Reach" : L"Install Reach",
            installer_version_subtitle(update != 0 ? gui->installed_version : L""), 1, update);
        fail.primary_shield = gui->is_elevated != 0 ? 0 : 1;
        reach_setup_ui_set_state(ui, &fail);
        return;
    }
    CloseHandle(thread);
}

static void installer_on_click(reach_setup_ui *ui, int32_t element, void *user)
{
    installer_gui *gui = reinterpret_cast<installer_gui *>(user);

    if (element >= REACH_SETUP_UI_ELEMENT_COMPONENT_BASE)
    {
        int32_t index = element - REACH_SETUP_UI_ELEMENT_COMPONENT_BASE;
        if (index == 0)
        {
            gui->retriever_checked = gui->retriever_checked == 0 ? 1 : 0;
        }
        else if (index == 1)
        {
            gui->migrate_checked = gui->migrate_checked == 0 ? 1 : 0;
        }
        return;
    }

    if (element == REACH_SETUP_UI_ELEMENT_PRIMARY)
    {
        switch (ui->phase)
        {
        case REACH_INSTALLER_PHASE_FRESH_COMPONENTS:
        {
            reach_setup_ui_state next = installer_permissions_state(gui);
            reach_setup_ui_set_state(ui, &next);
            return;
        }
        case REACH_INSTALLER_PHASE_FRESH_PERMISSIONS:
            installer_begin_work(ui, gui, 0);
            return;
        case REACH_INSTALLER_PHASE_DONE:
            ExitWindowsEx(EWX_LOGOFF, 0);
            return;
        case REACH_INSTALLER_PHASE_FAILED:
            installer_begin_work(ui, gui, 0);
            return;
        case REACH_INSTALLER_PHASE_UPDATE:
            installer_begin_work(ui, gui, 1);
            return;
        case REACH_INSTALLER_PHASE_UPDATE_FAILED:
            installer_begin_work(ui, gui, 1);
            return;
        default:
            return;
        }
    }

    if (element == REACH_SETUP_UI_ELEMENT_SECONDARY)
    {
        if (ui->phase == REACH_INSTALLER_PHASE_DONE)
        {
            DestroyWindow(ui->window);
            return;
        }
        if (ui->phase == REACH_INSTALLER_PHASE_FRESH_PERMISSIONS ||
            ui->phase == REACH_INSTALLER_PHASE_FAILED)
        {
            reach_setup_ui_state prev = installer_components_state(gui);
            reach_setup_ui_set_state(ui, &prev);
        }
    }
}

static int32_t installer_run_gui(HINSTANCE instance)
{
    installer_gui gui = {};
    gui.ui.instance = instance;
    gui.ui.on_click = installer_on_click;
    gui.ui.user = &gui;
    gui.is_elevated = reach_windows_process_elevated();
    gui.retriever_checked = 1;
    gui.migrate_checked = 1;

    wchar_t installed_root[1024] = {};
    wchar_t installed_version[128] = {};
    gui.installed = reach_deploy_query_installed(installed_root, ARRAYSIZE(installed_root),
                                                 installed_version, ARRAYSIZE(installed_version));
    gui.installed_version = installer_wide(installed_version);

    if (gui.installed != 0)
    {
        gui.root = installer_wide(installed_root);
        gui.phase = REACH_INSTALLER_PHASE_UPDATE;
    }
    else
    {
        wchar_t root[1024] = {};
        if (reach_deploy_default_root(root, ARRAYSIZE(root)) == REACH_OK)
        {
            gui.root = installer_wide(root);
        }
        gui.phase = REACH_INSTALLER_PHASE_FRESH_COMPONENTS;

        int32_t has_task = 0;
        int32_t external_pipe = 0;
        reach_deploy_retriever_detect_standalone(gui.root.c_str(), &has_task, &external_pipe);
        gui.migrate_visible = has_task != 0 || external_pipe != 0;
    }

    wchar_t self[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, self, MAX_PATH) > 0 &&
        GetModuleFileNameW(nullptr, self, MAX_PATH) < MAX_PATH)
    {
        gui.self = installer_wide(self);
    }

    wchar_t sid[128] = {};
    int32_t has_sid = gui.is_elevated != 0 ? reach_deploy_linked_user_sid(sid, ARRAYSIZE(sid))
                                           : reach_deploy_current_user_sid(sid, ARRAYSIZE(sid));
    if (has_sid != 0)
    {
        gui.user_sid = installer_wide(sid);
    }

    reach_setup_ui_state *initial =
        gui.phase == REACH_INSTALLER_PHASE_UPDATE
            ? new (std::nothrow) reach_setup_ui_state(installer_update_state(&gui))
            : new (std::nothrow) reach_setup_ui_state(installer_components_state(&gui));
    if (initial == nullptr)
    {
        return 1;
    }
    gui.ui.initial_state = initial;

    int32_t result = reach_setup_ui_run(&gui.ui);
    delete initial;
    return result;
}

static int32_t installer_cli(int32_t update, int32_t retriever, int32_t migrate,
                             const std::wstring &user_sid)
{
    wchar_t root[1024] = {};
    if (update != 0)
    {
        if (reach_deploy_query_installed(root, ARRAYSIZE(root), nullptr, 0) == 0 || root[0] == 0)
        {
            return 1;
        }
    }
    else if (reach_deploy_default_root(root, ARRAYSIZE(root)) != REACH_OK)
    {
        return 1;
    }

    PWSTR program_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &program_data)))
    {
        return 1;
    }

    std::wstring extract = std::wstring(program_data) + L"\\ReachDesktop\\extract_";
    extract += std::to_wstring(GetCurrentProcessId());
    extract += L"_";
    extract += std::to_wstring(GetTickCount64());
    CoTaskMemFree(program_data);

    if (SHCreateDirectoryExW(nullptr, extract.c_str(), nullptr) != ERROR_SUCCESS)
    {
        return 1;
    }

    if (reach_deploy_extract_embedded_payload(GetModuleHandleW(nullptr), REACH_SETUP_IDR_PAYLOAD,
                                              extract.c_str()) != REACH_OK)
    {
        reach_deploy_remove_tree(extract.c_str());
        return 1;
    }

    int32_t enable_retriever = retriever;
    if (update != 0)
    {
        int32_t installed = 0;
        int32_t running = 0;
        int32_t auto_start = 0;
        int32_t owned = 0;
        (void)reach_deploy_retriever_query_state(&installed, &running, &auto_start, &owned, root);
        enable_retriever = installed != 0 ? auto_start : 1;
    }

    wchar_t version[64] = {};
    swprintf_s(version, L"%hs", REACH_VERSION_STRING);

    reach_deploy_swap_status status = reach_deploy_apply_machine_install(
        root, extract.c_str(), enable_retriever, migrate,
        user_sid.empty() ? nullptr : user_sid.c_str(), version, nullptr, nullptr);

    reach_deploy_remove_tree(extract.c_str());

    wchar_t self[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, self, MAX_PATH) > 0 &&
        GetModuleFileNameW(nullptr, self, MAX_PATH) < MAX_PATH)
    {
        std::wstring staging = std::wstring(root) + L"\\staging";
        if (_wcsnicmp(self, staging.c_str(), staging.size()) == 0)
        {
            (void)reach_deploy_cleanup_staging(root, self);
        }
    }

    if (status == REACH_DEPLOY_SWAP_OK)
    {
        return 0;
    }
    if (status == REACH_DEPLOY_SWAP_LOCKED)
    {
        return 10;
    }
    if (status == REACH_DEPLOY_SWAP_NO_SPACE)
    {
        return 11;
    }
    return 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t *, int)
{
    reach_diagnostics_log_install("installer");

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int32_t update = -1;
    int32_t retriever = 1;
    int32_t migrate = 0;
    std::wstring user_sid;
    for (int index = 1; argv != nullptr && index < argc; ++index)
    {
        if (lstrcmpW(argv[index], L"--elevated-install") == 0)
        {
            update = 0;
        }
        else if (lstrcmpW(argv[index], L"--elevated-update") == 0)
        {
            update = 1;
        }
        else if (lstrcmpW(argv[index], L"--retriever=1") == 0)
        {
            retriever = 1;
        }
        else if (lstrcmpW(argv[index], L"--retriever=0") == 0)
        {
            retriever = 0;
        }
        else if (lstrcmpW(argv[index], L"--migrate=1") == 0)
        {
            migrate = 1;
        }
        else if (lstrcmpW(argv[index], L"--migrate=0") == 0)
        {
            migrate = 0;
        }
        else if (lstrcmpW(argv[index], L"--user-sid=") == 0 ||
                 wcsncmp(argv[index], L"--user-sid=", 11) == 0)
        {
            user_sid = installer_wide(argv[index] + 11);
        }
    }
    if (argv != nullptr)
    {
        LocalFree(argv);
    }

    if (update >= 0)
    {
        return installer_cli(update, retriever, migrate, user_sid);
    }

    HANDLE mutex = CreateMutexW(nullptr, FALSE, REACH_INSTALLER_MUTEX);
    if (mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        MessageBoxW(nullptr, L"Reach setup is already running.", L"Reach",
                    MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND);
        CloseHandle(mutex);
        return 1;
    }

    int32_t result = installer_run_gui(instance);
    if (mutex != nullptr)
    {
        CloseHandle(mutex);
    }
    return result;
}