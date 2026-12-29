#include "render_d2d_internal.h"
#include "render_d2d_wuc_effect.h"

#include <d2d1effects.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>

namespace composition = winrt::Windows::UI::Composition;

using reach_wuc_source = winrt::Windows::Graphics::Effects::IGraphicsEffectSource;
using reach_wuc_value = winrt::Windows::Foundation::IInspectable;

static constexpr float REACH_WUC_LUMA_R = 0.2126f;
static constexpr float REACH_WUC_LUMA_G = 0.7152f;
static constexpr float REACH_WUC_LUMA_B = 0.0722f;

static reach_wuc_source reach_wuc_glass_backdrop(winrt::hstring name, reach_glass glass)
{
    using winrt::Windows::Foundation::PropertyValue;
    const float luma_scale = 1.00f;
    const float chroma_scale = glass.preset == REACH_GLASS_PRESET_LIQUID ? 1.65f : 1.70f;
    const float offset = 0.00f;
    const float delta = luma_scale - chroma_scale;
    const float r = delta * REACH_WUC_LUMA_R;
    const float g = delta * REACH_WUC_LUMA_G;
    const float b = delta * REACH_WUC_LUMA_B;
    float matrix[20] = {
        r + chroma_scale,
        r,
        r,
        0,
        g,
        g + chroma_scale,
        g,
        0,
        b,
        b,
        b + chroma_scale,
        0,
        offset,
        offset,
        offset,
        reach_glass_backdrop_weight(glass),
        0,
        0,
        0,
        0,
    };
    auto blurred_backdrop = winrt::make<reach_wuc_effect>(
        CLSID_D2D1GaussianBlur, name + L"Blur",
        std::vector<reach_wuc_value>{
            PropertyValue::CreateSingle(1.5f),
            PropertyValue::CreateUInt32(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED),
            PropertyValue::CreateUInt32(D2D1_BORDER_MODE_SOFT)},
        std::vector<reach_wuc_source>{composition::CompositionEffectSourceParameter(L"Backdrop")});
    return winrt::make<reach_wuc_effect>(
        CLSID_D2D1ColorMatrix, std::move(name),
        std::vector<reach_wuc_value>{
            PropertyValue::CreateSingleArray(matrix),
            PropertyValue::CreateUInt32(D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED),
            PropertyValue::CreateBoolean(true)},
        std::vector<reach_wuc_source>{std::move(blurred_backdrop)});
}

static composition::CompositionEffectFactory
reach_wuc_create_glass_factory(const composition::Compositor &compositor, reach_glass glass,
                               bool has_rim)
{
    using winrt::Windows::Foundation::PropertyValue;
    auto glass_body = winrt::make<reach_wuc_effect>(
        CLSID_D2D1Composite, L"GlassBody",
        std::vector<reach_wuc_value>{PropertyValue::CreateUInt32(D2D1_COMPOSITE_MODE_SOURCE_ATOP)},
        std::vector<reach_wuc_source>{composition::CompositionEffectSourceParameter(L"Paint"),
                                      reach_wuc_glass_backdrop(L"GlassBackdrop", glass)});
    reach_wuc_source final_node =
        has_rim
            ? winrt::make<reach_wuc_effect>(
                  CLSID_D2D1Composite, L"GlassWithRim",
                  std::vector<reach_wuc_value>{
                      PropertyValue::CreateUInt32(D2D1_COMPOSITE_MODE_SOURCE_ATOP)},
                  std::vector<reach_wuc_source>{
                      std::move(glass_body), composition::CompositionEffectSourceParameter(L"Rim")})
            : reach_wuc_source(std::move(glass_body));
    return compositor.CreateEffectFactory(
        final_node.as<winrt::Windows::Graphics::Effects::IGraphicsEffect>());
}

