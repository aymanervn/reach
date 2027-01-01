#include "reach/adapters/windows/app_adapters.h"
#include "reach/adapters/windows/render_adapters.h"
#include "reach_service_client_win32.h"
#include "reach/adapters/windows/reach_service_shared_state.h"
#include "reach/adapters/windows/reach_service_task.h"
#include "shell_access_win32.h"
#include "reach/adapters/windows/window_focus.h"
#include "reach/adapters/windows/window_query.h"
#include "window_restored_bounds_internal.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <wchar.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <new>
#include <thread>
#include <vector>

using reach_launcher_key = std::tuple<uint32_t, std::wstring, std::wstring>;
using reach_launcher_cache = std::map<reach_launcher_key, std::wstring>;

struct reach_window_manager
{
    reach_launcher_cache launchers;
    std::vector<reach_service_window_snapshot> helper_windows;
    int32_t dirty;
    CRITICAL_SECTION lock;
    int32_t lock_initialized;
    int32_t game_mode_active;
    int32_t has_shell_access;
    std::vector<HWND> hidden_windows;
    LONG helper_prompt_active;
    LONG helper_start_active;
    LONG helper_retry_suppressed_until;
    std::thread helper_start_thread;
    std::mutex helper_start_mutex;
    std::condition_variable helper_start_cv;
    int32_t helper_start_stop;
    int32_t helper_start_requested;
};

static const DWORD REACH_HELPER_RESTART_FAILED_COOLDOWN_MS = 5000;
static int32_t
reach_window_manager_is_store_frame_helper(const reach_service_window_snapshot &helper)
{
    return lstrcmpiW(helper.class_name, L"ApplicationFrameWindow") == 0;
}

static int32_t reach_window_manager_explorer_path(uint16_t *out_path, size_t out_count)
{
    if (out_path == nullptr || out_count == 0)
    {
        return 0;
    }

    out_path[0] = 0;
    wchar_t path[MAX_PATH] = {};
    UINT length = GetWindowsDirectoryW(path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathAppendW(path, L"explorer.exe"))
    {
        return 0;
    }
    return reach_copy_utf16(out_path, out_count, reinterpret_cast<const uint16_t *>(path)) ==
           REACH_OK;
}

static void reach_window_manager_icon_ref_for_helper(const reach_service_window_snapshot &helper,
                                                     uint16_t *out_icon_ref,
                                                     size_t out_icon_ref_count)
{
    if (out_icon_ref == nullptr || out_icon_ref_count == 0)
    {
        return;
    }

    out_icon_ref[0] = 0;
    if (helper.kind == REACH_SERVICE_WINDOW_SYSTEM_PROMPT)
    {
        SHSTOCKICONINFO shield = {};
        shield.cbSize = sizeof(shield);
        if (SUCCEEDED(SHGetStockIconInfo(SIID_SHIELD, SHGSI_ICONLOCATION, &shield)) &&
            _snwprintf_s(reinterpret_cast<wchar_t *>(out_icon_ref), out_icon_ref_count, _TRUNCATE,
                         L"%ls,%d", shield.szPath, shield.iIcon) > 0)
        {
            return;
        }
        out_icon_ref[0] = 0;
    }
    if (helper.kind == REACH_SERVICE_WINDOW_DIALOG &&
        reach_window_manager_explorer_path(out_icon_ref, out_icon_ref_count))
    {
        return;
    }
    if (helper.relaunch_icon[0])
    {
        reach_copy_utf16(out_icon_ref, out_icon_ref_count,
                         reinterpret_cast<const uint16_t *>(helper.relaunch_icon));
        return;
    }
    if (reach_window_manager_is_store_frame_helper(helper) ||
        reach_windows_packaged_aumid(reinterpret_cast<const uint16_t *>(helper.app_user_model_id)))
    {
        if (helper.app_user_model_id[0] != 0)
        {
            (void)_snwprintf_s(reinterpret_cast<wchar_t *>(out_icon_ref), out_icon_ref_count,
                               _TRUNCATE, L"shell:AppsFolder\\%ls", helper.app_user_model_id);
        }
        return;
    }
    if (helper.process_path[0] == 0)
    {
        return;
    }

    (void)reach_copy_utf16(out_icon_ref, out_icon_ref_count,
                           reinterpret_cast<const uint16_t *>(helper.process_path));
}

static const reach_service_window_snapshot *
reach_window_manager_find_helper_window(const reach_window_manager *manager, uintptr_t window_id)
{
    if (manager == nullptr || window_id == 0)
    {
        return nullptr;
    }

    for (const reach_service_window_snapshot &snapshot : manager->helper_windows)
    {
        if (snapshot.window == static_cast<uint64_t>(window_id))
        {
            return &snapshot;
        }
    }
    return nullptr;
}

static void reach_window_manager_lock(const reach_window_manager *manager)
{
    if (manager != nullptr && manager->lock_initialized)
    {
        EnterCriticalSection(&const_cast<reach_window_manager *>(manager)->lock);
    }
}

static void reach_window_manager_unlock(const reach_window_manager *manager)
{
    if (manager != nullptr && manager->lock_initialized)
    {
        LeaveCriticalSection(&const_cast<reach_window_manager *>(manager)->lock);
    }
}

static void reach_window_manager_fill_request_identity(const reach_window_manager *manager,
                                                       uintptr_t window_id,
                                                       reach_service_request *request)
{
    if (request == nullptr)
    {
        return;
    }

    request->window = static_cast<uint64_t>(window_id);
    reach_window_manager_lock(manager);
    const reach_service_window_snapshot *snapshot =
        reach_window_manager_find_helper_window(manager, window_id);
    if (snapshot != nullptr)
    {
        request->process_id = snapshot->process_id;
        request->thread_id = snapshot->thread_id;
        lstrcpynW(request->class_name, snapshot->class_name, 128);
    }
    reach_window_manager_unlock(manager);
}

