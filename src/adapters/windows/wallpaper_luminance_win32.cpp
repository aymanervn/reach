#include "reach/adapters/windows/render_adapters.h"
#include "reach/core/wallpaper_luminance.h"
#include "reach/ports/wallpaper_luminance.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <inspectable.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <cwchar>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
using winrt::Windows::Foundation::Metadata::ApiInformation;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
using winrt::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus;

static const uint32_t REACH_WALLPAPER_WPE_CREATE_INITIAL_MS = 350;
static const uint32_t REACH_WALLPAPER_WPE_SETTLE_MS = 1500;
static const uint32_t REACH_WALLPAPER_WPE_DESTROY_MS = 100;
static const uint32_t REACH_WALLPAPER_DIR_CHANGE_MS = 250;
static const uint32_t REACH_WALLPAPER_BLACK_RETRY_MS = 1000;
static const uint32_t REACH_WALLPAPER_LIVE_SAFETY_POLL_MS = 3000;
static const uint32_t REACH_WALLPAPER_POKE_FALLBACK_MS = 150;
static const uint32_t REACH_WALLPAPER_STAGING_DEFER_MS = 20;
static const int32_t REACH_WALLPAPER_MAX_STAGING_RETRIES = 3;
static const int32_t REACH_WALLPAPER_MAX_BLACK_RETRIES = 2;
static const uint32_t REACH_WALLPAPER_SAMPLE_STEP_X = 13u;
static const uint32_t REACH_WALLPAPER_SAMPLE_STEP_Y = 4u;
static const uint32_t REACH_WALLPAPER_MAX_CACHED_ROWS = 256u;
static const size_t REACH_WALLPAPER_MAX_CACHED_MONITORS = 16u;
static const size_t REACH_WALLPAPER_MAX_DIR_WATCHERS = 4u;

struct reach_wallpaper_monitor_rows
{
    reach_rect_i32 monitor_bounds;
    std::vector<reach_wallpaper_row_histogram> row_histograms;
};

struct reach_workerw_child_info
{
    HWND hwnd;
    RECT rect;
    int32_t visible;
};

struct reach_wallpaper_luminance_impl
{
    reach_desktop_host_port desktop_host;
    std::mutex mutex;
    HANDLE wake_event;
    HANDLE stop_event;
    std::thread worker;
    std::thread hook_thread;
    std::atomic<DWORD> hook_thread_id;
    int32_t stop;
    int32_t enabled;
    std::vector<reach_wallpaper_target> targets;
    int32_t targets_dirty;
    int32_t pending;
    std::chrono::steady_clock::time_point target_time;
    int32_t followup_pending;
    std::chrono::steady_clock::time_point followup_time;
    int32_t pending_on_show;
    int32_t visibility_check_pending;
    int32_t reset_black_retries;
    reach_wallpaper_luminance_on_worker callback;
    void *callback_user;
    std::vector<reach_wallpaper_monitor_rows> cached_monitors;
};

static std::mutex g_hookInstanceMutex;
static reach_wallpaper_luminance_impl *g_hookInstance = nullptr;

static HWND reach_wallpaper_luminance_workerw(const reach_wallpaper_luminance_impl *impl)
{
    if (impl == nullptr || impl->desktop_host.ops.wallpaper_window == nullptr)
    {
        return nullptr;
    }
    return reinterpret_cast<HWND>(impl->desktop_host.ops.wallpaper_window(impl->desktop_host.host));
}

struct reach_wallpaper_workerw_enum_context
{
    HWND workerw;
    std::vector<reach_workerw_child_info> *children;
};

static BOOL CALLBACK reach_wallpaper_collect_workerw_children(HWND child, LPARAM lparam)
{
    auto *context = reinterpret_cast<reach_wallpaper_workerw_enum_context *>(lparam);
    if (context == nullptr || context->children == nullptr)
    {
        return FALSE;
    }
    if (GetParent(child) != context->workerw)
    {
        return TRUE;
    }
    RECT rect = {};
    if (!GetWindowRect(child, &rect))
    {
        return TRUE;
    }
    context->children->push_back({child, rect, IsWindowVisible(child) ? 1 : 0});
    return TRUE;
}

static void reach_wallpaper_snapshot_workerw_children(const reach_wallpaper_luminance_impl *impl,
                                                      std::vector<reach_workerw_child_info> *out)
{
    out->clear();
    HWND workerw = reach_wallpaper_luminance_workerw(impl);
    if (workerw != nullptr && IsWindow(workerw))
    {
        reach_wallpaper_workerw_enum_context context = {workerw, out};
        EnumChildWindows(workerw, reach_wallpaper_collect_workerw_children,
                         reinterpret_cast<LPARAM>(&context));
    }
}

struct reach_workerw_strip_match
{
    int32_t any_covering;
    int32_t any_visible;
    HWND covering_hwnd;
};

static reach_workerw_strip_match
reach_wallpaper_match_strip(const std::vector<reach_workerw_child_info> &children,
                            reach_wallpaper_strip strip)
{
    reach_workerw_strip_match match = {};
    RECT strip_rect = {strip.left, strip.top, strip.right, strip.bottom};
    for (const reach_workerw_child_info &child : children)
    {
        RECT intersect = {};
        if (IntersectRect(&intersect, &child.rect, &strip_rect))
        {
            match.any_covering = 1;
            if (match.covering_hwnd == nullptr)
            {
                match.covering_hwnd = child.hwnd;
            }
            if (child.visible)
            {
                match.any_visible = 1;
                match.covering_hwnd = child.hwnd;
                break;
            }
        }
    }
    return match;
}

