#include "windows_adapters_internal.h"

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
static const uint32_t REACH_WALLPAPER_SAMPLE_STEP_X = 4u;
static const uint32_t REACH_WALLPAPER_SAMPLE_STEP_Y = 2u;
static const uint32_t REACH_WALLPAPER_MAX_CACHED_ROWS = 256u;
static const size_t REACH_WALLPAPER_MAX_CACHED_MONITORS = 16u;

struct reach_wallpaper_monitor_rows
{
    reach_rect_i32 monitor_bounds;
    std::vector<reach_wallpaper_row_histogram> row_histograms;
};

struct reach_wallpaper_luminance_impl
{
    std::mutex mutex;
    HANDLE wake_event;
    HANDLE stop_event;
    std::thread worker;
    std::thread hook_thread;
    std::atomic<DWORD> hook_thread_id;
    int32_t stop;
    int32_t enabled;
    reach_wallpaper_strip strip_bounds;
    int32_t pending;
    std::chrono::steady_clock::time_point target_time;
    int32_t followup_pending;
    std::chrono::steady_clock::time_point followup_time;
    int32_t pending_on_show;
    int32_t reset_black_retries;
    reach_wallpaper_luminance_callback callback;
    void *callback_user;
    std::vector<reach_wallpaper_monitor_rows> cached_monitors;
};

static std::mutex g_hookInstanceMutex;
static reach_wallpaper_luminance_impl *g_hookInstance = nullptr;

struct reach_workerw_child_probe
{
    RECT strip;
    int32_t any_covering;
    int32_t any_visible;
    HWND covering_hwnd;
};

