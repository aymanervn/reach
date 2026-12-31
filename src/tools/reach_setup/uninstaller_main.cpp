#include "setup_resources.h"
#include "setup_ui.h"

#include "reach/adapters/windows/deploy.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/shell_registration.h"

#include <shellapi.h>
#include <shlobj.h>
#include <windows.h>

#include <new>
#include <stdint.h>

#include <string>

static const wchar_t REACH_UNINSTALLER_MUTEX[] = L"Global\\ReachUninstallerInstance";

enum
{
    REACH_UNINSTALLER_PHASE_CONFIRM = 0,
    REACH_UNINSTALLER_PHASE_BUSY,
    REACH_UNINSTALLER_PHASE_DONE
};

struct uninstaller_work
{
    reach_setup_ui *ui;
    int32_t elevated;
    HANDLE wait_process;
    std::wstring root;
};

struct uninstaller_gui
{
    reach_setup_ui ui;
    int32_t is_elevated;
    int32_t installed;
    int32_t phase;
    std::wstring root;
    std::wstring version;
};

static int32_t uninstaller_path_under_dir(const wchar_t *path, const wchar_t *dir)
{
    if (path == nullptr || dir == nullptr || dir[0] == 0)
    {
        return 0;
    }
    size_t length = wcslen(dir);
    while (length > 0 && dir[length - 1] == L'\\')
    {
        --length;
    }
    if (length == 0 || _wcsnicmp(path, dir, length) != 0)
    {
        return 0;
    }
    return path[length] == L'\\' || path[length] == 0;
}

static void uninstaller_leave_install_cwd(void)
{
    wchar_t temp_dir[MAX_PATH] = {};
    DWORD length = GetTempPathW(MAX_PATH, temp_dir);
    if (length > 0 && length < MAX_PATH)
    {
        (void)SetCurrentDirectoryW(temp_dir);
    }
}

static int32_t uninstaller_relaunch_from_temp(const wchar_t *self, int32_t silent)
{
    wchar_t root[1024] = {};
    if (reach_deploy_query_installed(root, ARRAYSIZE(root), nullptr, 0) == 0 || root[0] == 0)
    {
        if (reach_deploy_default_root(root, ARRAYSIZE(root)) != REACH_OK || root[0] == 0)
        {
            return 0;
        }
    }
    if (!uninstaller_path_under_dir(self, root))
    {
        return 0;
    }

    wchar_t temp_dir[MAX_PATH] = {};
    DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);
    if (temp_length == 0 || temp_length >= MAX_PATH)
    {
        return 0;
    }

    std::wstring temp_exe(temp_dir);
    if (!temp_exe.empty() && temp_exe.back() != L'\\')
    {
        temp_exe += L'\\';
    }
    temp_exe += L"reach_uninstall_";
    temp_exe += std::to_wstring(GetCurrentProcessId());
    temp_exe += L"_";
    temp_exe += std::to_wstring(GetTickCount64());
    temp_exe += L".exe";

    if (!CopyFileW(self, temp_exe.c_str(), FALSE))
    {
        return 0;
    }

    const wchar_t *arguments = silent != 0 ? L"--from-temp --silent" : L"--from-temp";
    if (reach_deploy_run_process(temp_exe.c_str(), arguments, temp_dir, 0, 0, nullptr) != REACH_OK)
    {
        (void)DeleteFileW(temp_exe.c_str());
        return 0;
    }
    return 1;
}

static void uninstaller_schedule_temp_self_delete(const wchar_t *self)
{
    if (self == nullptr || self[0] == 0)
    {
        return;
    }

    wchar_t system_dir[MAX_PATH] = {};
    UINT system_length = GetSystemDirectoryW(system_dir, MAX_PATH);
    if (system_length == 0 || system_length >= MAX_PATH)
    {
        return;
    }

    wchar_t temp_dir[MAX_PATH] = {};
    DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);
    const wchar_t *working_dir = temp_length > 0 && temp_length < MAX_PATH ? temp_dir : system_dir;

    std::wstring cmd_exe = std::wstring(system_dir) + L"\\cmd.exe";
    std::wstring command = L"\"";
    command += cmd_exe;
    command += L"\" /d /c ping -n 2 127.0.0.1 >nul & del /f /q \"";
    command += self;
    command += L"\"";

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION info = {};
    if (CreateProcessW(cmd_exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, working_dir, &startup, &info))
    {
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
    }
}

static int32_t uninstaller_spawn_elevated(HANDLE *out_process)
{
    *out_process = nullptr;

    wchar_t self[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return 0;
    }

    wchar_t temp_dir[MAX_PATH] = {};
    DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);

    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = self;
    info.lpParameters = L"--elevated-uninstall";
    info.lpDirectory = temp_length > 0 && temp_length < MAX_PATH ? temp_dir : nullptr;
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info))
    {
        return GetLastError() == ERROR_CANCELLED ? 1 : 0;
    }
    *out_process = info.hProcess;
    return 2;
}