static void reach_wallpaper_luminance_schedule_locked(reach_wallpaper_luminance_impl *impl,
                                                      uint32_t delay_ms, int32_t with_followup,
                                                      uint32_t followup_delay_ms,
                                                      int32_t clear_followup, int32_t reset_black)
{
    if (impl == nullptr || !impl->enabled)
    {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    auto desired = now + std::chrono::milliseconds(delay_ms);
    if (!impl->pending || desired < impl->target_time)
    {
        impl->target_time = desired;
    }
    impl->pending = 1;
    if (clear_followup)
    {
        impl->followup_pending = 0;
    }
    if (with_followup)
    {
        auto followup = now + std::chrono::milliseconds(followup_delay_ms);
        if (!impl->followup_pending || followup > impl->followup_time)
        {
            impl->followup_time = followup;
        }
        impl->followup_pending = 1;
    }
    if (reset_black)
    {
        impl->reset_black_retries = 1;
    }
    if (impl->wake_event != nullptr)
    {
        SetEvent(impl->wake_event);
    }
}

static void reach_wallpaper_luminance_schedule(reach_wallpaper_luminance_impl *impl,
                                               uint32_t delay_ms, int32_t with_followup,
                                               uint32_t followup_delay_ms, int32_t clear_followup,
                                               int32_t reset_black)
{
    if (impl == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    reach_wallpaper_luminance_schedule_locked(impl, delay_ms, with_followup, followup_delay_ms,
                                              clear_followup, reset_black);
}

static int64_t reach_wallpaper_rect_overlap_area(reach_rect_i32 a, reach_wallpaper_strip b)
{
    int64_t left = a.left > b.left ? a.left : b.left;
    int64_t top = a.top > b.top ? a.top : b.top;
    int64_t right = a.right < b.right ? a.right : b.right;
    int64_t bottom = a.bottom < b.bottom ? a.bottom : b.bottom;
    if (right <= left || bottom <= top)
    {
        return 0;
    }
    return (right - left) * (bottom - top);
}

static int32_t
reach_wallpaper_luminance_compute_cached_locked(const reach_wallpaper_luminance_impl *impl,
                                                reach_wallpaper_strip strip, float *out_luminance)
{
    if (impl == nullptr || out_luminance == nullptr || strip.right <= strip.left ||
        strip.bottom <= strip.top)
    {
        return 0;
    }
    const reach_wallpaper_monitor_rows *best = nullptr;
    int64_t best_area = 0;
    for (const reach_wallpaper_monitor_rows &entry : impl->cached_monitors)
    {
        int64_t area = reach_wallpaper_rect_overlap_area(entry.monitor_bounds, strip);
        if (area > 0 && area >= best_area)
        {
            best_area = area;
            best = &entry;
        }
    }
    if (best == nullptr || best->row_histograms.empty())
    {
        return 0;
    }
    int32_t row_count = static_cast<int32_t>(best->row_histograms.size());
    int32_t y0 = strip.top - best->monitor_bounds.top;
    int32_t y1 = strip.bottom - best->monitor_bounds.top;
    if (y0 < 0)
    {
        y0 = 0;
    }
    if (y1 > row_count)
    {
        y1 = row_count;
    }
    if (y1 <= y0)
    {
        return 0;
    }
    uint32_t bins[REACH_WALLPAPER_LIGHTNESS_BINS] = {};
    for (int32_t y = y0; y < y1; ++y)
    {
        const reach_wallpaper_row_histogram &row = best->row_histograms[static_cast<size_t>(y)];
        for (uint32_t b = 0; b < REACH_WALLPAPER_LIGHTNESS_BINS; ++b)
        {
            bins[b] += static_cast<uint32_t>(row.bins[b]);
        }
    }
    *out_luminance = reach_wallpaper_score_from_histogram(bins);
    return 1;
}

static void CALLBACK reach_wallpaper_object_visibility_hook(HWINEVENTHOOK hook, DWORD event,
                                                            HWND hwnd, LONG id_object,
                                                            LONG id_child, DWORD event_thread,
                                                            DWORD event_time)
{
    (void)hook;
    (void)event_thread;
    (void)event_time;
    if ((event != EVENT_OBJECT_SHOW && event != EVENT_OBJECT_HIDE) || id_object != OBJID_WINDOW ||
        id_child != CHILDID_SELF || hwnd == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> guard(g_hookInstanceMutex);
    reach_wallpaper_luminance_impl *impl = g_hookInstance;
    if (impl == nullptr)
    {
        return;
    }
    HWND workerw = reach_wallpaper_luminance_workerw(impl);
    if (workerw == nullptr || GetParent(hwnd) != workerw)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (!impl->enabled)
    {
        return;
    }
    if (event == EVENT_OBJECT_SHOW)
    {
        if (impl->pending_on_show || impl->visibility_check_pending)
        {
            impl->pending_on_show = 0;
            impl->visibility_check_pending = 0;
            reach_wallpaper_luminance_schedule_locked(impl, 0, 0, 0, 0, 1);
        }
    }
    else
    {
        impl->visibility_check_pending = 1;
        if (impl->wake_event != nullptr)
        {
            SetEvent(impl->wake_event);
        }
    }
}

static void reach_wallpaper_hook_thread_main(reach_wallpaper_luminance_impl *impl,
                                             HANDLE ready_event)
{
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    impl->hook_thread_id.store(GetCurrentThreadId());
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, nullptr,
                                         reach_wallpaper_object_visibility_hook, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (ready_event != nullptr)
    {
        SetEvent(ready_event);
    }
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (message.message == WM_QUIT)
        {
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (hook != nullptr)
    {
        UnhookWinEvent(hook);
    }
}

static int32_t reach_wallpaper_path_is_system_root(const wchar_t *dir_path)
{
    if (dir_path == nullptr || dir_path[0] == 0)
    {
        return 1;
    }
    wchar_t win_dir[MAX_PATH] = {};
    UINT win_len = GetWindowsDirectoryW(win_dir, MAX_PATH);
    if (win_len == 0 || win_len >= MAX_PATH)
    {
        return 0;
    }
    while (win_len > 0 && (win_dir[win_len - 1] == L'\\' || win_dir[win_len - 1] == L'/'))
    {
        win_dir[--win_len] = 0;
    }
    if (win_len == 0)
    {
        return 0;
    }
    if (_wcsnicmp(dir_path, win_dir, win_len) == 0 &&
        (dir_path[win_len] == 0 || dir_path[win_len] == L'\\' || dir_path[win_len] == L'/'))
    {
        return 1;
    }
    return 0;
}

static int32_t reach_wallpaper_filename_is_ignored(const wchar_t *name, size_t count)
{
    if (name == nullptr || count < 4)
    {
        return 0;
    }
    const wchar_t *ext = name + (count - 4);
    return _wcsnicmp(ext, L".log", 4) == 0 || _wcsnicmp(ext, L".txt", 4) == 0;
}

static int32_t reach_wallpaper_resolve_hwnd_dir(HWND hwnd, wchar_t *out_dir, size_t out_capacity)
{
    if (hwnd == nullptr || out_dir == nullptr || out_capacity == 0)
    {
        return 0;
    }
    out_dir[0] = 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0)
    {
        return 0;
    }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr)
    {
        return 0;
    }
    DWORD size = static_cast<DWORD>(out_capacity);
    BOOL ok = QueryFullProcessImageNameW(process, 0, out_dir, &size);
    CloseHandle(process);
    if (!ok || out_dir[0] == 0)
    {
        out_dir[0] = 0;
        return 0;
    }
    wchar_t *slash = wcsrchr(out_dir, L'\\');
    if (slash == nullptr || slash == out_dir)
    {
        out_dir[0] = 0;
        return 0;
    }
    *slash = 0;
    if (reach_wallpaper_path_is_system_root(out_dir))
    {
        out_dir[0] = 0;
        return 0;
    }
    return 1;
}

struct reach_wallpaper_dir_watcher
{
    HANDLE dir_handle = INVALID_HANDLE_VALUE;
    OVERLAPPED overlapped = {};
    alignas(DWORD) uint8_t buffer[4096] = {};
    wchar_t dir_path[520] = {};
    int32_t armed = 0;

    void init(void)
    {
        if (overlapped.hEvent == nullptr)
        {
            overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        }
    }

    void close(void)
    {
        if (dir_handle != INVALID_HANDLE_VALUE)
        {
            if (armed)
            {
                CancelIoEx(dir_handle, &overlapped);
                DWORD transferred = 0;
                GetOverlappedResult(dir_handle, &overlapped, &transferred, TRUE);
                armed = 0;
            }
            CloseHandle(dir_handle);
            dir_handle = INVALID_HANDLE_VALUE;
        }
        dir_path[0] = 0;
        if (overlapped.hEvent != nullptr)
        {
            ResetEvent(overlapped.hEvent);
        }
    }

    void destroy(void)
    {
        close();
        if (overlapped.hEvent != nullptr)
        {
            CloseHandle(overlapped.hEvent);
            overlapped.hEvent = nullptr;
        }
    }

    void arm(void)
    {
        if (dir_handle == INVALID_HANDLE_VALUE || overlapped.hEvent == nullptr || armed)
        {
            return;
        }
        ResetEvent(overlapped.hEvent);
        overlapped.Internal = 0;
        overlapped.InternalHigh = 0;
        overlapped.Offset = 0;
        overlapped.OffsetHigh = 0;
        BOOL ok =
            ReadDirectoryChangesW(dir_handle, buffer, static_cast<DWORD>(sizeof(buffer)), FALSE,
                                  FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME,
                                  nullptr, &overlapped, nullptr);
        if (ok)
        {
            armed = 1;
        }
        else
        {
            close();
        }
    }

    int32_t open_dir(const wchar_t *next_dir)
    {
        init();
        if (overlapped.hEvent == nullptr || next_dir == nullptr || next_dir[0] == 0)
        {
            return 0;
        }
        close();
        HANDLE handle = CreateFileW(
            next_dir, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            return 0;
        }
        dir_handle = handle;
        wcsncpy_s(dir_path, next_dir, _TRUNCATE);
        arm();
        return armed;
    }

    int32_t consume_and_rearm(void)
    {
        if (dir_handle == INVALID_HANDLE_VALUE || !armed)
        {
            return 0;
        }
        DWORD bytes = 0;
        BOOL ok = GetOverlappedResult(dir_handle, &overlapped, &bytes, FALSE);
        armed = 0;
        if (!ok)
        {
            close();
            return 0;
        }
        int32_t relevant = 0;
        if (bytes == 0)
        {
            relevant = 1;
        }
        else
        {
            DWORD offset = 0;
            while (offset + sizeof(FILE_NOTIFY_INFORMATION) <= bytes)
            {
                const FILE_NOTIFY_INFORMATION *info =
                    reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(buffer + offset);
                size_t name_bytes = info->FileNameLength;
                size_t available_bytes = static_cast<size_t>(bytes - offset) -
                                         offsetof(FILE_NOTIFY_INFORMATION, FileName);
                if (name_bytes > available_bytes)
                {
                    name_bytes = available_bytes;
                }
                size_t name_chars = name_bytes / sizeof(WCHAR);
                if (!reach_wallpaper_filename_is_ignored(info->FileName, name_chars))
                {
                    relevant = 1;
                    break;
                }
                if (info->NextEntryOffset == 0 || info->NextEntryOffset > bytes - offset)
                {
                    break;
                }
                offset += info->NextEntryOffset;
            }
        }
        arm();
        return relevant;
    }
};

struct reach_wallpaper_hwnd_dir_entry
{
    HWND hwnd;
    wchar_t dir_path[520];
};

struct reach_wallpaper_dir_watcher_pool
{
    reach_wallpaper_dir_watcher watchers[REACH_WALLPAPER_MAX_DIR_WATCHERS];
    std::vector<reach_wallpaper_hwnd_dir_entry> hwnd_cache;

    void close_all(void)
    {
        for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
        {
            watchers[i].close();
        }
        hwnd_cache.clear();
    }

    void destroy_all(void)
    {
        for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
        {
            watchers[i].destroy();
        }
        hwnd_cache.clear();
    }

    const wchar_t *resolve_cached_dir(HWND hwnd)
    {
        if (hwnd == nullptr)
        {
            return nullptr;
        }
        for (const reach_wallpaper_hwnd_dir_entry &entry : hwnd_cache)
        {
            if (entry.hwnd == hwnd)
            {
                return entry.dir_path[0] != 0 ? entry.dir_path : nullptr;
            }
        }
        reach_wallpaper_hwnd_dir_entry added = {};
        added.hwnd = hwnd;
        (void)reach_wallpaper_resolve_hwnd_dir(hwnd, added.dir_path, 520);
        if (hwnd_cache.size() >= REACH_WALLPAPER_MAX_TARGETS)
        {
            hwnd_cache.erase(hwnd_cache.begin());
        }
        hwnd_cache.push_back(added);
        const reach_wallpaper_hwnd_dir_entry &back = hwnd_cache.back();
        return back.dir_path[0] != 0 ? back.dir_path : nullptr;
    }

    void sync_hwnds(const std::vector<HWND> &hwnds)
    {
        if (hwnds.empty())
        {
            close_all();
            return;
        }

        for (size_t i = hwnd_cache.size(); i > 0; --i)
        {
            int32_t present = 0;
            for (HWND hwnd : hwnds)
            {
                if (hwnd_cache[i - 1].hwnd == hwnd)
                {
                    present = 1;
                    break;
                }
            }
            if (!present)
            {
                hwnd_cache.erase(hwnd_cache.begin() + static_cast<ptrdiff_t>(i - 1));
            }
        }

        wchar_t desired_dirs[REACH_WALLPAPER_MAX_DIR_WATCHERS][520] = {};
        size_t desired_count = 0;
        for (HWND hwnd : hwnds)
        {
            const wchar_t *dir = resolve_cached_dir(hwnd);
            if (dir == nullptr || dir[0] == 0)
            {
                continue;
            }
            int32_t duplicate = 0;
            for (size_t j = 0; j < desired_count; ++j)
            {
                if (_wcsicmp(desired_dirs[j], dir) == 0)
                {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate && desired_count < REACH_WALLPAPER_MAX_DIR_WATCHERS)
            {
                wcsncpy_s(desired_dirs[desired_count++], dir, _TRUNCATE);
            }
        }

        for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
        {
            if (watchers[i].dir_handle == INVALID_HANDLE_VALUE)
            {
                continue;
            }
            int32_t needed = 0;
            for (size_t j = 0; j < desired_count; ++j)
            {
                if (_wcsicmp(watchers[i].dir_path, desired_dirs[j]) == 0)
                {
                    needed = 1;
                    break;
                }
            }
            if (!needed)
            {
                watchers[i].close();
            }
            else
            {
                watchers[i].arm();
            }
        }

        for (size_t j = 0; j < desired_count; ++j)
        {
            int32_t found = 0;
            for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
            {
                if (watchers[i].dir_handle != INVALID_HANDLE_VALUE &&
                    _wcsicmp(watchers[i].dir_path, desired_dirs[j]) == 0)
                {
                    found = 1;
                    break;
                }
            }
            if (found)
            {
                continue;
            }
            for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
            {
                if (watchers[i].dir_handle == INVALID_HANDLE_VALUE)
                {
                    (void)watchers[i].open_dir(desired_dirs[j]);
                    break;
                }
            }
        }
    }
};

struct reach_wallpaper_copy_slice
{
    uint32_t target_id;
    UINT dst_y;
    UINT width;
    UINT height;
};

struct reach_wallpaper_target_sample
{
    uint32_t target_id;
    reach_wallpaper_strip_sample sample;
};

struct reach_wallpaper_capture_context
{
    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11DeviceContext> d3d_context;
    IDirect3DDevice winrt_device{nullptr};
    ComPtr<ID3D11Texture2D> staging;
    UINT staging_width = 0;
    UINT staging_height = 0;
    DXGI_FORMAT staging_format = DXGI_FORMAT_UNKNOWN;
    int32_t capabilities_checked = 0;
    int32_t borderless_supported = 0;
    int32_t min_interval_supported = 0;

    HANDLE frame_event = nullptr;
    HWND session_hwnd = nullptr;
    GraphicsCaptureItem item{nullptr};
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};
    winrt::event_token frame_token{};
    winrt::event_token closed_token{};
    int32_t session_active = 0;
    int32_t pool_width = 0;
    int32_t pool_height = 0;
    int32_t fast_interval = 0;
    std::atomic<int32_t> item_closed{0};

    int32_t staging_pending = 0;
    int32_t staging_retries = 0;
    std::vector<reach_wallpaper_copy_slice> pending_slices;
    std::chrono::steady_clock::time_point staging_ready_time;

    void init(void)
    {
        if (frame_event == nullptr)
        {
            frame_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        }
    }

    void close_session(void)
    {
        if (pool && frame_token.value != 0)
        {
            try
            {
                pool.FrameArrived(frame_token);
            }
            catch (...)
            {
            }
        }
        frame_token = {};
        if (item && closed_token.value != 0)
        {
            try
            {
                item.Closed(closed_token);
            }
            catch (...)
            {
            }
        }
        closed_token = {};
        if (session)
        {
            try
            {
                session.Close();
            }
            catch (...)
            {
            }
            session = nullptr;
        }
        if (pool)
        {
            try
            {
                pool.Close();
            }
            catch (...)
            {
            }
            pool = nullptr;
        }
        item = nullptr;
        session_hwnd = nullptr;
        session_active = 0;
        pool_width = 0;
        pool_height = 0;
        fast_interval = 0;
        item_closed.store(0);
        staging_pending = 0;
        staging_retries = 0;
        pending_slices.clear();
        if (frame_event != nullptr)
        {
            ResetEvent(frame_event);
        }
    }

    void reset(void)
    {
        close_session();
        staging.Reset();
        staging_width = 0;
        staging_height = 0;
        staging_format = DXGI_FORMAT_UNKNOWN;
        winrt_device = nullptr;
        d3d_context.Reset();
        d3d_device.Reset();
    }

    void destroy(void)
    {
        reset();
        if (frame_event != nullptr)
        {
            CloseHandle(frame_event);
            frame_event = nullptr;
        }
    }

    int32_t ensure_device(void)
    {
        init();
        if (frame_event == nullptr)
        {
            return 0;
        }
        if (d3d_device != nullptr && d3d_context != nullptr && winrt_device != nullptr)
        {
            if (SUCCEEDED(d3d_device->GetDeviceRemovedReason()))
            {
                return 1;
            }
            reset();
        }

        D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                       D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                       D3D11_SDK_VERSION, &d3d_device, &fl, &d3d_context);
        if (FAILED(hr))
        {
            reset();
            return 0;
        }

        ComPtr<IDXGIDevice> dxgi_device;
        hr = d3d_device.As(&dxgi_device);
        if (FAILED(hr))
        {
            reset();
            return 0;
        }

        ComPtr<IInspectable> inspectable_device;
        hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi_device.Get(), &inspectable_device);
        if (FAILED(hr))
        {
            reset();
            return 0;
        }
        winrt::copy_from_abi(winrt_device, inspectable_device.Get());
        if (!winrt_device)
        {
            reset();
            return 0;
        }

        if (!capabilities_checked)
        {
            capabilities_checked = 1;
            borderless_supported = 0;
            min_interval_supported = 0;
            try
            {
                if (ApiInformation::IsPropertyPresent(
                        L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired"))
                {
                    borderless_supported = 1;
                    if (ApiInformation::IsTypePresent(
                            L"Windows.Graphics.Capture.GraphicsCaptureAccess"))
                    {
                        try
                        {
                            auto status = GraphicsCaptureAccess::RequestAccessAsync(
                                              GraphicsCaptureAccessKind::Borderless)
                                              .get();
                            if (status == AppCapabilityAccessStatus::DeniedByUser ||
                                status == AppCapabilityAccessStatus::DeniedBySystem)
                            {
                                borderless_supported = 0;
                            }
                        }
                        catch (...)
                        {
                        }
                    }
                }
            }
            catch (...)
            {
                borderless_supported = 0;
            }
            try
            {
                min_interval_supported =
                    ApiInformation::IsPropertyPresent(
                        L"Windows.Graphics.Capture.GraphicsCaptureSession", L"MinUpdateInterval")
                        ? 1
                        : 0;
            }
            catch (...)
            {
                min_interval_supported = 0;
            }
        }
        return 1;
    }

    int32_t ensure_staging(UINT width, UINT height, DXGI_FORMAT format)
    {
        if (staging != nullptr && staging_width >= width && staging_height >= height &&
            staging_format == format)
        {
            return 1;
        }
        staging.Reset();
        staging_width = 0;
        staging_height = 0;
        staging_format = DXGI_FORMAT_UNKNOWN;

        D3D11_TEXTURE2D_DESC staging_desc = {};
        staging_desc.Width = width;
        staging_desc.Height = height;
        staging_desc.MipLevels = 1;
        staging_desc.ArraySize = 1;
        staging_desc.Format = format;
        staging_desc.SampleDesc.Count = 1;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(d3d_device->CreateTexture2D(&staging_desc, nullptr, &staging)))
        {
            return 0;
        }
        staging_width = width;
        staging_height = height;
        staging_format = format;
        return 1;
    }

    void set_interval_fast(int32_t fast)
    {
        if (!session_active || !session || !min_interval_supported)
        {
            return;
        }
        int32_t desired = fast ? 1 : 0;
        if (fast_interval == desired)
        {
            return;
        }
        try
        {
            session.MinUpdateInterval(
                desired ? std::chrono::milliseconds(0)
                        : std::chrono::milliseconds(REACH_WALLPAPER_LIVE_SAFETY_POLL_MS));
            fast_interval = desired;
        }
        catch (...)
        {
        }
    }

    int32_t open_session(HWND progman, HANDLE wake_event)
    {
        close_session();
        if (progman == nullptr || !IsWindow(progman) || !ensure_device())
        {
            return 0;
        }
        if (!borderless_supported)
        {
            return 0;
        }
        try
        {
            auto factory =
                winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
            GraphicsCaptureItem created_item{nullptr};
            HRESULT hr = factory->CreateForWindow(
                progman, winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(),
                winrt::put_abi(created_item));
            if (FAILED(hr) || !created_item)
            {
                return 0;
            }
            auto size = created_item.Size();
            if (size.Width <= 0 || size.Height <= 0)
            {
                return 0;
            }
            auto created_pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
                winrt_device, DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, size);
            auto created_session = created_pool.CreateCaptureSession(created_item);
            created_session.IsCursorCaptureEnabled(false);
            try
            {
                created_session.IsBorderRequired(false);
                if (created_session.IsBorderRequired())
                {
                    borderless_supported = 0;
                    created_session.Close();
                    created_pool.Close();
                    return 0;
                }
            }
            catch (...)
            {
                borderless_supported = 0;
                try
                {
                    created_session.Close();
                }
                catch (...)
                {
                }
                try
                {
                    created_pool.Close();
                }
                catch (...)
                {
                }
                return 0;
            }
            if (min_interval_supported)
            {
                try
                {
                    created_session.MinUpdateInterval(std::chrono::milliseconds(0));
                }
                catch (...)
                {
                }
            }

            ResetEvent(frame_event);
            item_closed.store(0);
            HANDLE fe = frame_event;
            frame_token = created_pool.FrameArrived(
                [fe](Direct3D11CaptureFramePool const &,
                     winrt::Windows::Foundation::IInspectable const &) { SetEvent(fe); });
            closed_token = created_item.Closed(
                [this, wake_event](GraphicsCaptureItem const &,
                                   winrt::Windows::Foundation::IInspectable const &)
                {
                    item_closed.store(1);
                    if (wake_event != nullptr)
                    {
                        SetEvent(wake_event);
                    }
                });

            item = std::move(created_item);
            pool = std::move(created_pool);
            session = std::move(created_session);
            session_hwnd = progman;
            pool_width = size.Width;
            pool_height = size.Height;
            fast_interval = 1;
            session_active = 1;
            session.StartCapture();
            return 1;
        }
        catch (...)
        {
            reset();
            return 0;
        }
    }

    int32_t copy_arrived_frame(const std::vector<reach_wallpaper_target> &live_targets)
    {
        if (!session_active || !pool || session_hwnd == nullptr || !IsWindow(session_hwnd))
        {
            close_session();
            return 0;
        }
        ResetEvent(frame_event);
        if (live_targets.empty())
        {
            return 0;
        }
        RECT progman_rect = {};
        if (!GetWindowRect(session_hwnd, &progman_rect))
        {
            close_session();
            return 0;
        }

        try
        {
            Direct3D11CaptureFrame frame{nullptr};
            while (auto next = pool.TryGetNextFrame())
            {
                if (frame)
                {
                    frame.Close();
                }
                frame = std::move(next);
            }
            if (!frame)
            {
                return 0;
            }

            auto content_size = frame.ContentSize();
            int32_t resized =
                content_size.Width > 0 && content_size.Height > 0 &&
                (content_size.Width != pool_width || content_size.Height != pool_height);
            int32_t copied = 0;
            auto surface = frame.Surface();
            ComPtr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
            if (SUCCEEDED(surface.as<IUnknown>()->QueryInterface(IID_PPV_ARGS(&access))))
            {
                ComPtr<ID3D11Texture2D> src_tex;
                if (SUCCEEDED(access->GetInterface(IID_PPV_ARGS(&src_tex))))
                {
                    D3D11_TEXTURE2D_DESC desc = {};
                    src_tex->GetDesc(&desc);

                    struct copy_job
                    {
                        uint32_t target_id;
                        D3D11_BOX box;
                        UINT dst_y;
                        UINT width;
                        UINT height;
                    };
                    std::vector<copy_job> jobs;
                    jobs.reserve(live_targets.size());
                    UINT max_w = 0;
                    UINT total_h = 0;
                    for (const reach_wallpaper_target &target : live_targets)
                    {
                        int32_t strip_w = target.strip.right - target.strip.left;
                        int32_t strip_h = target.strip.bottom - target.strip.top;
                        if (strip_w <= 0 || strip_h <= 0)
                        {
                            continue;
                        }
                        int32_t rel_x = target.strip.left - progman_rect.left;
                        int32_t rel_y = target.strip.top - progman_rect.top;
                        int32_t x0 = rel_x < 0 ? 0 : rel_x;
                        int32_t y0 = rel_y < 0 ? 0 : rel_y;
                        int32_t x1 = rel_x + strip_w;
                        int32_t y1 = rel_y + strip_h;
                        if (x1 > static_cast<int32_t>(desc.Width))
                        {
                            x1 = static_cast<int32_t>(desc.Width);
                        }
                        if (y1 > static_cast<int32_t>(desc.Height))
                        {
                            y1 = static_cast<int32_t>(desc.Height);
                        }
                        if (x1 > x0 && y1 > y0)
                        {
                            UINT cw = static_cast<UINT>(x1 - x0);
                            UINT ch = static_cast<UINT>(y1 - y0);
                            D3D11_BOX box = {static_cast<UINT>(x0), static_cast<UINT>(y0), 0,
                                             static_cast<UINT>(x1), static_cast<UINT>(y1), 1};
                            jobs.push_back({target.id, box, total_h, cw, ch});
                            if (cw > max_w)
                            {
                                max_w = cw;
                            }
                            total_h += ch;
                        }
                    }

                    if (!jobs.empty() && max_w > 0 && total_h > 0 &&
                        ensure_staging(max_w, total_h, desc.Format))
                    {
                        pending_slices.clear();
                        pending_slices.reserve(jobs.size());
                        for (const copy_job &job : jobs)
                        {
                            d3d_context->CopySubresourceRegion(staging.Get(), 0, 0, job.dst_y, 0,
                                                               src_tex.Get(), 0, &job.box);
                            pending_slices.push_back(
                                {job.target_id, job.dst_y, job.width, job.height});
                        }
                        d3d_context->Flush();
                        staging_pending = 1;
                        staging_retries = 0;
                        staging_ready_time =
                            std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(REACH_WALLPAPER_STAGING_DEFER_MS);
                        copied = 1;
                    }
                }
            }
            frame.Close();

            if (resized)
            {
                pool.Recreate(winrt_device, DirectXPixelFormat::B8G8R8A8UIntNormalized, 1,
                              content_size);
                pool_width = content_size.Width;
                pool_height = content_size.Height;
            }

            if (min_interval_supported)
            {
                if (!resized)
                {
                    set_interval_fast(0);
                }
            }
            else
            {
                close_session();
            }

            if (!copied && d3d_device != nullptr && FAILED(d3d_device->GetDeviceRemovedReason()))
            {
                reset();
            }
            return copied;
        }
        catch (...)
        {
            reset();
            return 0;
        }
    }

    int32_t try_read_staging(std::vector<reach_wallpaper_target_sample> *out_samples)
    {
        if (!staging_pending || staging == nullptr || d3d_context == nullptr ||
            out_samples == nullptr || pending_slices.empty())
        {
            staging_pending = 0;
            pending_slices.clear();
            return -1;
        }
        UINT flags =
            staging_retries < REACH_WALLPAPER_MAX_STAGING_RETRIES ? D3D11_MAP_FLAG_DO_NOT_WAIT : 0u;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        HRESULT hr = d3d_context->Map(staging.Get(), 0, D3D11_MAP_READ, flags, &mapped);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
        {
            ++staging_retries;
            staging_ready_time = std::chrono::steady_clock::now() +
                                 std::chrono::milliseconds(REACH_WALLPAPER_STAGING_DEFER_MS);
            return 0;
        }
        staging_pending = 0;
        staging_retries = 0;
        if (FAILED(hr))
        {
            pending_slices.clear();
            if (d3d_device != nullptr && FAILED(d3d_device->GetDeviceRemovedReason()))
            {
                reset();
            }
            return -1;
        }

        out_samples->clear();
        out_samples->reserve(pending_slices.size());
        const uint8_t *base = static_cast<const uint8_t *>(mapped.pData);
        for (const reach_wallpaper_copy_slice &slice : pending_slices)
        {
            const uint8_t *slice_ptr =
                base + static_cast<size_t>(slice.dst_y) * static_cast<size_t>(mapped.RowPitch);
            reach_wallpaper_strip_sample sample = reach_wallpaper_strip_sample_bgra(
                slice_ptr, slice.width, slice.height, mapped.RowPitch,
                REACH_WALLPAPER_SAMPLE_STEP_X, REACH_WALLPAPER_SAMPLE_STEP_Y);
            out_samples->push_back({slice.target_id, sample});
        }
        d3d_context->Unmap(staging.Get(), 0);
        pending_slices.clear();
        return 1;
    }
};

