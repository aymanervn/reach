#include "reach/adapters/windows/render_adapters.h"
#include "reach/core/config.h"
#include "render_d2d_shared_device.h"
#include "render_d2d_internal.h"
#include "../display_color_win32.h"
#include "../wic_orientation_win32.h"
#include "reach/adapters/windows/diagnostics_log.h"

#include <windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <wincodec.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

#define REACH_WALLPAPER_WM_RENDER_READY (WM_APP + 92)
#define REACH_WALLPAPER_WM_DISPLAY_SYNC (WM_APP + 93)

static const UINT REACH_WALLPAPER_STRIP_ROWS = 64u;
static const UINT REACH_WALLPAPER_COLOR_THREADS = 8u;
static const float REACH_WALLPAPER_SDR_SCALE_EPSILON = 0.005f;
static const uint16_t REACH_WALLPAPER_FP16_ONE = 0x3C00u;

struct reach_wallpaper_display_desc
{
    reach_rect_f32 bounds;
    int32_t hdr_enabled;
    float sdr_scale;
};

struct reach_wallpaper_monitor
{
    IDCompositionVisual2 *visual;
    IDCompositionSurface *surface;
    ComPtr<IDCompositionGaussianBlurEffect> blur_effect;
    reach_motion blur_motion;
    int surface_width;
    int surface_height;
    int32_t surface_hdr;
    uint16_t rendered_path[260];
    int32_t rendered_hdr_enabled;
    float rendered_sdr_scale;
    reach_wallpaper_look rendered_look;
    reach_wallpaper_look scheduled_look;
    uint16_t scheduled_path[260];
    reach_rect_f32 last_bounds;
    int32_t bounds_valid;
    int32_t hdr_enabled;
    float sdr_scale;
    uint32_t render_generation;
};

struct reach_wallpaper_prepared_frame
{
    std::vector<uint8_t> pixels;
    int width;
    int height;
    int32_t hdr;
};

struct reach_wallpaper_picture_cache
{
    uint16_t path[260];
    reach_wallpaper_fit fit;
    int target_width;
    int target_height;
    DWORD file_size_low;
    DWORD file_size_high;
    FILETIME last_write_time;
    int32_t file_info_valid;
    reach_wallpaper_prepared_frame picture;
};

struct reach_wallpaper_render_job
{
    reach_wallpaper_monitor *monitor;
    size_t monitor_index;
    uint32_t generation;
    uint16_t path[260];
    reach_wallpaper_look look;
    reach_rect_i32 monitor_bounds;
    int target_width;
    int target_height;
    int32_t hdr_enabled;
    float sdr_scale;
};

struct reach_wallpaper_render_result
{
    reach_wallpaper_monitor *monitor;
    size_t monitor_index;
    uint32_t generation;
    uint16_t path[260];
    reach_wallpaper_look look;
    int32_t hdr_enabled;
    float sdr_scale;
    reach_result result;
    reach_wallpaper_prepared_frame frame;
};

struct reach_wallpaper_surface
{
    reach_render_device *render_device;
    reach_desktop_host_port desktop_host;
    IDCompositionDesktopDevice *dcomp_device;
    IDCompositionTarget *dcomp_target;
    IDCompositionVisual2 *root_visual;
    HWND target_hwnd;
    HWND message_window;
    int32_t last_worker_origin_x;
    int32_t last_worker_origin_y;
    int32_t worker_origin_valid;
    uint16_t path[260];
    reach_motion blur_motion;
    uint16_t monitor_paths[REACH_MAX_WALLPAPER_MONITORS][260];
    reach_wallpaper_look look;
    reach_wallpaper_look monitor_looks[REACH_MAX_WALLPAPER_MONITORS];
    std::vector<reach_wallpaper_monitor *> monitors;
    int32_t visible;
    std::thread render_thread;
    std::mutex render_mutex;
    std::condition_variable render_cv;
    std::vector<reach_wallpaper_render_job> render_jobs;
    std::vector<reach_wallpaper_render_result> render_results;
    reach_wallpaper_render_job render_in_flight_job;
    int32_t render_in_flight;
    int32_t cache_clear_requested;
    int32_t render_thread_started;
    int32_t render_stop_requested;
    uint32_t last_render_generation;
    std::mutex frame_callback_mutex;
    reach_wallpaper_frame_on_worker frame_callback;
    void *frame_callback_user;
};

static reach_result reach_wallpaper_prepare_job(IWICImagingFactory *wic_factory,
                                                const reach_wallpaper_render_job *job,
                                                reach_wallpaper_picture_cache *cache,
                                                reach_wallpaper_prepared_frame *out_frame);
static int32_t reach_wallpaper_apply_render_results(reach_wallpaper_surface *surface);
static reach_result reach_wallpaper_sync_monitors(reach_wallpaper_surface *surface,
                                                  reach_rect_f32 fallback_bounds);

template <typename T> static void reach_wallpaper_release(T **object)
{
    if (object != nullptr && *object != nullptr)
    {
        (*object)->Release();
        *object = nullptr;
    }
}

static void reach_wallpaper_log_hresult(const char *stage, HRESULT hr)
{
    char line[160] = {};
    snprintf(line, sizeof(line), "wallpaper %s failed hr=0x%08X", stage, (unsigned)hr);
    reach_diagnostics_log_write("error", line);
}

static uint16_t reach_wallpaper_float_to_half(float value)
{
    if (!(value == value))
    {
        return 0;
    }
    if (value > 65504.0f)
    {
        value = 65504.0f;
    }
    else if (value < -65504.0f)
    {
        value = -65504.0f;
    }

    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    uint32_t sign = (bits >> 16) & 0x8000u;
    int32_t exponent = (int32_t)((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mantissa = bits & 0x007FFFFFu;

    if (exponent <= 0)
    {
        if (exponent < -10)
        {
            return (uint16_t)sign;
        }
        mantissa |= 0x00800000u;
        uint32_t shift = (uint32_t)(14 - exponent);
        uint32_t round_bit = 1u << (shift - 1u);
        uint32_t remainder_mask = (1u << shift) - 1u;
        uint32_t half_mantissa = mantissa >> shift;
        uint32_t remainder = mantissa & remainder_mask;
        if (remainder > round_bit || (remainder == round_bit && (half_mantissa & 1u) != 0))
        {
            ++half_mantissa;
        }
        return (uint16_t)(sign | half_mantissa);
    }

    if (exponent >= 31)
    {
        return (uint16_t)(sign | 0x7BFFu);
    }

    uint32_t half_mantissa = mantissa >> 13;
    uint32_t remainder = mantissa & 0x1FFFu;
    if (remainder > 0x1000u || (remainder == 0x1000u && (half_mantissa & 1u) != 0))
    {
        ++half_mantissa;
        if (half_mantissa == 0x0400u)
        {
            half_mantissa = 0;
            ++exponent;
            if (exponent >= 31)
            {
                return (uint16_t)(sign | 0x7BFFu);
            }
        }
    }
    return (uint16_t)(sign | ((uint32_t)exponent << 10) | half_mantissa);
}

static void reach_wallpaper_on_compat_display_changed_on_worker(void *user)
{
    HWND message_window = static_cast<HWND>(user);
    if (message_window != nullptr)
    {
        PostMessageW(message_window, REACH_WALLPAPER_WM_DISPLAY_SYNC, 0, 0);
    }
}

static LRESULT CALLBACK reach_wallpaper_message_window_proc(HWND hwnd, UINT message, WPARAM wparam,
                                                            LPARAM lparam)
{
    (void)wparam;
    (void)lparam;

    reach_wallpaper_surface *surface =
        reinterpret_cast<reach_wallpaper_surface *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (message == REACH_WALLPAPER_WM_RENDER_READY)
    {
        (void)reach_wallpaper_apply_render_results(surface);
        return 0;
    }

    if (message == REACH_WALLPAPER_WM_DISPLAY_SYNC && surface != nullptr)
    {
        reach_rect_f32 fallback = {};
        (void)reach_wallpaper_sync_monitors(surface, fallback);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static HWND reach_wallpaper_create_message_window(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return nullptr;
    }

    HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = reach_wallpaper_message_window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = L"ReachWallpaperMessageWindow";

    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                instance, nullptr);

    if (hwnd != nullptr)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(surface));
    }

    return hwnd;
}

static void reach_wallpaper_render_thread_main(reach_wallpaper_surface *surface)
{
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IWICImagingFactory *worker_wic_factory = nullptr;
    HRESULT factory_hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(&worker_wic_factory));
    reach_wallpaper_picture_cache cache = {};

    for (;;)
    {
        reach_wallpaper_render_job job = {};
        {
            std::unique_lock<std::mutex> lock(surface->render_mutex);
            auto wake = [surface]()
            {
                return surface->render_stop_requested || surface->cache_clear_requested ||
                       !surface->render_jobs.empty();
            };
            if (!cache.picture.pixels.empty())
            {
                if (!surface->render_cv.wait_for(lock, std::chrono::seconds(10), wake))
                {
                    cache = {};
                    continue;
                }
            }
            else
            {
                surface->render_cv.wait(lock, wake);
            }

            if (surface->render_stop_requested)
            {
                break;
            }

            if (surface->cache_clear_requested)
            {
                cache = {};
                surface->cache_clear_requested = 0;
            }

            if (surface->render_jobs.empty())
            {
                continue;
            }

            job = surface->render_jobs.front();
            surface->render_jobs.erase(surface->render_jobs.begin());
            surface->render_in_flight = 1;
            surface->render_in_flight_job = job;
        }

        reach_wallpaper_render_result result = {};
        result.monitor = job.monitor;
        result.monitor_index = job.monitor_index;
        result.generation = job.generation;
        result.hdr_enabled = job.hdr_enabled;
        result.sdr_scale = job.sdr_scale;
        result.look = job.look;
        (void)reach_copy_utf16(result.path, 260, job.path);

        if (SUCCEEDED(factory_hr) && worker_wic_factory != nullptr)
        {
            result.result =
                reach_wallpaper_prepare_job(worker_wic_factory, &job, &cache, &result.frame);
            if (result.result == REACH_OK && !result.frame.pixels.empty() &&
                result.frame.width > 0 && result.frame.height > 0)
            {
                std::lock_guard<std::mutex> callback_lock(surface->frame_callback_mutex);
                if (surface->frame_callback != nullptr)
                {
                    reach_wallpaper_frame frame = {};
                    frame.monitor_bounds = job.monitor_bounds;
                    frame.width = static_cast<uint32_t>(result.frame.width);
                    frame.height = static_cast<uint32_t>(result.frame.height);
                    frame.format =
                        result.frame.hdr ? REACH_PIXEL_FORMAT_RGBA16F : REACH_PIXEL_FORMAT_BGRA8;
                    frame.stride_bytes =
                        static_cast<size_t>(frame.width) * (result.frame.hdr ? 8u : 4u);
                    frame.pixels = result.frame.pixels.data();
                    surface->frame_callback(surface->frame_callback_user, &frame);
                }
            }
        }
        else
        {
            result.result = REACH_ERROR;
        }

        int32_t queued_result = 0;
        {
            std::lock_guard<std::mutex> lock(surface->render_mutex);
            surface->render_in_flight = 0;
            surface->render_in_flight_job = {};
            if (!surface->render_stop_requested)
            {
                surface->render_results.push_back(std::move(result));
                queued_result = 1;
            }
        }

        if (queued_result && surface->message_window != nullptr)
        {
            PostMessageW(surface->message_window, REACH_WALLPAPER_WM_RENDER_READY, 0, 0);
        }
    }

    reach_wallpaper_release(&worker_wic_factory);

    if (SUCCEEDED(com_hr))
    {
        CoUninitialize();
    }
}