HRESULT reach_wuc_sync_glass(reach_render_backend *backend, reach_d2d_retained_layer &layer,
                             reach_glass glass, bool has_rim, bool surface_recreated)
{
    if (surface_recreated)
    {
        layer.glass = {};
        layer.has_rim = false;
    }
    if (reach_glass_equal(layer.glass, glass) && layer.has_rim == has_rim)
        return S_OK;

    ComPtr<ABI::Windows::UI::Composition::ICompositionBrush> paint;
    HRESULT hr = layer.nine_grid_brush != nullptr ? layer.nine_grid_brush.As(&paint)
                                                  : layer.surface_brush.As(&paint);
    if (FAILED(hr))
        return hr;
    if (layer.glass.intensity != 0)
    {
        hr = layer.visual->put_Brush(paint.Get());
        if (FAILED(hr))
            return hr;
        layer.glass = {};
        layer.has_rim = false;
    }
    if (glass.intensity == 0)
        return S_OK;

    try
    {
        composition::Compositor compositor{nullptr};
        winrt::copy_from_abi(compositor, backend->compositor.Get());
        if (backend->host_backdrop_brush == nullptr)
        {
            BOOL use_host_backdrop = TRUE;
            HRESULT backdrop_result =
                DwmSetWindowAttribute(backend->hwnd, DWMWA_USE_HOSTBACKDROPBRUSH,
                                      &use_host_backdrop, sizeof(use_host_backdrop));
            reach_d2d_log_hresult(L"DWMWA_USE_HOSTBACKDROPBRUSH", backdrop_result);
            if (FAILED(backdrop_result))
                return S_OK;

            auto backdrop =
                compositor.CreateHostBackdropBrush().as<composition::ICompositionBrush>();
            backend->host_backdrop_brush =
                static_cast<ABI::Windows::UI::Composition::ICompositionBrush *>(
                    winrt::get_abi(backdrop));
        }

        ComPtr<ABI::Windows::UI::Composition::ICompositionEffectFactory> cached_factory;
        for (const auto &entry : backend->glass_factories)
        {
            if (reach_glass_equal(entry.glass, glass) && entry.has_rim == has_rim)
            {
                cached_factory = entry.factory;
                break;
            }
        }
        if (cached_factory == nullptr)
        {
            auto factory = reach_wuc_create_glass_factory(compositor, glass, has_rim);
            winrt::check_hresult(factory.ExtendedError());
            cached_factory =
                static_cast<ABI::Windows::UI::Composition::ICompositionEffectFactory *>(
                    winrt::get_abi(factory));
            if (backend->glass_factories.size() >= 16)
                backend->glass_factories.erase(backend->glass_factories.begin());
            backend->glass_factories.push_back({glass, has_rim, cached_factory});
        }

        if (cached_factory != nullptr)
        {
            composition::CompositionEffectFactory factory{nullptr};
            composition::CompositionBrush backdrop{nullptr}, surface{nullptr};
            winrt::copy_from_abi(factory, cached_factory.Get());
            winrt::copy_from_abi(backdrop, backend->host_backdrop_brush.Get());
            winrt::copy_from_abi(surface, paint.Get());
            auto effect = factory.CreateBrush();
            effect.SetSourceParameter(L"Backdrop", backdrop);
            effect.SetSourceParameter(L"Paint", surface);
            if (has_rim)
            {
                ComPtr<ABI::Windows::UI::Composition::ICompositionBrush> rim_abi;
                HRESULT rim_hr = layer.rim_nine_grid_brush != nullptr
                                     ? layer.rim_nine_grid_brush.As(&rim_abi)
                                     : layer.rim_surface_brush.As(&rim_abi);
                winrt::check_hresult(rim_hr);
                composition::CompositionBrush rim{nullptr};
                winrt::copy_from_abi(rim, rim_abi.Get());
                effect.SetSourceParameter(L"Rim", rim);
            }
            composition::SpriteVisual visual{nullptr};
            winrt::copy_from_abi(visual, layer.visual.Get());
            visual.Brush(effect);
            layer.glass = glass;
            layer.has_rim = has_rim;
        }
    }
    catch (...)
    {
        reach_d2d_log_hresult(L"glass brush", winrt::to_hresult());
    }
    return S_OK;
}

