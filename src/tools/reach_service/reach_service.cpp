#include "reach/adapters/windows/shell_resolver.h"
#include "reach/adapters/windows/crash_dump.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/workload_metrics.h"
#include "reach/protocol/reach_service_protocol.h"
#include "reach/adapters/windows/reach_service_shared_state.h"
#include "reach/adapters/windows/window_query.h"
#include "reach/support/workload.h"
#include "window_actions.h"
#include "window_drag.h"
#include "window_placement.h"
#include "sleep_restore.h"
#include "hotkeys.h"
#include "press_hold.h"

#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <vector>

static std::atomic<uintptr_t> g_manipulated_window;

struct reach_helper_session_state
{
    HANDLE window_event_thread;
    DWORD window_event_thread_id;
    HANDLE move_thread;
    HANDLE move_stop_event;
    HWINEVENTHOOK create_hook;
    HWINEVENTHOOK destroy_hook;
    HWINEVENTHOOK show_hook;
    HWINEVENTHOOK hide_hook;
    HWINEVENTHOOK minimize_start_hook;
    HWINEVENTHOOK minimize_end_hook;
    HWINEVENTHOOK foreground_hook;
    HWINEVENTHOOK location_hook;
    HWINEVENTHOOK reorder_hook;
    HWINEVENTHOOK name_hook;
    HWINEVENTHOOK move_size_start_hook;
    HWINEVENTHOOK move_size_end_hook;
};

static thread_local reach_shell_resolver *g_resolver;

struct reach_helper_window_metadata
{
    HWND hwnd;
    DWORD process_id;
    uint64_t seen_generation;
    wchar_t class_name[128];
    wchar_t process_path[260];
    wchar_t app_user_model_id[260];
    wchar_t integrity[32];
    bool resolved;
    int32_t pinning_prevented;
    wchar_t relaunch_path[260];
    wchar_t relaunch_icon[260];
    wchar_t relaunch_arguments[260];
};

using reach_helper_window_state = std::vector<reach_service_window_snapshot>;

static reach_helper_session_state g_session;
static INIT_ONCE g_metadata_cache_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_metadata_cache_lock;
static std::unordered_map<HWND, reach_helper_window_metadata> g_metadata_cache;
static uint64_t g_metadata_generation;
static INIT_ONCE g_window_state_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_window_state_lock;
static reach_helper_window_state g_window_state;
static LONG g_game_mode_active;

static const wchar_t *REACH_SHELL_INSTANCE_MUTEX = REACH_SHELL_INSTANCE_MUTEX_NAME;
static const wchar_t *REACH_HELPER_INSTANCE_MUTEX = L"Local\\ReachServiceInstance";
static const UINT REACH_HELPER_WM_ACTIVATE_EXPLORER_DIALOG = WM_APP + 42;
static const UINT REACH_HELPER_WM_PLACEMENT_SETTLED = WM_APP + 43;
static const ULONGLONG REACH_HELPER_MEASURE_LIMIT_MS = 400;

static reach_result reach_helper_execute(const reach_service_request *request,
                                         reach_service_response *response,
                                         const std::vector<HWND> &targets);
static void reach_helper_publish_window_state(void);

static void reach_helper_copy_wide(wchar_t *destination, size_t destination_count,
                                   const wchar_t *source)
{
    if (destination == nullptr || destination_count == 0)
    {
        return;
    }
    destination[0] = 0;
    if (source != nullptr)
    {
        lstrcpynW(destination, source, static_cast<int>(destination_count));
    }
}

