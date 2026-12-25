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

static reach_wuc_source reach_wuc_glass_luma_matrix(winrt::hstring name, reach_wuc_source input,
                                                    float scale, float alpha_weight,
                                                    float alpha_scale)
{
    using winrt::Windows::Foundation::PropertyValue;
    const float r = scale * REACH_WUC_LUMA_R;
    const float g = scale * REACH_WUC_LUMA_G;
    const float b = scale * REACH_WUC_LUMA_B;
    float matrix[20] = {
        r,           r, r, 0, g, g, g, 0, b, b, b, 0, alpha_weight, alpha_weight, alpha_weight,
        alpha_scale, 0, 0, 0, 0,
    };
    return winrt::make<reach_wuc_effect>(
        CLSID_D2D1ColorMatrix, std::move(name),
        std::vector<reach_wuc_value>{
            PropertyValue::CreateSingleArray(matrix),
            PropertyValue::CreateUInt32(D2D1_COLORMATRIX_ALPHA_MODE_STRAIGHT),
            PropertyValue::CreateBoolean(true)},
        std::vector<reach_wuc_source>{std::move(input)});
}

static reach_wuc_source reach_wuc_glass_backdrop(winrt::hstring name, reach_glass glass)
{
    using winrt::Windows::Foundation::PropertyValue;
    float luma_scale = 1.0f;
    float chroma_scale = 1.0f;
    float offset = 0.0f;
    if (glass.ceiling < 1.0f)
    {
        luma_scale = 0.22f;
        chroma_scale = 1.20f;
    }
    else if (glass.floor > 0.0f)
    {
        luma_scale = 0.25f;
        chroma_scale = 1.00f;
        offset = 1.0f - luma_scale;
    }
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
    return winrt::make<reach_wuc_effect>(
        CLSID_D2D1ColorMatrix, std::move(name),
        std::vector<reach_wuc_value>{
            PropertyValue::CreateSingleArray(matrix),
            PropertyValue::CreateUInt32(D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED),
            PropertyValue::CreateBoolean(true)},
        std::vector<reach_wuc_source>{composition::CompositionEffectSourceParameter(L"Backdrop")});
}

static reach_wuc_source reach_wuc_glass_composite(winrt::hstring name, winrt::hstring backdrop_name,
                                                  reach_glass glass)
{
    using winrt::Windows::Foundation::PropertyValue;
    return winrt::make<reach_wuc_effect>(
        CLSID_D2D1Composite, std::move(name),
        std::vector<reach_wuc_value>{PropertyValue::CreateUInt32(D2D1_COMPOSITE_MODE_SOURCE_ATOP)},
        std::vector<reach_wuc_source>{composition::CompositionEffectSourceParameter(L"Paint"),
                                      reach_wuc_glass_backdrop(std::move(backdrop_name), glass)});
}

static reach_wuc_source reach_wuc_glass_sum(winrt::hstring name, reach_wuc_source first,
                                            reach_wuc_source second, float second_weight)
{
    using winrt::Windows::Foundation::PropertyValue;
    float coefficients[4] = {0, 1, second_weight, 0};
    return winrt::make<reach_wuc_effect>(
        CLSID_D2D1ArithmeticComposite, std::move(name),
        std::vector<reach_wuc_value>{PropertyValue::CreateSingleArray(coefficients),
                                     PropertyValue::CreateBoolean(true)},
        std::vector<reach_wuc_source>{std::move(first), std::move(second)});
}

static reach_wuc_source reach_wuc_glass_bound(winrt::hstring prefix, float level, bool ceiling)
{
    auto luma = reach_wuc_glass_luma_matrix(prefix + L"PaintLuma",
                                            composition::CompositionEffectSourceParameter(L"Paint"),
                                            1.0f, 0.0f, 1.0f);
    auto offset = reach_wuc_glass_luma_matrix(
        prefix + L"Offset", composition::CompositionEffectSourceParameter(L"Paint"),
        ceiling ? -1.0f : 1.0f, ceiling ? level : -level, 0.0f);
    return reach_wuc_glass_sum(prefix + L"Bound", std::move(luma), std::move(offset),
                               ceiling ? 1.0f : -1.0f);
}