static reach_result reach_wallpaper_start_render_worker(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (surface->render_thread_started)
    {
        return REACH_OK;
    }

    surface->render_stop_requested = 0;

    try
    {
        surface->render_thread = std::thread(reach_wallpaper_render_thread_main, surface);
    }
    catch (...)
    {
        return REACH_ERROR;
    }

    surface->render_thread_started = 1;
    return REACH_OK;
}

static void reach_wallpaper_stop_render_worker(reach_wallpaper_surface *surface)
{
    if (surface == nullptr || !surface->render_thread_started)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);
        surface->render_stop_requested = 1;
        surface->render_jobs.clear();
        surface->render_results.clear();
    }

    surface->render_cv.notify_one();

    if (surface->render_thread.joinable())
    {
        surface->render_thread.join();
    }

    surface->render_thread_started = 0;
    surface->render_stop_requested = 0;
}

static int reach_wallpaper_width(reach_rect_f32 bounds)
{
    int width = (int)bounds.width;
    return width > 0 ? width : 1;
}

static int reach_wallpaper_height(reach_rect_f32 bounds)
{
    int height = (int)bounds.height;
    return height > 0 ? height : 1;
}

static void reach_wallpaper_release_monitor_gpu(reach_wallpaper_monitor *monitor)
{
    if (monitor == nullptr)
    {
        return;
    }

    if (monitor->visual != nullptr)
    {
        (void)monitor->visual->SetEffect(nullptr);
        (void)monitor->visual->SetContent(nullptr);
    }
    monitor->blur_effect.Reset();
    monitor->blur_motion = {};
    reach_wallpaper_release(&monitor->surface);
    reach_wallpaper_release(&monitor->visual);
    monitor->surface_width = 0;
    monitor->surface_height = 0;
    monitor->surface_hdr = 0;
    monitor->rendered_path[0] = 0;
    monitor->rendered_hdr_enabled = 0;
    monitor->rendered_sdr_scale = 0.0f;
}

static void reach_wallpaper_release_dcomp(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return;
    }

    if (surface->root_visual != nullptr)
    {
        (void)surface->root_visual->RemoveAllVisuals();
    }
    for (reach_wallpaper_monitor *monitor : surface->monitors)
    {
        reach_wallpaper_release_monitor_gpu(monitor);
    }
    if (surface->dcomp_target != nullptr)
    {
        (void)surface->dcomp_target->SetRoot(nullptr);
    }
    reach_wallpaper_release(&surface->root_visual);
    reach_wallpaper_release(&surface->dcomp_target);
    if (surface->dcomp_device != nullptr)
    {
        (void)surface->dcomp_device->Commit();
    }
    reach_wallpaper_release(&surface->dcomp_device);
    surface->target_hwnd = nullptr;
}

static reach_result reach_wallpaper_ensure_dcomp(reach_wallpaper_surface *surface)
{
    if (surface == nullptr || surface->render_device == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HWND workerw = surface->desktop_host.ops.wallpaper_window != nullptr
                       ? reinterpret_cast<HWND>(
                             surface->desktop_host.ops.wallpaper_window(surface->desktop_host.host))
                       : nullptr;
    if (workerw == nullptr || !IsWindow(workerw))
    {
        return REACH_ERROR;
    }

    if (surface->dcomp_device != nullptr && surface->dcomp_target != nullptr &&
        surface->root_visual != nullptr && surface->target_hwnd == workerw)
    {
        return REACH_OK;
    }

    reach_wallpaper_release_dcomp(surface);

    IDXGIDevice *dxgi_device =
        static_cast<IDXGIDevice *>(reach_windows_render_device_dxgi_device(surface->render_device));
    if (dxgi_device == nullptr)
    {
        return REACH_DEVICE_LOST;
    }

    HRESULT hr = DCompositionCreateDevice3(dxgi_device, IID_PPV_ARGS(&surface->dcomp_device));
    if (SUCCEEDED(hr))
    {
        hr = surface->dcomp_device->CreateTargetForHwnd(workerw, FALSE, &surface->dcomp_target);
    }
    if (SUCCEEDED(hr))
    {
        hr = surface->dcomp_device->CreateVisual(&surface->root_visual);
    }
    if (SUCCEEDED(hr))
    {
        hr = surface->dcomp_target->SetRoot(surface->root_visual);
    }

    reach_result checked = reach_windows_render_device_check_hresult(surface->render_device, hr,
                                                                     L"WallpaperCreateDComp");
    if (checked != REACH_OK)
    {
        reach_wallpaper_log_hresult("dcomp_init", hr);
        reach_wallpaper_release_dcomp(surface);
        return checked;
    }

    surface->target_hwnd = workerw;
    return REACH_OK;
}

static void reach_wallpaper_get_worker_origin(HWND workerw, int32_t *out_x, int32_t *out_y)
{
    RECT rect = {};
    if (workerw != nullptr && IsWindow(workerw) && GetWindowRect(workerw, &rect))
    {
        *out_x = rect.left;
        *out_y = rect.top;
        return;
    }
    *out_x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    *out_y = GetSystemMetrics(SM_YVIRTUALSCREEN);
}

static void reach_wallpaper_sync_visual_tree(reach_wallpaper_surface *surface)
{
    if (surface == nullptr || surface->dcomp_device == nullptr || surface->root_visual == nullptr)
    {
        return;
    }

    (void)surface->root_visual->RemoveAllVisuals();

    if (surface->visible)
    {
        int32_t origin_x = 0;
        int32_t origin_y = 0;
        reach_wallpaper_get_worker_origin(surface->target_hwnd, &origin_x, &origin_y);
        surface->last_worker_origin_x = origin_x;
        surface->last_worker_origin_y = origin_y;
        surface->worker_origin_valid = 1;

        for (reach_wallpaper_monitor *monitor : surface->monitors)
        {
            if (monitor == nullptr || monitor->visual == nullptr || monitor->surface == nullptr ||
                !monitor->bounds_valid)
            {
                continue;
            }
            float offset_x = monitor->last_bounds.x - (float)origin_x;
            float offset_y = monitor->last_bounds.y - (float)origin_y;
            (void)monitor->visual->SetOffsetX(offset_x);
            (void)monitor->visual->SetOffsetY(offset_y);
            (void)surface->root_visual->AddVisual(monitor->visual, FALSE, nullptr);
        }
    }

    HRESULT hr = surface->dcomp_device->Commit();
    if (FAILED(hr))
    {
        reach_wallpaper_log_hresult("dcomp_commit", hr);
        (void)reach_windows_render_device_check_hresult(surface->render_device, hr,
                                                        L"WallpaperCommit");
    }
}

static void reach_wallpaper_unload_surface(reach_wallpaper_surface *surface,
                                           reach_wallpaper_monitor *monitor)
{
    if (monitor == nullptr)
    {
        return;
    }

    if (monitor->visual == nullptr && monitor->surface == nullptr)
    {
        monitor->rendered_path[0] = 0;
        return;
    }

    reach_wallpaper_release_monitor_gpu(monitor);
    reach_wallpaper_sync_visual_tree(surface);
}

static reach_result reach_wallpaper_upload_frame(reach_wallpaper_surface *surface,
                                                 reach_wallpaper_monitor *monitor,
                                                 const reach_wallpaper_prepared_frame *frame,
                                                 const uint16_t *path, int32_t hdr_enabled,
                                                 float sdr_scale)
{
    if (surface == nullptr || monitor == nullptr || frame == nullptr || frame->width <= 0 ||
        frame->height <= 0 || frame->pixels.empty())
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result dcomp_result = reach_wallpaper_ensure_dcomp(surface);
    if (dcomp_result != REACH_OK)
    {
        return dcomp_result;
    }

    ID3D11Device *d3d_device =
        static_cast<ID3D11Device *>(reach_windows_render_device_d3d_device(surface->render_device));
    if (d3d_device == nullptr)
    {
        return REACH_DEVICE_LOST;
    }

    ID3D11DeviceContext *d3d_context = nullptr;
    d3d_device->GetImmediateContext(&d3d_context);
    if (d3d_context == nullptr)
    {
        return REACH_ERROR;
    }

    HRESULT hr = S_OK;
    if (monitor->visual == nullptr)
    {
        hr = surface->dcomp_device->CreateVisual(&monitor->visual);
    }

    if (SUCCEEDED(hr) &&
        (monitor->surface == nullptr || monitor->surface_width != frame->width ||
         monitor->surface_height != frame->height || monitor->surface_hdr != frame->hdr))
    {
        if (monitor->visual != nullptr)
        {
            (void)monitor->visual->SetContent(nullptr);
        }
        reach_wallpaper_release(&monitor->surface);
        monitor->surface_width = 0;
        monitor->surface_height = 0;
        monitor->surface_hdr = 0;

        hr = surface->dcomp_device->CreateSurface((UINT)frame->width, (UINT)frame->height,
                                                  frame->hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                                             : DXGI_FORMAT_B8G8R8A8_UNORM,
                                                  DXGI_ALPHA_MODE_IGNORE, &monitor->surface);
        if (SUCCEEDED(hr))
        {
            monitor->surface_width = frame->width;
            monitor->surface_height = frame->height;
            monitor->surface_hdr = frame->hdr;
        }
    }

    if (SUCCEEDED(hr))
    {
        ID3D11Texture2D *texture = nullptr;
        POINT offset = {};
        hr = monitor->surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset);
        if (SUCCEEDED(hr) && texture != nullptr)
        {
            const UINT row_pitch = (UINT)frame->width * (frame->hdr ? 8u : 4u);
            const UINT total_rows = (UINT)frame->height;
            for (UINT y = 0; y < total_rows; y += REACH_WALLPAPER_STRIP_ROWS)
            {
                const UINT strip_rows = std::min(REACH_WALLPAPER_STRIP_ROWS, total_rows - y);
                D3D11_BOX box = {};
                box.left = (UINT)offset.x;
                box.top = (UINT)offset.y + y;
                box.front = 0;
                box.right = (UINT)offset.x + (UINT)frame->width;
                box.bottom = (UINT)offset.y + y + strip_rows;
                box.back = 1;
                const uint8_t *strip_data = frame->pixels.data() + (size_t)y * row_pitch;
                d3d_context->UpdateSubresource(texture, 0, &box, strip_data, row_pitch,
                                               row_pitch * strip_rows);
            }
            texture->Release();
            hr = monitor->surface->EndDraw();
        }
        else if (texture != nullptr)
        {
            texture->Release();
        }
    }

    if (SUCCEEDED(hr))
    {
        hr = monitor->visual->SetContent(monitor->surface);
    }

    d3d_context->Release();

    reach_result checked = reach_windows_render_device_check_hresult(surface->render_device, hr,
                                                                     L"WallpaperUploadSurface");
    if (checked != REACH_OK)
    {
        reach_wallpaper_log_hresult("surface_upload", hr);
        return checked;
    }

    if (path != nullptr)
    {
        (void)reach_copy_utf16(monitor->rendered_path, 260, path);
    }
    monitor->rendered_hdr_enabled = hdr_enabled;
    monitor->rendered_sdr_scale = sdr_scale;

    double now = reach_motion_now_seconds();
    hr = reach_dcomp_sync_blur(surface->dcomp_device, monitor->visual, monitor->blur_effect,
                               monitor->blur_motion, surface->blur_motion,
                               reach_motion_value_at(&surface->blur_motion, now), now);
    checked =
        reach_windows_render_device_check_hresult(surface->render_device, hr, L"WallpaperBlur");
    if (checked != REACH_OK)
        return checked;

    reach_wallpaper_sync_visual_tree(surface);
    return REACH_OK;
}

