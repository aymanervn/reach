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
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

static const uint32_t REACH_WALLPAPER_WPE_SETTLE_MS = 1500;
static const uint32_t REACH_WALLPAPER_COALESCE_MS = 2000;

struct reach_wallpaper_luminance_impl
{
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    std::thread hook_thread;
    DWORD hook_thread_id;
    int32_t stop;
    int32_t enabled;
    reach_wallpaper_strip strip_bounds;
    int32_t pending;
    int32_t pending_on_show;
    std::chrono::steady_clock::time_point target_time;
    std::chrono::steady_clock::time_point last_measure_time;
    int32_t has_last_measure;
    reach_wallpaper_luminance_callback callback;
    void *callback_user;
    float reach_wallpaper_luminance;
    int32_t has_reach_wallpaper_luminance;
};

static std::mutex g_luminanceInstanceMutex;
static reach_wallpaper_luminance_impl *g_luminanceInstance = nullptr;

struct reach_workerw_child_probe
{
    RECT strip;
    int32_t any_covering;
    int32_t any_visible;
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
        if (IsWindowVisible(child))
        {
            probe->any_visible = 1;
            return FALSE;
        }
    }
    return TRUE;
}

static void reach_wallpaper_luminance_schedule(reach_wallpaper_luminance_impl *impl,
                                               uint32_t delay_ms)
{
    if (impl == nullptr)
    {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (!impl->enabled)
    {
        return;
    }
    auto desired = now + std::chrono::milliseconds(delay_ms);
    if (impl->has_last_measure)
    {
        auto earliest =
            impl->last_measure_time + std::chrono::milliseconds(REACH_WALLPAPER_COALESCE_MS);
        if (desired < earliest)
        {
            desired = earliest;
        }
    }
    if (!impl->pending || desired > impl->target_time)
    {
        impl->target_time = desired;
    }
    impl->pending = 1;
    impl->cv.notify_one();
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
    std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
    reach_wallpaper_luminance_impl *impl = g_luminanceInstance;
    if (impl == nullptr)
    {
        return;
    }
    int32_t need_measure = 0;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (impl->enabled && impl->pending_on_show)
        {
            impl->pending_on_show = 0;
            need_measure = 1;
        }
    }
    if (need_measure)
    {
        reach_wallpaper_luminance_schedule(impl, 0);
    }
}

static void reach_wallpaper_hook_thread_main(reach_wallpaper_luminance_impl *impl)
{
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
                                         reach_wallpaper_object_show_hook, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    MSG message = {};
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
    (void)impl;
}

static int32_t reach_wallpaper_capture_progman_strip(HWND progman, reach_wallpaper_strip strip,
                                                     float *out_luminance)
{
    if (progman == nullptr || !IsWindow(progman) || out_luminance == nullptr)
    {
        return 0;
    }
    RECT progman_rect = {};
    if (!GetWindowRect(progman, &progman_rect))
    {
        return 0;
    }
    int32_t strip_w = strip.right - strip.left;
    int32_t strip_h = strip.bottom - strip.top;
    if (strip_w <= 0 || strip_h <= 0)
    {
        return 0;
    }

    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11DeviceContext> d3d_context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                   &d3d_device, &fl, &d3d_context);
    if (FAILED(hr))
    {
        return 0;
    }

    ComPtr<IDXGIDevice> dxgi_device;
    hr = d3d_device.As(&dxgi_device);
    if (FAILED(hr))
    {
        return 0;
    }

    ComPtr<IInspectable> inspectable_device;
    hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi_device.Get(), &inspectable_device);
    if (FAILED(hr))
    {
        return 0;
    }
    IDirect3DDevice winrt_device{nullptr};
    winrt::copy_from_abi(winrt_device, inspectable_device.Get());

    try
    {
        auto factory =
            winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        hr = factory->CreateForWindow(
            progman, winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(),
            winrt::put_abi(item));
        if (FAILED(hr) || !item)
        {
            return 0;
        }
        auto size = item.Size();
        if (size.Width <= 0 || size.Height <= 0)
        {
            return 0;
        }

        auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrt_device, DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, size);
        auto session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);

        HANDLE frame_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (frame_event == nullptr)
        {
            session.Close();
            pool.Close();
            return 0;
        }
        auto token =
            pool.FrameArrived([frame_event](Direct3D11CaptureFramePool const &,
                                            winrt::Windows::Foundation::IInspectable const &)
                              { SetEvent(frame_event); });
        session.StartCapture();

        int32_t captured = 0;
        if (WaitForSingleObject(frame_event, 2000) == WAIT_OBJECT_0)
        {
            auto frame = pool.TryGetNextFrame();
            if (frame)
            {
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
                        if (x1 > (int32_t)desc.Width)
                        {
                            x1 = (int32_t)desc.Width;
                        }
                        if (y1 > (int32_t)desc.Height)
                        {
                            y1 = (int32_t)desc.Height;
                        }
                        if (x1 > x0 && y1 > y0)
                        {
                            UINT cw = (UINT)(x1 - x0);
                            UINT ch = (UINT)(y1 - y0);
                            D3D11_TEXTURE2D_DESC staging_desc = desc;
                            staging_desc.Width = cw;
                            staging_desc.Height = ch;
                            staging_desc.Usage = D3D11_USAGE_STAGING;
                            staging_desc.BindFlags = 0;
                            staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                            staging_desc.MiscFlags = 0;
                            ComPtr<ID3D11Texture2D> staging;
                            if (SUCCEEDED(
                                    d3d_device->CreateTexture2D(&staging_desc, nullptr, &staging)))
                            {
                                D3D11_BOX box = {(UINT)x0, (UINT)y0, 0, (UINT)x1, (UINT)y1, 1};
                                d3d_context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0,
                                                                   src_tex.Get(), 0, &box);
                                D3D11_MAPPED_SUBRESOURCE mapped = {};
                                if (SUCCEEDED(d3d_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0,
                                                               &mapped)))
                                {
                                    *out_luminance = reach_wallpaper_strip_mean_luminance_bgra(
                                        static_cast<const uint8_t *>(mapped.pData), cw, ch,
                                        mapped.RowPitch);
                                    d3d_context->Unmap(staging.Get(), 0);
                                    captured = 1;
                                }
                            }
                        }
                    }
                }
                frame.Close();
            }
        }
        pool.FrameArrived(token);
        session.Close();
        pool.Close();
        CloseHandle(frame_event);
        return captured;
    }
    catch (...)
    {
        return 0;
    }
}

