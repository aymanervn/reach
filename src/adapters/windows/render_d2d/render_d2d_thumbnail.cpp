#include "render_d2d_internal.h"
#include "../window_management/window_restored_bounds_internal.h"
#include "reach/support/workload.h"

#include <algorithm>
#include <math.h>

// WORKAROUND: undocumented dwmapi ordinal 147 gives a live thumbnail as a DirectComposition visual;
// its properties are fixed at creation, so a size or crop change recreates it (build 26100,
// 2026-11-23).
typedef HRESULT(WINAPI *reach_d2d_shared_thumbnail_fn)(HWND destination, HWND source, DWORD flags,
                                                       DWM_THUMBNAIL_PROPERTIES *properties,
                                                       void *dcomp_device, void **out_visual,
                                                       PHTHUMBNAIL out_handle);

static const DWORD REACH_D2D_THUMBNAIL_FREEZE = 0x100000;

static reach_d2d_shared_thumbnail_fn reach_d2d_shared_thumbnail(void)
{
    static reach_d2d_shared_thumbnail_fn function = []
    {
        HMODULE module = GetModuleHandleW(L"dwmapi.dll");
        if (module == nullptr)
            module = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return module != nullptr ? reinterpret_cast<reach_d2d_shared_thumbnail_fn>(
                                       GetProcAddress(module, MAKEINTRESOURCEA(147)))
                                 : nullptr;
    }();
    return function;
}

reach_d2d_window_thumbnail::~reach_d2d_window_thumbnail()
{
    if (parent != nullptr && visual != nullptr)
    {
        reach_workload_add(REACH_WORKLOAD_VISUAL_TREE_MUTATIONS, 1);
        (void)parent->RemoveVisual(visual.Get());
    }
    visual.Reset();
    if (handle != nullptr)
    {
        reach_workload_add(REACH_WORKLOAD_THUMBNAIL_RELEASES, 1);
        (void)DwmUnregisterThumbnail(handle);
    }
}

int32_t reach_d2d_window_thumbnails_supported(const reach_render_backend *backend)
{
    return backend != nullptr && backend->compositor == nullptr &&
           backend->dcomp_device != nullptr && reach_d2d_shared_thumbnail() != nullptr;
}

static bool reach_d2d_query_thumbnail_source_size(HWND destination, HWND source,
                                                  HTHUMBNAIL existing, SIZE *out_size)
{
    if (out_size == nullptr || source == nullptr)
        return false;
    *out_size = {};
    if (existing != nullptr && SUCCEEDED(DwmQueryThumbnailSourceSize(existing, out_size)) &&
        out_size->cx > 0 && out_size->cy > 0)
    {
        return true;
    }
    if (destination == nullptr)
        return false;
    HTHUMBNAIL probe = nullptr;
    if (FAILED(DwmRegisterThumbnail(destination, source, &probe)))
        return false;
    HRESULT hr = DwmQueryThumbnailSourceSize(probe, out_size);
    (void)DwmUnregisterThumbnail(probe);
    return SUCCEEDED(hr) && out_size->cx > 0 && out_size->cy > 0;
}

static bool reach_d2d_minimized_source_is_iconic(HWND source, SIZE source_size)
{
    RECT minimized = {};
    if (!GetWindowRect(source, &minimized))
        return false;
    LONG minimized_w = minimized.right - minimized.left;
    LONG minimized_h = minimized.bottom - minimized.top;
    return minimized_w > 0 && minimized_h > 0 && source_size.cx <= minimized_w &&
           source_size.cy <= minimized_h;
}

static bool reach_d2d_minimized_thumbnail_crop(HWND source, SIZE source_size, RECT *out_crop)
{
    reach_rect_f32 restored_window = {};
    reach_rect_f32 restored_frame = {};
    if (!reach_windows_restored_bounds((uintptr_t)source, &restored_window, &restored_frame))
        return false;

    LONG expected_w = (LONG)lroundf(restored_window.width);
    LONG expected_h = (LONG)lroundf(restored_window.height);
    LONG inset_left = (LONG)lroundf(restored_frame.x - restored_window.x);
    LONG inset_top = (LONG)lroundf(restored_frame.y - restored_window.y);
    LONG inset_right = (LONG)lroundf((restored_window.x + restored_window.width) -
                                     (restored_frame.x + restored_frame.width));
    LONG inset_bottom = (LONG)lroundf((restored_window.y + restored_window.height) -
                                      (restored_frame.y + restored_frame.height));

    if (source_size.cx != expected_w || source_size.cy != expected_h)
    {
        if (inset_top > 0 && source_size.cx != expected_w && source_size.cy != expected_h)
            inset_top = 0;
    }

    RECT crop = {inset_left, inset_top, source_size.cx - inset_right,
                 source_size.cy - inset_bottom};
    if (crop.left < 0 || crop.top < 0 || crop.right <= crop.left || crop.bottom <= crop.top ||
        crop.right > source_size.cx || crop.bottom > source_size.cy)
    {
        return false;
    }
    *out_crop = crop;
    return true;
}