static reach_result reach_wallpaper_target_size(reach_wallpaper_monitor *monitor, int *out_width,
                                                int *out_height)
{
    if (monitor == nullptr || !monitor->bounds_valid || out_width == nullptr ||
        out_height == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_width = reach_wallpaper_width(monitor->last_bounds);
    *out_height = reach_wallpaper_height(monitor->last_bounds);
    return REACH_OK;
}

static int32_t reach_wallpaper_pixel_format_is_hdr(const WICPixelFormatGUID &format)
{
    return IsEqualGUID(format, GUID_WICPixelFormat64bppRGBAHalf) ||
           IsEqualGUID(format, GUID_WICPixelFormat64bppPRGBAHalf) ||
           IsEqualGUID(format, GUID_WICPixelFormat64bppRGBHalf) ||
           IsEqualGUID(format, GUID_WICPixelFormat48bppRGBHalf) ||
           IsEqualGUID(format, GUID_WICPixelFormat128bppRGBAFloat) ||
           IsEqualGUID(format, GUID_WICPixelFormat128bppPRGBAFloat) ||
           IsEqualGUID(format, GUID_WICPixelFormat128bppRGBFloat) ||
           IsEqualGUID(format, GUID_WICPixelFormat96bppRGBFloat) ||
           IsEqualGUID(format, GUID_WICPixelFormat32bppRGBE) ||
           IsEqualGUID(format, GUID_WICPixelFormat64bppRGBAFixedPoint) ||
           IsEqualGUID(format, GUID_WICPixelFormat64bppRGBFixedPoint) ||
           IsEqualGUID(format, GUID_WICPixelFormat48bppRGBFixedPoint) ||
           IsEqualGUID(format, GUID_WICPixelFormat128bppRGBAFixedPoint) ||
           IsEqualGUID(format, GUID_WICPixelFormat96bppRGBFixedPoint);
}

static IWICColorContext *reach_wallpaper_find_source_color_context(IWICImagingFactory *wic_factory,
                                                                   IWICBitmapFrameDecode *frame)
{
    UINT count = 0;
    if (FAILED(frame->GetColorContexts(0, nullptr, &count)) || count == 0)
    {
        return nullptr;
    }

    std::vector<IWICColorContext *> contexts(count, nullptr);
    for (UINT index = 0; index < count; ++index)
    {
        if (FAILED(wic_factory->CreateColorContext(&contexts[index])))
        {
            for (IWICColorContext *context : contexts)
            {
                reach_wallpaper_release(&context);
            }
            return nullptr;
        }
    }

    UINT actual = 0;
    IWICColorContext *selected = nullptr;
    if (SUCCEEDED(frame->GetColorContexts(count, contexts.data(), &actual)))
    {
        for (UINT index = 0; index < actual && index < count; ++index)
        {
            WICColorContextType type = WICColorContextUninitialized;
            if (SUCCEEDED(contexts[index]->GetType(&type)))
            {
                if (type == WICColorContextProfile)
                {
                    selected = contexts[index];
                    selected->AddRef();
                    break;
                }
                if (type == WICColorContextExifColorSpace && selected == nullptr)
                {
                    UINT exif_space = 0;
                    if (SUCCEEDED(contexts[index]->GetExifColorSpace(&exif_space)) &&
                        exif_space != 1u)
                    {
                        selected = contexts[index];
                        selected->AddRef();
                    }
                }
            }
        }
    }

    for (IWICColorContext *context : contexts)
    {
        reach_wallpaper_release(&context);
    }
    return selected;
}

static std::wstring reach_wallpaper_find_scrgb_profile(void)
{
    wchar_t system_dir[MAX_PATH] = {};
    UINT length = GetSystemDirectoryW(system_dir, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return {};
    }

    wchar_t profile_path[MAX_PATH] = {};
    if (swprintf_s(profile_path, L"%ls\\spool\\drivers\\color\\wscRGB.cdmp", system_dir) <= 0)
    {
        return {};
    }
    if (GetFileAttributesW(profile_path) == INVALID_FILE_ATTRIBUTES)
    {
        return {};
    }
    return profile_path;
}

static IWICColorContext *reach_wallpaper_create_scrgb_context(IWICImagingFactory *wic_factory,
                                                              const wchar_t *profile_path)
{
    if (profile_path == nullptr || profile_path[0] == 0)
    {
        return nullptr;
    }

    IWICColorContext *context = nullptr;
    if (FAILED(wic_factory->CreateColorContext(&context)) || context == nullptr)
    {
        return nullptr;
    }
    if (FAILED(context->InitializeFromFilename(profile_path)))
    {
        context->Release();
        return nullptr;
    }
    return context;
}

static IWICColorTransform *reach_wallpaper_create_color_transform(IWICImagingFactory *wic_factory,
                                                                  IWICColorContext *source_context,
                                                                  IWICBitmapSource *source,
                                                                  const wchar_t *scrgb_profile_path)
{
    IWICColorTransform *transform = nullptr;
    IWICColorContext *scrgb_context =
        reach_wallpaper_create_scrgb_context(wic_factory, scrgb_profile_path);
    if (scrgb_context != nullptr)
    {
        if (SUCCEEDED(wic_factory->CreateColorTransformer(&transform)) && transform != nullptr)
        {
            if (FAILED(transform->Initialize(source, source_context, scrgb_context,
                                             GUID_WICPixelFormat128bppRGBAFloat)))
            {
                reach_wallpaper_release(&transform);
            }
        }
        scrgb_context->Release();
    }

    if (transform == nullptr)
    {
        IWICColorContext *srgb_context = nullptr;
        if (SUCCEEDED(wic_factory->CreateColorContext(&srgb_context)) && srgb_context != nullptr &&
            SUCCEEDED(srgb_context->InitializeFromExifColorSpace(1u)))
        {
            if (SUCCEEDED(wic_factory->CreateColorTransformer(&transform)) && transform != nullptr)
            {
                if (FAILED(transform->Initialize(source, source_context, srgb_context,
                                                 GUID_WICPixelFormat64bppRGBA)) &&
                    FAILED(transform->Initialize(source, source_context, srgb_context,
                                                 GUID_WICPixelFormat32bppBGRA)))
                {
                    reach_wallpaper_release(&transform);
                }
            }
        }
        reach_wallpaper_release(&srgb_context);
    }

    return transform;
}

static HRESULT reach_wallpaper_convert_rows(IWICImagingFactory *wic_factory,
                                            IWICColorContext *source_context, IWICBitmap *source,
                                            REFWICPixelFormatGUID format,
                                            const wchar_t *scrgb_profile_path, WICRect rows,
                                            UINT stride, BYTE *pixels)
{
    IWICColorTransform *transform = reach_wallpaper_create_color_transform(
        wic_factory, source_context, source, scrgb_profile_path);
    WICPixelFormatGUID actual_format = {};
    HRESULT hr = transform != nullptr ? transform->GetPixelFormat(&actual_format) : E_FAIL;
    if (SUCCEEDED(hr) && !IsEqualGUID(actual_format, format))
    {
        hr = E_FAIL;
    }
    if (SUCCEEDED(hr))
    {
        hr = transform->CopyPixels(&rows, stride, stride * (UINT)rows.Height, pixels);
    }
    reach_wallpaper_release(&transform);
    return hr;
}

static HRESULT reach_wallpaper_convert_all_rows(IWICImagingFactory *wic_factory,
                                                IWICColorContext *source_context,
                                                IWICBitmap *source, REFWICPixelFormatGUID format,
                                                const wchar_t *scrgb_profile_path, UINT width,
                                                UINT height, UINT stride, BYTE *pixels)
{
    HRESULT results[REACH_WALLPAPER_COLOR_THREADS] = {};
    std::thread threads[REACH_WALLPAPER_COLOR_THREADS];
    for (UINT index = 0; index < REACH_WALLPAPER_COLOR_THREADS; ++index)
    {
        UINT top = height * index / REACH_WALLPAPER_COLOR_THREADS;
        UINT bottom = height * (index + 1u) / REACH_WALLPAPER_COLOR_THREADS;
        if (top == bottom)
        {
            continue;
        }
        WICRect rows = {0, (INT)top, (INT)width, (INT)(bottom - top)};
        auto convert = [=, &results, &format]()
        {
            const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            results[index] = reach_wallpaper_convert_rows(wic_factory, source_context, source,
                                                          format, scrgb_profile_path, rows, stride,
                                                          pixels + (size_t)top * stride);
            if (SUCCEEDED(com_hr))
            {
                CoUninitialize();
            }
        };
        try
        {
            threads[index] = std::thread(convert);
        }
        catch (...)
        {
            convert();
        }
    }

    HRESULT hr = S_OK;
    for (UINT index = 0; index < REACH_WALLPAPER_COLOR_THREADS; ++index)
    {
        if (threads[index].joinable())
        {
            threads[index].join();
        }
        if (FAILED(results[index]))
        {
            hr = results[index];
        }
    }
    return hr;
}

static IWICBitmap *reach_wallpaper_convert_colors(IWICImagingFactory *wic_factory,
                                                  IWICColorContext *source_context,
                                                  IWICBitmap *source,
                                                  const wchar_t *scrgb_profile_path)
{
    UINT width = 0;
    UINT height = 0;
    WICPixelFormatGUID format = {};
    IWICBitmap *converted = nullptr;
    IWICBitmapLock *lock = nullptr;
    IWICColorTransform *transform = reach_wallpaper_create_color_transform(
        wic_factory, source_context, source, scrgb_profile_path);
    HRESULT hr = transform != nullptr ? transform->GetPixelFormat(&format) : E_FAIL;
    reach_wallpaper_release(&transform);
    if (SUCCEEDED(hr))
    {
        hr = source->GetSize(&width, &height);
    }
    if (SUCCEEDED(hr))
    {
        hr = wic_factory->CreateBitmap(width, height, format, WICBitmapCacheOnLoad, &converted);
    }
    if (SUCCEEDED(hr))
    {
        hr = converted->Lock(nullptr, WICBitmapLockWrite, &lock);
    }
    UINT stride = 0;
    UINT size = 0;
    BYTE *pixels = nullptr;
    if (SUCCEEDED(hr))
    {
        hr = lock->GetStride(&stride);
    }
    if (SUCCEEDED(hr))
    {
        hr = lock->GetDataPointer(&size, &pixels);
    }
    if (SUCCEEDED(hr))
    {
        hr = reach_wallpaper_convert_all_rows(wic_factory, source_context, source, format,
                                              scrgb_profile_path, width, height, stride, pixels);
    }
    reach_wallpaper_release(&lock);
    if (FAILED(hr))
    {
        reach_wallpaper_release(&converted);
    }
    return converted;
}

static float reach_wallpaper_linear(float value)
{
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

static reach_color reach_wallpaper_linear_color(uint32_t rgb, float gain)
{
    const reach_color color = reach_wallpaper_color(rgb);
    return {reach_wallpaper_linear(color.r) * gain, reach_wallpaper_linear(color.g) * gain,
            reach_wallpaper_linear(color.b) * gain, 1.0f};
}

static HRESULT reach_wallpaper_copy_fp16(IWICBitmapSource *source, int width, int height,
                                         float gain, reach_color behind,
                                         std::vector<uint8_t> *out_pixels)
{
    size_t pixel_count = (size_t)width * (size_t)height;
    if (pixel_count / (size_t)width != (size_t)height || pixel_count > SIZE_MAX / 8u)
    {
        return E_OUTOFMEMORY;
    }

    try
    {
        out_pixels->resize(pixel_count * 8u);
        UINT strip_rows = REACH_WALLPAPER_STRIP_ROWS;
        if ((int)strip_rows > height)
        {
            strip_rows = (UINT)height;
        }
        std::vector<float> strip((size_t)width * (size_t)strip_rows * 4u);
        uint16_t *pixels = reinterpret_cast<uint16_t *>(out_pixels->data());

        HRESULT hr = S_OK;
        for (int y = 0; y < height && SUCCEEDED(hr); y += (int)strip_rows)
        {
            int rows = height - y;
            if (rows > (int)strip_rows)
            {
                rows = (int)strip_rows;
            }
            WICRect rect = {0, y, width, rows};
            UINT stride = (UINT)width * 16u;
            hr = source->CopyPixels(&rect, stride, stride * (UINT)rows,
                                    reinterpret_cast<BYTE *>(strip.data()));
            if (SUCCEEDED(hr))
            {
                size_t strip_pixels = (size_t)width * (size_t)rows;
                const float *src = strip.data();
                uint16_t *dst = pixels + ((size_t)y * (size_t)width * 4u);
                for (size_t index = 0; index < strip_pixels; ++index)
                {
                    const float alpha = std::clamp(src[3], 0.0f, 1.0f);
                    const float bare = 1.0f - alpha;
                    dst[0] = reach_wallpaper_float_to_half(src[0] * gain + behind.r * bare);
                    dst[1] = reach_wallpaper_float_to_half(src[1] * gain + behind.g * bare);
                    dst[2] = reach_wallpaper_float_to_half(src[2] * gain + behind.b * bare);
                    dst[3] = REACH_WALLPAPER_FP16_ONE;
                    src += 4;
                    dst += 4;
                }
            }
        }
        return hr;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

static HRESULT reach_wallpaper_copy_bgra8(IWICBitmapSource *source, int width, int height,
                                          std::vector<uint8_t> *out_pixels)
{
    size_t pixel_count = (size_t)width * (size_t)height;
    if (pixel_count / (size_t)width != (size_t)height || pixel_count > UINT_MAX / 4u)
    {
        return E_OUTOFMEMORY;
    }

    try
    {
        out_pixels->resize(pixel_count * 4u);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }

    UINT stride = (UINT)width * 4u;
    return source->CopyPixels(nullptr, stride, stride * (UINT)height, out_pixels->data());
}

static int32_t reach_wallpaper_covering_size(UINT source_width, UINT source_height,
                                             UINT target_width, UINT target_height, UINT *out_width,
                                             UINT *out_height)
{
    if (source_width <= target_width || source_height <= target_height)
    {
        return 0;
    }
    double width_scale = (double)target_width / (double)source_width;
    double height_scale = (double)target_height / (double)source_height;
    *out_width = target_width;
    *out_height = target_height;
    if (height_scale > width_scale)
    {
        *out_width = (std::max)(target_width, (UINT)std::ceil(source_width * height_scale));
    }
    else
    {
        *out_height = (std::max)(target_height, (UINT)std::ceil(source_height * width_scale));
    }
    return 1;
}

static IWICBitmap *reach_wallpaper_shrink_to_cover(IWICImagingFactory *wic_factory,
                                                   IWICBitmapFrameDecode *frame,
                                                   REFWICPixelFormatGUID source_format,
                                                   UINT target_width, UINT target_height)
{
    if (!IsEqualGUID(source_format, GUID_WICPixelFormat24bppBGR) &&
        !IsEqualGUID(source_format, GUID_WICPixelFormat32bppBGR))
    {
        return nullptr;
    }

    UINT source_width = 0;
    UINT source_height = 0;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(frame->GetSize(&source_width, &source_height)) ||
        !reach_wallpaper_covering_size(source_width, source_height, target_width, target_height,
                                       &width, &height))
    {
        return nullptr;
    }

    IWICBitmapScaler *scaler = nullptr;
    IWICBitmap *shrunk = nullptr;
    HRESULT hr = wic_factory->CreateBitmapScaler(&scaler);
    if (SUCCEEDED(hr))
    {
        int32_t halves = source_width >= width * 2u;
        hr = scaler->Initialize(frame, width, height,
                                halves ? WICBitmapInterpolationModeFant
                                       : WICBitmapInterpolationModeHighQualityCubic);
    }
    if (SUCCEEDED(hr))
    {
        hr = wic_factory->CreateBitmapFromSource(scaler, WICBitmapCacheOnLoad, &shrunk);
    }
    reach_wallpaper_release(&scaler);
    if (FAILED(hr))
    {
        reach_wallpaper_release(&shrunk);
    }
    return shrunk;
}

static reach_result reach_wallpaper_prepare_frame(IWICImagingFactory *wic_factory,
                                                  const uint16_t *path, int target_width,
                                                  int target_height, int32_t hdr_output,
                                                  float sdr_scale, reach_wallpaper_look look,
                                                  reach_wallpaper_prepared_frame *out_frame)
{
    if (wic_factory == nullptr || path == nullptr || path[0] == 0 || target_width <= 0 ||
        target_height <= 0 || out_frame == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    out_frame->pixels.clear();
    out_frame->width = 0;
    out_frame->height = 0;
    out_frame->hdr = 0;

    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICBitmap *decoded = nullptr;
    IWICColorContext *source_context = nullptr;
    IWICColorTransform *color_transform = nullptr;
    IWICFormatConverter *intermediate_converter = nullptr;
    IWICFormatConverter *converter = nullptr;
    IWICBitmapFlipRotator *rotator = nullptr;
    IWICBitmapClipper *clipper = nullptr;
    IWICBitmapScaler *scaler = nullptr;
    IWICFormatConverter *output_converter = nullptr;

    HRESULT hr = wic_factory->CreateDecoderFromFilename(reinterpret_cast<const wchar_t *>(path),
                                                        nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnLoad, &decoder);
    if (SUCCEEDED(hr))
    {
        hr = decoder->GetFrame(0, &frame);
    }

    WICPixelFormatGUID source_format = {};
    int32_t is_hdr_source = 0;
    WICBitmapTransformOptions exif_transform = WICBitmapTransformRotate0;
    if (SUCCEEDED(hr))
    {
        if (SUCCEEDED(frame->GetPixelFormat(&source_format)))
        {
            is_hdr_source = reach_wallpaper_pixel_format_is_hdr(source_format);
        }
        exif_transform = reach_wic_exif_transform(frame);
    }

    IWICBitmapSource *current = frame;
    if (SUCCEEDED(hr))
    {
        int32_t sideways = reach_wic_transform_swaps_size(exif_transform);
        UINT picture_width = 0;
        UINT picture_height = 0;
        hr = sideways ? frame->GetSize(&picture_height, &picture_width)
                      : frame->GetSize(&picture_width, &picture_height);
        const reach_rect_f32 placed =
            reach_wallpaper_place(look.fit, (float)picture_width, (float)picture_height,
                                  (float)target_width, (float)target_height);
        target_width = (std::min)(target_width, (std::max)(1, (int)lroundf(placed.width)));
        target_height = (std::min)(target_height, (std::max)(1, (int)lroundf(placed.height)));
    }

    if (SUCCEEDED(hr) && look.fit != REACH_WALLPAPER_FIT_CENTER)
    {
        int32_t sideways = reach_wic_transform_swaps_size(exif_transform);
        decoded = reach_wallpaper_shrink_to_cover(wic_factory, frame, source_format,
                                                  (UINT)(sideways ? target_height : target_width),
                                                  (UINT)(sideways ? target_width : target_height));
        if (decoded != nullptr)
        {
            current = decoded;
        }
    }

    if (SUCCEEDED(hr) && exif_transform != WICBitmapTransformRotate0 && decoded == nullptr)
    {
        UINT frame_width = 0;
        UINT frame_height = 0;
        hr = frame->GetSize(&frame_width, &frame_height);
        if (SUCCEEDED(hr) && look.fit == REACH_WALLPAPER_FIT_CENTER)
        {
            const int32_t sideways = reach_wic_transform_swaps_size(exif_transform);
            const UINT width = (UINT)(sideways ? target_height : target_width);
            const UINT height = (UINT)(sideways ? target_width : target_height);
            hr = wic_factory->CreateBitmapFromSourceRect(frame, (frame_width - width) / 2u,
                                                         (frame_height - height) / 2u, width,
                                                         height, &decoded);
        }
        else if (SUCCEEDED(hr))
        {
            hr = wic_factory->CreateBitmapFromSource(frame, WICBitmapCacheOnLoad, &decoded);
        }
        current = decoded;
    }

    if (SUCCEEDED(hr))
    {
        source_context = reach_wallpaper_find_source_color_context(wic_factory, frame);
    }

    if (source_context != nullptr)
    {
        const std::wstring scrgb_profile_path = reach_wallpaper_find_scrgb_profile();
        if (decoded != nullptr)
        {
            IWICBitmap *converted = reach_wallpaper_convert_colors(
                wic_factory, source_context, decoded, scrgb_profile_path.c_str());
            if (converted != nullptr)
            {
                decoded->Release();
                decoded = converted;
                current = decoded;
            }
            else
            {
                color_transform = reach_wallpaper_create_color_transform(
                    wic_factory, source_context, current, scrgb_profile_path.c_str());
                if (color_transform != nullptr)
                {
                    current = color_transform;
                }
            }
        }
        else
        {
            color_transform = reach_wallpaper_create_color_transform(
                wic_factory, source_context, current, scrgb_profile_path.c_str());
            if (color_transform != nullptr)
            {
                current = color_transform;
            }
        }
    }

    if (SUCCEEDED(hr) && exif_transform != WICBitmapTransformRotate0)
    {
        hr = wic_factory->CreateBitmapFlipRotator(&rotator);
        if (SUCCEEDED(hr))
        {
            hr = rotator->Initialize(current, exif_transform);
        }
        if (SUCCEEDED(hr))
        {
            current = rotator;
        }
    }

    if (SUCCEEDED(hr))
    {
        WICPixelFormatGUID current_format = {};
        if (FAILED(current->GetPixelFormat(&current_format)) ||
            !IsEqualGUID(current_format, GUID_WICPixelFormat128bppPRGBAFloat))
        {
            hr = wic_factory->CreateFormatConverter(&converter);
            if (SUCCEEDED(hr))
            {
                hr = converter->Initialize(current, GUID_WICPixelFormat128bppPRGBAFloat,
                                           WICBitmapDitherTypeNone, nullptr, 0.0,
                                           WICBitmapPaletteTypeCustom);
                if (FAILED(hr))
                {
                    HRESULT step_hr = wic_factory->CreateFormatConverter(&intermediate_converter);
                    if (SUCCEEDED(step_hr))
                    {
                        step_hr = intermediate_converter->Initialize(
                            current, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                            nullptr, 0.0, WICBitmapPaletteTypeCustom);
                    }
                    if (SUCCEEDED(step_hr))
                    {
                        hr = converter->Initialize(
                            intermediate_converter, GUID_WICPixelFormat128bppPRGBAFloat,
                            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
                    }
                }
            }
            if (SUCCEEDED(hr))
            {
                current = converter;
            }
        }
    }

    UINT source_width = 0;
    UINT source_height = 0;
    if (SUCCEEDED(hr))
    {
        hr = current->GetSize(&source_width, &source_height);
    }

    WICRect crop = {};
    if (SUCCEEDED(hr))
    {
        if (source_width == 0 || source_height == 0)
        {
            hr = E_FAIL;
        }
        else if (look.fit == REACH_WALLPAPER_FIT_CENTER)
        {
            crop = {((INT)source_width - target_width) / 2,
                    ((INT)source_height - target_height) / 2, target_width, target_height};
        }
        else
        {
            double target_aspect = (double)target_width / (double)target_height;
            double source_aspect = (double)source_width / (double)source_height;

            crop.X = 0;
            crop.Y = 0;
            crop.Width = (INT)source_width;
            crop.Height = (INT)source_height;

            if (look.fit == REACH_WALLPAPER_FIT_FILL && source_aspect > target_aspect)
            {
                long long rounded = std::llround((double)source_height * target_aspect);
                UINT crop_width = rounded < 1 ? 1u
                                              : (rounded > (long long)source_width ? source_width
                                                                                   : (UINT)rounded);
                crop.X = (INT)((source_width - crop_width) / 2u);
                crop.Width = (INT)crop_width;
            }
            else if (look.fit == REACH_WALLPAPER_FIT_FILL && source_aspect < target_aspect)
            {
                long long rounded = std::llround((double)source_width / target_aspect);
                UINT crop_height =
                    rounded < 1
                        ? 1u
                        : (rounded > (long long)source_height ? source_height : (UINT)rounded);
                crop.Y = (INT)((source_height - crop_height) / 2u);
                crop.Height = (INT)crop_height;
            }
        }
    }

    if (SUCCEEDED(hr) && (crop.X != 0 || crop.Y != 0 || crop.Width != (INT)source_width ||
                          crop.Height != (INT)source_height))
    {
        hr = wic_factory->CreateBitmapClipper(&clipper);
        if (SUCCEEDED(hr))
        {
            hr = clipper->Initialize(current, &crop);
        }
        if (SUCCEEDED(hr))
        {
            current = clipper;
        }
    }

    if (SUCCEEDED(hr) && (crop.Width != target_width || crop.Height != target_height))
    {
        hr = wic_factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr))
        {
            hr = scaler->Initialize(current, (UINT)target_width, (UINT)target_height,
                                    WICBitmapInterpolationModeHighQualityCubic);
            if (FAILED(hr))
            {
                hr = scaler->Initialize(current, (UINT)target_width, (UINT)target_height,
                                        WICBitmapInterpolationModeFant);
            }
        }
        if (SUCCEEDED(hr))
        {
            current = scaler;
        }
    }

    if (SUCCEEDED(hr) && hdr_output)
    {
        const float white = sdr_scale > 0.0f ? sdr_scale : 1.0f;
        const reach_color behind = look.fit == REACH_WALLPAPER_FIT_FILL
                                       ? reach_color{}
                                       : reach_wallpaper_linear_color(look.color, white);
        hr = reach_wallpaper_copy_fp16(current, target_width, target_height,
                                       is_hdr_source ? 1.0f : white, behind, &out_frame->pixels);
    }
    else if (SUCCEEDED(hr))
    {
        hr = wic_factory->CreateFormatConverter(&output_converter);
        if (SUCCEEDED(hr))
        {
            hr = output_converter->Initialize(current, GUID_WICPixelFormat32bppPBGRA,
                                              WICBitmapDitherTypeNone, nullptr, 0.0,
                                              WICBitmapPaletteTypeCustom);
        }
        if (SUCCEEDED(hr))
        {
            hr = reach_wallpaper_copy_bgra8(output_converter, target_width, target_height,
                                            &out_frame->pixels);
        }
    }

    reach_wallpaper_release(&output_converter);
    reach_wallpaper_release(&scaler);
    reach_wallpaper_release(&clipper);
    reach_wallpaper_release(&rotator);
    reach_wallpaper_release(&converter);
    reach_wallpaper_release(&intermediate_converter);
    reach_wallpaper_release(&color_transform);
    reach_wallpaper_release(&source_context);
    reach_wallpaper_release(&decoded);
    reach_wallpaper_release(&frame);
    reach_wallpaper_release(&decoder);

    if (FAILED(hr))
    {
        reach_wallpaper_log_hresult("prepare_frame", hr);
        out_frame->pixels.clear();
        out_frame->width = 0;
        out_frame->height = 0;
        return REACH_ERROR;
    }

    out_frame->width = target_width;
    out_frame->height = target_height;
    out_frame->hdr = hdr_output ? 1 : 0;
    return REACH_OK;
}

static void reach_wallpaper_fill_fp16(uint16_t *pixels, size_t count, uint32_t rgb, float sdr_scale)
{
    const reach_color color =
        reach_wallpaper_linear_color(rgb, sdr_scale > 0.0f ? sdr_scale : 1.0f);
    const uint16_t half[4] = {reach_wallpaper_float_to_half(color.r),
                              reach_wallpaper_float_to_half(color.g),
                              reach_wallpaper_float_to_half(color.b), REACH_WALLPAPER_FP16_ONE};
    for (size_t index = 0; index < count; ++index)
    {
        memcpy(pixels + index * 4u, half, sizeof(half));
    }
}

static void reach_wallpaper_blend_row(uint8_t *row, const uint8_t *picture, int width, uint32_t rgb)
{
    for (int x = 0; x < width; ++x, row += 4, picture += 4)
    {
        const uint32_t bare = 255u - picture[3];
        for (uint32_t channel = 0; channel < 3u; ++channel)
        {
            const uint32_t behind = (rgb >> (channel * 8u)) & 0xFFu;
            const uint32_t blended = picture[channel] + (behind * bare + 127u) / 255u;
            row[channel] = (uint8_t)(std::min)(blended, 255u);
        }
    }
}

static reach_result reach_wallpaper_place_on_color(const reach_wallpaper_prepared_frame *picture,
                                                   const reach_wallpaper_render_job *job,
                                                   reach_wallpaper_prepared_frame *out_frame)
{
    const size_t pixel_bytes = picture->hdr ? 8u : 4u;
    const size_t pixel_count = (size_t)job->target_width * (size_t)job->target_height;
    try
    {
        out_frame->pixels.resize(pixel_count * pixel_bytes);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    if (picture->hdr)
    {
        reach_wallpaper_fill_fp16(reinterpret_cast<uint16_t *>(out_frame->pixels.data()),
                                  pixel_count, job->look.color, job->sdr_scale);
    }
    else
    {
        std::fill_n(reinterpret_cast<uint32_t *>(out_frame->pixels.data()), pixel_count,
                    0xFF000000u | job->look.color);
    }

    const size_t left = (size_t)(job->target_width - picture->width) / 2u;
    const size_t top = (size_t)(job->target_height - picture->height) / 2u;
    const size_t picture_stride = (size_t)picture->width * pixel_bytes;
    for (size_t y = 0; y < (size_t)picture->height; ++y)
    {
        const uint8_t *source = picture->pixels.data() + y * picture_stride;
        uint8_t *row =
            out_frame->pixels.data() + ((top + y) * (size_t)job->target_width + left) * pixel_bytes;
        if (picture->hdr)
        {
            memcpy(row, source, picture_stride);
        }
        else
        {
            reach_wallpaper_blend_row(row, source, picture->width, job->look.color);
        }
    }
    out_frame->width = job->target_width;
    out_frame->height = job->target_height;
    out_frame->hdr = picture->hdr;
    return REACH_OK;
}

static void reach_wallpaper_request_cache_clear(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);
        surface->cache_clear_requested = 1;
    }
    surface->render_cv.notify_one();
}

static reach_result reach_wallpaper_prepare_job(IWICImagingFactory *wic_factory,
                                                const reach_wallpaper_render_job *job,
                                                reach_wallpaper_picture_cache *cache,
                                                reach_wallpaper_prepared_frame *out_frame)
{
    if (job->look.fit == REACH_WALLPAPER_FIT_FILL)
    {
        *cache = {};
        return reach_wallpaper_prepare_frame(wic_factory, job->path, job->target_width,
                                             job->target_height, job->hdr_enabled, job->sdr_scale,
                                             job->look, out_frame);
    }

    WIN32_FILE_ATTRIBUTE_DATA file_info = {};
    const int32_t file_info_valid =
        GetFileAttributesExW(reinterpret_cast<const wchar_t *>(job->path), GetFileExInfoStandard,
                             &file_info) != FALSE;

    const int32_t cached =
        !job->hdr_enabled && !cache->picture.pixels.empty() && cache->fit == job->look.fit &&
        cache->target_width == job->target_width && cache->target_height == job->target_height &&
        cache->file_info_valid && file_info_valid &&
        cache->file_size_low == file_info.nFileSizeLow &&
        cache->file_size_high == file_info.nFileSizeHigh &&
        CompareFileTime(&cache->last_write_time, &file_info.ftLastWriteTime) == 0 &&
        reach_path_equals(cache->path, job->path);
    if (!cached)
    {
        *cache = {};
        const reach_result prepared = reach_wallpaper_prepare_frame(
            wic_factory, job->path, job->target_width, job->target_height, job->hdr_enabled,
            job->sdr_scale, job->look, &cache->picture);
        if (prepared != REACH_OK)
        {
            return prepared;
        }
        cache->fit = job->look.fit;
        cache->target_width = job->target_width;
        cache->target_height = job->target_height;
        cache->file_info_valid = file_info_valid;
        if (file_info_valid)
        {
            cache->file_size_low = file_info.nFileSizeLow;
            cache->file_size_high = file_info.nFileSizeHigh;
            cache->last_write_time = file_info.ftLastWriteTime;
        }
        (void)reach_copy_utf16(cache->path, 260, job->path);
    }
    const reach_result placed = reach_wallpaper_place_on_color(&cache->picture, job, out_frame);
    if (job->hdr_enabled)
    {
        *cache = {};
    }
    return placed;
}

static const uint16_t *reach_wallpaper_path_for_monitor(reach_wallpaper_surface *surface,
                                                        size_t monitor_index)
{
    if (surface == nullptr)
    {
        return nullptr;
    }

    if (monitor_index < REACH_MAX_WALLPAPER_MONITORS &&
        surface->monitor_paths[monitor_index][0] != 0)
    {
        return surface->monitor_paths[monitor_index];
    }

    return surface->path[0] != 0 ? surface->path : nullptr;
}

static reach_wallpaper_look reach_wallpaper_look_for_monitor(const reach_wallpaper_surface *surface,
                                                             size_t monitor_index)
{
    return monitor_index < REACH_MAX_WALLPAPER_MONITORS &&
                   surface->monitor_paths[monitor_index][0] != 0
               ? surface->monitor_looks[monitor_index]
               : surface->look;
}

static int32_t reach_wallpaper_scale_equal(float a, float b)
{
    return fabsf(a - b) < REACH_WALLPAPER_SDR_SCALE_EPSILON;
}

static void reach_wallpaper_drop_queued_jobs_locked(reach_wallpaper_surface *surface,
                                                    const reach_wallpaper_monitor *monitor)
{
    surface->render_jobs.erase(std::remove_if(surface->render_jobs.begin(),
                                              surface->render_jobs.end(),
                                              [monitor](const reach_wallpaper_render_job &queued)
                                              { return queued.monitor == monitor; }),
                               surface->render_jobs.end());
}

static reach_result reach_wallpaper_schedule_render(reach_wallpaper_surface *surface,
                                                    reach_wallpaper_monitor *monitor,
                                                    size_t monitor_index, const uint16_t *path)
{
    if (surface == nullptr || monitor == nullptr || path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const reach_wallpaper_look look = reach_wallpaper_look_for_monitor(surface, monitor_index);
    int target_width = 0;
    int target_height = 0;
    reach_result size_result = reach_wallpaper_target_size(monitor, &target_width, &target_height);
    if (size_result != REACH_OK)
    {
        return size_result;
    }

    if (monitor->surface != nullptr && monitor->surface_width == target_width &&
        monitor->surface_height == target_height &&
        monitor->rendered_hdr_enabled == monitor->hdr_enabled &&
        reach_wallpaper_scale_equal(monitor->rendered_sdr_scale, monitor->sdr_scale) &&
        reach_wallpaper_look_equal(&monitor->rendered_look, &look) &&
        reach_wallpaper_look_equal(&monitor->scheduled_look, &look) &&
        reach_path_equals(monitor->rendered_path, path) &&
        reach_path_equals(monitor->scheduled_path, path))
    {
        return REACH_OK;
    }

    if (reach_wallpaper_start_render_worker(surface) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);

        auto same_job = [monitor, monitor_index, target_width, target_height, &look,
                         path](const reach_wallpaper_render_job &job)
        {
            return job.monitor == monitor && job.monitor_index == monitor_index &&
                   job.generation == monitor->render_generation &&
                   job.target_width == target_width && job.target_height == target_height &&
                   job.hdr_enabled == monitor->hdr_enabled &&
                   reach_wallpaper_scale_equal(job.sdr_scale, monitor->sdr_scale) &&
                   reach_wallpaper_look_equal(&job.look, &look) &&
                   reach_path_equals(job.path, path);
        };

        if (surface->render_in_flight && same_job(surface->render_in_flight_job))
        {
            return REACH_OK;
        }

        for (const reach_wallpaper_render_job &job : surface->render_jobs)
        {
            if (same_job(job))
            {
                return REACH_OK;
            }
        }

        reach_wallpaper_drop_queued_jobs_locked(surface, monitor);

        reach_wallpaper_render_job job = {};
        job.monitor = monitor;
        job.monitor_index = monitor_index;
        job.generation = monitor->render_generation;
        job.monitor_bounds.left = static_cast<int32_t>(lroundf(monitor->last_bounds.x));
        job.monitor_bounds.top = static_cast<int32_t>(lroundf(monitor->last_bounds.y));
        job.monitor_bounds.right = job.monitor_bounds.left + target_width;
        job.monitor_bounds.bottom = job.monitor_bounds.top + target_height;
        job.target_width = target_width;
        job.target_height = target_height;
        job.hdr_enabled = monitor->hdr_enabled;
        job.sdr_scale = monitor->sdr_scale;
        job.look = look;
        (void)reach_copy_utf16(job.path, 260, path);

        surface->render_jobs.push_back(job);
        monitor->scheduled_look = look;
        (void)reach_copy_utf16(monitor->scheduled_path, 260, path);
    }

    surface->render_cv.notify_one();
    return REACH_OK;
}

static reach_result reach_wallpaper_render_monitor(reach_wallpaper_surface *surface,
                                                   reach_wallpaper_monitor *monitor,
                                                   size_t monitor_index)
{
    if (surface == nullptr || monitor == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    (void)reach_wallpaper_apply_render_results(surface);

    const uint16_t *path = reach_wallpaper_path_for_monitor(surface, monitor_index);
    if (path != nullptr && path[0] != 0)
    {
        (void)reach_wallpaper_schedule_render(surface, monitor, monitor_index, path);
    }
    else
    {
        reach_wallpaper_unload_surface(surface, monitor);
    }

    return REACH_OK;
}

static reach_result reach_wallpaper_render_all(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = REACH_OK;
    for (size_t index = 0; index < surface->monitors.size(); ++index)
    {
        reach_result monitor_result =
            reach_wallpaper_render_monitor(surface, surface->monitors[index], index);
        if (result == REACH_OK && monitor_result != REACH_OK)
        {
            result = monitor_result;
        }
    }

    return result;
}

static void reach_wallpaper_monitor_destroy(reach_wallpaper_surface *surface,
                                            reach_wallpaper_monitor *monitor)
{
    if (monitor == nullptr)
    {
        return;
    }

    if (surface != nullptr)
    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);
        reach_wallpaper_drop_queued_jobs_locked(surface, monitor);
    }
    reach_wallpaper_unload_surface(surface, monitor);
    delete monitor;
}

struct reach_wallpaper_monitor_enum
{
    std::vector<reach_wallpaper_display_desc> displays;
    const std::vector<reach_windows_display_color> *colors;
};

static BOOL CALLBACK reach_wallpaper_monitor_enum_proc(HMONITOR monitor, HDC dc, LPRECT rect,
                                                       LPARAM param)
{
    (void)dc;

    reach_wallpaper_monitor_enum *state = reinterpret_cast<reach_wallpaper_monitor_enum *>(param);
    if (state == nullptr || rect == nullptr)
    {
        return TRUE;
    }

    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    const RECT *source_rect = rect;
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info))
    {
        source_rect = &info.rcMonitor;
    }

    reach_wallpaper_display_desc desc = {};
    desc.bounds.x = (float)source_rect->left;
    desc.bounds.y = (float)source_rect->top;
    desc.bounds.width = (float)(source_rect->right - source_rect->left);
    desc.bounds.height = (float)(source_rect->bottom - source_rect->top);
    desc.hdr_enabled = 0;
    desc.sdr_scale = 1.0f;

    if (info.szDevice[0] != 0 && state->colors != nullptr)
    {
        for (const reach_windows_display_color &color : *state->colors)
        {
            if (_wcsicmp(color.device_name.c_str(), info.szDevice) == 0)
            {
                desc.hdr_enabled = color.hdr_enabled;
                desc.sdr_scale = color.sdr_scale;
                break;
            }
        }
    }

    if (desc.bounds.width > 0.0f && desc.bounds.height > 0.0f)
    {
        state->displays.push_back(desc);
    }

    return TRUE;
}