static int32_t &reach_wallpaper_black_retry_slot(std::vector<std::pair<uint32_t, int32_t>> &slots,
                                                 uint32_t target_id)
{
    for (auto &entry : slots)
    {
        if (entry.first == target_id)
        {
            return entry.second;
        }
    }
    slots.push_back({target_id, 0});
    return slots.back().second;
}

static DWORD reach_wallpaper_compute_wait_ms(std::chrono::steady_clock::time_point now,
                                             int32_t has_deadline,
                                             std::chrono::steady_clock::time_point deadline)
{
    if (!has_deadline)
    {
        return INFINITE;
    }
    if (now >= deadline)
    {
        return 0;
    }
    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    if (diff < 1)
    {
        return 1;
    }
    if (diff > 60000)
    {
        return 60000;
    }
    return static_cast<DWORD>(diff);
}

static void reach_wallpaper_luminance_worker_main(reach_wallpaper_luminance_impl *impl)
{
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    {
        reach_wallpaper_capture_context capture_ctx;
        reach_wallpaper_dir_watcher_pool dir_watchers;
        std::vector<reach_wallpaper_target> live_targets;
        std::vector<std::pair<uint32_t, int32_t>> black_retries;
        std::vector<reach_workerw_child_info> workerw_children;
        std::vector<HWND> covering_hwnds;
        std::vector<reach_wallpaper_target_sample> read_samples;
        std::vector<reach_wallpaper_luminance_sample> batch;
        int32_t has_last_live_measure = 0;
        int32_t poke_fallback_pending = 0;
        std::chrono::steady_clock::time_point last_live_measure_time;
        std::chrono::steady_clock::time_point poke_fallback_time;

        for (;;)
        {
            std::vector<reach_wallpaper_target> active_targets;
            reach_wallpaper_luminance_on_worker callback = nullptr;
            void *callback_user = nullptr;
            int32_t should_measure = 0;
            int32_t should_check_visibility = 0;
            int32_t should_read_staging = 0;
            int32_t should_reopen_session = 0;
            DWORD wait_ms = INFINITE;
            int32_t enabled = 0;

            {
                std::lock_guard<std::mutex> lock(impl->mutex);
                if (impl->stop)
                {
                    break;
                }
                enabled = impl->enabled;
                if (enabled)
                {
                    auto now = std::chrono::steady_clock::now();
                    if (capture_ctx.staging_pending && now >= capture_ctx.staging_ready_time)
                    {
                        should_read_staging = 1;
                        callback = impl->callback;
                        callback_user = impl->callback_user;
                    }
                    else if (poke_fallback_pending && now >= poke_fallback_time)
                    {
                        poke_fallback_pending = 0;
                        should_reopen_session = 1;
                    }
                    else
                    {
                        int32_t live_active = !live_targets.empty() ? 1 : 0;
                        int32_t borderless_unavailable =
                            capture_ctx.capabilities_checked && !capture_ctx.borderless_supported;
                        int32_t use_fallback_timer =
                            live_active && has_last_live_measure && !borderless_unavailable &&
                            (!capture_ctx.min_interval_supported || !capture_ctx.session_active);
                        auto safety_deadline =
                            last_live_measure_time +
                            std::chrono::milliseconds(REACH_WALLPAPER_LIVE_SAFETY_POLL_MS);
                        int32_t pending_due = impl->pending && now >= impl->target_time;
                        int32_t followup_due = impl->followup_pending && now >= impl->followup_time;
                        int32_t safety_due = use_fallback_timer && now >= safety_deadline;

                        if (pending_due || followup_due || safety_due)
                        {
                            if (pending_due)
                            {
                                impl->pending = 0;
                            }
                            if (followup_due)
                            {
                                impl->followup_pending = 0;
                            }
                            impl->visibility_check_pending = 0;
                            impl->targets_dirty = 0;
                            if (impl->reset_black_retries)
                            {
                                black_retries.clear();
                                impl->reset_black_retries = 0;
                            }
                            active_targets = impl->targets;
                            callback = impl->callback;
                            callback_user = impl->callback_user;
                            should_measure = 1;
                        }
                        else if (impl->visibility_check_pending || impl->targets_dirty)
                        {
                            impl->visibility_check_pending = 0;
                            impl->targets_dirty = 0;
                            active_targets = impl->targets;
                            should_check_visibility = 1;
                        }
                        else
                        {
                            int32_t has_next = 0;
                            std::chrono::steady_clock::time_point next_deadline;
                            if (capture_ctx.staging_pending)
                            {
                                has_next = 1;
                                next_deadline = capture_ctx.staging_ready_time;
                            }
                            if (poke_fallback_pending &&
                                (!has_next || poke_fallback_time < next_deadline))
                            {
                                has_next = 1;
                                next_deadline = poke_fallback_time;
                            }
                            if (impl->pending && (!has_next || impl->target_time < next_deadline))
                            {
                                has_next = 1;
                                next_deadline = impl->target_time;
                            }
                            if (impl->followup_pending &&
                                (!has_next || impl->followup_time < next_deadline))
                            {
                                has_next = 1;
                                next_deadline = impl->followup_time;
                            }
                            if (use_fallback_timer &&
                                (!has_next || safety_deadline < next_deadline))
                            {
                                has_next = 1;
                                next_deadline = safety_deadline;
                            }
                            wait_ms = reach_wallpaper_compute_wait_ms(now, has_next, next_deadline);
                        }
                    }
                }
            }

            if (!enabled)
            {
                capture_ctx.close_session();
                dir_watchers.close_all();
                live_targets.clear();
                black_retries.clear();
                has_last_live_measure = 0;
                poke_fallback_pending = 0;
                HANDLE handles[2] = {impl->wake_event, impl->stop_event};
                WaitForMultipleObjects(2, handles, FALSE, INFINITE);
                continue;
            }

            if (capture_ctx.session_active && capture_ctx.item_closed.load())
            {
                capture_ctx.close_session();
                poke_fallback_pending = 0;
            }

            if (should_read_staging)
            {
                int32_t read_status = capture_ctx.try_read_staging(&read_samples);
                if (read_status == 1)
                {
                    last_live_measure_time = std::chrono::steady_clock::now();
                    has_last_live_measure = 1;
                    int32_t still_active = 0;
                    {
                        std::lock_guard<std::mutex> lock(impl->mutex);
                        still_active = impl->enabled && !impl->stop;
                        callback = impl->callback;
                        callback_user = impl->callback_user;
                    }
                    if (still_active && callback != nullptr)
                    {
                        batch.clear();
                        int32_t need_black_retry = 0;
                        for (const reach_wallpaper_target_sample &item : read_samples)
                        {
                            int32_t &retries =
                                reach_wallpaper_black_retry_slot(black_retries, item.target_id);
                            if (item.sample.all_black &&
                                retries < REACH_WALLPAPER_MAX_BLACK_RETRIES)
                            {
                                ++retries;
                                need_black_retry = 1;
                            }
                            else
                            {
                                if (!item.sample.all_black)
                                {
                                    retries = 0;
                                }
                                batch.push_back({item.target_id, item.sample.luminance});
                            }
                        }
                        if (need_black_retry)
                        {
                            reach_wallpaper_luminance_schedule(impl, REACH_WALLPAPER_BLACK_RETRY_MS,
                                                               0, 0, 1, 0);
                        }
                        if (!batch.empty())
                        {
                            callback(callback_user, batch.data(), batch.size());
                        }
                    }
                }
                continue;
            }

            if (should_reopen_session)
            {
                if (!live_targets.empty())
                {
                    HWND workerw = reach_wallpaper_luminance_workerw(impl);
                    if (workerw != nullptr && IsWindow(workerw))
                    {
                        capture_ctx.open_session(workerw, impl->wake_event);
                    }
                }
                continue;
            }

            if (!should_measure && !should_check_visibility)
            {
                HANDLE handles[2 + REACH_WALLPAPER_MAX_DIR_WATCHERS + 1] = {};
                handles[0] = impl->wake_event;
                handles[1] = impl->stop_event;
                DWORD count = 2u;
                DWORD dir_handle_indices[REACH_WALLPAPER_MAX_DIR_WATCHERS];
                for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
                {
                    dir_handle_indices[i] = 0xFFFFFFFFu;
                    if (dir_watchers.watchers[i].armed &&
                        dir_watchers.watchers[i].overlapped.hEvent != nullptr)
                    {
                        dir_handle_indices[i] = count;
                        handles[count++] = dir_watchers.watchers[i].overlapped.hEvent;
                    }
                }
                DWORD frame_index = 0xFFFFFFFFu;
                if (capture_ctx.session_active && !capture_ctx.staging_pending &&
                    capture_ctx.frame_event != nullptr)
                {
                    frame_index = count;
                    handles[count++] = capture_ctx.frame_event;
                }
                DWORD wait_result = WaitForMultipleObjects(count, handles, FALSE, wait_ms);
                if (wait_result == WAIT_OBJECT_0 + 1)
                {
                    break;
                }
                if (frame_index != 0xFFFFFFFFu && wait_result == WAIT_OBJECT_0 + frame_index)
                {
                    poke_fallback_pending = 0;
                    capture_ctx.copy_arrived_frame(live_targets);
                }
                else
                {
                    for (size_t i = 0; i < REACH_WALLPAPER_MAX_DIR_WATCHERS; ++i)
                    {
                        if (dir_handle_indices[i] != 0xFFFFFFFFu &&
                            wait_result == WAIT_OBJECT_0 + dir_handle_indices[i])
                        {
                            if (dir_watchers.watchers[i].consume_and_rearm())
                            {
                                reach_wallpaper_luminance_schedule(
                                    impl, REACH_WALLPAPER_DIR_CHANGE_MS, 1,
                                    REACH_WALLPAPER_WPE_SETTLE_MS, 0, 1);
                            }
                            break;
                        }
                    }
                }
                continue;
            }

            reach_wallpaper_snapshot_workerw_children(impl, &workerw_children);
            live_targets.clear();
            covering_hwnds.clear();
            batch.clear();
            int32_t any_covering = 0;
            int32_t any_hidden_covering = 0;

            for (const reach_wallpaper_target &target : active_targets)
            {
                if (target.strip.right <= target.strip.left ||
                    target.strip.bottom <= target.strip.top)
                {
                    continue;
                }
                reach_workerw_strip_match match =
                    reach_wallpaper_match_strip(workerw_children, target.strip);
                if (match.any_covering)
                {
                    any_covering = 1;
                    if (match.any_visible)
                    {
                        live_targets.push_back(target);
                        if (match.covering_hwnd != nullptr)
                        {
                            covering_hwnds.push_back(match.covering_hwnd);
                        }
                    }
                    else
                    {
                        any_hidden_covering = 1;
                    }
                }
                else if (should_measure)
                {
                    float cached_lum = 0.0f;
                    int32_t has_cached = 0;
                    {
                        std::lock_guard<std::mutex> lock(impl->mutex);
                        has_cached = reach_wallpaper_luminance_compute_cached_locked(
                            impl, target.strip, &cached_lum);
                    }
                    if (has_cached)
                    {
                        batch.push_back({target.id, cached_lum});
                    }
                }
            }

            if (any_hidden_covering)
            {
                std::lock_guard<std::mutex> lock(impl->mutex);
                if (impl->enabled)
                {
                    impl->pending_on_show = 1;
                }
            }

            if (live_targets.empty())
            {
                dir_watchers.close_all();
                if (any_covering)
                {
                    capture_ctx.close_session();
                }
                else
                {
                    capture_ctx.reset();
                }
                has_last_live_measure = 0;
                black_retries.clear();
                poke_fallback_pending = 0;
            }
            else if (capture_ctx.capabilities_checked && !capture_ctx.borderless_supported)
            {
                dir_watchers.close_all();
                capture_ctx.reset();
                has_last_live_measure = 0;
                black_retries.clear();
                poke_fallback_pending = 0;
            }
            else
            {
                if (should_measure)
                {
                    HWND workerw = reach_wallpaper_luminance_workerw(impl);
                    if (capture_ctx.session_active && capture_ctx.session_hwnd == workerw &&
                        !capture_ctx.item_closed.load() && capture_ctx.min_interval_supported)
                    {
                        capture_ctx.set_interval_fast(1);
                        poke_fallback_pending = 1;
                        poke_fallback_time =
                            std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(REACH_WALLPAPER_POKE_FALLBACK_MS);
                    }
                    else
                    {
                        poke_fallback_pending = 0;
                        capture_ctx.open_session(workerw, impl->wake_event);
                    }
                }
                else if (!capture_ctx.session_active)
                {
                    HWND workerw = reach_wallpaper_luminance_workerw(impl);
                    poke_fallback_pending = 0;
                    capture_ctx.open_session(workerw, impl->wake_event);
                }
                if (capture_ctx.capabilities_checked && !capture_ctx.borderless_supported)
                {
                    dir_watchers.close_all();
                    capture_ctx.reset();
                    has_last_live_measure = 0;
                    black_retries.clear();
                    poke_fallback_pending = 0;
                }
                else
                {
                    dir_watchers.sync_hwnds(covering_hwnds);
                    if (!has_last_live_measure)
                    {
                        last_live_measure_time = std::chrono::steady_clock::now();
                        has_last_live_measure = 1;
                    }
                }
            }

            if (should_measure && !batch.empty() && callback != nullptr)
            {
                int32_t still_active = 0;
                {
                    std::lock_guard<std::mutex> lock(impl->mutex);
                    still_active = impl->enabled && !impl->stop;
                }
                if (still_active)
                {
                    callback(callback_user, batch.data(), batch.size());
                }
            }
        }

        dir_watchers.destroy_all();
        capture_ctx.destroy();
    }

    winrt::uninit_apartment();
}