static reach_result reach_window_manager_send_helper(reach_window_manager *manager,
                                                     reach_service_command command,
                                                     uintptr_t window_id)
{
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }

    reach_service_request request = {};
    request.version = reach_service_protocol_version();
    request.command = command;
    reach_window_manager_fill_request_identity(manager, window_id, &request);

    return reach_service_send_request(&request, nullptr);
}

static reach_result reach_window_manager_restack(reach_window_manager *manager,
                                                 const reach_window_restack_request *request)
{
    if (manager == nullptr || request == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (request->lower_count > INT32_MAX || request->raise_count > INT32_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    size_t total = request->lower_count + request->raise_count;
    if (total == 0 || total > INT32_MAX ||
        (request->lower_count > 0 &&
         (request->lower_reference == 0 || request->lower_windows == nullptr)) ||
        (request->raise_count > 0 && request->raise_windows == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }

    reach_service_request service_request = {};
    service_request.version = reach_service_protocol_version();
    service_request.command = REACH_SERVICE_COMMAND_RESTACK;
    service_request.window = request->lower_reference;
    service_request.lower_count = static_cast<uint32_t>(request->lower_count);
    service_request.raise_count = static_cast<uint32_t>(request->raise_count);
    if ((request->flags & REACH_WINDOW_RESTACK_RESTORE_TOP) != 0)
    {
        service_request.restack_flags |= REACH_SERVICE_RESTACK_RESTORE_TOP;
    }
    if ((request->flags & REACH_WINDOW_RESTACK_KEEP_FOCUS) != 0)
    {
        service_request.restack_flags |= REACH_SERVICE_RESTACK_KEEP_FOCUS;
    }
    std::vector<uint64_t> targets(total);
    for (size_t index = 0; index < request->lower_count; ++index)
    {
        targets[index] = request->lower_windows[index];
    }
    for (size_t index = 0; index < request->raise_count; ++index)
    {
        targets[request->lower_count + index] = request->raise_windows[index];
    }
    return reach_service_send_request(&service_request, nullptr, targets.data());
}

static int32_t
reach_window_manager_privileged_control_available(const reach_window_manager *manager)
{
    if (manager != nullptr && reach_service_shared_reader_connected())
    {
        InterlockedExchange(
            &const_cast<reach_window_manager *>(manager)->helper_retry_suppressed_until, 0);
        return 1;
    }
    return reach_service_shared_reader_connected();
}

static int32_t reach_window_manager_retry_suppressed(const reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return 0;
    }

    LONG suppressed_until = InterlockedCompareExchange(
        &const_cast<reach_window_manager *>(manager)->helper_retry_suppressed_until, 0, 0);
    if (suppressed_until == 0)
    {
        return 0;
    }
    DWORD now = GetTickCount();
    return static_cast<LONG>(now - static_cast<DWORD>(suppressed_until)) < 0;
}

static void reach_window_manager_suppress_helper_retry(reach_window_manager *manager,
                                                       DWORD cooldown_ms)
{
    if (manager != nullptr)
    {
        InterlockedExchange(&manager->helper_retry_suppressed_until,
                            static_cast<LONG>(GetTickCount() + cooldown_ms));
    }
}

static reach_result reach_window_manager_sibling_path(const wchar_t *filename, wchar_t *path,
                                                      size_t path_count)
{
    if (filename == nullptr || filename[0] == 0 || path == nullptr || path_count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(path_count));
    if (length == 0 || length >= path_count)
    {
        return REACH_ERROR;
    }
    if (!PathRemoveFileSpecW(path) || !PathAppendW(path, filename))
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

static reach_result reach_window_manager_repair_privileged_control(void)
{
    wchar_t reachctl_path[MAX_PATH] = {};
    if (reach_window_manager_sibling_path(L"reachctl.exe", reachctl_path, MAX_PATH) != REACH_OK)
    {
        return REACH_ERROR;
    }

    wchar_t user_id[192] = {};
    if (reach_service_current_user_id(user_id, 192) != REACH_OK)
    {
        return REACH_ERROR;
    }
    wchar_t arguments[256] = {};
    swprintf_s(arguments, L"--install-service --user-id %ls", user_id);

    SHELLEXECUTEINFOW execute = {};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOCLOSEPROCESS;
    execute.lpVerb = L"runas";
    execute.lpFile = reachctl_path;
    execute.lpParameters = arguments;
    execute.nShow = SW_HIDE;
    if (!ShellExecuteExW(&execute) || execute.hProcess == nullptr)
    {
        return REACH_ERROR;
    }

    DWORD wait = WaitForSingleObject(execute.hProcess, INFINITE);
    DWORD exit_code = 1;
    if (wait == WAIT_OBJECT_0)
    {
        (void)GetExitCodeProcess(execute.hProcess, &exit_code);
    }
    CloseHandle(execute.hProcess);
    return wait == WAIT_OBJECT_0 && exit_code == 0 ? REACH_OK : REACH_ERROR;
}

struct reach_window_manager_prompt_owner_state
{
    DWORD process_id;
    HWND window;
};

static BOOL CALLBACK reach_window_manager_find_prompt_owner(HWND window, LPARAM parameter)
{
    reach_window_manager_prompt_owner_state *state =
        reinterpret_cast<reach_window_manager_prompt_owner_state *>(parameter);
    if (state == nullptr || window == nullptr || !IsWindowVisible(window))
    {
        return TRUE;
    }

    DWORD process_id = 0;
    (void)GetWindowThreadProcessId(window, &process_id);
    if (process_id != state->process_id)
    {
        return TRUE;
    }

    wchar_t class_name[64] = {};
    GetClassNameW(window, class_name, 64);
    if (lstrcmpW(class_name, L"ReachPlatformWindow") == 0)
    {
        state->window = window;
        return FALSE;
    }
    return TRUE;
}

static HWND reach_window_manager_prompt_owner(void)
{
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        reach_window_manager_prompt_owner_state state = {};
        state.process_id = GetCurrentProcessId();
        (void)EnumWindows(reach_window_manager_find_prompt_owner, reinterpret_cast<LPARAM>(&state));
        if (state.window != nullptr)
        {
            return state.window;
        }
        Sleep(20);
    }
    return nullptr;
}

static int32_t reach_window_manager_confirm_privileged_control_repair(reach_window_manager *manager)
{
    if (manager == nullptr || InterlockedCompareExchange(&manager->helper_prompt_active, 1, 0) != 0)
    {
        return 0;
    }

    HWND owner = reach_window_manager_prompt_owner();
    (void)reach_window_take_foreground_any_thread(owner, REACH_WINDOW_FOCUS_RAISE);
    int response = MessageBoxW(
        owner,
        L"Reach's privileged helper task is missing or points to a different installation. "
        L"Repairing it requires administrator approval.",
        L"Reach",
        MB_ICONWARNING | MB_OKCANCEL | MB_DEFBUTTON1 | MB_SETFOREGROUND | MB_TOPMOST |
            MB_TASKMODAL);
    InterlockedExchange(&manager->helper_prompt_active, 0);
    return response == IDOK;
}

static reach_result reach_window_manager_start_privileged_control(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (reach_window_manager_retry_suppressed(manager) ||
        InterlockedCompareExchange(&manager->helper_start_active, 1, 0) != 0)
    {
        return REACH_ERROR;
    }

    wchar_t helper_path[MAX_PATH] = {};
    reach_result result = REACH_ERROR;

    int32_t helper_path_ok =
        reach_window_manager_sibling_path(L"reachService.exe", helper_path, MAX_PATH) == REACH_OK;

    int32_t task_valid = helper_path_ok && reach_service_task_valid(helper_path);

    if (!task_valid)
    {
        if (helper_path_ok && reach_window_manager_confirm_privileged_control_repair(manager))
        {
            result = reach_window_manager_repair_privileged_control();

            task_valid = result == REACH_OK && reach_service_task_valid(helper_path);
        }
    }

    if (task_valid)
    {
        result = reach_service_task_run();
    }

    InterlockedExchange(&manager->helper_start_active, 0);

    if (result != REACH_OK)
    {
        reach_window_manager_suppress_helper_retry(manager,
                                                   REACH_HELPER_RESTART_FAILED_COOLDOWN_MS);
    }

    return result;
}

static void reach_window_manager_request_privileged_control_start(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(manager->helper_start_mutex);
        if (manager->helper_start_stop)
        {
            return;
        }
        manager->helper_start_requested = 1;
    }
    manager->helper_start_cv.notify_one();
}

static void reach_window_manager_privileged_control_thread(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return;
    }

    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(manager->helper_start_mutex);
            manager->helper_start_cv.wait(
                lock, [manager]()
                { return manager->helper_start_stop || manager->helper_start_requested; });
            if (manager->helper_start_stop)
            {
                return;
            }
            manager->helper_start_requested = 0;
        }
        (void)reach_window_manager_start_privileged_control(manager);
    }
}

