#include "reach/adapters/windows/render_adapters.h"
#include "render_d2d_internal.h"
#include "render_d2d_retained_policy.h"

#include "reach/adapters/windows/diagnostics_log.h"
#include "render_d2d_device_loss.h"

#include <atomic>
#include <stdio.h>

void reach_d2d_device_register_removed_event(reach_render_device *device)
{
    device->removed_cookie = 0;
    if (device->removed_event == nullptr)
    {
        device->removed_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    reach_windows_render_device_set_hint_wake(device->removed_event);
    if (device->removed_event == nullptr || device->d3d_device == nullptr)
    {
        return;
    }

    ComPtr<ID3D11Device4> device4;
    if (SUCCEEDED(device->d3d_device->QueryInterface(IID_PPV_ARGS(&device4))) &&
        FAILED(device4->RegisterDeviceRemovedEvent(device->removed_event, &device->removed_cookie)))
    {
        device->removed_cookie = 0;
    }
}

void reach_d2d_device_unregister_removed_event(reach_render_device *device)
{
    if (device->removed_cookie == 0 || device->d3d_device == nullptr)
    {
        return;
    }

    ComPtr<ID3D11Device4> device4;
    if (SUCCEEDED(device->d3d_device->QueryInterface(IID_PPV_ARGS(&device4))))
    {
        device4->UnregisterDeviceRemoved(device->removed_cookie);
    }
    device->removed_cookie = 0;
}

void reach_d2d_device_register_adapters_event(reach_render_device *device)
{
    if (device->removed_event == nullptr || device->adapters_factory != nullptr)
    {
        return;
    }

    IDXGIFactory7 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        return;
    }
    if (FAILED(
            factory->RegisterAdaptersChangedEvent(device->removed_event, &device->adapters_cookie)))
    {
        factory->Release();
        device->adapters_cookie = 0;
        return;
    }
    device->adapters_factory = factory;
}

void reach_d2d_device_unregister_adapters_event(reach_render_device *device)
{
    if (device->adapters_factory == nullptr)
    {
        return;
    }

    device->adapters_factory->UnregisterAdaptersChangedEvent(device->adapters_cookie);
    device->adapters_factory->Release();
    device->adapters_factory = nullptr;
    device->adapters_cookie = 0;
}

reach_result reach_d2d_device_check(reach_render_device *device, HRESULT hr,
                                    const wchar_t *operation)
{
    if (SUCCEEDED(hr))
    {
        return REACH_OK;
    }
    if (device == nullptr)
    {
        return REACH_ERROR;
    }

    HRESULT reason =
        device->d3d_device != nullptr ? device->d3d_device->GetDeviceRemovedReason() : S_OK;
    bool lost = device->lost || FAILED(reason) ||
                reach_render_classify_hresult((int32_t)hr) == REACH_RENDER_HRESULT_DEVICE_LOST;
    if (!lost)
    {
        return REACH_ERROR;
    }

    if (!device->lost)
    {
        device->lost = true;
        device->lost_hr = hr;
        device->lost_reason = reason;
        device->losses += 1;

        char message[256] = {};
        sprintf_s(message, "device_lost op=%ls hr=0x%08X reason=0x%08X",
                  operation != nullptr ? operation : L"unknown", (unsigned)hr, (unsigned)reason);
        reach_diagnostics_log_write("error", message);
    }
    return REACH_DEVICE_LOST;
}

reach_result reach_d2d_device_result(reach_render_device *device, reach_result result,
                                     const wchar_t *operation)
{
    if (device != nullptr && device->lost)
    {
        return REACH_DEVICE_LOST;
    }
    if (result == REACH_ERROR)
    {
        return reach_d2d_device_check(device, E_FAIL, operation);
    }
    return result;
}