static bool reach_d2d_thumbnail_source(HWND source, const reach_render_command &command,
                                       RECT *out_crop)
{
    RECT window = {};
    RECT visible = {};
    bool explicit_source = false;
    if (!GetWindowRect(source, &window))
        return false;
    if (command.source_screen.width > 0.0f && command.source_screen.height > 0.0f)
    {
        explicit_source = true;
        visible.left = (LONG)lroundf(command.source_screen.x);
        visible.top = (LONG)lroundf(command.source_screen.y);
        visible.right = (LONG)lroundf(command.source_screen.x + command.source_screen.width);
        visible.bottom = (LONG)lroundf(command.source_screen.y + command.source_screen.height);
    }
    else if (FAILED(DwmGetWindowAttribute(source, DWMWA_EXTENDED_FRAME_BOUNDS, &visible,
                                          sizeof(visible))))
        return false;
    LONG width = window.right - window.left;
    LONG height = window.bottom - window.top;
    RECT crop = {visible.left - window.left, visible.top - window.top, visible.right - window.left,
                 visible.bottom - window.top};
    if (explicit_source)
    {
        crop.left = std::clamp(crop.left, 0L, width);
        crop.top = std::clamp(crop.top, 0L, height);
        crop.right = std::clamp(crop.right, 0L, width);
        crop.bottom = std::clamp(crop.bottom, 0L, height);
        if (crop.right <= crop.left || crop.bottom <= crop.top)
            return false;
        *out_crop = crop;
        return true;
    }
    if (crop.left < 0 || crop.top < 0 || crop.right <= crop.left || crop.bottom <= crop.top ||
        crop.right > width || crop.bottom > height)
        return false;
    *out_crop = crop;
    return true;
}

HRESULT reach_d2d_sync_window_thumbnail(reach_render_backend *backend,
                                        reach_d2d_retained_layer &layer,
                                        const reach_render_command &command)
{
    reach_d2d_shared_thumbnail_fn create = reach_d2d_shared_thumbnail();
    HWND source = reinterpret_cast<HWND>((uintptr_t)command.window_id);
    if (!reach_d2d_window_thumbnails_supported(backend) || layer.dcomp_visual == nullptr)
        return S_OK;
    HRESULT hr = layer.dcomp_visual->SetContent(nullptr);
    if (FAILED(hr))
        return hr;
    if (!IsWindow(source))
    {
        layer.thumbnail.reset();
        return S_OK;
    }
    UINT width = (UINT)std::max(1.0f, ceilf(command.rect.width));
    UINT height = (UINT)std::max(1.0f, ceilf(command.rect.height));
    auto *current = layer.thumbnail.get();
    HTHUMBNAIL existing =
        current != nullptr && current->window == command.window_id ? current->handle : nullptr;
    RECT crop = {};
    bool has_crop = false;
    if (IsIconic(source))
    {
        SIZE source_size = {};
        if (!reach_d2d_query_thumbnail_source_size(backend->hwnd, source, existing, &source_size) ||
            reach_d2d_minimized_source_is_iconic(source, source_size))
        {
            layer.thumbnail.reset();
            return S_FALSE;
        }
        has_crop =
            !command.source_whole && reach_d2d_minimized_thumbnail_crop(source, source_size, &crop);
    }
    else
    {
        has_crop = !command.source_whole && reach_d2d_thumbnail_source(source, command, &crop);
    }
    bool reusable =
        current != nullptr && current->window == command.window_id && current->width == width &&
        current->height == height && current->frozen == (command.source_frozen != 0) &&
        current->has_source == has_crop && (!has_crop || EqualRect(&current->source, &crop));
    if (!reusable)
    {
        layer.thumbnail.reset();
        DWM_THUMBNAIL_PROPERTIES properties = {};
        properties.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY |
                             DWM_TNP_SOURCECLIENTAREAONLY;
        properties.rcDestination = {0, 0, (LONG)width, (LONG)height};
        properties.fVisible = TRUE;
        properties.opacity = 255;
        properties.fSourceClientAreaOnly = FALSE;
        if (has_crop)
        {
            properties.dwFlags |= DWM_TNP_RECTSOURCE;
            properties.rcSource = crop;
        }
        if (command.source_frozen)
        {
            properties.dwFlags |= REACH_D2D_THUMBNAIL_FREEZE;
        }
        auto thumbnail = std::make_shared<reach_d2d_window_thumbnail>();
        IUnknown *visual = nullptr;
        reach_workload_add(REACH_WORKLOAD_THUMBNAIL_REGISTRATIONS, 1);
        hr = create(backend->hwnd, source, 0, &properties, backend->dcomp_device,
                    reinterpret_cast<void **>(&visual), &thumbnail->handle);
        if (SUCCEEDED(hr) && visual == nullptr)
            hr = E_POINTER;
        if (SUCCEEDED(hr))
            hr = visual->QueryInterface(IID_PPV_ARGS(&thumbnail->visual));
        if (visual != nullptr)
            visual->Release();
        if (FAILED(hr))
        {
            reach_d2d_log_hresult(L"DwmpCreateSharedThumbnailVisual", hr);
            return S_FALSE;
        }
        reach_workload_add(REACH_WORKLOAD_VISUAL_TREE_MUTATIONS, 1);
        hr = layer.dcomp_visual->AddVisual(thumbnail->visual.Get(), FALSE, nullptr);
        if (FAILED(hr))
            return hr;
        thumbnail->parent = layer.dcomp_visual;
        thumbnail->window = command.window_id;
        thumbnail->width = width;
        thumbnail->height = height;
        thumbnail->source = crop;
        thumbnail->has_source = has_crop;
        thumbnail->frozen = command.source_frozen != 0;
        layer.thumbnail = std::move(thumbnail);
    }
    hr = layer.thumbnail->visual->SetOffsetX(command.rect.x);
    if (SUCCEEDED(hr))
        hr = layer.thumbnail->visual->SetOffsetY(command.rect.y);
    return hr;
}