static int32_t reach_helper_string_in_list(const wchar_t *value, const wchar_t *const *items,
                                           size_t count)
{
    if (value == nullptr)
    {
        return 0;
    }
    for (size_t index = 0; index < count; ++index)
    {
        if (lstrcmpiW(value, items[index]) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_helper_string_has_prefix(const wchar_t *value, const wchar_t *const *prefixes,
                                              size_t count)
{
    if (value == nullptr)
    {
        return 0;
    }
    for (size_t index = 0; index < count; ++index)
    {
        size_t prefix_length = lstrlenW(prefixes[index]);
        if (_wcsnicmp(value, prefixes[index], prefix_length) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_helper_is_reach_window_class(const wchar_t *class_name)
{
    return lstrcmpiW(class_name, L"ReachPlatformWindow") == 0 ||
           lstrcmpiW(class_name, L"ReachInputMessageWindow") == 0 ||
           lstrcmpiW(class_name, L"ReachScreenHotspotWindow") == 0 ||
           lstrcmpiW(class_name, L"ReachDesktopSurface") == 0 ||
           lstrcmpiW(class_name, L"ReachDesktopFocusBarrier") == 0 ||
           lstrcmpiW(class_name, L"ReachSleepRestoreWindow") == 0;
}

static int32_t reach_helper_window_cloaked(HWND hwnd)
{
    typedef HRESULT(WINAPI * reach_dwm_get_window_attribute_fn)(HWND, DWORD, PVOID, DWORD);
    static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    static reach_dwm_get_window_attribute_fn get_window_attribute =
        dwm != nullptr ? reinterpret_cast<reach_dwm_get_window_attribute_fn>(
                             GetProcAddress(dwm, "DwmGetWindowAttribute"))
                       : nullptr;
    static const DWORD reach_dwma_cloaked = 14;
    DWORD cloaked = 0;
    HRESULT hr = get_window_attribute != nullptr
                     ? get_window_attribute(hwnd, reach_dwma_cloaked, &cloaked, sizeof(cloaked))
                     : E_FAIL;
    return SUCCEEDED(hr) && cloaked != 0;
}

static int32_t reach_helper_is_ghost_window(HWND hwnd)
{
    wchar_t class_name[32] = {};
    return GetClassNameW(hwnd, class_name, 32) > 0 && lstrcmpiW(class_name, L"Ghost") == 0;
}

static int32_t reach_helper_window_covered_in_normal_band(HWND target)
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
        if (!IsWindowVisible(above) || IsIconic(above) || reach_helper_window_cloaked(above))
        {
            continue;
        }
        HWND above_root = GetAncestor(above, GA_ROOTOWNER);
        if (above == target_root || (target_root != nullptr && above_root == target_root))
        {
            continue;
        }
        int32_t is_ghost = reach_helper_is_ghost_window(above);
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

static int32_t reach_helper_window_has_foreground(HWND hwnd)
{
    HWND foreground = GetForegroundWindow();
    if (hwnd == nullptr || foreground == nullptr)
    {
        return 0;
    }

    int32_t matches = 0;
    if (foreground == hwnd || GetAncestor(foreground, GA_ROOT) == hwnd ||
        GetAncestor(foreground, GA_ROOTOWNER) == hwnd)
    {
        matches = 1;
    }
    else
    {
        HWND root_owner = GetAncestor(hwnd, GA_ROOTOWNER);
        HWND popup = root_owner != nullptr ? GetLastActivePopup(root_owner) : nullptr;
        matches =
            popup != nullptr && (foreground == popup || GetAncestor(foreground, GA_ROOT) == popup ||
                                 GetAncestor(foreground, GA_ROOTOWNER) == popup);
    }
    return matches && !reach_helper_window_covered_in_normal_band(hwnd);
}

static BOOL CALLBACK reach_helper_initialize_metadata_cache(PINIT_ONCE init_once, PVOID parameter,
                                                            PVOID *context)
{
    (void)init_once;
    (void)parameter;
    (void)context;
    InitializeCriticalSection(&g_metadata_cache_lock);
    return TRUE;
}

static void reach_helper_lock_metadata_cache(void)
{
    InitOnceExecuteOnce(&g_metadata_cache_once, reach_helper_initialize_metadata_cache, nullptr,
                        nullptr);
    EnterCriticalSection(&g_metadata_cache_lock);
}

static void reach_helper_unlock_metadata_cache(void)
{
    LeaveCriticalSection(&g_metadata_cache_lock);
}

static BOOL CALLBACK reach_helper_initialize_window_state(PINIT_ONCE init_once, PVOID parameter,
                                                          PVOID *context)
{
    (void)init_once;
    (void)parameter;
    (void)context;
    InitializeCriticalSection(&g_window_state_lock);
    return TRUE;
}

static void reach_helper_lock_window_state(void)
{
    InitOnceExecuteOnce(&g_window_state_once, reach_helper_initialize_window_state, nullptr,
                        nullptr);
    EnterCriticalSection(&g_window_state_lock);
}

static void reach_helper_unlock_window_state(void)
{
    LeaveCriticalSection(&g_window_state_lock);
}

static void reach_helper_process_integrity_text(DWORD process_id, wchar_t *text, size_t text_count)
{
    if (text == nullptr || text_count == 0)
    {
        return;
    }
    text[0] = 0;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        reach_helper_copy_wide(text, text_count, L"unknown");
        return;
    }

    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        CloseHandle(process);
        reach_helper_copy_wide(text, text_count, L"unknown");
        return;
    }

    BYTE buffer[512] = {};
    DWORD needed = 0;
    DWORD integrity = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &needed))
    {
        TOKEN_MANDATORY_LABEL *label = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(buffer);
        DWORD sub_authority_count = *GetSidSubAuthorityCount(label->Label.Sid);
        integrity = *GetSidSubAuthority(label->Label.Sid, sub_authority_count - 1);
    }

    CloseHandle(token);
    CloseHandle(process);

    if (integrity >= SECURITY_MANDATORY_SYSTEM_RID)
    {
        reach_helper_copy_wide(text, text_count, L"system");
    }
    else if (integrity >= SECURITY_MANDATORY_HIGH_RID)
    {
        reach_helper_copy_wide(text, text_count, L"high");
    }
    else if (integrity >= SECURITY_MANDATORY_MEDIUM_RID)
    {
        reach_helper_copy_wide(text, text_count, L"medium");
    }
    else if (integrity >= SECURITY_MANDATORY_LOW_RID)
    {
        reach_helper_copy_wide(text, text_count, L"low");
    }
    else
    {
        reach_helper_copy_wide(text, text_count, L"unknown");
    }
}

static void reach_helper_copy_metadata_to_snapshot(const reach_helper_window_metadata *metadata,
                                                   reach_service_window_snapshot *snapshot)
{
    if (metadata == nullptr || snapshot == nullptr)
    {
        return;
    }
    reach_helper_copy_wide(snapshot->class_name, 128, metadata->class_name);
    reach_helper_copy_wide(snapshot->process_path, 260, metadata->process_path);
    reach_helper_copy_wide(snapshot->app_user_model_id, 260, metadata->app_user_model_id);
    snapshot->pinning_prevented = metadata->pinning_prevented;
    reach_helper_copy_wide(snapshot->relaunch_path, 260, metadata->relaunch_path);
    reach_helper_copy_wide(snapshot->relaunch_icon, 260, metadata->relaunch_icon);
    reach_helper_copy_wide(snapshot->relaunch_arguments, 260, metadata->relaunch_arguments);
    reach_helper_copy_wide(snapshot->integrity, 32, metadata->integrity);
}

static int32_t reach_helper_awaits_app_id(const reach_helper_window_metadata *metadata)
{
    return metadata->app_user_model_id[0] == 0 && reach_window_is_store_frame(metadata->hwnd);
}

static int32_t reach_helper_cached_window_metadata(HWND hwnd, DWORD process_id,
                                                   uint64_t seen_generation,
                                                   reach_service_window_snapshot *snapshot)
{
    if (hwnd == nullptr || snapshot == nullptr)
    {
        return 0;
    }

    int32_t found = 0;
    reach_helper_lock_metadata_cache();
    auto it = g_metadata_cache.find(hwnd);
    if (it != g_metadata_cache.end() && it->second.process_id == process_id &&
        !reach_helper_awaits_app_id(&it->second))
    {
        it->second.seen_generation = seen_generation;
        reach_helper_copy_metadata_to_snapshot(&it->second, snapshot);
        found = 1;
    }
    reach_helper_unlock_metadata_cache();
    return found;
}

static void reach_helper_query_window_metadata(HWND hwnd, DWORD process_id,
                                               uint64_t seen_generation,
                                               reach_service_window_snapshot *snapshot)
{
    if (hwnd == nullptr || snapshot == nullptr)
    {
        return;
    }

    reach_helper_window_metadata metadata = {};
    metadata.hwnd = hwnd;
    metadata.process_id = process_id;
    metadata.seen_generation = seen_generation;
    GetClassNameW(hwnd, metadata.class_name, 128);
    (void)reach_window_query_process_image_path(
        process_id, reinterpret_cast<uint16_t *>(metadata.process_path), 260);
    if (!reach_window_app_user_model_id(
            hwnd, reinterpret_cast<uint16_t *>(metadata.app_user_model_id), 260))
    {
        if (reach_window_is_store_frame(hwnd))
        {
            HWND core = FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
            DWORD core_process_id = 0;
            if (core != nullptr && GetWindowThreadProcessId(core, &core_process_id) != 0 &&
                core_process_id != 0)
            {
                (void)reach_window_process_app_user_model_id_for_process(
                    core_process_id, reinterpret_cast<uint16_t *>(metadata.app_user_model_id), 260);
            }
        }
        else
        {
            (void)reach_window_process_app_user_model_id_for_process(
                process_id, reinterpret_cast<uint16_t *>(metadata.app_user_model_id), 260);
        }
    }
    reach_helper_process_integrity_text(process_id, metadata.integrity, 32);

    reach_helper_lock_metadata_cache();
    g_metadata_cache[hwnd] = metadata;
    reach_helper_unlock_metadata_cache();

    reach_helper_copy_metadata_to_snapshot(&metadata, snapshot);
}

static void reach_helper_load_window_metadata(HWND hwnd, DWORD process_id, uint64_t seen_generation,
                                              reach_service_window_snapshot *snapshot)
{
    if (!reach_helper_cached_window_metadata(hwnd, process_id, seen_generation, snapshot))
    {
        reach_helper_query_window_metadata(hwnd, process_id, seen_generation, snapshot);
    }
}

static void reach_helper_forget_window_metadata(HWND hwnd)
{
    if (hwnd == nullptr)
    {
        return;
    }

    reach_helper_lock_metadata_cache();
    g_metadata_cache.erase(hwnd);
    reach_helper_unlock_metadata_cache();
}

static void reach_helper_prune_window_metadata(uint64_t seen_generation)
{
    reach_helper_lock_metadata_cache();
    for (auto it = g_metadata_cache.begin(); it != g_metadata_cache.end();)
    {
        if (it->second.seen_generation != seen_generation || !IsWindow(it->first))
        {
            it = g_metadata_cache.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (g_metadata_cache.bucket_count() > 64 &&
        g_metadata_cache.size() * 4 < g_metadata_cache.bucket_count())
    {
        std::unordered_map<HWND, reach_helper_window_metadata> shrunk;
        shrunk.reserve(g_metadata_cache.size());
        for (const auto &entry : g_metadata_cache)
        {
            shrunk.emplace(entry.first, entry.second);
        }
        g_metadata_cache.swap(shrunk);
    }
    reach_helper_unlock_metadata_cache();
}

static void reach_helper_classify_window(reach_service_window_snapshot *snapshot)
{
    if (snapshot == nullptr)
    {
        return;
    }

    static const wchar_t *helper_classes[] = {
        L"GDI+ Hook Window Class",
        L"OleDdeWndClass",
        L"ConsoleWindowClass",
        L"OperationStatusWindow",
        L"COMTASKSWINDOWCLASS",
        L"Dwm",
        L"PushNotificationsPowerManagement",
        L"BluetoothNotificationAreaIconWindowClass",
        L"MiracastConnectionWindow",
        L"MS_WebcheckMonitor",
        L"TscShellContainerClass",
        L"WorkerW",
        L"Progman",
        L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd",
        L"DV2ControlHost",
        L"Windows.UI.Core.CoreWindow",
    };
    static const wchar_t *helper_class_prefixes[] = {
        L".NET-BroadcastEventWindow",
        L"HwndWrapper[",
        L"NvContainerWindowClass",
    };
    static const wchar_t *helper_titles[] = {
        L"DDE Server Window",
        L"MediaContextNotificationWindow",
        L"SystemResourceNotifyWindow",
        L"Windows Push Notifications Platform",
        L"DWM Notification Window",
        L"Task Host Window",
        L"RemoteApp",
    };
    static const wchar_t *helper_title_prefixes[] = {
        L"GDI+ Window",
        L".NET-BroadcastEventWindow",
    };

    snapshot->kind = REACH_SERVICE_WINDOW_UNKNOWN;
    snapshot->include_in_switcher = 0;

    HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(snapshot->window));
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        snapshot->kind = REACH_SERVICE_WINDOW_UNKNOWN;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"not a window");
        return;
    }

    if (hwnd == GetShellWindow() || reach_helper_is_reach_window_class(snapshot->class_name))
    {
        snapshot->kind = REACH_SERVICE_WINDOW_SHELL;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"shell/reach surface");
        return;
    }

    if (snapshot->cloaked)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_SYSTEM;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"cloaked window");
        return;
    }

    if (GetAncestor(hwnd, GA_ROOT) == hwnd &&
        reach_window_identity_is_system_prompt(
            reinterpret_cast<const uint16_t *>(snapshot->class_name)))
    {
        snapshot->kind = REACH_SERVICE_WINDOW_SYSTEM_PROMPT;
        snapshot->include_in_switcher = 1;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"system prompt");
        return;
    }

    if (snapshot->visible && GetAncestor(hwnd, GA_ROOT) == hwnd &&
        reach_window_identity_is_explorer_dialog(
            reinterpret_cast<const uint16_t *>(snapshot->process_path),
            reinterpret_cast<const uint16_t *>(snapshot->class_name)))
    {
        snapshot->kind = REACH_SERVICE_WINDOW_DIALOG;
        snapshot->include_in_switcher = reach_window_explorer_dialog_in_switcher(
            reinterpret_cast<HWND>(static_cast<uintptr_t>(snapshot->owner_window)),
            reinterpret_cast<const uint16_t *>(snapshot->title),
            GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"explorer dialog");
        return;
    }

    if (GetAncestor(hwnd, GA_ROOT) != hwnd)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"not root top-level window");
        return;
    }

    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex_style & WS_EX_TOOLWINDOW) != 0)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"tool window");
        return;
    }

    int32_t app_window = (ex_style & WS_EX_APPWINDOW) != 0;
    if (!app_window && snapshot->owner_window && (ex_style & WS_EX_LAYERED) != 0)
    {
        HWND owner = reinterpret_cast<HWND>(snapshot->owner_window);
        DWORD owner_pid = 0;
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        if ((style & (WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU)) == WS_POPUP &&
            GetWindowThreadProcessId(owner, &owner_pid) && owner_pid == snapshot->process_id &&
            (GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_APPWINDOW) &&
            GetClassLongPtrW(hwnd, GCW_ATOM) == GetClassLongPtrW(owner, GCW_ATOM) &&
            IsWindowVisible(owner) && IsWindowEnabled(owner))
        {
            snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
            reach_helper_copy_wide(snapshot->classification_reason, 160, L"layered part of owner");
            return;
        }
    }
    int32_t helper_class =
        reach_helper_string_in_list(snapshot->class_name, helper_classes,
                                    sizeof(helper_classes) / sizeof(helper_classes[0])) ||
        reach_helper_string_has_prefix(snapshot->class_name, helper_class_prefixes,
                                       sizeof(helper_class_prefixes) /
                                           sizeof(helper_class_prefixes[0]));
    if (helper_class && !app_window)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"known helper class");
        return;
    }

    if (reach_helper_string_in_list(snapshot->title, helper_titles,
                                    sizeof(helper_titles) / sizeof(helper_titles[0])) ||
        reach_helper_string_has_prefix(snapshot->title, helper_title_prefixes,
                                       sizeof(helper_title_prefixes) /
                                           sizeof(helper_title_prefixes[0])))
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"known helper title");
        return;
    }

    if (snapshot->iconic && snapshot->visible)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_MINIMIZED_APP;
        snapshot->include_in_switcher = 1;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"accepted minimized app");
        return;
    }

    if (snapshot->title[0] == 0 && !app_window)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"empty title");
        return;
    }

    if (!snapshot->visible)
    {
        snapshot->kind = REACH_SERVICE_WINDOW_HELPER;
        reach_helper_copy_wide(snapshot->classification_reason, 160, L"hidden window");
        return;
    }

    snapshot->kind = REACH_SERVICE_WINDOW_APP;
    snapshot->include_in_switcher = 1;
    reach_helper_copy_wide(snapshot->classification_reason, 160, L"accepted visible app");
}