reach_result reach_windows_create_render_device(reach_render_device **out_device)
{
    REACH_ASSERT(out_device != nullptr);
    if (out_device == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_device = nullptr;
    reach_render_device *device = new (std::nothrow) reach_render_device();
    if (device == nullptr)
    {
        return REACH_ERROR;
    }

    HRESULT hr = RoInitialize(RO_INIT_SINGLETHREADED);
    reach_d2d_log_hresult(L"RoInitialize", hr);
    if (SUCCEEDED(hr))
    {
        device->ro_initialized = 1;
    }
    else if (hr == RPC_E_CHANGED_MODE)
    {
        hr = S_OK;
    }

    if (SUCCEEDED(hr))
    {
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &device->factory);
    }
    if (SUCCEEDED(hr))
    {
        D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        hr = reach_d3d11_create_adapter_device(false, &device->d3d_device, &level);
        reach_d2d_log_hresult(L"D3D11CreateDevice", hr);
        if (reach_render_hardware_unavailable_hresult((int32_t)hr))
        {
            char message[96] = {};
            sprintf_s(message, "device_warp_selected reason=no_hardware hr=0x%08X phase=startup",
                      (unsigned)hr);
            reach_diagnostics_log_write("warn", message);
            hr = reach_d3d11_create_adapter_device(true, &device->d3d_device, &level);
            reach_d2d_log_hresult(L"D3D11CreateDevice(WARP)", hr);
            device->warp_active = SUCCEEDED(hr);
        }
    }
    if (SUCCEEDED(hr))
    {
        hr = device->d3d_device->QueryInterface(IID_PPV_ARGS(&device->dxgi_device));
    }
    if (SUCCEEDED(hr))
    {
        reach_d2d_device_register_removed_event(device);
        reach_d2d_device_register_adapters_event(device);
    }
    if (SUCCEEDED(hr))
    {
        hr = device->factory->CreateDevice(device->dxgi_device, &device->d2d_device);
        reach_d2d_log_hresult(L"ID2D1Factory1::CreateDevice", hr);
    }
    if (SUCCEEDED(hr))
    {
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown **>(&device->text_factory));
    }
    if (SUCCEEDED(hr))
    {
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&device->wic_factory));
    }

    if (SUCCEEDED(hr))
    {
        HRESULT compositor_hr = reach_winrt_activate_compositor(device);
        reach_d2d_log_hresult(L"RoActivateInstance(Compositor)", compositor_hr);
        if (SUCCEEDED(compositor_hr))
        {
            ComPtr<ABI::Windows::UI::Composition::ICompositorInterop> interop;
            compositor_hr = device->compositor.As(&interop);
            if (SUCCEEDED(compositor_hr))
            {
                compositor_hr = interop->CreateGraphicsDevice(device->d2d_device,
                                                              &device->composition_graphics_device);
                reach_d2d_log_hresult(L"ICompositorInterop::CreateGraphicsDevice", compositor_hr);
            }
        }
        if (FAILED(compositor_hr))
        {
            reach_diagnostics_log_write(
                "error",
                "Windows.UI.Composition is unavailable; Reach does not support this setup");
            device->composition_graphics_device.Reset();
            device->compositor.Reset();
            hr = compositor_hr;
        }
    }
    if (SUCCEEDED(hr))
    {
        hr = DCompositionCreateDevice3(device->d2d_device, IID_PPV_ARGS(&device->dcomp_device));
        reach_d2d_log_hresult(L"DCompositionCreateDevice3", hr);
    }

    if (FAILED(hr))
    {
        reach_windows_destroy_render_device(device);
        return REACH_ERROR;
    }

    *out_device = device;
    return REACH_OK;
}

void reach_windows_destroy_render_device(reach_render_device *device)
{
    if (device == nullptr)
    {
        return;
    }

    reach_d2d_device_release_device_resources(device);
    reach_d2d_device_release_fonts(device);
    device->dcomp_device.Reset();
    device->composition_graphics_device.Reset();
    device->compositor.Reset();
    reach_winrt_shutdown_dispatcher_queue(device);
    reach_d2d_device_unregister_removed_event(device);
    reach_d2d_device_unregister_adapters_event(device);
    if (device->d2d_device != nullptr)
    {
        device->d2d_device->Release();
    }
    if (device->dxgi_device != nullptr)
    {
        device->dxgi_device->Release();
    }
    if (device->d3d_device != nullptr)
    {
        device->d3d_device->Release();
    }
    if (device->wic_factory != nullptr)
    {
        device->wic_factory->Release();
    }
    if (device->text_factory != nullptr)
    {
        device->text_factory->Release();
    }
    if (device->factory != nullptr)
    {
        device->factory->Release();
    }
    if (device->removed_event != nullptr)
    {
        reach_windows_render_device_set_hint_wake(nullptr);
        CloseHandle(device->removed_event);
    }
    if (device->ro_initialized)
    {
        RoUninitialize();
    }

    delete device;
}

void reach_d2d_device_surface_activated(reach_render_backend *backend)
{
    if (backend == nullptr || backend->device == nullptr)
    {
        return;
    }

    reach_d2d_surface_count_activate(&backend->surface_active, &backend->device->active_surfaces);
}

void reach_d2d_device_surface_deactivated(reach_render_backend *backend)
{
    if (backend == nullptr || backend->device == nullptr)
    {
        return;
    }

    reach_d2d_surface_count_deactivate(&backend->surface_active, &backend->device->active_surfaces);
}