static reach_result reach_wallpaper_collect_monitor_bounds(reach_wallpaper_monitor_enum *out_state,
                                                           reach_rect_f32 fallback)
{
    if (out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::vector<reach_windows_display_color> colors;
    reach_windows_collect_display_colors(&colors);

    out_state->displays.clear();
    out_state->colors = &colors;
    EnumDisplayMonitors(nullptr, nullptr, reach_wallpaper_monitor_enum_proc,
                        reinterpret_cast<LPARAM>(out_state));
    out_state->colors = nullptr;

    if (out_state->displays.empty() && fallback.width > 0.0f && fallback.height > 0.0f)
    {
        reach_wallpaper_display_desc desc = {};
        desc.bounds = fallback;
        desc.hdr_enabled = 0;
        desc.sdr_scale = 1.0f;
        out_state->displays.push_back(desc);
    }

    if (out_state->displays.empty())
    {
        reach_wallpaper_display_desc primary = {};
        primary.bounds.x = 0.0f;
        primary.bounds.y = 0.0f;
        primary.bounds.width = (float)GetSystemMetrics(SM_CXSCREEN);
        primary.bounds.height = (float)GetSystemMetrics(SM_CYSCREEN);
        primary.hdr_enabled = 0;
        primary.sdr_scale = 1.0f;
        out_state->displays.push_back(primary);
    }

    return REACH_OK;
}

static reach_wallpaper_monitor *reach_wallpaper_monitor_create(reach_wallpaper_display_desc desc)
{
    reach_wallpaper_monitor *monitor = new (std::nothrow) reach_wallpaper_monitor();
    if (monitor == nullptr)
    {
        return nullptr;
    }

    monitor->last_bounds = desc.bounds;
    monitor->bounds_valid = 1;
    monitor->hdr_enabled = desc.hdr_enabled;
    monitor->sdr_scale = desc.sdr_scale;
    return monitor;
}

static reach_result reach_wallpaper_apply_monitor_desc(reach_wallpaper_surface *surface,
                                                       reach_wallpaper_monitor *monitor,
                                                       reach_wallpaper_display_desc desc,
                                                       int32_t *out_changed,
                                                       int32_t *out_offset_changed)
{
    if (monitor == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (out_changed != nullptr)
    {
        *out_changed = 0;
    }
    if (out_offset_changed != nullptr)
    {
        *out_offset_changed = 0;
    }

    int32_t same_bounds =
        monitor->bounds_valid && reach_rect_equal(monitor->last_bounds, desc.bounds);
    int32_t same_size =
        monitor->bounds_valid &&
        reach_wallpaper_width(monitor->last_bounds) == reach_wallpaper_width(desc.bounds) &&
        reach_wallpaper_height(monitor->last_bounds) == reach_wallpaper_height(desc.bounds);
    int32_t same_color = monitor->hdr_enabled == desc.hdr_enabled &&
                         reach_wallpaper_scale_equal(monitor->sdr_scale, desc.sdr_scale);

    if (same_bounds && same_color)
    {
        return REACH_OK;
    }

    monitor->last_bounds = desc.bounds;
    monitor->bounds_valid = 1;
    monitor->hdr_enabled = desc.hdr_enabled;
    monitor->sdr_scale = desc.sdr_scale;

    if (!same_bounds && out_offset_changed != nullptr)
    {
        *out_offset_changed = 1;
    }

    if (!same_size || !same_color)
    {
        monitor->render_generation = ++surface->last_render_generation;
        if (!same_size)
        {
            reach_wallpaper_unload_surface(surface, monitor);
            if (surface->desktop_host.ops.request_sync != nullptr)
            {
                surface->desktop_host.ops.request_sync(surface->desktop_host.host);
            }
        }
        if (out_changed != nullptr)
        {
            *out_changed = 1;
        }
    }
    else if (surface->desktop_host.ops.request_sync != nullptr)
    {
        surface->desktop_host.ops.request_sync(surface->desktop_host.host);
    }

    return REACH_OK;
}

static reach_result reach_wallpaper_sync_monitors(reach_wallpaper_surface *surface,
                                                  reach_rect_f32 fallback_bounds)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_wallpaper_monitor_enum monitors = {};
    reach_result result = reach_wallpaper_collect_monitor_bounds(&monitors, fallback_bounds);
    if (result != REACH_OK)
    {
        return result;
    }

    int32_t tree_changed = 0;
    while (surface->monitors.size() > monitors.displays.size())
    {
        reach_wallpaper_monitor *monitor = surface->monitors.back();
        surface->monitors.pop_back();
        reach_wallpaper_monitor_destroy(surface, monitor);
        tree_changed = 1;
    }

    int32_t needs_render = 0;
    while (surface->monitors.size() < monitors.displays.size())
    {
        reach_wallpaper_monitor *monitor =
            reach_wallpaper_monitor_create(monitors.displays[surface->monitors.size()]);
        if (monitor == nullptr)
        {
            return REACH_ERROR;
        }
        monitor->render_generation = ++surface->last_render_generation;

        surface->monitors.push_back(monitor);
        needs_render = 1;
        tree_changed = 1;
    }

    for (size_t index = 0; index < surface->monitors.size(); ++index)
    {
        int32_t changed = 0;
        int32_t offset_changed = 0;
        result = reach_wallpaper_apply_monitor_desc(
            surface, surface->monitors[index], monitors.displays[index], &changed, &offset_changed);
        if (result != REACH_OK)
        {
            return result;
        }

        if (changed)
        {
            needs_render = 1;
        }
        if (offset_changed)
        {
            tree_changed = 1;
        }
    }

    int32_t origin_x = 0;
    int32_t origin_y = 0;
    reach_wallpaper_get_worker_origin(surface->target_hwnd, &origin_x, &origin_y);
    if (!surface->worker_origin_valid || surface->last_worker_origin_x != origin_x ||
        surface->last_worker_origin_y != origin_y)
    {
        tree_changed = 1;
    }

    if (tree_changed)
    {
        reach_wallpaper_sync_visual_tree(surface);
    }

    return needs_render ? reach_wallpaper_render_all(surface) : REACH_OK;
}

static reach_result reach_wallpaper_surface_show(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    surface->visible = 1;

    reach_rect_f32 fallback = {};
    reach_result result = reach_wallpaper_sync_monitors(surface, fallback);
    reach_wallpaper_sync_visual_tree(surface);
    return result;
}

static reach_result reach_wallpaper_surface_hide(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    surface->visible = 0;
    reach_wallpaper_request_cache_clear(surface);
    reach_wallpaper_sync_visual_tree(surface);
    return REACH_OK;
}

static reach_result reach_wallpaper_surface_set_bounds(reach_wallpaper_surface *surface,
                                                       reach_rect_f32 bounds)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = reach_wallpaper_sync_monitors(surface, bounds);
    if (result == REACH_OK && surface->desktop_host.ops.request_sync != nullptr)
    {
        surface->desktop_host.ops.request_sync(surface->desktop_host.host);
    }
    return result;
}