static reach_wuc_source reach_wuc_glass_ceiling(reach_glass glass)
{
    auto base = reach_wuc_glass_composite(L"GlassCeilingBase", L"GlassCeilingBackdropA", glass);
    auto luma = reach_wuc_glass_luma_matrix(
        L"GlassCeilingLuma",
        reach_wuc_glass_composite(L"GlassCeilingLumaBase", L"GlassCeilingBackdropB", glass), 1.0f,
        0.0f, 1.0f);
    auto bound = reach_wuc_glass_bound(L"GlassCeiling", glass.ceiling, true);
    auto excess = reach_wuc_glass_sum(L"GlassCeilingExcess", std::move(luma), std::move(bound), -1);
    return reach_wuc_glass_sum(L"GlassCeiling", std::move(base), std::move(excess), -1);
}

static reach_wuc_source reach_wuc_glass_floor_lift(winrt::hstring prefix, reach_glass glass)
{
    auto base = reach_wuc_glass_composite(prefix + L"Base", prefix + L"BackdropA", glass);
    auto luma = reach_wuc_glass_luma_matrix(
        prefix + L"Luma",
        reach_wuc_glass_composite(prefix + L"LumaBase", prefix + L"BackdropB", glass), 1.0f, 0.0f,
        1.0f);
    auto bound = reach_wuc_glass_bound(prefix, glass.floor, false);
    auto deficit =
        reach_wuc_glass_sum(prefix + L"Deficit", std::move(bound), std::move(luma), -1.0f);
    return reach_wuc_glass_sum(prefix + L"Lift", std::move(base), std::move(deficit), 1.0f);
}

static reach_wuc_source reach_wuc_glass_floor(reach_glass glass)
{
    auto lifted_a = reach_wuc_glass_floor_lift(L"GlassFloorA", glass);
    auto lifted_b = reach_wuc_glass_floor_lift(L"GlassFloorB", glass);
    auto alpha = reach_wuc_glass_luma_matrix(
        L"GlassFloorAlpha", composition::CompositionEffectSourceParameter(L"Paint"), 0.0f, 1.0f,
        1.0f);
    auto over = reach_wuc_glass_sum(L"GlassFloorOver", std::move(lifted_b), std::move(alpha), -1);
    return reach_wuc_glass_sum(L"GlassFloor", std::move(lifted_a), std::move(over), -1);
}

static composition::CompositionEffectFactory
reach_wuc_create_glass_factory(const composition::Compositor &compositor, reach_glass glass)
{
    reach_wuc_source result =
        glass.ceiling < 1.0f
            ? reach_wuc_glass_ceiling(glass)
            : (glass.floor > 0.0f ? reach_wuc_glass_floor(glass)
                                  : reach_wuc_glass_composite(L"Glass", L"GlassBackdrop", glass));
    return compositor.CreateEffectFactory(
        result.as<winrt::Windows::Graphics::Effects::IGraphicsEffect>());
}

HRESULT reach_wuc_sync_glass(reach_render_backend *backend, reach_d2d_retained_layer &layer,
                             reach_glass glass, bool surface_recreated)
{
    if (surface_recreated)
        layer.glass = {};
    if (reach_glass_equal(layer.glass, glass))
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
    }
    if (glass.intensity == 0)
        return S_OK;

    try
    {
        if (!reach_glass_equal(backend->glass_factory_glass, glass))
        {
            backend->glass_factory_glass = glass;
            backend->glass_factory.Reset();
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
            auto factory = reach_wuc_create_glass_factory(compositor, glass);
            winrt::check_hresult(factory.ExtendedError());
            backend->glass_factory =
                static_cast<ABI::Windows::UI::Composition::ICompositionEffectFactory *>(
                    winrt::get_abi(factory));
        }
        if (backend->glass_factory != nullptr)
        {
            composition::CompositionEffectFactory factory{nullptr};
            composition::CompositionBrush backdrop{nullptr}, surface{nullptr};
            winrt::copy_from_abi(factory, backend->glass_factory.Get());
            winrt::copy_from_abi(backdrop, backend->host_backdrop_brush.Get());
            winrt::copy_from_abi(surface, paint.Get());
            auto effect = factory.CreateBrush();
            effect.SetSourceParameter(L"Backdrop", backdrop);
            effect.SetSourceParameter(L"Paint", surface);
            composition::SpriteVisual visual{nullptr};
            winrt::copy_from_abi(visual, layer.visual.Get());
            visual.Brush(effect);
            layer.glass = glass;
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