static void reach_wallpaper_luminance_worker_main(reach_wallpaper_luminance_impl *impl)
{
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    for (;;)
    {
        reach_wallpaper_strip strip = {};
        reach_wallpaper_luminance_callback callback = nullptr;
        void *callback_user = nullptr;
        float cached_reach_lum = 0.0f;
        int32_t has_cached_reach_lum = 0;

        {
            std::unique_lock<std::mutex> lock(impl->mutex);
            impl->cv.wait(lock, [&]() { return impl->stop || (impl->enabled && impl->pending); });
            if (impl->stop)
            {
                break;
            }
            while (!impl->stop && impl->enabled && impl->pending)
            {
                auto now = std::chrono::steady_clock::now();
                if (now >= impl->target_time)
                {
                    break;
                }
                impl->cv.wait_until(lock, impl->target_time);
            }
            if (impl->stop)
            {
                break;
            }
            if (!impl->enabled || !impl->pending)
            {
                continue;
            }
            impl->pending = 0;
            strip = impl->strip_bounds;
            callback = impl->callback;
            callback_user = impl->callback_user;
            cached_reach_lum = impl->reach_wallpaper_luminance;
            has_cached_reach_lum = impl->has_reach_wallpaper_luminance;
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
                std::lock_guard<std::mutex> lock(impl->mutex);
                impl->pending_on_show = 1;
                continue;
            }
            float luminance = 0.0f;
            if (reach_wallpaper_capture_progman_strip(progman, strip, &luminance))
            {
                {
                    std::lock_guard<std::mutex> lock(impl->mutex);
                    impl->last_measure_time = std::chrono::steady_clock::now();
                    impl->has_last_measure = 1;
                }
                callback(callback_user, luminance);
            }
        }
        else if (has_cached_reach_lum)
        {
            {
                std::lock_guard<std::mutex> lock(impl->mutex);
                impl->last_measure_time = std::chrono::steady_clock::now();
                impl->has_last_measure = 1;
            }
            callback(callback_user, cached_reach_lum);
        }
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
        impl->pending_on_show = 0;
    }
    impl->cv.notify_one();
}

static void reach_wallpaper_luminance_request_measure(void *raw, uint32_t delay_ms)
{
    reach_wallpaper_luminance_schedule(static_cast<reach_wallpaper_luminance_impl *>(raw),
                                       delay_ms);
}