static reach_result reach_wallpaper_surface_set_blur(reach_wallpaper_surface *surface,
                                                     const reach_motion *blur)
{
    if (surface == nullptr)
        return REACH_INVALID_ARGUMENT;
    reach_motion next = blur != nullptr ? *blur : reach_motion{};
    if (reach_motion_equal(&surface->blur_motion, &next))
        return REACH_OK;
    reach_motion previous = surface->blur_motion;
    surface->blur_motion = next;
    if (surface->dcomp_device == nullptr)
        return REACH_OK;
    HRESULT hr = S_OK;
    for (reach_wallpaper_monitor *monitor : surface->monitors)
    {
        double now = reach_motion_now_seconds();
        HRESULT monitor_hr = reach_dcomp_sync_blur(
            surface->dcomp_device, monitor->visual, monitor->blur_effect, monitor->blur_motion,
            surface->blur_motion, reach_motion_value_at(&surface->blur_motion, now), now);
        if (FAILED(monitor_hr))
        {
            hr = monitor_hr;
            break;
        }
    }
    reach_result checked =
        reach_windows_render_device_check_hresult(surface->render_device, hr, L"WallpaperBlur");
    if (checked == REACH_OK)
    {
        checked = reach_windows_render_device_check_hresult(
            surface->render_device, surface->dcomp_device->Commit(), L"WallpaperBlurCommit");
    }
    if (checked != REACH_OK)
    {
        surface->blur_motion = previous;
        for (reach_wallpaper_monitor *monitor : surface->monitors)
        {
            double now = reach_motion_now_seconds();
            (void)reach_dcomp_sync_blur(
                surface->dcomp_device, monitor->visual, monitor->blur_effect, monitor->blur_motion,
                surface->blur_motion, reach_motion_value_at(&surface->blur_motion, now), now);
        }
        (void)surface->dcomp_device->Commit();
        return checked;
    }
    return REACH_OK;
}