static void reach_helper_relaunch_command(wchar_t *command, reach_service_window_snapshot &snapshot)
{
    command += wcsspn(command, L" \t");
    const bool quoted = *command == L'"';
    wchar_t *path = command + (quoted ? 1 : 0);
    if (!iswalpha(path[0]) || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/'))
        return;
    wchar_t root[] = {path[0], L':', L'\\', 0};
    if (GetDriveTypeW(root) == DRIVE_REMOTE)
        return;
    wchar_t *end = nullptr;
    if (quoted)
    {
        end = wcschr(path, L'"');
        if (!end || (end[1] && end[1] != L' ' && end[1] != L'\t'))
            return;
    }
    else
    {
        wchar_t *space = wcspbrk(path, L" \t");
        if (space && space - path >= 4 && !_wcsnicmp(space - 4, L".exe", 4))
            end = space;
    }
    const wchar_t *arguments = L"";
    if (end)
    {
        *end++ = 0;
        arguments = end + wcsspn(end, L" \t");
    }
    size_t length = wcslen(path);
    if (length < 7 || length >= ARRAYSIZE(snapshot.relaunch_path) ||
        _wcsicmp(path + length - 4, L".exe") ||
        wcslen(arguments) >= ARRAYSIZE(snapshot.relaunch_arguments))
        return;
    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
        return;
    wcscpy_s(snapshot.relaunch_path, path);
    wcscpy_s(snapshot.relaunch_arguments, arguments);
}

static void reach_helper_resolve_identity(HWND hwnd, reach_service_window_snapshot &snapshot)
{
    if (!snapshot.include_in_switcher || snapshot.kind == REACH_SERVICE_WINDOW_SYSTEM_PROMPT ||
        snapshot.kind == REACH_SERVICE_WINDOW_DIALOG ||
        GetCurrentThreadId() != g_session.window_event_thread_id)
        return;
    reach_helper_lock_metadata_cache();
    auto it = g_metadata_cache.find(hwnd);
    bool done = it != g_metadata_cache.end() && it->second.resolved;
    reach_helper_unlock_metadata_cache();
    if (done)
        return;
    if (g_resolver)
    {
        PWSTR id = nullptr;
        BOOL prevented = FALSE;
        BOOL explicit_id = FALSE;
        if (SUCCEEDED(g_resolver->window_id(hwnd, &id, &prevented, &explicit_id, nullptr)))
        {
            snapshot.pinning_prevented = prevented != FALSE;
            if (id && id[0] && !snapshot.app_user_model_id[0] &&
                (explicit_id || !reach_window_is_store_frame(hwnd)) && wcslen(id) < 260 &&
                !wcspbrk(id, L"\r\n"))
                wcscpy_s(snapshot.app_user_model_id, id);
        }
        CoTaskMemFree(id);
    }
    IPropertyStore *store = nullptr;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))))
    {
        PROPVARIANT pin = {};
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_PreventPinning, &pin)) &&
            pin.vt == VT_BOOL && pin.boolVal != VARIANT_FALSE)
            snapshot.pinning_prevented = 1;
        PropVariantClear(&pin);
        wchar_t id[260] = {};
        if (reach_window_property_string(store, PKEY_AppUserModel_ID,
                                         reinterpret_cast<uint16_t *>(id), 260) &&
            !wcspbrk(id, L"\r\n"))
        {
            wcscpy_s(snapshot.app_user_model_id, id);
            wchar_t command[1024] = {};
            if (reach_window_property_string(store, PKEY_AppUserModel_RelaunchCommand,
                                             reinterpret_cast<uint16_t *>(command), 1024) &&
                !wcspbrk(command, L"\r\n"))
                reach_helper_relaunch_command(command, snapshot);
            wchar_t icon[260] = {};
            if (reach_window_property_string(store, PKEY_AppUserModel_RelaunchIconResource,
                                             reinterpret_cast<uint16_t *>(icon), 260) &&
                !wcspbrk(icon, L"\r\n") && iswalpha(icon[0]) && icon[1] == L':' && icon[2] == L'\\')
                wcscpy_s(snapshot.relaunch_icon, icon);
        }
        store->Release();
    }
    reach_helper_lock_metadata_cache();
    it = g_metadata_cache.find(hwnd);
    if (it != g_metadata_cache.end() && it->second.process_id == snapshot.process_id)
    {
        auto &metadata = it->second;
        metadata.resolved = true;
        wcscpy_s(metadata.app_user_model_id, snapshot.app_user_model_id);
        metadata.pinning_prevented = snapshot.pinning_prevented;
        wcscpy_s(metadata.relaunch_path, snapshot.relaunch_path);
        wcscpy_s(metadata.relaunch_icon, snapshot.relaunch_icon);
        wcscpy_s(metadata.relaunch_arguments, snapshot.relaunch_arguments);
    }
    reach_helper_unlock_metadata_cache();
}