static void uninstaller_run_worker(uninstaller_work *work)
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
        wchar_t self[MAX_PATH] = {};
        DWORD length = GetModuleFileNameW(nullptr, self, MAX_PATH);
        const wchar_t *self_arg = length > 0 && length < MAX_PATH ? self : nullptr;
        auto progress = [](int32_t percent, const wchar_t *status, void *user)
        {
            reach_setup_ui_post_progress(reinterpret_cast<reach_setup_ui *>(user), percent, status);
        };
        exit_code = reach_deploy_apply_machine_uninstall(work->root.c_str(), self_arg, progress,
                                                         work->ui) == REACH_OK
                        ? 0
                        : 1;
    }

    if (exit_code == 0)
    {
        (void)reach_deploy_finish_user_uninstall(work->root.c_str(), work->elevated);

        reach_setup_ui_state state = {};
        state.title = L"Uninstall Reach";
        state.status = L"Reach has been uninstalled.";
        state.primary_text = L"Close";
        state.primary_enabled = 1;
        state.phase = REACH_UNINSTALLER_PHASE_DONE;
        reach_setup_ui_post_state(work->ui, new (std::nothrow) reach_setup_ui_state(state));
    }
    else
    {
        reach_setup_ui_state state = {};
        state.title = L"Uninstall Reach";
        state.status_error = 1;
        state.status = L"Reach could not be uninstalled.";
        state.primary_text = L"Close";
        state.primary_enabled = 1;
        state.phase = REACH_UNINSTALLER_PHASE_DONE;
        reach_setup_ui_post_state(work->ui, new (std::nothrow) reach_setup_ui_state(state));
    }

    delete work;
}

static DWORD WINAPI uninstaller_work_proc(void *parameter)
{
    uninstaller_run_worker(reinterpret_cast<uninstaller_work *>(parameter));
    return 0;
}

static void uninstaller_on_click(reach_setup_ui *ui, int32_t element, void *user)
{
    uninstaller_gui *gui = reinterpret_cast<uninstaller_gui *>(user);
    (void)element;

    if (ui->phase == REACH_UNINSTALLER_PHASE_BUSY)
    {
        return;
    }

    if (ui->phase == REACH_UNINSTALLER_PHASE_DONE || gui->installed == 0)
    {
        DestroyWindow(ui->window);
        return;
    }

    uninstaller_work *work = new (std::nothrow) uninstaller_work();
    if (work == nullptr)
    {
        return;
    }
    work->ui = ui;
    work->elevated = gui->is_elevated;
    work->root = gui->root;
    work->wait_process = nullptr;

    if (gui->is_elevated == 0)
    {
        HANDLE process = nullptr;
        int32_t spawn = uninstaller_spawn_elevated(&process);
        if (spawn == 1)
        {
            delete work;
            return;
        }
        if (spawn == 0)
        {
            delete work;
            return;
        }
        work->wait_process = process;
    }

    reach_setup_ui_state busy = {};
    busy.title = L"Uninstall Reach";
    busy.status = L"Uninstalling Reach...";
    busy.progress_visible = 1;
    busy.progress = -1;
    busy.busy = 1;
    busy.phase = REACH_UNINSTALLER_PHASE_BUSY;
    reach_setup_ui_set_state(ui, &busy);

    HANDLE thread = CreateThread(nullptr, 0, uninstaller_work_proc, work, 0, nullptr);
    if (thread == nullptr)
    {
        if (work->wait_process != nullptr)
        {
            CloseHandle(work->wait_process);
        }
        delete work;
        reach_setup_ui_state state = {};
        state.title = L"Uninstall Reach";
        state.status_error = 1;
        state.status = L"Reach could not be uninstalled.";
        state.primary_text = L"Close";
        state.primary_enabled = 1;
        state.phase = REACH_UNINSTALLER_PHASE_DONE;
        reach_setup_ui_set_state(ui, &state);
        return;
    }
    CloseHandle(thread);
}