static void reach_wallpaper_luminance_destroy(void *raw)
{
    reach_wallpaper_luminance_impl *impl = static_cast<reach_wallpaper_luminance_impl *>(raw);
    if (impl == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
        if (g_luminanceInstance == impl)
        {
            g_luminanceInstance = nullptr;
        }
    }
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->stop = 1;
        impl->cv.notify_all();
    }
    if (impl->hook_thread_id != 0)
    {
        PostThreadMessageW(impl->hook_thread_id, WM_QUIT, 0, 0);
    }
    if (impl->worker.joinable())
    {
        impl->worker.join();
    }
    if (impl->hook_thread.joinable())
    {
        impl->hook_thread.join();
    }
    delete impl;
}

extern "C" void reach_windows_notify_workerw_child_created(void)
{
    std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
    if (g_luminanceInstance != nullptr)
    {
        reach_wallpaper_luminance_schedule(g_luminanceInstance, REACH_WALLPAPER_WPE_SETTLE_MS);
    }
}

extern "C" void reach_windows_notify_session_unlocked(void)
{
    std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
    if (g_luminanceInstance != nullptr)
    {
        reach_wallpaper_luminance_schedule(g_luminanceInstance, 0);
    }
}

extern "C" void reach_windows_notify_wallpaper_frame(void *monitor_handle, int width, int height,
                                                     const uint8_t *pixels, int32_t hdr)
{
    if (pixels == nullptr || width <= 0 || height <= 0)
    {
        return;
    }
    reach_wallpaper_strip strip = {};
    int32_t enabled = 0;
    reach_wallpaper_luminance_callback callback = nullptr;
    void *callback_user = nullptr;
    {
        std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
        reach_wallpaper_luminance_impl *impl = g_luminanceInstance;
        if (impl == nullptr)
        {
            return;
        }
        std::lock_guard<std::mutex> lock(impl->mutex);
        strip = impl->strip_bounds;
        enabled = impl->enabled;
        callback = impl->callback;
        callback_user = impl->callback_user;
    }
    int32_t strip_h = strip.bottom - strip.top;
    if (strip_h <= 0)
    {
        strip_h = 35;
    }
    if (strip_h > height)
    {
        strip_h = height;
    }
    RECT strip_rect = {strip.left, strip.top, strip.right, strip.bottom};
    if (strip.right > strip.left && strip.bottom > strip.top && monitor_handle != nullptr)
    {
        HMONITOR target_monitor = MonitorFromRect(&strip_rect, MONITOR_DEFAULTTONEAREST);
        if (target_monitor != static_cast<HMONITOR>(monitor_handle))
        {
            return;
        }
    }
    float luminance =
        hdr ? reach_wallpaper_strip_mean_luminance_fp16(reinterpret_cast<const uint16_t *>(pixels),
                                                        (uint32_t)width, (uint32_t)strip_h,
                                                        (size_t)width * 8u)
            : reach_wallpaper_strip_mean_luminance_bgra(pixels, (uint32_t)width, (uint32_t)strip_h,
                                                        (size_t)width * 4u);

    {
        std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
        reach_wallpaper_luminance_impl *impl = g_luminanceInstance;
        if (impl == nullptr)
        {
            return;
        }
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->reach_wallpaper_luminance = luminance;
        impl->has_reach_wallpaper_luminance = 1;
        enabled = impl->enabled;
        callback = impl->callback;
        callback_user = impl->callback_user;
    }

    if (!enabled || callback == nullptr)
    {
        return;
    }
    HWND workerw = static_cast<HWND>(reach_windows_explorer_workerw_hwnd());
    reach_workerw_child_probe probe = {};
    probe.strip = strip_rect;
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
    impl->stop = 0;
    impl->enabled = 0;
    impl->pending = 0;
    impl->pending_on_show = 0;
    impl->has_last_measure = 0;
    impl->callback = nullptr;
    impl->callback_user = nullptr;
    impl->reach_wallpaper_luminance = 0.0f;
    impl->has_reach_wallpaper_luminance = 0;
    impl->hook_thread_id = 0;

    {
        std::lock_guard<std::mutex> guard(g_luminanceInstanceMutex);
        g_luminanceInstance = impl;
    }

    impl->worker = std::thread(reach_wallpaper_luminance_worker_main, impl);
    impl->hook_thread = std::thread(
        [impl]()
        {
            impl->hook_thread_id = GetCurrentThreadId();
            reach_wallpaper_hook_thread_main(impl);
        });

    out_port->impl = impl;
    out_port->ops.set_callback = reach_wallpaper_luminance_set_callback;
    out_port->ops.set_strip = reach_wallpaper_luminance_set_strip;
    out_port->ops.set_enabled = reach_wallpaper_luminance_set_enabled;
    out_port->ops.request_measure = reach_wallpaper_luminance_request_measure;
    out_port->ops.destroy = reach_wallpaper_luminance_destroy;
    return REACH_OK;
}