static reach_service_window_snapshot reach_helper_inspect_window(HWND hwnd)
{
    reach_service_window_snapshot snapshot = {};
    snapshot.window = reinterpret_cast<uint64_t>(hwnd);
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        reach_helper_classify_window(&snapshot);
        return snapshot;
    }

    DWORD process_id = 0;
    DWORD thread_id = GetWindowThreadProcessId(hwnd, &process_id);
    snapshot.process_id = process_id;
    snapshot.thread_id = thread_id;

    InternalGetWindowText(hwnd, snapshot.title, 260);
    reach_helper_load_window_metadata(hwnd, process_id, g_metadata_generation, &snapshot);
    snapshot.visible = IsWindowVisible(hwnd) ? 1 : 0;
    snapshot.iconic = IsIconic(hwnd) ? 1 : 0;
    snapshot.cloaked =
        reach_helper_window_cloaked(hwnd) && !reach_service_shared_window_hidden(snapshot.window);
    snapshot.focused = reach_helper_window_has_foreground(hwnd);
    snapshot.enabled = IsWindowEnabled(hwnd) ? 1 : 0;
    snapshot.maximized = IsZoomed(hwnd) ? 1 : 0;
    snapshot.fullscreen = reach_window_management_is_fullscreen(hwnd);
    snapshot.fullscreen_game = reach_window_management_is_fullscreen_game(hwnd);
    snapshot.topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 ? 1 : 0;
    HWND root_owner = GetAncestor(hwnd, GA_ROOTOWNER);
    snapshot.owner_window =
        root_owner != nullptr && root_owner != hwnd ? reinterpret_cast<uint64_t>(root_owner) : 0;
    reach_helper_classify_window(&snapshot);
    reach_helper_resolve_identity(hwnd, snapshot);
    return snapshot;
}

static BOOL CALLBACK reach_helper_enum_windows_proc(HWND hwnd, LPARAM param)
{
    reinterpret_cast<std::vector<HWND> *>(param)->push_back(hwnd);
    return TRUE;
}

static int32_t reach_helper_window_is_desktop(HWND hwnd, HWND shell_window, DWORD shell_pid)
{
    if (hwnd == shell_window)
    {
        return 1;
    }
    if (shell_pid == 0)
    {
        return 0;
    }
    DWORD process_id = 0;
    (void)GetWindowThreadProcessId(hwnd, &process_id);
    wchar_t class_name[64] = {};
    return process_id == shell_pid && GetClassNameW(hwnd, class_name, 64) > 0 &&
           lstrcmpiW(class_name, L"WorkerW") == 0 &&
           FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr) != nullptr;
}

static int32_t reach_helper_window_is_behind_desktop(HWND hwnd)
{
    if (hwnd == nullptr)
    {
        return 0;
    }
    HWND shell_window = GetShellWindow();
    DWORD shell_pid = 0;
    if (shell_window != nullptr)
    {
        (void)GetWindowThreadProcessId(shell_window, &shell_pid);
    }
    for (HWND cursor = GetWindow(hwnd, GW_HWNDPREV); cursor != nullptr;
         cursor = GetWindow(cursor, GW_HWNDPREV))
    {
        if (reach_helper_window_is_desktop(cursor, shell_window, shell_pid))
        {
            return 1;
        }
    }
    return 0;
}

static void reach_helper_publish_game_mode(void)
{
    HWND foreground = GetForegroundWindow();
    int32_t game_mode_active = reach_window_management_is_fullscreen_game(foreground) &&
                               !reach_helper_window_is_behind_desktop(foreground);
    InterlockedExchange(&g_game_mode_active, game_mode_active ? 1 : 0);
    (void)reach_service_shared_publish_game_mode(game_mode_active);
}

static reach_helper_window_state reach_helper_collect_window_state(void)
{
    reach_helper_window_state windows;
    HWND shell_window = GetShellWindow();
    DWORD shell_pid = 0;
    if (shell_window != nullptr)
    {
        (void)GetWindowThreadProcessId(shell_window, &shell_pid);
    }
    ++g_metadata_generation;

    std::vector<HWND> front_to_back;
    EnumWindows(reach_helper_enum_windows_proc, reinterpret_cast<LPARAM>(&front_to_back));

    int32_t behind_desktop = 0;
    for (HWND hwnd : front_to_back)
    {
        behind_desktop =
            behind_desktop || reach_helper_window_is_desktop(hwnd, shell_window, shell_pid);
        reach_service_window_snapshot snapshot = reach_helper_inspect_window(hwnd);
        snapshot.behind_desktop = behind_desktop;
        if (!snapshot.include_in_switcher)
        {
            continue;
        }
        windows.push_back(snapshot);
    }
    reach_helper_prune_window_metadata(g_metadata_generation);
    return windows;
}

static void reach_helper_publish_cached_window_state(
    reach_helper_window_state &state,
    const reach_service_window_manipulation *manipulation = nullptr)
{
    const auto count = static_cast<uint32_t>(state.size());
    const reach_result result =
        manipulation
            ? reach_service_shared_finish_window_manipulation(manipulation, state.data(), count)
            : reach_service_shared_publish_windows(state.data(), count);
    if (result != REACH_OK)
        return;
    reach_helper_lock_window_state();
    g_window_state.swap(state);
    reach_helper_unlock_window_state();
}

static void reach_helper_publish_window_state(void)
{
    auto state = reach_helper_collect_window_state();
    reach_helper_publish_cached_window_state(state);
    reach_helper_publish_game_mode();
}

static void
reach_helper_finish_window_manipulation(const reach_service_window_manipulation *manipulation)
{
    g_manipulated_window.store(0);
    auto state = reach_helper_collect_window_state();
    reach_helper_publish_cached_window_state(state, manipulation);
    reach_helper_publish_game_mode();
}

static reach_helper_window_state reach_helper_current_window_state()
{
    reach_helper_lock_window_state();
    auto state = g_window_state;
    reach_helper_unlock_window_state();
    return state;
}

static int32_t reach_helper_publish_foreground_change(void)
{
    auto state = reach_helper_current_window_state();
    if (state.size() == 0)
    {
        return 0;
    }

    int32_t changed = 0;
    for (uint32_t index = 0; index < state.size(); ++index)
    {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(state[index].window));
        if (hwnd == nullptr || !IsWindow(hwnd))
        {
            return 0;
        }
        int32_t focused = reach_helper_window_has_foreground(hwnd);
        if (focused && state[index].behind_desktop != 0)
        {
            return 0;
        }
        if (focused)
        {
            auto updated = reach_helper_inspect_window(hwnd);
            if (!updated.include_in_switcher ||
                lstrcmpW(updated.app_user_model_id, state[index].app_user_model_id) ||
                updated.pinning_prevented != state[index].pinning_prevented ||
                lstrcmpW(updated.relaunch_path, state[index].relaunch_path) ||
                lstrcmpW(updated.relaunch_icon, state[index].relaunch_icon) ||
                lstrcmpW(updated.relaunch_arguments, state[index].relaunch_arguments))
                return 0;
            int32_t fullscreen = updated.fullscreen;
            int32_t fullscreen_game = updated.fullscreen_game;
            int32_t topmost = updated.topmost;
            if (state[index].fullscreen != fullscreen ||
                state[index].fullscreen_game != fullscreen_game || state[index].topmost != topmost)
            {
                return 0;
            }
        }
        if (state[index].focused != focused)
        {
            state[index].focused = focused;
            changed = 1;
        }
    }

    if (changed)
    {
        reach_helper_publish_cached_window_state(state);
    }
    reach_helper_publish_game_mode();
    return 1;
}

static int32_t reach_helper_publish_name_change(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return 0;
    }

    auto state = reach_helper_current_window_state();
    size_t target_index = state.size();
    uint64_t window_id = reinterpret_cast<uint64_t>(hwnd);
    for (uint32_t index = 0; index < state.size(); ++index)
    {
        if (state[index].window == window_id)
        {
            target_index = index;
            break;
        }
    }

    if (target_index == state.size())
    {
        return 0;
    }

    reach_service_window_snapshot updated = reach_helper_inspect_window(hwnd);
    if (!updated.include_in_switcher)
    {
        return 0;
    }

    updated.behind_desktop = state[target_index].behind_desktop;
    state[target_index] = updated;
    reach_helper_publish_cached_window_state(state);
    reach_helper_publish_game_mode();
    return 1;
}