static void reach_wallpaper_luminance_set_callback(void *raw,
                                                   reach_wallpaper_luminance_on_worker callback,
                                                   void *user)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->callback = callback;
    impl->callback_user = user;
}

static void reach_wallpaper_luminance_set_targets(void *raw, const reach_wallpaper_target *targets,
                                                  size_t count)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    if (count > REACH_WALLPAPER_MAX_TARGETS)
    {
        count = REACH_WALLPAPER_MAX_TARGETS;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->targets.clear();
    if (targets != nullptr && count > 0)
    {
        impl->targets.assign(targets, targets + count);
    }
    impl->targets_dirty = 1;
    if (impl->wake_event != nullptr)
    {
        SetEvent(impl->wake_event);
    }
}

static void reach_wallpaper_luminance_set_enabled(void *raw, int32_t enabled)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->enabled = enabled ? 1 : 0;
    if (!impl->enabled)
    {
        impl->pending = 0;
        impl->followup_pending = 0;
        impl->pending_on_show = 0;
        impl->visibility_check_pending = 0;
        impl->reset_black_retries = 0;
    }
    if (impl->wake_event != nullptr)
    {
        SetEvent(impl->wake_event);
    }
}

static void reach_wallpaper_luminance_request_measure(void *raw, uint32_t delay_ms)
{
    reach_wallpaper_luminance_schedule(static_cast<reach_wallpaper_luminance_impl *>(raw), delay_ms,
                                       0, 0, 0, 1);
}