static reach_result reach_wallpaper_surface_set_looks(reach_wallpaper_surface *surface,
                                                      const reach_wallpaper_look *shared,
                                                      const reach_wallpaper_look *monitors,
                                                      size_t monitor_count)
{
    if (surface == nullptr || shared == nullptr || monitors == nullptr ||
        monitor_count > REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    surface->look = *shared;
    std::copy_n(monitors, monitor_count, surface->monitor_looks);
    const reach_wallpaper_look default_look = {REACH_WALLPAPER_FIT_FILL,
                                               REACH_WALLPAPER_COLOR_DEFAULT};
    for (size_t index = monitor_count; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        surface->monitor_looks[index] = default_look;
    }
    return REACH_OK;
}

static reach_result reach_wallpaper_surface_set_wallpaper(reach_wallpaper_surface *surface,
                                                          const uint16_t *path)
{
    if (surface == nullptr || path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = reach_copy_utf16(surface->path, 260, path);
    if (result != REACH_OK)
    {
        return result;
    }

    return reach_wallpaper_render_all(surface);
}

static reach_result reach_wallpaper_surface_set_monitor_wallpaper(reach_wallpaper_surface *surface,
                                                                  size_t monitor_index,
                                                                  const uint16_t *path)
{
    if (surface == nullptr || path == nullptr || path[0] == 0 ||
        monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = reach_copy_utf16(surface->monitor_paths[monitor_index], 260, path);
    if (result != REACH_OK)
    {
        return result;
    }

    if (monitor_index < surface->monitors.size())
    {
        return reach_wallpaper_render_monitor(surface, surface->monitors[monitor_index],
                                              monitor_index);
    }

    return REACH_OK;
}

static reach_result
reach_wallpaper_surface_clear_monitor_wallpaper(reach_wallpaper_surface *surface,
                                                size_t monitor_index)
{
    if (surface == nullptr || monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    surface->monitor_paths[monitor_index][0] = 0;

    if (monitor_index < surface->monitors.size())
    {
        return reach_wallpaper_render_monitor(surface, surface->monitors[monitor_index],
                                              monitor_index);
    }

    return REACH_OK;
}

static reach_result reach_wallpaper_surface_clear(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);
        surface->render_jobs.clear();
        surface->cache_clear_requested = 1;
    }
    surface->render_cv.notify_one();

    for (reach_wallpaper_monitor *monitor : surface->monitors)
    {
        reach_wallpaper_unload_surface(surface, monitor);
    }

    surface->path[0] = 0;
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        surface->monitor_paths[index][0] = 0;
    }
    surface->blur_motion = {};

    return reach_wallpaper_render_all(surface);
}

static void reach_wallpaper_surface_recover_device(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return;
    }

    reach_wallpaper_request_cache_clear(surface);
    reach_wallpaper_release_dcomp(surface);
    for (reach_wallpaper_monitor *monitor : surface->monitors)
    {
        if (monitor != nullptr)
        {
            monitor->render_generation = ++surface->last_render_generation;
        }
    }
    (void)reach_wallpaper_render_all(surface);
}