static BOOL CALLBACK reach_wallpaper_probe_workerw_child(HWND child, LPARAM lparam)
{
    reach_workerw_child_probe *probe = reinterpret_cast<reach_workerw_child_probe *>(lparam);
    if (probe == nullptr)
    {
        return FALSE;
    }
    HWND workerw = static_cast<HWND>(reach_windows_explorer_workerw_hwnd());
    if (GetParent(child) != workerw)
    {
        return TRUE;
    }
    RECT rect = {};
    if (!GetWindowRect(child, &rect))
    {
        return TRUE;
    }
    RECT intersect = {};
    if (IntersectRect(&intersect, &rect, &probe->strip))
    {
        probe->any_covering = 1;
        if (probe->covering_hwnd == nullptr)
        {
            probe->covering_hwnd = child;
        }
        if (IsWindowVisible(child))
        {
            probe->any_visible = 1;
            probe->covering_hwnd = child;
            return FALSE;
        }
    }
    return TRUE;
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

static void CALLBACK reach_wallpaper_object_show_hook(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                      LONG id_object, LONG id_child,
                                                      DWORD event_thread, DWORD event_time)
{
    (void)hook;
    (void)event_thread;
    (void)event_time;
    if (event != EVENT_OBJECT_SHOW || id_object != OBJID_WINDOW || id_child != CHILDID_SELF ||
        hwnd == nullptr)
    {
        return;
    }
    HWND workerw = static_cast<HWND>(reach_windows_explorer_workerw_hwnd());
    if (workerw == nullptr || GetParent(hwnd) != workerw)
    {
        return;
    }
    std::lock_guard<std::mutex> guard(g_hookInstanceMutex);
    reach_wallpaper_luminance_impl *impl = g_hookInstance;
    if (impl == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->enabled && impl->pending_on_show)
    {
        impl->pending_on_show = 0;
        reach_wallpaper_luminance_schedule_locked(impl, 0, 0, 0, 0, 1);
    }
}

static void reach_wallpaper_hook_thread_main(reach_wallpaper_luminance_impl *impl,
                                             HANDLE ready_event)
{
    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    impl->hook_thread_id.store(GetCurrentThreadId());
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
                                         reach_wallpaper_object_show_hook, 0, 0,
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
    HWND watched_hwnd = nullptr;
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
        watched_hwnd = nullptr;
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

    void ensure_watching_hwnd(HWND hwnd)
    {
        init();
        if (overlapped.hEvent == nullptr || hwnd == nullptr)
        {
            return;
        }
        if (dir_handle != INVALID_HANDLE_VALUE && watched_hwnd == hwnd)
        {
            arm();
            return;
        }
        wchar_t next_dir[520] = {};
        if (!reach_wallpaper_resolve_hwnd_dir(hwnd, next_dir, 520))
        {
            close();
            return;
        }
        if (dir_handle != INVALID_HANDLE_VALUE && _wcsicmp(dir_path, next_dir) == 0)
        {
            watched_hwnd = hwnd;
            arm();
            return;
        }
        close();
        HANDLE handle = CreateFileW(
            next_dir, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            return;
        }
        dir_handle = handle;
        watched_hwnd = hwnd;
        wcsncpy_s(dir_path, next_dir, _TRUNCATE);
        arm();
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
    UINT pending_copy_width = 0;
    UINT pending_copy_height = 0;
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
            try
            {
                if (ApiInformation::IsPropertyPresent(
                        L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired"))
                {
                    if (ApiInformation::IsTypePresent(
                            L"Windows.Graphics.Capture.GraphicsCaptureAccess"))
                    {
                        auto status = GraphicsCaptureAccess::RequestAccessAsync(
                                          GraphicsCaptureAccessKind::Borderless)
                                          .get();
                        borderless_supported = status == AppCapabilityAccessStatus::Allowed ? 1 : 0;
                    }
                    else
                    {
                        borderless_supported = 1;
                    }
                }
                min_interval_supported =
                    ApiInformation::IsPropertyPresent(
                        L"Windows.Graphics.Capture.GraphicsCaptureSession", L"MinUpdateInterval")
                        ? 1
                        : 0;
            }
            catch (...)
            {
                borderless_supported = 0;
                min_interval_supported = 0;
            }
        }
        return 1;
    }

    int32_t ensure_staging(UINT width, UINT height, DXGI_FORMAT format)
    {
        if (staging != nullptr && staging_width == width && staging_height == height &&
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
            if (borderless_supported)
            {
                try
                {
                    created_session.IsBorderRequired(false);
                }
                catch (...)
                {
                }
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

    int32_t copy_arrived_frame(reach_wallpaper_strip strip)
    {
        if (!session_active || !pool || session_hwnd == nullptr || !IsWindow(session_hwnd))
        {
            close_session();
            return 0;
        }
        ResetEvent(frame_event);
        RECT progman_rect = {};
        if (!GetWindowRect(session_hwnd, &progman_rect))
        {
            close_session();
            return 0;
        }
        int32_t strip_w = strip.right - strip.left;
        int32_t strip_h = strip.bottom - strip.top;
        if (strip_w <= 0 || strip_h <= 0)
        {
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
                    int32_t rel_x = strip.left - progman_rect.left;
                    int32_t rel_y = strip.top - progman_rect.top;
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
                        if (ensure_staging(cw, ch, desc.Format))
                        {
                            D3D11_BOX box = {static_cast<UINT>(x0), static_cast<UINT>(y0), 0,
                                             static_cast<UINT>(x1), static_cast<UINT>(y1), 1};
                            d3d_context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0,
                                                               src_tex.Get(), 0, &box);
                            d3d_context->Flush();
                            pending_copy_width = cw;
                            pending_copy_height = ch;
                            staging_pending = 1;
                            staging_retries = 0;
                            staging_ready_time =
                                std::chrono::steady_clock::now() +
                                std::chrono::milliseconds(REACH_WALLPAPER_STAGING_DEFER_MS);
                            copied = 1;
                        }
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

    int32_t try_read_staging(reach_wallpaper_strip_sample *out_sample)
    {
        if (!staging_pending || staging == nullptr || d3d_context == nullptr ||
            out_sample == nullptr)
        {
            staging_pending = 0;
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
            if (d3d_device != nullptr && FAILED(d3d_device->GetDeviceRemovedReason()))
            {
                reset();
            }
            return -1;
        }
        *out_sample = reach_wallpaper_strip_sample_bgra(
            static_cast<const uint8_t *>(mapped.pData), pending_copy_width, pending_copy_height,
            mapped.RowPitch, REACH_WALLPAPER_SAMPLE_STEP_X, REACH_WALLPAPER_SAMPLE_STEP_Y);
        d3d_context->Unmap(staging.Get(), 0);
        return 1;
    }
};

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
        reach_wallpaper_dir_watcher dir_watcher;
        int32_t live_wallpaper_active = 0;
        int32_t has_last_live_measure = 0;
        int32_t black_retries = 0;
        int32_t poke_fallback_pending = 0;
        std::chrono::steady_clock::time_point last_live_measure_time;
        std::chrono::steady_clock::time_point poke_fallback_time;

        for (;;)
        {
            reach_wallpaper_strip strip = {};
            reach_wallpaper_luminance_callback callback = nullptr;
            void *callback_user = nullptr;
            float cached_reach_lum = 0.0f;
            int32_t has_cached_reach_lum = 0;
            int32_t should_measure = 0;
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
                        strip = impl->strip_bounds;
                    }
                    else
                    {
                        int32_t use_fallback_timer =
                            live_wallpaper_active && has_last_live_measure &&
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
                            if (impl->reset_black_retries)
                            {
                                black_retries = 0;
                                impl->reset_black_retries = 0;
                            }
                            strip = impl->strip_bounds;
                            callback = impl->callback;
                            callback_user = impl->callback_user;
                            has_cached_reach_lum = reach_wallpaper_luminance_compute_cached_locked(
                                impl, strip, &cached_reach_lum);
                            should_measure = 1;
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
                dir_watcher.close();
                live_wallpaper_active = 0;
                has_last_live_measure = 0;
                black_retries = 0;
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
                reach_wallpaper_strip_sample sample = {};
                int32_t read_status = capture_ctx.try_read_staging(&sample);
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
                        if (sample.all_black && black_retries < REACH_WALLPAPER_MAX_BLACK_RETRIES)
                        {
                            ++black_retries;
                            reach_wallpaper_luminance_schedule(impl, REACH_WALLPAPER_BLACK_RETRY_MS,
                                                               0, 0, 1, 0);
                        }
                        else
                        {
                            if (!sample.all_black)
                            {
                                black_retries = 0;
                            }
                            callback(callback_user, sample.luminance);
                        }
                    }
                }
                continue;
            }

            if (should_reopen_session)
            {
                HWND progman = static_cast<HWND>(reach_windows_explorer_progman_hwnd());
                if (progman != nullptr && IsWindow(progman))
                {
                    capture_ctx.open_session(progman, impl->wake_event);
                }
                continue;
            }

            if (!should_measure)
            {
                HANDLE handles[4] = {impl->wake_event, impl->stop_event, nullptr, nullptr};
                DWORD count = 2u;
                DWORD dir_index = 0xFFFFFFFFu;
                DWORD frame_index = 0xFFFFFFFFu;
                if (dir_watcher.armed && dir_watcher.overlapped.hEvent != nullptr)
                {
                    dir_index = count;
                    handles[count++] = dir_watcher.overlapped.hEvent;
                }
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
                if (dir_index != 0xFFFFFFFFu && wait_result == WAIT_OBJECT_0 + dir_index)
                {
                    if (dir_watcher.consume_and_rearm())
                    {
                        reach_wallpaper_luminance_schedule(impl, REACH_WALLPAPER_DIR_CHANGE_MS, 1,
                                                           REACH_WALLPAPER_WPE_SETTLE_MS, 0, 1);
                    }
                }
                else if (frame_index != 0xFFFFFFFFu && wait_result == WAIT_OBJECT_0 + frame_index)
                {
                    reach_wallpaper_strip current_strip = {};
                    {
                        std::lock_guard<std::mutex> lock(impl->mutex);
                        current_strip = impl->strip_bounds;
                    }
                    poke_fallback_pending = 0;
                    capture_ctx.copy_arrived_frame(current_strip);
                }
                continue;
            }

            if (callback == nullptr || strip.right <= strip.left || strip.bottom <= strip.top)
            {
                continue;
            }

            HWND progman = static_cast<HWND>(reach_windows_explorer_progman_hwnd());
            HWND workerw = static_cast<HWND>(reach_windows_explorer_workerw_hwnd());
            reach_workerw_child_probe probe = {};
            probe.strip = {strip.left, strip.top, strip.right, strip.bottom};
            if (workerw != nullptr && IsWindow(workerw))
            {
                EnumChildWindows(workerw, reach_wallpaper_probe_workerw_child,
                                 reinterpret_cast<LPARAM>(&probe));
            }

            if (probe.any_covering)
            {
                if (!probe.any_visible)
                {
                    capture_ctx.close_session();
                    dir_watcher.close();
                    live_wallpaper_active = 0;
                    has_last_live_measure = 0;
                    black_retries = 0;
                    poke_fallback_pending = 0;
                    std::lock_guard<std::mutex> lock(impl->mutex);
                    if (impl->enabled)
                    {
                        impl->pending_on_show = 1;
                    }
                    continue;
                }

                dir_watcher.ensure_watching_hwnd(probe.covering_hwnd);
                live_wallpaper_active = 1;
                if (!has_last_live_measure)
                {
                    last_live_measure_time = std::chrono::steady_clock::now();
                    has_last_live_measure = 1;
                }

                if (capture_ctx.session_active && capture_ctx.session_hwnd == progman &&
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
                    capture_ctx.open_session(progman, impl->wake_event);
                }
            }
            else
            {
                capture_ctx.reset();
                dir_watcher.close();
                live_wallpaper_active = 0;
                has_last_live_measure = 0;
                black_retries = 0;
                poke_fallback_pending = 0;
                if (has_cached_reach_lum)
                {
                    int32_t still_active = 0;
                    {
                        std::lock_guard<std::mutex> lock(impl->mutex);
                        still_active = impl->enabled && !impl->stop;
                    }
                    if (still_active)
                    {
                        callback(callback_user, cached_reach_lum);
                    }
                }
            }
        }

        dir_watcher.destroy();
        capture_ctx.destroy();
    }

    winrt::uninit_apartment();
}

static void reach_wallpaper_luminance_set_callback(void *raw,
                                                   reach_wallpaper_luminance_callback callback,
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

static void reach_wallpaper_luminance_set_strip(void *raw, reach_wallpaper_strip strip_bounds)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->strip_bounds = strip_bounds;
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

static void reach_wallpaper_luminance_on_wallpaper_frame(void *raw, reach_rect_i32 monitor_bounds,
                                                         uint32_t width, uint32_t height,
                                                         const uint8_t *pixels, int32_t hdr)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr || pixels == nullptr || width == 0 || height == 0)
    {
        return;
    }

    uint32_t row_count =
        height < REACH_WALLPAPER_MAX_CACHED_ROWS ? height : REACH_WALLPAPER_MAX_CACHED_ROWS;
    std::vector<reach_wallpaper_row_histogram> rows(row_count);
    if (hdr)
    {
        reach_wallpaper_row_histograms_fp16(reinterpret_cast<const uint16_t *>(pixels), width,
                                            row_count, static_cast<size_t>(width) * 8u,
                                            REACH_WALLPAPER_SAMPLE_STEP_X, rows.data());
    }
    else
    {
        reach_wallpaper_row_histograms_bgra(pixels, width, row_count,
                                            static_cast<size_t>(width) * 4u,
                                            REACH_WALLPAPER_SAMPLE_STEP_X, rows.data());
    }

    reach_wallpaper_strip strip = {};
    int32_t enabled = 0;
    reach_wallpaper_luminance_callback callback = nullptr;
    void *callback_user = nullptr;
    float luminance = 0.0f;
    int32_t has_luminance = 0;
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

        strip = impl->strip_bounds;
        enabled = impl->enabled;
        callback = impl->callback;
        callback_user = impl->callback_user;
        if (reach_wallpaper_rect_overlap_area(monitor_bounds, strip) > 0)
        {
            has_luminance =
                reach_wallpaper_luminance_compute_cached_locked(impl, strip, &luminance);
        }
    }

    if (!enabled || !has_luminance || callback == nullptr)
    {
        return;
    }
    HWND workerw = static_cast<HWND>(reach_windows_explorer_workerw_hwnd());
    reach_workerw_child_probe probe = {};
    probe.strip = {strip.left, strip.top, strip.right, strip.bottom};
    if (workerw != nullptr && IsWindow(workerw))
    {
        EnumChildWindows(workerw, reach_wallpaper_probe_workerw_child,
                         reinterpret_cast<LPARAM>(&probe));
    }
    if (!probe.any_covering)
    {
        callback(callback_user, luminance);
    }
}

static void reach_wallpaper_luminance_destroy(void *raw)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    reach_windows_desktop_compat_set_workerw_child_callback(nullptr, nullptr);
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
reach_windows_create_wallpaper_luminance(reach_wallpaper_luminance_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_wallpaper_luminance_impl *impl = new (std::nothrow) reach_wallpaper_luminance_impl();
    if (impl == nullptr)
    {
        return REACH_ERROR;
    }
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
    impl->pending = 0;
    impl->followup_pending = 0;
    impl->pending_on_show = 0;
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

    reach_windows_desktop_compat_set_workerw_child_callback(
        reach_wallpaper_luminance_on_workerw_child_event, impl);

    out_port->impl = impl;
    out_port->ops.set_callback = reach_wallpaper_luminance_set_callback;
    out_port->ops.set_strip = reach_wallpaper_luminance_set_strip;
    out_port->ops.set_enabled = reach_wallpaper_luminance_set_enabled;
    out_port->ops.request_measure = reach_wallpaper_luminance_request_measure;
    out_port->ops.on_wallpaper_frame = reach_wallpaper_luminance_on_wallpaper_frame;
    out_port->ops.destroy = reach_wallpaper_luminance_destroy;
    return REACH_OK;
}