static void reach_wallpaper_luminance_on_workerw_child_event(void *user, int32_t created)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(user);
    if (created)
    {
        reach_wallpaper_luminance_schedule(impl, REACH_WALLPAPER_WPE_CREATE_INITIAL_MS, 1,
                                           REACH_WALLPAPER_WPE_SETTLE_MS, 0, 1);
    }
    else
    {
        reach_wallpaper_luminance_schedule(impl, REACH_WALLPAPER_WPE_DESTROY_MS, 0, 0, 1, 1);
    }
}

static void
reach_wallpaper_luminance_on_wallpaper_frame_any_thread(void *raw,
                                                        const reach_wallpaper_frame *frame)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr || frame == nullptr || frame->pixels == nullptr || frame->width == 0 ||
        frame->height == 0)
    {
        return;
    }
    const size_t min_stride =
        static_cast<size_t>(frame->width) * (frame->format == REACH_PIXEL_FORMAT_RGBA16F ? 8u : 4u);
    if (frame->stride_bytes < min_stride)
    {
        return;
    }

    const reach_rect_i32 monitor_bounds = frame->monitor_bounds;
    const uint32_t width = frame->width;
    const uint32_t height = frame->height;
    uint32_t row_count =
        height < REACH_WALLPAPER_MAX_CACHED_ROWS ? height : REACH_WALLPAPER_MAX_CACHED_ROWS;
    std::vector<reach_wallpaper_row_histogram> rows(row_count);
    if (frame->format == REACH_PIXEL_FORMAT_RGBA16F)
    {
        reach_wallpaper_row_histograms_fp16(reinterpret_cast<const uint16_t *>(frame->pixels),
                                            width, row_count, frame->stride_bytes,
                                            REACH_WALLPAPER_SAMPLE_STEP_X, rows.data());
    }
    else
    {
        reach_wallpaper_row_histograms_bgra(frame->pixels, width, row_count, frame->stride_bytes,
                                            REACH_WALLPAPER_SAMPLE_STEP_X, rows.data());
    }

    int32_t enabled = 0;
    reach_wallpaper_luminance_on_worker callback = nullptr;
    void *callback_user = nullptr;
    std::vector<std::pair<reach_wallpaper_target, float>> candidates;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        for (size_t index = impl->cached_monitors.size(); index > 0; --index)
        {
            const reach_rect_i32 existing = impl->cached_monitors[index - 1].monitor_bounds;
            if (existing.left == monitor_bounds.left && existing.top == monitor_bounds.top)
            {
                impl->cached_monitors.erase(impl->cached_monitors.begin() +
                                            static_cast<ptrdiff_t>(index - 1));
            }
        }
        if (impl->cached_monitors.size() >= REACH_WALLPAPER_MAX_CACHED_MONITORS)
        {
            impl->cached_monitors.erase(impl->cached_monitors.begin());
        }
        impl->cached_monitors.push_back({monitor_bounds, std::move(rows)});

        enabled = impl->enabled;
        callback = impl->callback;
        callback_user = impl->callback_user;
        if (enabled && callback != nullptr)
        {
            for (const reach_wallpaper_target &target : impl->targets)
            {
                if (reach_wallpaper_rect_overlap_area(monitor_bounds, target.strip) > 0)
                {
                    float lum = 0.0f;
                    if (reach_wallpaper_luminance_compute_cached_locked(impl, target.strip, &lum))
                    {
                        candidates.push_back({target, lum});
                    }
                }
            }
        }
    }

    if (!enabled || callback == nullptr || candidates.empty())
    {
        return;
    }

    std::vector<reach_workerw_child_info> workerw_children;
    reach_wallpaper_snapshot_workerw_children(impl, &workerw_children);
    std::vector<reach_wallpaper_luminance_sample> batch;
    batch.reserve(candidates.size());
    for (const auto &entry : candidates)
    {
        reach_workerw_strip_match match =
            reach_wallpaper_match_strip(workerw_children, entry.first.strip);
        if (!match.any_covering)
        {
            batch.push_back({entry.first.id, entry.second});
        }
    }
    if (!batch.empty())
    {
        callback(callback_user, batch.data(), batch.size());
    }
}