static void reach_wallpaper_surface_set_frame_callback(reach_wallpaper_surface *surface,
                                                       reach_wallpaper_frame_on_worker callback,
                                                       void *user)
{
    if (surface == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(surface->frame_callback_mutex);
    surface->frame_callback = callback;
    surface->frame_callback_user = user;
}

static void reach_wallpaper_surface_destroy(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return;
    }

    if (surface->desktop_host.ops.set_display_callback != nullptr)
    {
        surface->desktop_host.ops.set_display_callback(surface->desktop_host.host, nullptr,
                                                       nullptr);
    }
    reach_wallpaper_surface_set_frame_callback(surface, nullptr, nullptr);
    reach_wallpaper_stop_render_worker(surface);

    surface->visible = 0;
    reach_wallpaper_release_dcomp(surface);

    std::vector<reach_wallpaper_monitor *> monitors;
    monitors.swap(surface->monitors);
    for (reach_wallpaper_monitor *monitor : monitors)
    {
        delete monitor;
    }

    if (surface->message_window != nullptr)
    {
        DestroyWindow(surface->message_window);
        surface->message_window = nullptr;
    }

    delete surface;
}

static reach_window_id
reach_wallpaper_surface_desktop_window(const reach_wallpaper_surface *surface)
{
    if (surface == nullptr || surface->desktop_host.ops.wallpaper_window == nullptr)
    {
        return 0;
    }
    return surface->desktop_host.ops.wallpaper_window(surface->desktop_host.host);
}