static bool reach_window_manager_launcher_candidate(const reach_service_window_snapshot &window)
{
    return (window.kind == REACH_SERVICE_WINDOW_APP ||
            window.kind == REACH_SERVICE_WINDOW_MINIMIZED_APP) &&
           !reach_window_manager_is_store_frame_helper(window) && !window.relaunch_arguments[0] &&
           window.process_path[0] && window.app_user_model_id[0];
}

static reach_launcher_key
reach_window_manager_launcher_key(const reach_service_window_snapshot &window)
{
    return {window.process_id, window.process_path, window.app_user_model_id};
}

static reach_launcher_cache
reach_window_manager_resolve_launchers(reach_window_manager *manager,
                                       const std::vector<reach_service_window_snapshot> &windows)
{
    reach_launcher_cache result;
    for (const auto &window : windows)
    {
        if (!reach_window_manager_launcher_candidate(window))
            continue;
        auto inserted = result.try_emplace(reach_window_manager_launcher_key(window));
        if (!inserted.second)
            continue;
        auto &entry = *inserted.first;
        reach_window_manager_lock(manager);
        auto cached = manager->launchers.find(entry.first);
        bool found = cached != manager->launchers.end();
        if (found)
            entry.second = cached->second;
        reach_window_manager_unlock(manager);
        if (!found)
        {
            uint16_t path[REACH_APPLICATION_TEXT_CAPACITY] = {};
            if (reach_windows_verified_launcher(
                    window.process_id, reinterpret_cast<const uint16_t *>(window.process_path),
                    reinterpret_cast<const uint16_t *>(window.app_user_model_id), path))
                entry.second = reinterpret_cast<const wchar_t *>(path);
        }
    }
    return result;
}