static void reach_helper_close_window_event_hooks(void)
{
    HWINEVENTHOOK *hooks[] = {
        &g_session.create_hook,     &g_session.destroy_hook,         &g_session.show_hook,
        &g_session.hide_hook,       &g_session.minimize_start_hook,  &g_session.minimize_end_hook,
        &g_session.foreground_hook, &g_session.location_hook,        &g_session.reorder_hook,
        &g_session.name_hook,       &g_session.move_size_start_hook, &g_session.move_size_end_hook,
    };
    for (HWINEVENTHOOK *hook : hooks)
    {
        if (*hook != nullptr)
        {
            UnhookWinEvent(*hook);
            *hook = nullptr;
        }
    }
}

static int32_t reach_helper_window_affects_list(HWND hwnd)
{
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (root != nullptr && root != hwnd)
    {
        return 0;
    }
    wchar_t class_name[64] = {};
    return (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & (WS_EX_TOPMOST | WS_EX_TOOLWINDOW)) == 0 ||
           GetClassNameW(hwnd, class_name, 64) == 0 ||
           !reach_helper_is_reach_window_class(class_name);
}

static void CALLBACK reach_helper_window_event_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                    LONG object_id, LONG child_id,
                                                    DWORD event_thread, DWORD event_time)
{
    (void)hook;
    (void)event_thread;
    (void)event_time;

    if (event == EVENT_OBJECT_REORDER)
    {
        if (hwnd == GetDesktopWindow())
        {
            reach_window_placement_keep_fronts();
        }
        return;
    }
    if (object_id == OBJID_WINDOW && child_id == CHILDID_SELF)
    {
        if (event == EVENT_OBJECT_DESTROY || event == EVENT_SYSTEM_MOVESIZESTART)
        {
            reach_sleep_restore_forget(hwnd);
        }
        reach_window_management_note_window_event(hwnd);
        if (event == EVENT_OBJECT_DESTROY || event == EVENT_OBJECT_SHOW ||
            event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_NAMECHANGE ||
            event == EVENT_SYSTEM_FOREGROUND)
        {
            reach_helper_forget_window_metadata(hwnd);
        }
        if (event == EVENT_OBJECT_SHOW && reach_window_is_explorer_dialog(hwnd) &&
            g_session.window_event_thread_id != 0)
        {
            (void)PostThreadMessageW(g_session.window_event_thread_id,
                                     REACH_HELPER_WM_ACTIVATE_EXPLORER_DIALOG,
                                     reinterpret_cast<WPARAM>(hwnd), 0);
        }

        if (reach_window_placement_note_event(hwnd, event))
        {
            reach_window_drag_sync_foreground();
            return;
        }
        if (reach_window_drag_handle_event(hwnd, event))
        {
            return;
        }

        if (event == EVENT_SYSTEM_FOREGROUND && reach_helper_publish_foreground_change())
        {
            reach_window_drag_sync_foreground();
            return;
        }
        if (event == EVENT_OBJECT_NAMECHANGE && reach_helper_publish_name_change(hwnd))
        {
            return;
        }
        if (event != EVENT_SYSTEM_FOREGROUND && !reach_helper_window_affects_list(hwnd))
        {
            return;
        }
        reach_helper_publish_window_state();
        reach_window_drag_sync_foreground();
    }
}

static int32_t reach_helper_drag_relevant(HWND hwnd)
{
    return reach_helper_inspect_window(hwnd).include_in_switcher != 0;
}

static void reach_helper_drag_publish(const reach_service_window_manipulation *manipulation)
{
    g_manipulated_window.store(manipulation != nullptr && manipulation->active
                                   ? static_cast<uintptr_t>(manipulation->window)
                                   : 0);
    (void)reach_service_shared_publish_window_manipulation(manipulation);
}

static void reach_helper_drag_abandoned(void)
{
    g_manipulated_window.store(0);
    reach_helper_publish_window_state();
    (void)reach_service_shared_bump_window_sequence();
}

static void reach_helper_placement_settled_any_thread(void)
{
    if (g_session.window_event_thread_id != 0)
    {
        (void)PostThreadMessageW(g_session.window_event_thread_id,
                                 REACH_HELPER_WM_PLACEMENT_SETTLED, 0, 0);
    }
}

static DWORD WINAPI reach_helper_window_event_thread(void *ready_event)
{
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(initialized))
        CoCreateInstance(reach_resolver_class, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_resolver));
    g_session.window_event_thread_id = GetCurrentThreadId();
    reach_window_management_set_event_thread(g_session.window_event_thread_id);
    SetEvent(static_cast<HANDLE>(ready_event));

    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    g_session.create_hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr,
                                            reach_helper_window_event_proc, 0, 0, flags);
    g_session.destroy_hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY, nullptr,
                                             reach_helper_window_event_proc, 0, 0, flags);
    g_session.show_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
                                          reach_helper_window_event_proc, 0, 0, flags);
    g_session.hide_hook = SetWinEventHook(EVENT_OBJECT_HIDE, EVENT_OBJECT_HIDE, nullptr,
                                          reach_helper_window_event_proc, 0, 0, flags);
    g_session.minimize_start_hook =
        SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZESTART, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);
    g_session.minimize_end_hook =
        SetWinEventHook(EVENT_SYSTEM_MINIMIZEEND, EVENT_SYSTEM_MINIMIZEEND, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);
    g_session.foreground_hook =
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);
    g_session.location_hook =
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);
    g_session.reorder_hook = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr,
                                             reach_helper_window_event_proc, 0, 0, flags);
    g_session.name_hook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr,
                                          reach_helper_window_event_proc, 0, 0, flags);
    g_session.move_size_start_hook =
        SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZESTART, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);
    g_session.move_size_end_hook =
        SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr,
                        reach_helper_window_event_proc, 0, 0, flags);

    reach_helper_publish_window_state();
    reach_window_drag_callbacks drag_callbacks = {};
    drag_callbacks.relevant = reach_helper_drag_relevant;
    drag_callbacks.publish = reach_helper_drag_publish;
    drag_callbacks.finish = reach_helper_finish_window_manipulation;
    drag_callbacks.abandon = reach_helper_drag_abandoned;
    reach_window_drag_attach(&drag_callbacks);

    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (reach_window_drag_handle_message(&message))
        {
            continue;
        }
        if (message.message == REACH_HELPER_WM_PLACEMENT_SETTLED)
        {
            reach_helper_publish_window_state();
            (void)reach_service_shared_bump_window_sequence();
            continue;
        }
        if (message.message == REACH_HELPER_WM_ACTIVATE_EXPLORER_DIALOG)
        {
            HWND hwnd = reinterpret_cast<HWND>(message.wParam);
            if (reach_window_is_explorer_dialog(hwnd))
            {
                (void)reach_window_management_activate_exact(hwnd);
            }
        }
        DispatchMessageW(&message);
    }

    reach_window_drag_detach();
    reach_helper_close_window_event_hooks();
    reach_window_management_set_event_thread(0);
    g_session.window_event_thread_id = 0;
    if (g_resolver)
    {
        g_resolver->Release();
        g_resolver = nullptr;
    }
    if (SUCCEEDED(initialized))
        CoUninitialize();
    return 0;
}

static void reach_helper_start_window_events(void)
{
    if (g_session.window_event_thread != nullptr)
    {
        return;
    }
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ready == nullptr)
    {
        return;
    }
    g_session.window_event_thread =
        CreateThread(nullptr, 0, reach_helper_window_event_thread, ready, 0, nullptr);
    if (g_session.window_event_thread != nullptr)
    {
        HANDLE waits[2] = {ready, g_session.window_event_thread};
        (void)WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    }
    CloseHandle(ready);
}

static int32_t reach_helper_is_tracked_window(HWND hwnd)
{
    if (hwnd == nullptr)
    {
        return 0;
    }
    uint64_t target = reinterpret_cast<uint64_t>(hwnd);
    int32_t found = 0;
    reach_helper_lock_window_state();
    for (uint32_t index = 0; index < g_window_state.size(); ++index)
    {
        if (g_window_state[index].window == target && g_window_state[index].include_in_switcher)
        {
            found = 1;
            break;
        }
    }
    reach_helper_unlock_window_state();
    return found;
}