HRESULT reach_winrt_activate_compositor(reach_render_device *device)
{
    try
    {
        if (!winrt::Windows::System::DispatcherQueue::GetForCurrentThread())
        {
            DispatcherQueueOptions options = {sizeof(options), DQTYPE_THREAD_CURRENT,
                                              DQTAT_COM_STA};
            ComPtr<ABI::Windows::System::IDispatcherQueueController> controller;
            HRESULT hr = CreateDispatcherQueueController(options, &controller);
            reach_d2d_log_hresult(L"CreateDispatcherQueueController", hr);
            winrt::check_hresult(hr);
            device->dispatcher_queue_controller = controller.Get();
        }

        composition::Compositor compositor;
        device->compositor =
            static_cast<ABI::Windows::UI::Composition::ICompositor *>(winrt::get_abi(compositor));
        return S_OK;
    }
    catch (...)
    {
        return winrt::to_hresult();
    }
}

void reach_winrt_shutdown_dispatcher_queue(reach_render_device *device)
{
    if (device->dispatcher_queue_controller == nullptr)
        return;

    try
    {
        winrt::Windows::System::DispatcherQueueController controller{nullptr};
        winrt::copy_from_abi(controller, device->dispatcher_queue_controller.Get());
        auto action = controller.ShutdownQueueAsync();
        const DWORD thread_id = GetCurrentThreadId();
        action.Completed([thread_id](const auto &, auto)
                         { (void)PostThreadMessageW(thread_id, WM_NULL, 0, 0); });

        MSG message = {};
        bool repost_quit = false;
        int quit_code = 0;
        while (action.Status() == winrt::Windows::Foundation::AsyncStatus::Started)
        {
            BOOL received = GetMessageW(&message, nullptr, 0, 0);
            if (received == -1)
                break;
            if (received == 0)
            {
                repost_quit = true;
                quit_code = static_cast<int>(message.wParam);
                continue;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (repost_quit)
            PostQuitMessage(quit_code);
    }
    catch (...)
    {
        reach_d2d_log_hresult(L"ShutdownQueueAsync", winrt::to_hresult());
    }
    device->dispatcher_queue_controller.Reset();
}

HRESULT reach_visual_set_size(IInspectable *inspectable, float width, float height)
{
    if (inspectable == nullptr)
    {
        return E_INVALIDARG;
    }

    ComPtr<ABI::Windows::UI::Composition::IVisual> visual;
    HRESULT hr = inspectable->QueryInterface(IID_PPV_ARGS(&visual));

    if (SUCCEEDED(hr))
    {
        ABI::Windows::Foundation::Numerics::Vector2 size = {};
        size.X = width;
        size.Y = height;
        hr = visual->put_Size(size);
    }

    return hr;
}

reach_result reach_wuc_create_target(reach_render_backend *backend)
{
    if (backend == nullptr || backend->hwnd == nullptr || backend->device->factory == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    RECT client = {};
    GetClientRect(backend->hwnd, &client);

    UINT width = static_cast<UINT>(client.right - client.left);
    UINT height = static_cast<UINT>(client.bottom - client.top);

    if (width == 0)
    {
        width = 1;
    }
    if (height == 0)
    {
        height = 1;
    }

    HRESULT hr = backend->device->d2d_device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,
                                                                  &backend->d2d_context);
    reach_d2d_log_hresult(L"ID2D1Device::CreateDeviceContext", hr);
    if (SUCCEEDED(hr))
    {
        hr = reach_dcomp_create_swap_chain(backend, width, height) == REACH_OK ? S_OK : E_FAIL;
        reach_d2d_log_hresult(L"CreateSwapChainForComposition", hr);
    }
    if (SUCCEEDED(hr))
    {
        hr = backend->device->compositor != nullptr &&
                     backend->device->composition_graphics_device != nullptr
                 ? S_OK
                 : E_FAIL;
    }
    if (SUCCEEDED(hr))
    {
        backend->compositor = backend->device->compositor;
        backend->composition_graphics_device = backend->device->composition_graphics_device;
    }

    ComPtr<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop> desktop_interop;
    if (SUCCEEDED(hr))
    {
        hr = backend->compositor.As(&desktop_interop);
        reach_d2d_log_hresult(L"ICompositorDesktopInterop", hr);
    }

    ComPtr<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget> desktop_target;
    if (SUCCEEDED(hr))
    {
        hr = desktop_interop->CreateDesktopWindowTarget(backend->hwnd, TRUE, &desktop_target);
        reach_d2d_log_hresult(L"CreateDesktopWindowTarget", hr);
    }

    if (SUCCEEDED(hr))
    {
        hr = desktop_target.As(&backend->composition_target);
        reach_d2d_log_hresult(L"ICompositionTarget", hr);
    }
    if (SUCCEEDED(hr))
    {
        hr = backend->compositor->CreateContainerVisual(&backend->root_visual);
        reach_d2d_log_hresult(L"CreateContainerVisual", hr);
    }

    ComPtr<ABI::Windows::UI::Composition::ICompositorInterop> compositor_interop;
    if (SUCCEEDED(hr))
    {
        hr = backend->compositor.As(&compositor_interop);
    }
    if (SUCCEEDED(hr))
    {
        hr = compositor_interop->CreateCompositionSurfaceForSwapChain(
            backend->swap_chain, &backend->composition_surface);
        reach_d2d_log_hresult(L"CreateCompositionSurfaceForSwapChain", hr);
    }

    ComPtr<ABI::Windows::UI::Composition::ICompositionSurfaceBrush> surface_brush;
    if (SUCCEEDED(hr))
    {
        hr = backend->compositor->CreateSurfaceBrushWithSurface(backend->composition_surface.Get(),
                                                                &surface_brush);
    }

    if (SUCCEEDED(hr))
    {
        hr = backend->compositor->CreateSpriteVisual(&backend->swap_chain_visual);
    }

    ComPtr<ABI::Windows::UI::Composition::ICompositionBrush> surface_base_brush;
    if (SUCCEEDED(hr))
    {
        hr = surface_brush.As(&surface_base_brush);
    }
    if (SUCCEEDED(hr))
    {
        hr = backend->swap_chain_visual->put_Brush(surface_base_brush.Get());
    }

    ComPtr<ABI::Windows::UI::Composition::IVisualCollection> children;
    if (SUCCEEDED(hr))
    {
        hr = backend->root_visual->get_Children(&children);
    }

    ComPtr<ABI::Windows::UI::Composition::IVisual> swap_chain_base_visual;
    if (SUCCEEDED(hr))
    {
        hr = backend->swap_chain_visual.As(&swap_chain_base_visual);
    }
    if (SUCCEEDED(hr))
    {
        hr = children->InsertAtTop(swap_chain_base_visual.Get());
    }

    ComPtr<ABI::Windows::UI::Composition::IVisual> root_base_visual;
    if (SUCCEEDED(hr))
    {
        hr = backend->root_visual.As(&root_base_visual);
    }
    if (SUCCEEDED(hr))
    {
        hr = backend->composition_target->put_Root(root_base_visual.Get());
    }

    if (SUCCEEDED(hr))
    {
        hr = reach_visual_set_size(root_base_visual.Get(), static_cast<float>(width),
                                   static_cast<float>(height));
    }
    if (SUCCEEDED(hr))
    {
        hr = reach_visual_set_size(swap_chain_base_visual.Get(), static_cast<float>(width),
                                   static_cast<float>(height));
    }
    if (SUCCEEDED(hr))
    {
        hr = reach_dcomp_create_target_bitmap(backend) == REACH_OK ? S_OK : E_FAIL;
    }
    if (SUCCEEDED(hr))
    {
        backend->target_width = width;
        backend->target_height = height;
    }

    return reach_d2d_device_check(backend->device, hr, L"wuc create target");
}