static void reach_wallpaper_luminance_destroy(void *raw)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    if (impl->desktop_host.ops.set_wallpaper_child_callback != nullptr)
    {
        impl->desktop_host.ops.set_wallpaper_child_callback(impl->desktop_host.host, nullptr,
                                                            nullptr);
    }
    {
        std::lock_guard<std::mutex> guard(g_hookInstanceMutex);
        if (g_hookInstance == impl)
        {
            g_hookInstance = nullptr;
        }
    }
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->stop = 1;
    }
    if (impl->stop_event != nullptr)
    {
        SetEvent(impl->stop_event);
    }
    if (impl->wake_event != nullptr)
    {
        SetEvent(impl->wake_event);
    }
    DWORD hook_thread_id = impl->hook_thread_id.load();
    if (hook_thread_id != 0)
    {
        PostThreadMessageW(hook_thread_id, WM_QUIT, 0, 0);
    }
    if (impl->worker.joinable())
    {
        impl->worker.join();
    }
    if (impl->hook_thread.joinable())
    {
        impl->hook_thread.join();
    }
    if (impl->wake_event != nullptr)
    {
        CloseHandle(impl->wake_event);
    }
    if (impl->stop_event != nullptr)
    {
        CloseHandle(impl->stop_event);
    }
    delete impl;
}