static void reach_helper_list_tracked_windows_any_thread(std::vector<HWND> &windows)
{
    reach_helper_lock_window_state();
    windows.reserve(g_window_state.size());
    for (const auto &entry : g_window_state)
    {
        if (entry.include_in_switcher && entry.window != 0)
            windows.push_back(reinterpret_cast<HWND>(static_cast<uintptr_t>(entry.window)));
    }
    reach_helper_unlock_window_state();
}

static HWND reach_helper_manipulated_window_any_thread(void)
{
    return reinterpret_cast<HWND>(g_manipulated_window.load());
}

static DWORD WINAPI reach_helper_move_thread_proc(void *param)
{
    (void)param;
    HANDLE placements_event = static_cast<HANDLE>(reach_service_shared_placements_event());
    if (placements_event == nullptr || g_session.move_stop_event == nullptr)
    {
        return 0;
    }

    HANDLE waits[2] = {g_session.move_stop_event, placements_event};
    for (;;)
    {
        DWORD wait = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wait != WAIT_OBJECT_0 + 1)
        {
            return 0;
        }
        reach_press_hold_sync();
        reach_window_placement_apply_pending();
    }
}

static void reach_helper_start_move_worker(void)
{
    if (g_session.move_thread != nullptr)
    {
        return;
    }
    g_session.move_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_session.move_stop_event == nullptr)
    {
        return;
    }
    g_session.move_thread =
        CreateThread(nullptr, 0, reach_helper_move_thread_proc, nullptr, 0, nullptr);
    if (g_session.move_thread == nullptr)
    {
        CloseHandle(g_session.move_stop_event);
        g_session.move_stop_event = nullptr;
    }
}

static void reach_helper_stop_move_worker(void)
{
    if (g_session.move_stop_event != nullptr)
    {
        SetEvent(g_session.move_stop_event);
    }
    if (g_session.move_thread != nullptr)
    {
        WaitForSingleObject(g_session.move_thread, 1000);
        CloseHandle(g_session.move_thread);
        g_session.move_thread = nullptr;
    }
    if (g_session.move_stop_event != nullptr)
    {
        CloseHandle(g_session.move_stop_event);
        g_session.move_stop_event = nullptr;
    }
}

static void reach_helper_stop_window_events(void)
{
    if (g_session.window_event_thread != nullptr)
    {
        if (g_session.window_event_thread_id != 0)
        {
            PostThreadMessageW(g_session.window_event_thread_id, WM_QUIT, 0, 0);
        }
        WaitForSingleObject(g_session.window_event_thread, 1000);
        CloseHandle(g_session.window_event_thread);
        g_session.window_event_thread = nullptr;
    }
    reach_helper_close_window_event_hooks();
    g_session.window_event_thread_id = 0;
}

static int32_t reach_helper_validate_window_identity(const reach_service_request *request,
                                                     HWND hwnd)
{
    if (request == nullptr || hwnd == nullptr || !IsWindow(hwnd))
    {
        return 0;
    }

    DWORD process_id = 0;
    DWORD thread_id = GetWindowThreadProcessId(hwnd, &process_id);
    if (request->process_id != 0 && request->process_id != process_id)
    {
        return 0;
    }
    if (request->thread_id != 0 && request->thread_id != thread_id)
    {
        return 0;
    }
    if (request->class_name[0] != 0)
    {
        wchar_t class_name[128] = {};
        GetClassNameW(hwnd, class_name, 128);
        if (lstrcmpiW(request->class_name, class_name) != 0)
        {
            return 0;
        }
    }

    reach_service_window_snapshot snapshot = reach_helper_inspect_window(hwnd);
    return snapshot.include_in_switcher != 0;
}

static reach_result reach_helper_query_token_user(HANDLE token, std::vector<BYTE> *out_user)
{
    if (token == nullptr || out_user == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    DWORD needed = 0;
    (void)GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (needed == 0)
    {
        return REACH_ERROR;
    }

    out_user->resize(needed);
    if (!GetTokenInformation(token, TokenUser, out_user->data(), needed, &needed))
    {
        out_user->clear();
        return REACH_ERROR;
    }

    return REACH_OK;
}

static int32_t reach_helper_same_user_client(HANDLE pipe)
{
    HANDLE process_token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &process_token))
    {
        return 0;
    }

    std::vector<BYTE> process_user;
    reach_result process_result = reach_helper_query_token_user(process_token, &process_user);
    CloseHandle(process_token);
    if (process_result != REACH_OK)
    {
        return 0;
    }

    if (!ImpersonateNamedPipeClient(pipe))
    {
        return 0;
    }

    HANDLE client_token = nullptr;
    BOOL opened_client = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &client_token);
    RevertToSelf();
    if (!opened_client)
    {
        return 0;
    }

    std::vector<BYTE> client_user;
    reach_result client_result = reach_helper_query_token_user(client_token, &client_user);
    CloseHandle(client_token);
    if (client_result != REACH_OK)
    {
        return 0;
    }

    TOKEN_USER *process_token_user = reinterpret_cast<TOKEN_USER *>(process_user.data());
    TOKEN_USER *client_token_user = reinterpret_cast<TOKEN_USER *>(client_user.data());
    if (process_token_user == nullptr || client_token_user == nullptr ||
        process_token_user->User.Sid == nullptr || client_token_user->User.Sid == nullptr)
    {
        return 0;
    }

    return EqualSid(process_token_user->User.Sid, client_token_user->User.Sid);
}

static int32_t reach_helper_game_mode_active(void)
{
    return InterlockedCompareExchange(&g_game_mode_active, 0, 0) != 0;
}

static reach_result reach_helper_activate_window(HWND target)
{
    if (reach_helper_inspect_window(target).kind == REACH_SERVICE_WINDOW_SYSTEM_PROMPT)
    {
        return reach_window_management_activate_system_prompt(target);
    }
    return reach_window_management_activate(target);
}

static reach_result reach_helper_execute_placement(const reach_service_request *request,
                                                   reach_service_response *response)
{
    if (response == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    response->placement_count = request->placement_count;
    if (request->command == REACH_SERVICE_COMMAND_MEASURE)
    {
        ULONGLONG started = GetTickCount64();
        for (uint32_t index = 0; index < request->placement_count; ++index)
        {
            if (GetTickCount64() - started > REACH_HELPER_MEASURE_LIMIT_MS)
            {
                response->placements[index].window = request->placements[index].window;
                response->placements[index].result = REACH_ERROR;
                continue;
            }
            reach_window_placement_measure(
                reinterpret_cast<HWND>(static_cast<uintptr_t>(request->placements[index].window)),
                &response->placements[index]);
        }
        response->action_result = REACH_SERVICE_ACTION_SUCCEEDED;
        return REACH_OK;
    }
    for (uint32_t index = 0; index < request->placement_count; ++index)
    {
        reach_sleep_restore_forget(
            reinterpret_cast<HWND>(static_cast<uintptr_t>(request->placements[index].window)));
    }
    reach_result result = reach_window_placement_place(
        request->placements, request->placement_count, response->placements);
    response->action_result =
        result == REACH_OK ? REACH_SERVICE_ACTION_SUCCEEDED : REACH_SERVICE_ACTION_TIMED_OUT;
    reach_helper_publish_window_state();
    return REACH_OK;
}

static reach_result reach_helper_execute(const reach_service_request *request,
                                         reach_service_response *response,
                                         const std::vector<HWND> &targets)
{
    if (!reach_service_request_valid(request))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (request->command == REACH_SERVICE_COMMAND_PING)
    {
        return REACH_OK;
    }

    if (request->command == REACH_SERVICE_COMMAND_RESTACK)
    {
        HWND reference = reinterpret_cast<HWND>(static_cast<uintptr_t>(request->window));
        if (request->lower_count > 0 && (reference == nullptr || !IsWindow(reference)))
        {
            return REACH_INVALID_ARGUMENT;
        }

        if (targets.size() != request->lower_count + request->raise_count)
            return REACH_INVALID_ARGUMENT;
        reach_result result = reach_window_management_restack(
            reference, targets.data(), request->lower_count, targets.data() + request->lower_count,
            request->raise_count, request->restack_flags);
        if (response != nullptr)
        {
            response->action_result = result == REACH_OK ? REACH_SERVICE_ACTION_SUCCEEDED
                                                         : REACH_SERVICE_ACTION_TIMED_OUT;
        }
        if (result == REACH_OK)
        {
            reach_helper_publish_window_state();
        }
        return result;
    }

    if (request->command == REACH_SERVICE_COMMAND_MEASURE ||
        request->command == REACH_SERVICE_COMMAND_PLACE)
    {
        return reach_helper_execute_placement(request, response);
    }

    HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(request->window));
    if (hwnd == nullptr || !IsWindow(hwnd))
    {
        return REACH_INVALID_ARGUMENT;
    }
    const bool focus_desktop =
        request->command == REACH_SERVICE_COMMAND_ACTIVATE && hwnd == GetShellWindow();
    if (!focus_desktop && !reach_helper_validate_window_identity(request, hwnd))
    {
        if (response != nullptr)
        {
            response->action_result = REACH_SERVICE_ACTION_STALE_WINDOW;
        }
        return REACH_ERROR;
    }

    reach_result result = REACH_INVALID_ARGUMENT;
    switch (request->command)
    {
    case REACH_SERVICE_COMMAND_ACTIVATE:
        result = focus_desktop ? reach_window_management_activate_desktop()
                               : reach_helper_activate_window(hwnd);
        break;
    case REACH_SERVICE_COMMAND_MINIMIZE:
        reach_sleep_restore_forget(hwnd);
        result = reach_window_management_minimize(hwnd);
        break;
    case REACH_SERVICE_COMMAND_CLOSE:
        result = reach_helper_inspect_window(hwnd).kind == REACH_SERVICE_WINDOW_SYSTEM_PROMPT
                     ? reach_window_management_close_system_prompt(hwnd)
                     : reach_window_management_close(hwnd);
        break;
    default:
        result = REACH_INVALID_ARGUMENT;
        break;
    }

    if (response != nullptr)
    {
        response->action_result =
            result == REACH_OK ? REACH_SERVICE_ACTION_SUCCEEDED : REACH_SERVICE_ACTION_TIMED_OUT;
    }
    if (result == REACH_OK)
    {
        reach_helper_publish_window_state();
    }
    return result;
}