static int32_t uninstaller_run_gui(HINSTANCE instance)
{
    uninstaller_gui gui = {};
    gui.ui.instance = instance;
    gui.ui.on_click = uninstaller_on_click;
    gui.ui.user = &gui;
    gui.is_elevated = reach_windows_process_elevated();
    gui.phase = REACH_UNINSTALLER_PHASE_CONFIRM;

    wchar_t root[1024] = {};
    wchar_t version[128] = {};
    gui.installed =
        reach_deploy_query_installed(root, ARRAYSIZE(root), version, ARRAYSIZE(version));
    if (gui.installed != 0)
    {
        gui.root = std::wstring(root);
        gui.version = std::wstring(version);
    }
    else
    {
        wchar_t default_root[1024] = {};
        if (reach_deploy_default_root(default_root, ARRAYSIZE(default_root)) == REACH_OK)
        {
            gui.root = std::wstring(default_root);
        }
    }

    reach_setup_ui_state state = {};
    state.title = L"Uninstall Reach";
    state.primary_text = gui.installed != 0 ? L"Uninstall Reach" : L"Close";
    state.primary_enabled = 1;
    state.primary_shield = gui.installed != 0 && gui.is_elevated == 0 ? 1 : 0;
    state.phase =
        gui.installed != 0 ? REACH_UNINSTALLER_PHASE_CONFIRM : REACH_UNINSTALLER_PHASE_DONE;
    if (gui.installed != 0)
    {
        if (!gui.version.empty())
        {
            state.subtitle = L"v" + gui.version;
        }
        reach_setup_card card = {};
        card.body =
            L"Removes Reach from this computer and restores Windows Explorer as your desktop "
            L"shell.";
        state.cards.push_back(card);
    }
    else
    {
        state.status = L"Reach is not installed on this computer.";
    }

    reach_setup_ui_state *initial = new (std::nothrow) reach_setup_ui_state(state);
    if (initial == nullptr)
    {
        return 1;
    }
    gui.ui.initial_state = initial;

    int32_t result = reach_setup_ui_run(&gui.ui);
    delete initial;
    return result;
}

static int32_t uninstaller_cli(int32_t elevated_uninstall, int32_t silent)
{
    wchar_t root[1024] = {};
    if (reach_deploy_query_installed(root, ARRAYSIZE(root), nullptr, 0) == 0 || root[0] == 0)
    {
        if (reach_deploy_default_root(root, ARRAYSIZE(root)) != REACH_OK)
        {
            return 1;
        }
    }

    int32_t is_elevated = reach_windows_process_elevated();
    wchar_t self[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return 1;
    }

    if (elevated_uninstall != 0)
    {
        uninstaller_leave_install_cwd();
        return reach_deploy_apply_machine_uninstall(root, self, nullptr, nullptr) == REACH_OK ? 0
                                                                                              : 1;
    }

    if (is_elevated == 0)
    {
        wchar_t temp_dir[MAX_PATH] = {};
        DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);

        SHELLEXECUTEINFOW info = {};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"runas";
        info.lpFile = self;
        info.lpParameters = L"--elevated-uninstall";
        info.lpDirectory = temp_length > 0 && temp_length < MAX_PATH ? temp_dir : nullptr;
        info.nShow = SW_HIDE;
        if (!ShellExecuteExW(&info))
        {
            return 1;
        }
        if (info.hProcess != nullptr)
        {
            WaitForSingleObject(info.hProcess, INFINITE);
            DWORD code = 1;
            (void)GetExitCodeProcess(info.hProcess, &code);
            CloseHandle(info.hProcess);
            if (code != 0)
            {
                return 1;
            }
        }
    }
    else
    {
        if (reach_deploy_apply_machine_uninstall(root, self, nullptr, nullptr) != REACH_OK)
        {
            return 1;
        }
    }

    (void)reach_deploy_finish_user_uninstall(root, is_elevated);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t *, int)
{
    reach_diagnostics_log_install("uninstaller");

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int32_t elevated_uninstall = 0;
    int32_t silent = 0;
    int32_t from_temp = 0;
    for (int index = 1; argv != nullptr && index < argc; ++index)
    {
        if (lstrcmpW(argv[index], L"--elevated-uninstall") == 0)
        {
            elevated_uninstall = 1;
        }
        else if (lstrcmpW(argv[index], L"--silent") == 0)
        {
            silent = 1;
        }
        else if (lstrcmpW(argv[index], L"--from-temp") == 0)
        {
            from_temp = 1;
        }
    }
    if (argv != nullptr)
    {
        LocalFree(argv);
    }

    wchar_t self[MAX_PATH] = {};
    DWORD self_length = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (elevated_uninstall == 0 && from_temp == 0 && self_length > 0 && self_length < MAX_PATH &&
        uninstaller_relaunch_from_temp(self, silent))
    {
        return 0;
    }
    if (from_temp != 0)
    {
        uninstaller_leave_install_cwd();
    }

    if (elevated_uninstall != 0 || silent != 0)
    {
        int32_t cli_result = uninstaller_cli(elevated_uninstall, silent);
        if (from_temp != 0 && self_length > 0 && self_length < MAX_PATH)
        {
            uninstaller_schedule_temp_self_delete(self);
        }
        return cli_result;
    }

    HANDLE mutex = CreateMutexW(nullptr, FALSE, REACH_UNINSTALLER_MUTEX);
    if (mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        MessageBoxW(nullptr, L"Reach uninstall is already running.", L"Reach",
                    MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND);
        CloseHandle(mutex);
        if (from_temp != 0 && self_length > 0 && self_length < MAX_PATH)
        {
            uninstaller_schedule_temp_self_delete(self);
        }
        return 1;
    }

    int32_t result = uninstaller_run_gui(instance);
    if (mutex != nullptr)
    {
        CloseHandle(mutex);
    }
    if (from_temp != 0 && self_length > 0 && self_length < MAX_PATH)
    {
        uninstaller_schedule_temp_self_delete(self);
    }
    return result;
}