void reach_d2d_device_release_device_resources(reach_render_device *device)
{
    if (device == nullptr)
    {
        return;
    }

    for (reach_d2d_icon_cache_entry &entry : device->icon_cache)
    {
        if (entry.bitmap != nullptr)
        {
            entry.bitmap->Release();
        }
    }
    device->icon_cache.clear();
    reach_d2d_release_shadow_icon_cache(device);
    device->cover_cache.clear();

    for (reach_d2d_shadow_cache_entry &entry : device->shadow_cache)
    {
        if (entry.bitmap != nullptr)
        {
            entry.bitmap->Release();
        }
    }
    device->shadow_cache.clear();

    ComPtr<ID2D1DeviceContext> &shadow_bake = device->shadow_bake_context;
    ComPtr<ID2D1DeviceContext> &shadow_fallback = device->shadow_fallback_context;
    ComPtr<ID2D1DeviceContext> &cover_bake = device->cover_bake_context;
    for (ID2D1DeviceContext *context : {shadow_bake.Get(), shadow_fallback.Get(), cover_bake.Get()})
    {
        if (context != nullptr)
        {
            context->SetTarget(nullptr);
        }
    }
    shadow_bake.Reset();
    shadow_fallback.Reset();
    cover_bake.Reset();
    device->shadow_fallback_parent_device = nullptr;
}

extern "C" void reach_windows_render_device_trim(reach_render_device *device)
{
    if (device == nullptr || device->lost)
    {
        return;
    }

    if (device->d3d_device != nullptr)
    {
        ComPtr<ID3D11DeviceContext> immediate;
        device->d3d_device->GetImmediateContext(&immediate);
        if (immediate != nullptr)
        {
            immediate->Flush();
        }
    }
    ComPtr<IDXGIDevice3> dxgi_device;
    if (device->dxgi_device != nullptr &&
        SUCCEEDED(device->dxgi_device->QueryInterface(IID_PPV_ARGS(&dxgi_device))))
    {
        dxgi_device->Trim();
    }
}

void reach_d2d_device_trim_if_idle(reach_render_device *device)
{
    if (device == nullptr || device->active_surfaces != 0)
    {
        return;
    }

    if (device->d2d_device != nullptr)
    {
        (void)device->d2d_device->ClearResources(0);
    }
    if (device->d3d_device != nullptr)
    {
        ComPtr<ID3D11DeviceContext> immediate;
        device->d3d_device->GetImmediateContext(&immediate);
        if (immediate != nullptr)
        {
            immediate->ClearState();
        }
    }
    reach_windows_render_device_trim(device);
}

extern "C" void *reach_windows_render_device_d3d_device(reach_render_device *device)
{
    return device != nullptr ? device->d3d_device : nullptr;
}

extern "C" void *reach_windows_render_device_dxgi_device(reach_render_device *device)
{
    return device != nullptr ? device->dxgi_device : nullptr;
}

extern "C" reach_result reach_windows_render_device_check_hresult(reach_render_device *device,
                                                                  int32_t hr,
                                                                  const wchar_t *operation)
{
    return reach_d2d_device_check(device, static_cast<HRESULT>(hr), operation);
}

extern "C" void reach_windows_render_device_query_stats(const reach_render_device *device,
                                                        reach_render_device_stats *out_stats)
{
    if (out_stats == nullptr)
    {
        return;
    }
    *out_stats = {};
    if (device == nullptr)
    {
        return;
    }
    out_stats->active_surfaces = static_cast<uint64_t>(device->active_surfaces);
    out_stats->icon_cache_count = static_cast<uint64_t>(device->icon_cache.size());
    out_stats->shadow_cache_count = static_cast<uint64_t>(device->shadow_cache.size());
    out_stats->cover_cache_count = static_cast<uint64_t>(device->cover_cache.size());

    if (device->dxgi_device != nullptr)
    {
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIAdapter3> adapter3;
        if (SUCCEEDED(device->dxgi_device->GetAdapter(&adapter)) && adapter != nullptr &&
            SUCCEEDED(adapter.As(&adapter3)) && adapter3 != nullptr)
        {
            DXGI_QUERY_VIDEO_MEMORY_INFO local_info = {};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                                                         &local_info)))
            {
                out_stats->gpu_local_bytes = local_info.CurrentUsage;
            }
            DXGI_QUERY_VIDEO_MEMORY_INFO shared_info = {};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,
                                                         &shared_info)))
            {
                out_stats->gpu_shared_bytes = shared_info.CurrentUsage;
            }
        }
    }
}