static SECURITY_ATTRIBUTES reach_helper_pipe_security(PSECURITY_DESCRIPTOR *sd)
{
    *sd = nullptr;
    SECURITY_ATTRIBUTES attributes = {};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = FALSE;

    const wchar_t *sddl = L"D:P(A;;GA;;;IU)(A;;GA;;;SY)(A;;GA;;;BA)";
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, sd, nullptr))
    {
        attributes.lpSecurityDescriptor = *sd;
    }

    return attributes;
}

static HANDLE reach_helper_create_pipe(void)
{
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    SECURITY_ATTRIBUTES security = reach_helper_pipe_security(&descriptor);
    HANDLE pipe =
        CreateNamedPipeW(REACH_SERVICE_PIPE_NAME,
                         PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                         PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, 1,
                         sizeof(reach_service_response), sizeof(reach_service_request), 1000,
                         security.lpSecurityDescriptor != nullptr ? &security : nullptr);

    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }

    return pipe;
}

enum reach_helper_pipe_wait_result
{
    REACH_HELPER_PIPE_WAIT_COMPLETED,
    REACH_HELPER_PIPE_WAIT_SHELL_EXITED,
    REACH_HELPER_PIPE_WAIT_FAILED,
};

static reach_helper_pipe_wait_result reach_helper_wait_for_pipe_io(HANDLE shell_mutex, HANDLE pipe,
                                                                   OVERLAPPED *overlapped,
                                                                   DWORD *out_transferred,
                                                                   DWORD timeout = INFINITE)
{
    HANDLE waits[] = {shell_mutex, overlapped->hEvent};
    DWORD wait = WaitForMultipleObjects(2, waits, FALSE, timeout);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED_0)
    {
        (void)CancelIoEx(pipe, overlapped);
        DWORD transferred = 0;
        (void)GetOverlappedResult(pipe, overlapped, &transferred, TRUE);
        return REACH_HELPER_PIPE_WAIT_SHELL_EXITED;
    }
    if (wait != WAIT_OBJECT_0 + 1)
    {
        (void)CancelIoEx(pipe, overlapped);
        DWORD transferred = 0;
        (void)GetOverlappedResult(pipe, overlapped, &transferred, TRUE);
        return REACH_HELPER_PIPE_WAIT_FAILED;
    }

    DWORD transferred = 0;
    if (!GetOverlappedResult(pipe, overlapped, &transferred, FALSE))
    {
        return REACH_HELPER_PIPE_WAIT_FAILED;
    }
    *out_transferred = transferred;
    return REACH_HELPER_PIPE_WAIT_COMPLETED;
}

static reach_helper_pipe_wait_result reach_helper_read_request(HANDLE shell_mutex, HANDLE pipe,
                                                               OVERLAPPED *overlapped,
                                                               void *request, DWORD bytes)
{
    ResetEvent(overlapped->hEvent);
    DWORD read = 0;
    if (ReadFile(pipe, request, bytes, &read, overlapped))
    {
        return read == bytes ? REACH_HELPER_PIPE_WAIT_COMPLETED : REACH_HELPER_PIPE_WAIT_FAILED;
    }
    if (GetLastError() != ERROR_IO_PENDING)
    {
        return REACH_HELPER_PIPE_WAIT_FAILED;
    }

    reach_helper_pipe_wait_result wait =
        reach_helper_wait_for_pipe_io(shell_mutex, pipe, overlapped, &read, 750);
    return wait == REACH_HELPER_PIPE_WAIT_COMPLETED && read != bytes ? REACH_HELPER_PIPE_WAIT_FAILED
                                                                     : wait;
}

static reach_helper_pipe_wait_result
reach_helper_write_response(HANDLE shell_mutex, HANDLE pipe, OVERLAPPED *overlapped,
                            const reach_service_response *response)
{
    ResetEvent(overlapped->hEvent);
    DWORD written = 0;
    if (WriteFile(pipe, response, sizeof(*response), &written, overlapped))
    {
        return written == sizeof(*response) ? REACH_HELPER_PIPE_WAIT_COMPLETED
                                            : REACH_HELPER_PIPE_WAIT_FAILED;
    }
    if (GetLastError() != ERROR_IO_PENDING)
    {
        return REACH_HELPER_PIPE_WAIT_FAILED;
    }

    reach_helper_pipe_wait_result wait =
        reach_helper_wait_for_pipe_io(shell_mutex, pipe, overlapped, &written);
    return wait == REACH_HELPER_PIPE_WAIT_COMPLETED && written != sizeof(*response)
               ? REACH_HELPER_PIPE_WAIT_FAILED
               : wait;
}

static reach_helper_pipe_wait_result
reach_helper_wait_for_client_close(HANDLE shell_mutex, HANDLE pipe, OVERLAPPED *overlapped)
{
    ResetEvent(overlapped->hEvent);
    BYTE scratch = 0;
    DWORD read = 0;
    if (ReadFile(pipe, &scratch, sizeof(scratch), &read, overlapped))
    {
        return REACH_HELPER_PIPE_WAIT_COMPLETED;
    }
    if (GetLastError() != ERROR_IO_PENDING)
    {
        return REACH_HELPER_PIPE_WAIT_COMPLETED;
    }

    HANDLE waits[] = {shell_mutex, overlapped->hEvent};
    DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 100);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED_0)
    {
        (void)CancelIoEx(pipe, overlapped);
        DWORD transferred = 0;
        (void)GetOverlappedResult(pipe, overlapped, &transferred, TRUE);
        return REACH_HELPER_PIPE_WAIT_SHELL_EXITED;
    }
    if (wait == WAIT_OBJECT_0 + 1)
    {
        DWORD transferred = 0;
        (void)GetOverlappedResult(pipe, overlapped, &transferred, FALSE);
        return REACH_HELPER_PIPE_WAIT_COMPLETED;
    }

    (void)CancelIoEx(pipe, overlapped);
    DWORD transferred = 0;
    (void)GetOverlappedResult(pipe, overlapped, &transferred, TRUE);
    return REACH_HELPER_PIPE_WAIT_COMPLETED;
}