static void reach_window_manager_copy_shared_windows(reach_window_manager *manager,
                                                     int32_t mark_dirty)
{
    if (manager == nullptr)
    {
        return;
    }

    std::vector<reach_service_window_snapshot> windows;
    uint32_t count = 0;
    for (;;)
    {
        if (reach_service_shared_copy_windows(windows.data(), (uint32_t)windows.size(), &count) !=
            REACH_OK)
            return;
        if (count <= windows.size())
            break;
        windows.resize(count);
    }
    windows.resize(count);
    windows.erase(std::remove_if(windows.begin(), windows.end(),
                                 [](const auto &window) { return !window.include_in_switcher; }),
                  windows.end());
    reach_launcher_cache launchers;
    if (mark_dirty)
        launchers = reach_window_manager_resolve_launchers(manager, windows);
    reach_window_manager_lock(manager);
    if (mark_dirty)
        manager->launchers.swap(launchers);
    manager->helper_windows.swap(windows);
    manager->dirty = mark_dirty ? 1 : 0;
    reach_window_manager_unlock(manager);
}

static void reach_window_manager_copy_shared_game_mode(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return;
    }

    int32_t active = 0;
    (void)reach_service_shared_copy_game_mode(&active);

    reach_window_manager_lock(manager);
    manager->game_mode_active = active ? 1 : 0;
    manager->dirty = 1;
    reach_window_manager_unlock(manager);
}

static void reach_window_manager_shared_callback_on_worker(void *user,
                                                           reach_service_shared_reader_event event)
{
    reach_window_manager *manager = static_cast<reach_window_manager *>(user);
    if (manager == nullptr)
    {
        return;
    }

    if (event == REACH_SERVICE_SHARED_EVENT_CONNECTED)
    {
        reach_window_manager_copy_shared_windows(manager, 1);
        reach_window_manager_copy_shared_game_mode(manager);
        return;
    }

    if (event == REACH_SERVICE_SHARED_EVENT_WINDOWS_CHANGED)
    {
        reach_window_manager_copy_shared_windows(manager, 1);
        return;
    }

    if (event == REACH_SERVICE_SHARED_EVENT_GAME_MODE_CHANGED)
    {
        reach_window_manager_copy_shared_game_mode(manager);
        return;
    }

    if (event == REACH_SERVICE_SHARED_EVENT_DISCONNECTED)
    {
        reach_window_manager_lock(manager);
        manager->helper_windows.clear();
        manager->launchers.clear();
        manager->game_mode_active = 0;
        manager->dirty = 1;
        reach_window_manager_unlock(manager);
        reach_window_manager_request_privileged_control_start(manager);
    }
}

struct reach_window_manager_cloak_call
{
    HWND window;
    BOOL cloaked;
};

static HRESULT reach_window_manager_cloak(const reach_shell_access *access, void *context)
{
    (void)access;
    const reach_window_manager_cloak_call *call =
        static_cast<const reach_window_manager_cloak_call *>(context);
    return reach_shell_access_cloak(call->window, call->cloaked);
}