extern "C" reach_result
reach_windows_create_wallpaper_luminance(const reach_desktop_host_port *desktop_host,
                                         reach_wallpaper_luminance_port *out_port)
{
    if (desktop_host == nullptr || out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_wallpaper_luminance_impl *impl = new (std::nothrow) reach_wallpaper_luminance_impl();
    if (impl == nullptr)
    {
        return REACH_ERROR;
    }
    impl->desktop_host = *desktop_host;
    impl->wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    impl->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (impl->wake_event == nullptr || impl->stop_event == nullptr)
    {
        if (impl->wake_event != nullptr)
        {
            CloseHandle(impl->wake_event);
        }
        if (impl->stop_event != nullptr)
        {
            CloseHandle(impl->stop_event);
        }
        delete impl;
        return REACH_ERROR;
    }
    impl->stop = 0;
    impl->enabled = 0;
    impl->targets_dirty = 0;
    impl->pending = 0;
    impl->followup_pending = 0;
    impl->pending_on_show = 0;
    impl->visibility_check_pending = 0;
    impl->reset_black_retries = 0;
    impl->callback = nullptr;
    impl->callback_user = nullptr;
    impl->hook_thread_id.store(0);

    {
        std::lock_guard<std::mutex> guard(g_hookInstanceMutex);
        g_hookInstance = impl;
    }

    HANDLE hook_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl->worker = std::thread(reach_wallpaper_luminance_worker_main, impl);
    impl->hook_thread = std::thread(reach_wallpaper_hook_thread_main, impl, hook_ready);
    if (hook_ready != nullptr)
    {
        WaitForSingleObject(hook_ready, INFINITE);
        CloseHandle(hook_ready);
    }

    if (impl->desktop_host.ops.set_wallpaper_child_callback != nullptr)
    {
        impl->desktop_host.ops.set_wallpaper_child_callback(
            impl->desktop_host.host, reach_wallpaper_luminance_on_workerw_child_event, impl);
    }

    out_port->impl = impl;
    out_port->ops.set_callback = reach_wallpaper_luminance_set_callback;
    out_port->ops.set_targets = reach_wallpaper_luminance_set_targets;
    out_port->ops.set_enabled = reach_wallpaper_luminance_set_enabled;
    out_port->ops.request_measure = reach_wallpaper_luminance_request_measure;
    out_port->ops.on_wallpaper_frame_any_thread =
        reach_wallpaper_luminance_on_wallpaper_frame_any_thread;
    out_port->ops.destroy = reach_wallpaper_luminance_destroy;
    return REACH_OK;
}