static reach_helper_pipe_wait_result reach_helper_serve_client(HANDLE shell_mutex, HANDLE pipe,
                                                               OVERLAPPED *overlapped)
{
    reach_service_request request = {};
    reach_helper_pipe_wait_result read =
        reach_helper_read_request(shell_mutex, pipe, overlapped, &request, sizeof(request));
    if (read != REACH_HELPER_PIPE_WAIT_COMPLETED)
    {
        return read;
    }

    reach_service_response response = {};
    response.version = reach_service_protocol_version();
    reach_result result = REACH_ERROR;
    if (reach_helper_same_user_client(pipe) && reach_service_request_valid(&request))
    {
        std::vector<HWND> targets;
        uint32_t remaining = request.lower_count + request.raise_count;
        while (remaining != 0)
        {
            uint64_t chunk[REACH_SERVICE_RESTACK_CHUNK];
            const uint32_t count =
                remaining < REACH_SERVICE_RESTACK_CHUNK ? remaining : REACH_SERVICE_RESTACK_CHUNK;
            read = reach_helper_read_request(shell_mutex, pipe, overlapped, chunk,
                                             count * sizeof(*chunk));
            if (read != REACH_HELPER_PIPE_WAIT_COMPLETED)
                return read;
            for (uint32_t i = 0; i < count; ++i)
                targets.push_back(reinterpret_cast<HWND>(static_cast<uintptr_t>(chunk[i])));
            remaining -= count;
        }
        result = reach_helper_execute(&request, &response, targets);
    }
    response.result = static_cast<int32_t>(result);
    reach_helper_pipe_wait_result write =
        reach_helper_write_response(shell_mutex, pipe, overlapped, &response);
    if (write != REACH_HELPER_PIPE_WAIT_COMPLETED)
    {
        return write;
    }
    return reach_helper_wait_for_client_close(shell_mutex, pipe, overlapped);
}

static void reach_helper_hide_minimized_window_icons(void)
{
    MINIMIZEDMETRICS metrics = {};
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoW(SPI_GETMINIMIZEDMETRICS, sizeof(metrics), &metrics, 0))
    {
        return;
    }

    if ((metrics.iArrange & ARW_HIDE) != 0)
    {
        return;
    }

    metrics.iArrange |= ARW_HIDE;
    (void)SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(metrics), &metrics,
                                SPIF_SENDCHANGE);
}

static void reach_helper_use_normal_priority(void)
{
    (void)SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
    MEMORY_PRIORITY_INFORMATION memory = {};
    memory.MemoryPriority = MEMORY_PRIORITY_NORMAL;
    (void)SetProcessInformation(GetCurrentProcess(), ProcessMemoryPriority, &memory,
                                sizeof(memory));
}

static int reach_helper_run_pipe_server(HANDLE shell_mutex)
{
    HANDLE pipe = reach_helper_create_pipe();
    if (pipe == INVALID_HANDLE_VALUE)
    {
        return 1;
    }

    HANDLE pipe_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (pipe_event == nullptr)
    {
        CloseHandle(pipe);
        return 1;
    }

    for (;;)
    {
        DWORD shell_wait = WaitForSingleObject(shell_mutex, 0);
        if (shell_wait == WAIT_OBJECT_0 || shell_wait == WAIT_ABANDONED)
        {
            CloseHandle(pipe_event);
            CloseHandle(pipe);
            return 0;
        }

        OVERLAPPED overlapped = {};
        overlapped.hEvent = pipe_event;
        ResetEvent(pipe_event);

        reach_helper_pipe_wait_result connection = REACH_HELPER_PIPE_WAIT_FAILED;
        if (ConnectNamedPipe(pipe, &overlapped))
        {
            connection = REACH_HELPER_PIPE_WAIT_COMPLETED;
        }
        else if (GetLastError() == ERROR_IO_PENDING)
        {
            DWORD transferred = 0;
            connection =
                reach_helper_wait_for_pipe_io(shell_mutex, pipe, &overlapped, &transferred);
        }
        else if (GetLastError() == ERROR_PIPE_CONNECTED)
        {
            connection = REACH_HELPER_PIPE_WAIT_COMPLETED;
        }

        reach_helper_pipe_wait_result served = connection;
        if (connection == REACH_HELPER_PIPE_WAIT_COMPLETED)
        {
            served = reach_helper_serve_client(shell_mutex, pipe, &overlapped);
            (void)DisconnectNamedPipe(pipe);
        }

        if (connection == REACH_HELPER_PIPE_WAIT_SHELL_EXITED ||
            served == REACH_HELPER_PIPE_WAIT_SHELL_EXITED)
        {
            CloseHandle(pipe_event);
            CloseHandle(pipe);
            return 0;
        }
        if (connection == REACH_HELPER_PIPE_WAIT_FAILED)
        {
            CloseHandle(pipe_event);
            CloseHandle(pipe);
            return 1;
        }
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show_command)
{
    (void)instance;
    (void)previous;
    (void)command_line;
    (void)show_command;

    HANDLE shell_mutex = OpenMutexW(SYNCHRONIZE, FALSE, REACH_SHELL_INSTANCE_MUTEX);
    if (shell_mutex == nullptr)
    {
        return 0;
    }

    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, REACH_HELPER_INSTANCE_MUTEX);
    if (instance_mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (instance_mutex != nullptr)
        {
            CloseHandle(instance_mutex);
        }
        CloseHandle(shell_mutex);
        return 0;
    }

    reach_helper_use_normal_priority();
    reach_diagnostics_log_install("service");
    (void)reach_crash_dump_register_local_dumps_elevated();
    reach_workload_session workload("service");
    reach_windows_workload_monitor *workload_monitor =
        reach_windows_workload_monitor_create("service", 1);
    reach_helper_hide_minimized_window_icons();

    if (reach_service_shared_writer_start() != REACH_OK)
    {
        reach_windows_workload_monitor_destroy(workload_monitor);
        CloseHandle(instance_mutex);
        CloseHandle(shell_mutex);
        return 1;
    }
    reach_helper_hotkey_callbacks hotkey_callbacks = {};
    hotkey_callbacks.game_mode_active = reach_helper_game_mode_active;
    hotkey_callbacks.escape_down = reach_window_drag_escape_any_thread;
    reach_helper_hotkeys_configure(&hotkey_callbacks);

    reach_window_placement_callbacks placement_callbacks = {};
    placement_callbacks.tracked_any_thread = reach_helper_is_tracked_window;
    placement_callbacks.list_tracked_any_thread = reach_helper_list_tracked_windows_any_thread;
    placement_callbacks.manipulated_any_thread = reach_helper_manipulated_window_any_thread;
    placement_callbacks.settled_any_thread = reach_helper_placement_settled_any_thread;
    (void)reach_window_placement_start(&placement_callbacks);

    reach_helper_publish_window_state();
    reach_helper_start_window_events();
    reach_sleep_restore_callbacks sleep_restore_callbacks = {};
    sleep_restore_callbacks.list_tracked_any_thread = reach_helper_list_tracked_windows_any_thread;
    sleep_restore_callbacks.manipulated_any_thread = reach_helper_manipulated_window_any_thread;
    if (reach_sleep_restore_start(&sleep_restore_callbacks) != REACH_OK)
    {
        reach_log_error("sleep restore registration failed");
    }
    reach_helper_start_move_worker();
    (void)reach_helper_start_hotkeys();
    reach_workload_record_phase("ready");

    int exit_code = reach_helper_run_pipe_server(shell_mutex);
    auto state = reach_helper_current_window_state();
    std::vector<HWND> raise(state.size());
    size_t raise_count = 0;
    for (uint32_t index = 0; index < state.size(); ++index)
    {
        if (state[index].behind_desktop == 0)
        {
            continue;
        }
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(state[index].window));
        if (hwnd == nullptr || !IsWindow(hwnd) || IsIconic(hwnd))
        {
            continue;
        }
        raise[raise_count++] = hwnd;
    }
    for (size_t index = 0; index < raise_count / 2; ++index)
    {
        HWND temporary = raise[index];
        raise[index] = raise[raise_count - 1 - index];
        raise[raise_count - 1 - index] = temporary;
    }
    if (raise_count > 0)
    {
        (void)reach_window_management_restack(nullptr, nullptr, 0, raise.data(), raise_count, 0);
    }
    reach_helper_stop_hotkeys();
    reach_helper_stop_move_worker();
    reach_press_hold_stop();
    reach_sleep_restore_stop();
    reach_helper_stop_window_events();
    reach_window_placement_stop();
    reach_service_shared_writer_stop();
    reach_windows_workload_monitor_destroy(workload_monitor);
    CloseHandle(instance_mutex);
    CloseHandle(shell_mutex);
    return exit_code;
}