reach_result reach_windows_create_wallpaper_surface(reach_render_device *device,
                                                    const reach_desktop_host_port *desktop_host,
                                                    reach_wallpaper_surface_port *out_port)
{
    if (device == nullptr || desktop_host == nullptr || out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};

    reach_wallpaper_surface *surface = new (std::nothrow) reach_wallpaper_surface();
    if (surface == nullptr)
    {
        return REACH_ERROR;
    }

    surface->render_device = device;
    surface->desktop_host = *desktop_host;
    surface->message_window = reach_wallpaper_create_message_window(surface);
    if (surface->message_window == nullptr)
    {
        reach_wallpaper_surface_destroy(surface);
        return REACH_ERROR;
    }

    if (surface->desktop_host.ops.set_display_callback != nullptr)
    {
        surface->desktop_host.ops.set_display_callback(
            surface->desktop_host.host, reach_wallpaper_on_compat_display_changed_on_worker,
            surface->message_window);
    }

    out_port->surface = surface;
    out_port->ops.show = reach_wallpaper_surface_show;
    out_port->ops.hide = reach_wallpaper_surface_hide;
    out_port->ops.set_bounds = reach_wallpaper_surface_set_bounds;
    out_port->ops.set_blur = reach_wallpaper_surface_set_blur;
    out_port->ops.set_looks = reach_wallpaper_surface_set_looks;
    out_port->ops.set_wallpaper = reach_wallpaper_surface_set_wallpaper;
    out_port->ops.set_monitor_wallpaper = reach_wallpaper_surface_set_monitor_wallpaper;
    out_port->ops.clear_monitor_wallpaper = reach_wallpaper_surface_clear_monitor_wallpaper;
    out_port->ops.clear = reach_wallpaper_surface_clear;
    out_port->ops.desktop_window = reach_wallpaper_surface_desktop_window;
    out_port->ops.set_frame_callback = reach_wallpaper_surface_set_frame_callback;
    out_port->ops.recover_device = reach_wallpaper_surface_recover_device;
    out_port->ops.destroy = reach_wallpaper_surface_destroy;
    return REACH_OK;
}

static int32_t reach_wallpaper_surface_contains_monitor(reach_wallpaper_surface *surface,
                                                        reach_wallpaper_monitor *monitor)
{
    if (surface == nullptr || monitor == nullptr)
    {
        return 0;
    }

    for (reach_wallpaper_monitor *candidate : surface->monitors)
    {
        if (candidate == monitor)
        {
            return 1;
        }
    }

    return 0;
}

static int32_t reach_wallpaper_apply_render_results(reach_wallpaper_surface *surface)
{
    if (surface == nullptr)
    {
        return 0;
    }

    std::vector<reach_wallpaper_render_result> results;
    {
        std::lock_guard<std::mutex> lock(surface->render_mutex);
        results.swap(surface->render_results);
    }

    int32_t applied = 0;

    for (reach_wallpaper_render_result &result : results)
    {
        if (result.result == REACH_OK && result.monitor != nullptr &&
            reach_wallpaper_surface_contains_monitor(surface, result.monitor) &&
            result.generation == result.monitor->render_generation &&
            result.hdr_enabled == result.monitor->hdr_enabled &&
            reach_wallpaper_scale_equal(result.sdr_scale, result.monitor->sdr_scale))
        {
            const uint16_t *current_path =
                reach_wallpaper_path_for_monitor(surface, result.monitor_index);

            const reach_wallpaper_look look =
                reach_wallpaper_look_for_monitor(surface, result.monitor_index);

            if (current_path != nullptr && reach_path_equals(current_path, result.path) &&
                reach_wallpaper_look_equal(&look, &result.look))
            {
                if (reach_wallpaper_upload_frame(surface, result.monitor, &result.frame,
                                                 result.path, result.hdr_enabled,
                                                 result.sdr_scale) == REACH_OK)
                {
                    result.monitor->rendered_look = result.look;
                    applied = 1;
                }
            }
        }
    }

    if (applied)
    {
        reach_windows_render_device_trim(surface->render_device);
    }

    return applied;
}