static reach_result reach_window_manager_show_hidden(HWND window)
{
    reach_window_manager_cloak_call call = {window, FALSE};
    const HRESULT result = reach_shell_access_run_any_thread(reach_window_manager_cloak, &call);
    if (FAILED(result) && IsWindow(window))
    {
        char line[96] = {};
        snprintf(line, sizeof(line), "hidden window not shown window=0x%llx hr=0x%08lx",
                 (unsigned long long)reinterpret_cast<uintptr_t>(window), (unsigned long)result);
        reach_log_error(line);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static BOOL CALLBACK reach_window_manager_show_leftover(HWND window, LPARAM parameter)
{
    (void)parameter;
    DWORD cloaked = 0;
    if (IsWindowVisible(window) && !reach_window_is_store_frame(window) &&
        SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked == DWM_CLOAKED_SHELL)
    {
        (void)reach_window_manager_show_hidden(window);
    }
    return TRUE;
}

static reach_result reach_window_manager_set_window_hidden(reach_window_manager *manager,
                                                           reach_window_id window_id,
                                                           int32_t hidden)
{
    const HWND window = reinterpret_cast<HWND>(window_id);
    if (manager == nullptr || window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const uint64_t shared_id = static_cast<uint64_t>(window_id);
    const auto entry =
        std::find(manager->hidden_windows.begin(), manager->hidden_windows.end(), window);
    const int32_t is_hidden = entry != manager->hidden_windows.end();
    if (is_hidden == (hidden != 0))
    {
        return REACH_OK;
    }
    if (!hidden)
    {
        manager->hidden_windows.erase(entry);
        const reach_result result = reach_window_manager_show_hidden(window);
        (void)reach_service_shared_set_window_hidden(shared_id, 0);
        return result;
    }
    if (!manager->has_shell_access ||
        reach_service_shared_set_window_hidden(shared_id, 1) != REACH_OK)
    {
        return REACH_ERROR;
    }
    reach_window_manager_cloak_call call = {window, TRUE};
    const HRESULT result = reach_shell_access_run_any_thread(reach_window_manager_cloak, &call);
    if (FAILED(result))
    {
        (void)reach_service_shared_set_window_hidden(shared_id, 0);
        return REACH_ERROR;
    }
    manager->hidden_windows.push_back(window);
    return REACH_OK;
}

static reach_result reach_window_manager_hold_presses(reach_window_manager *manager,
                                                      const reach_rect_i32 *areas, size_t count)
{
    if (manager == nullptr || (areas == nullptr && count > 0) ||
        count > REACH_SERVICE_MAX_PRESS_AREAS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_service_press_area held[REACH_SERVICE_MAX_PRESS_AREAS] = {};
    for (size_t index = 0; index < count; ++index)
    {
        held[index] = {areas[index].left, areas[index].top, areas[index].right,
                       areas[index].bottom};
    }
    return reach_service_shared_publish_press_areas(held, static_cast<uint32_t>(count));
}

static reach_result reach_window_manager_start(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    manager->dirty = 1;
    if (!manager->has_shell_access)
    {
        const HRESULT access = reach_shell_access_acquire_any_thread();
        manager->has_shell_access = SUCCEEDED(access);
        if (manager->has_shell_access)
        {
            EnumWindows(reach_window_manager_show_leftover, 0);
        }
        else
        {
            char line[80] = {};
            snprintf(line, sizeof(line), "windows cannot be hidden hr=0x%08lx",
                     (unsigned long)access);
            reach_log_error(line);
        }
    }
    (void)reach_service_shared_reader_subscribe(reach_window_manager_shared_callback_on_worker,
                                                manager);
    reach_window_manager_copy_shared_windows(manager, 1);
    reach_window_manager_copy_shared_game_mode(manager);
    try
    {
        manager->helper_start_thread =
            std::thread(reach_window_manager_privileged_control_thread, manager);
        reach_window_manager_request_privileged_control_start(manager);
    }
    catch (...)
    {
        reach_window_manager_suppress_helper_retry(manager,
                                                   REACH_HELPER_RESTART_FAILED_COOLDOWN_MS);
    }
    return REACH_OK;
}

static reach_result reach_window_manager_stop(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    while (!manager->hidden_windows.empty())
    {
        (void)reach_window_manager_set_window_hidden(
            manager, reinterpret_cast<reach_window_id>(manager->hidden_windows.back()), 0);
    }
    if (manager->has_shell_access)
    {
        reach_shell_access_release_any_thread();
        manager->has_shell_access = 0;
    }

    {
        std::lock_guard<std::mutex> lock(manager->helper_start_mutex);
        manager->helper_start_stop = 1;
        manager->helper_start_requested = 0;
    }
    manager->helper_start_cv.notify_one();
    if (manager->helper_start_thread.joinable())
    {
        manager->helper_start_thread.join();
    }

    reach_window_manager_lock(manager);
    manager->helper_windows.clear();
    manager->launchers.clear();
    manager->game_mode_active = 0;
    manager->dirty = 0;
    reach_window_manager_unlock(manager);
    reach_service_shared_reader_unsubscribe(manager);
    return REACH_OK;
}

static reach_result reach_window_manager_refresh(reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (reach_service_shared_reader_connected())
    {
        reach_window_manager_copy_shared_windows(manager, 0);
    }
    else
    {
        reach_window_manager_lock(manager);
        manager->dirty = 0;
        reach_window_manager_unlock(manager);
    }
    return REACH_OK;
}

static int32_t reach_window_manager_game_mode_active(const reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return 0;
    }

    reach_window_manager_lock(manager);
    int32_t active = manager->game_mode_active;
    reach_window_manager_unlock(manager);
    return active;
}

static int32_t reach_window_manager_needs_refresh(const reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return 0;
    }

    reach_window_manager_lock(manager);
    int32_t dirty = manager->dirty;
    reach_window_manager_unlock(manager);
    return dirty;
}

static size_t reach_window_manager_window_count(const reach_window_manager *manager)
{
    if (manager == nullptr)
    {
        return 0;
    }
    reach_window_manager_lock(manager);
    size_t count = manager->helper_windows.size();
    reach_window_manager_unlock(manager);
    return count;
}

static reach_result reach_window_manager_window_at(const reach_window_manager *manager,
                                                   size_t index, reach_window_snapshot *out_window)
{
    if (manager == nullptr || out_window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_window_manager_lock(manager);
    if (index >= manager->helper_windows.size())
    {
        reach_window_manager_unlock(manager);
        return REACH_INVALID_ARGUMENT;
    }

    const reach_service_window_snapshot &helper = manager->helper_windows[index];
    reach_window_snapshot snapshot = {};
    snapshot.id = static_cast<uintptr_t>(helper.window);
    snapshot.process_id = static_cast<reach_process_id>(helper.process_id);
    (void)reach_copy_utf16(snapshot.title, 260, reinterpret_cast<const uint16_t *>(helper.title));
    if (!reach_window_manager_is_store_frame_helper(helper))
    {
        uint16_t runtime_path[260] = {};
        if (helper.kind == REACH_SERVICE_WINDOW_DIALOG &&
            reach_window_manager_explorer_path(runtime_path, 260))
        {
            (void)reach_application_identity_add_runtime_path(&snapshot.identity, runtime_path);
        }
        else
        {
            (void)reach_application_identity_add_runtime_path(
                &snapshot.identity, reinterpret_cast<const uint16_t *>(helper.process_path));
        }
    }
    if (reach_window_manager_launcher_candidate(helper))
    {
        auto launcher = manager->launchers.find(reach_window_manager_launcher_key(helper));
        if (launcher != manager->launchers.end() && !launcher->second.empty())
            (void)reach_application_identity_add_runtime_path(
                &snapshot.identity, reinterpret_cast<const uint16_t *>(launcher->second.c_str()));
    }
    reach_window_manager_icon_ref_for_helper(helper, snapshot.icon_ref, 260);
    if (helper.kind == REACH_SERVICE_WINDOW_APP ||
        helper.kind == REACH_SERVICE_WINDOW_MINIMIZED_APP)
    {
        if (reach_windows_packaged_aumid(
                reinterpret_cast<const uint16_t *>(helper.app_user_model_id)))
        {
            if (_snwprintf_s(reinterpret_cast<wchar_t *>(snapshot.relaunch.path), 260, _TRUNCATE,
                             L"shell:AppsFolder\\%ls", helper.app_user_model_id) > 0)
                snapshot.relaunch.kind = REACH_APPLICATION_LAUNCH_PACKAGED;
        }
        else if (!reach_window_manager_is_store_frame_helper(helper))
        {
            if (!helper.relaunch_icon[0])
                reach_windows_window_icon_ref(helper.window, helper.process_id,
                                              snapshot.window_icon_ref, 80);
            if (helper.relaunch_arguments[0] && helper.process_path[0])
            {
                snapshot.relaunch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
                reach_copy_utf16(snapshot.relaunch.path, 260,
                                 reinterpret_cast<const uint16_t *>(helper.process_path));
                reach_copy_utf16(snapshot.relaunch.arguments, 260,
                                 reinterpret_cast<const uint16_t *>(helper.relaunch_arguments));
            }
        }
    }
    snapshot.visible = helper.visible;
    snapshot.maximized = helper.maximized;
    snapshot.minimized = helper.iconic;
    snapshot.fullscreen = helper.fullscreen;
    snapshot.fullscreen_game = helper.fullscreen_game;
    snapshot.system_prompt = helper.kind == REACH_SERVICE_WINDOW_SYSTEM_PROMPT;
    snapshot.dialog =
        helper.kind == REACH_SERVICE_WINDOW_DIALOG || lstrcmpiW(helper.class_name, L"#32770") == 0;
    snapshot.owner_window = static_cast<reach_window_id>(helper.owner_window);
    snapshot.topmost = helper.topmost;
    snapshot.behind_desktop = helper.behind_desktop;
    (void)reach_copy_utf16(snapshot.identity.app_user_model_id, 260,
                           reinterpret_cast<const uint16_t *>(helper.app_user_model_id));
    *out_window = snapshot;
    reach_window_manager_unlock(manager);
    return REACH_OK;
}

static reach_rect_f32 reach_windows_rect_f32(RECT rect)
{
    return {(float)rect.left, (float)rect.top, (float)(rect.right - rect.left),
            (float)(rect.bottom - rect.top)};
}

static reach_result reach_window_manager_frame_bounds(const reach_window_manager *manager,
                                                      reach_window_id window_id,
                                                      reach_rect_f32 *out_bounds)
{
    if (manager == nullptr || out_bounds == nullptr || window_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_bounds = {};

    HWND hwnd = reinterpret_cast<HWND>(window_id);
    if (!IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }

    RECT frame = {};
    if (IsIconic(hwnd))
    {
        reach_rect_f32 restored_window = {};
        return reach_windows_restored_bounds(window_id, &restored_window, out_bounds) ? REACH_OK
                                                                                      : REACH_ERROR;
    }
    else if (FAILED(
                 DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
             !GetWindowRect(hwnd, &frame))
    {
        return REACH_ERROR;
    }

    out_bounds->x = (float)frame.left;
    out_bounds->y = (float)frame.top;
    out_bounds->width = (float)(frame.right - frame.left);
    out_bounds->height = (float)(frame.bottom - frame.top);
    return REACH_OK;
}

static reach_result reach_window_manager_outer_bounds(const reach_window_manager *manager,
                                                      reach_window_id window_id,
                                                      reach_rect_f32 *out_bounds)
{
    if (manager == nullptr || out_bounds == nullptr || window_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_bounds = {};

    HWND hwnd = reinterpret_cast<HWND>(window_id);
    RECT rect = {};
    if (!IsWindow(hwnd) || IsIconic(hwnd) || !GetWindowRect(hwnd, &rect))
    {
        return REACH_ERROR;
    }

    out_bounds->x = (float)rect.left;
    out_bounds->y = (float)rect.top;
    out_bounds->width = (float)(rect.right - rect.left);
    out_bounds->height = (float)(rect.bottom - rect.top);
    return REACH_OK;
}

static_assert((uint32_t)REACH_WINDOW_PLACE_POSITION == REACH_SERVICE_PLACE_POSITION &&
                  (uint32_t)REACH_WINDOW_PLACE_SPOT == REACH_SERVICE_PLACE_SPOT &&
                  (uint32_t)REACH_WINDOW_PLACE_FREE == REACH_SERVICE_PLACE_FREE &&
                  (uint32_t)REACH_WINDOW_PLACE_MAXIMIZE == REACH_SERVICE_PLACE_MAXIMIZE &&
                  (uint32_t)REACH_WINDOW_PLACE_STACK_BEHIND == REACH_SERVICE_PLACE_STACK_BEHIND &&
                  (uint32_t)REACH_WINDOW_PLACE_STACK_FRONT == REACH_SERVICE_PLACE_STACK_FRONT &&
                  (uint32_t)REACH_WINDOW_PLACE_END == REACH_SERVICE_PLACE_END &&
                  (uint32_t)REACH_WINDOW_PLACE_CLEAR == REACH_SERVICE_PLACE_CLEAR &&
                  (uint32_t)REACH_WINDOW_PLACE_DROPPED == REACH_SERVICE_PLACE_DROPPED &&
                  (uint32_t)REACH_WINDOW_PLACE_EDGE_COLOR == REACH_SERVICE_PLACE_EDGE_COLOR &&
                  (uint32_t)REACH_WINDOW_PLACE_WORK_AREA == REACH_SERVICE_PLACE_WORK_AREA,
              "window placement flags match the service protocol");
static_assert(REACH_WINDOW_MAX_PLACEMENTS == REACH_SERVICE_MAX_PLACEMENTS,
              "window placement capacity matches the service protocol");

static reach_service_window_placement
reach_window_manager_service_placement(const reach_window_placement *placement)
{
    reach_service_window_placement out = {};
    out.window = static_cast<uint64_t>(placement->window);
    out.reference = static_cast<uint64_t>(placement->reference);
    out.x = static_cast<int32_t>(placement->bounds.x);
    out.y = static_cast<int32_t>(placement->bounds.y);
    out.width = static_cast<int32_t>(placement->bounds.width);
    out.height = static_cast<int32_t>(placement->bounds.height);
    out.flags = placement->flags;
    out.edge_color = RGB(static_cast<BYTE>(placement->edge_color.r * 255.0f + 0.5f),
                         static_cast<BYTE>(placement->edge_color.g * 255.0f + 0.5f),
                         static_cast<BYTE>(placement->edge_color.b * 255.0f + 0.5f));
    return out;
}

static reach_result reach_window_manager_stream_windows(reach_window_manager *manager,
                                                        const reach_window_placement *placements,
                                                        size_t count)
{
    if (manager == nullptr || placements == nullptr || count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_service_window_placement batch[REACH_SERVICE_MAX_PLACEMENTS] = {};
    size_t offset = 0;
    while (offset < count)
    {
        uint32_t batch_count = 0;
        while (offset < count && batch_count < REACH_SERVICE_MAX_PLACEMENTS)
        {
            if (placements[offset].window != 0 ||
                (placements[offset].flags & REACH_WINDOW_PLACE_WORK_AREA) != 0)
            {
                batch[batch_count++] = reach_window_manager_service_placement(&placements[offset]);
            }
            ++offset;
        }
        if (batch_count == 0)
        {
            continue;
        }
        reach_result result = reach_service_shared_publish_placements(batch, batch_count);
        if (result != REACH_OK)
        {
            return result;
        }
    }

    return REACH_OK;
}

static reach_result
reach_window_manager_request_placements(reach_service_command command,
                                        const reach_service_window_placement *placements,
                                        size_t count, reach_window_placement_result *out_results)
{
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }
    reach_service_request request = {};
    request.version = reach_service_protocol_version();
    request.command = command;
    request.placement_count = static_cast<uint32_t>(count);
    memcpy(request.placements, placements, count * sizeof(placements[0]));

    reach_service_response response = {};
    reach_result result = reach_service_send_request(&request, &response);
    for (size_t index = 0; index < count && index < response.placement_count; ++index)
    {
        const reach_service_placement_result &source = response.placements[index];
        reach_window_placement_result *target = &out_results[index];
        target->window = static_cast<reach_window_id>(source.window);
        target->result = static_cast<reach_result>(source.result);
        target->frame = {static_cast<float>(source.x), static_cast<float>(source.y),
                         static_cast<float>(source.width), static_cast<float>(source.height)};
        target->own_frame = {static_cast<float>(source.own_x), static_cast<float>(source.own_y),
                             static_cast<float>(source.own_width),
                             static_cast<float>(source.own_height)};
        target->minimum_width = source.minimum_width;
        target->minimum_height = source.minimum_height;
        target->resizable = source.resizable;
    }
    return result;
}

struct reach_window_manager_snap_call
{
    HWND window;
    RECT frame;
};

static HRESULT reach_window_manager_snap(const reach_shell_access *access, void *context)
{
    (void)access;
    const reach_window_manager_snap_call *call =
        static_cast<const reach_window_manager_snap_call *>(context);
    return reach_shell_access_snap(call->window, &call->frame);
}

static void reach_window_manager_mark_snapped(const reach_window_manager *manager,
                                              reach_service_window_placement *placement)
{
    const HWND window = reinterpret_cast<HWND>(static_cast<uintptr_t>(placement->window));
    if (!manager->has_shell_access || (placement->flags & REACH_SERVICE_PLACE_SPOT) == 0 ||
        IsIconic(window) || (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) == 0)
    {
        return;
    }
    reach_window_manager_snap_call call = {window,
                                           {placement->x, placement->y,
                                            placement->x + placement->width,
                                            placement->y + placement->height}};
    if (SUCCEEDED(reach_shell_access_run_any_thread(reach_window_manager_snap, &call)))
    {
        placement->flags |= REACH_SERVICE_PLACE_SNAPPED;
    }
}

static reach_result reach_window_manager_place_windows(reach_window_manager *manager,
                                                       const reach_window_placement *placements,
                                                       size_t count,
                                                       reach_window_placement_result *out_results)
{
    if (manager == nullptr || placements == nullptr || out_results == nullptr || count == 0 ||
        count > REACH_SERVICE_MAX_PLACEMENTS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_service_window_placement batch[REACH_SERVICE_MAX_PLACEMENTS] = {};
    for (size_t index = 0; index < count; ++index)
    {
        batch[index] = reach_window_manager_service_placement(&placements[index]);
        out_results[index] = {};
        out_results[index].window = placements[index].window;
        out_results[index].result = REACH_ERROR;
    }
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }
    for (size_t index = 0; index < count; ++index)
    {
        reach_window_manager_mark_snapped(manager, &batch[index]);
    }
    return reach_window_manager_request_placements(REACH_SERVICE_COMMAND_PLACE, batch, count,
                                                   out_results);
}

static reach_result reach_window_manager_measure_windows(reach_window_manager *manager,
                                                         const reach_window_id *windows,
                                                         size_t count,
                                                         reach_window_placement_result *out_results)
{
    if (manager == nullptr || windows == nullptr || out_results == nullptr || count == 0 ||
        count > REACH_SERVICE_MAX_PLACEMENTS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_service_window_placement batch[REACH_SERVICE_MAX_PLACEMENTS] = {};
    for (size_t index = 0; index < count; ++index)
    {
        batch[index].window = static_cast<uint64_t>(windows[index]);
        out_results[index] = {};
        out_results[index].window = windows[index];
        out_results[index].result = REACH_ERROR;
    }
    return reach_window_manager_request_placements(REACH_SERVICE_COMMAND_MEASURE, batch, count,
                                                   out_results);
}

static reach_result reach_window_manager_activate(reach_window_manager *manager,
                                                  uintptr_t window_id)
{
    reach_result result =
        reach_window_manager_send_helper(manager, REACH_SERVICE_COMMAND_ACTIVATE, window_id);
    return result;
}

static int32_t reach_window_manager_window_cloaked(HWND hwnd)
{
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
           cloaked != 0;
}

static int32_t reach_window_manager_is_ghost_window(HWND hwnd)
{
    wchar_t class_name[32] = {};
    return GetClassNameW(hwnd, class_name, 32) > 0 && lstrcmpiW(class_name, L"Ghost") == 0;
}

static int32_t reach_window_manager_covered_in_normal_band(HWND target)
{
    if (target == nullptr || !IsWindow(target) || IsIconic(target))
    {
        return 0;
    }
    if ((GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
    {
        return 0;
    }

    RECT target_rect = {};
    if (!GetWindowRect(target, &target_rect) || IsRectEmpty(&target_rect))
    {
        return 0;
    }

    HWND target_root = GetAncestor(target, GA_ROOTOWNER);
    for (HWND above = GetWindow(target, GW_HWNDPREV); above != nullptr;
         above = GetWindow(above, GW_HWNDPREV))
    {
        LONG_PTR ex_style = GetWindowLongPtrW(above, GWL_EXSTYLE);
        if ((ex_style & WS_EX_TOPMOST) != 0)
        {
            continue;
        }
        if (!IsWindowVisible(above) || IsIconic(above) ||
            reach_window_manager_window_cloaked(above))
        {
            continue;
        }
        HWND above_root = GetAncestor(above, GA_ROOTOWNER);
        if (above == target_root || (target_root != nullptr && above_root == target_root))
        {
            continue;
        }
        int32_t is_ghost = reach_window_manager_is_ghost_window(above);
        if (!is_ghost && (ex_style & WS_EX_TOOLWINDOW) != 0)
        {
            continue;
        }
        RECT above_rect = {};
        if (!GetWindowRect(above, &above_rect) || IsRectEmpty(&above_rect))
        {
            continue;
        }
        RECT overlap = {};
        if (is_ghost || IsHungAppWindow(above) ||
            IntersectRect(&overlap, &target_rect, &above_rect))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_window_manager_is_foreground(const reach_window_manager *manager,
                                                  reach_window_id window)
{
    if (manager == nullptr || window == 0)
    {
        return 0;
    }
    HWND target = reinterpret_cast<HWND>(window);
    HWND foreground = GetForegroundWindow();
    if (!IsWindow(target) || foreground == nullptr)
    {
        return 0;
    }
    int32_t matches_foreground =
        foreground == target || GetAncestor(foreground, GA_ROOTOWNER) == target ||
        (GetAncestor(target, GA_ROOTOWNER) != nullptr &&
         GetAncestor(foreground, GA_ROOTOWNER) == GetAncestor(target, GA_ROOTOWNER));
    return matches_foreground && !reach_window_manager_covered_in_normal_band(target);
}

static reach_result reach_window_manager_minimize(reach_window_manager *manager,
                                                  uintptr_t window_id)
{
    reach_result result =
        reach_window_manager_send_helper(manager, REACH_SERVICE_COMMAND_MINIMIZE, window_id);
    return result;
}

static reach_result reach_window_manager_close(reach_window_manager *manager, uintptr_t window_id)
{
    reach_result result =
        reach_window_manager_send_helper(manager, REACH_SERVICE_COMMAND_CLOSE, window_id);
    return result;
}

static void reach_window_manager_destroy(reach_window_manager *manager)
{
    if (manager != nullptr)
    {
        (void)reach_window_manager_stop(manager);
        if (manager->lock_initialized)
        {
            DeleteCriticalSection(&manager->lock);
            manager->lock_initialized = 0;
        }
    }
    delete manager;
}

reach_result reach_windows_create_window_manager(reach_window_manager_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_window_manager *manager = new (std::nothrow) reach_window_manager();
    if (manager == nullptr)
    {
        return REACH_ERROR;
    }

    InitializeCriticalSection(&manager->lock);
    manager->lock_initialized = 1;
    manager->dirty = 1;
    out_port->manager = manager;
    out_port->ops.start = reach_window_manager_start;
    out_port->ops.stop = reach_window_manager_stop;
    out_port->ops.refresh = reach_window_manager_refresh;
    out_port->ops.game_mode_active = reach_window_manager_game_mode_active;
    out_port->ops.needs_refresh = reach_window_manager_needs_refresh;
    out_port->ops.window_count = reach_window_manager_window_count;
    out_port->ops.window_at = reach_window_manager_window_at;
    out_port->ops.frame_bounds = reach_window_manager_frame_bounds;
    out_port->ops.outer_bounds = reach_window_manager_outer_bounds;
    out_port->ops.stream_windows = reach_window_manager_stream_windows;
    out_port->ops.place_windows = reach_window_manager_place_windows;
    out_port->ops.measure_windows = reach_window_manager_measure_windows;
    out_port->ops.set_window_hidden = reach_window_manager_set_window_hidden;
    out_port->ops.hold_presses = reach_window_manager_hold_presses;
    out_port->ops.window_control_ready = reach_window_manager_privileged_control_available;
    out_port->ops.start_window_control = reach_window_manager_start_privileged_control;
    out_port->ops.activate = reach_window_manager_activate;
    out_port->ops.is_foreground = reach_window_manager_is_foreground;
    out_port->ops.minimize = reach_window_manager_minimize;
    out_port->ops.close = reach_window_manager_close;
    out_port->ops.restack = reach_window_manager_restack;
    out_port->ops.destroy = reach_window_manager_destroy;
    return REACH_OK;
}
