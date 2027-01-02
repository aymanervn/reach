#include "reach/adapters/windows/render_adapters.h"
#include "wic_orientation_win32.h"
#include "windows_icon_handle_internal.h"

#include <windows.h>

#include <wincodec.h>

#include <algorithm>
#include <climits>
#include <new>
#include <utility>

struct reach_image_loader
{
};

struct reach_picture_provider
{
};

static void reach_image_loader_scaled_size(UINT source_width, UINT source_height,
                                           int32_t target_width, int32_t target_height,
                                           UINT *out_width, UINT *out_height)
{
    *out_width = source_width;
    *out_height = source_height;
    if (target_width <= 0 || target_height <= 0 || source_width == 0 || source_height == 0)
    {
        return;
    }

    double scale_x = (double)target_width / (double)source_width;
    double scale_y = (double)target_height / (double)source_height;
    double scale = scale_x > scale_y ? scale_x : scale_y;
    if (scale >= 1.0)
    {
        return;
    }

    UINT width = (UINT)((double)source_width * scale + 0.5);
    UINT height = (UINT)((double)source_height * scale + 0.5);
    *out_width = width > 0 ? width : 1;
    *out_height = height > 0 ? height : 1;
}

static IWICBitmapSource *reach_image_loader_turn(IWICImagingFactory *factory,
                                                 IWICBitmapSource *source,
                                                 WICBitmapTransformOptions transform)
{
    IWICBitmap *cached = nullptr;
    IWICBitmapFlipRotator *rotator = nullptr;
    if (SUCCEEDED(factory->CreateBitmapFromSource(source, WICBitmapCacheOnLoad, &cached)) &&
        SUCCEEDED(factory->CreateBitmapFlipRotator(&rotator)) &&
        FAILED(rotator->Initialize(cached, transform)))
    {
        rotator->Release();
        rotator = nullptr;
    }
    if (cached != nullptr)
    {
        cached->Release();
    }
    return rotator;
}

static reach_result reach_image_loader_decode(IWICImagingFactory *factory, const uint16_t *path,
                                              int32_t target_width, int32_t target_height,
                                              int32_t upright, uint64_t *out_image_id)
{

    IWICBitmapDecoder *decoder = nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(reinterpret_cast<LPCWSTR>(path), nullptr,
                                                  GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                                  &decoder)) ||
        decoder == nullptr)
    {
        return REACH_ERROR;
    }

    IWICBitmapFrameDecode *frame = nullptr;
    if (FAILED(decoder->GetFrame(0, &frame)) || frame == nullptr)
    {
        decoder->Release();
        return REACH_ERROR;
    }

    UINT source_width = 0;
    UINT source_height = 0;
    if (FAILED(frame->GetSize(&source_width, &source_height)) || source_width == 0 ||
        source_height == 0)
    {
        frame->Release();
        decoder->Release();
        return REACH_ERROR;
    }

    const WICBitmapTransformOptions transform =
        upright ? reach_wic_exif_transform(frame) : WICBitmapTransformRotate0;
    if (reach_wic_transform_swaps_size(transform))
    {
        std::swap(target_width, target_height);
    }

    UINT width = 0;
    UINT height = 0;
    reach_image_loader_scaled_size(source_width, source_height, target_width, target_height, &width,
                                   &height);

    IWICBitmapSource *source = nullptr;
    IWICFormatConverter *pre_converter = nullptr;
    IWICBitmapScaler *scaler = nullptr;
    if (width != source_width || height != source_height)
    {
        if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && scaler != nullptr)
        {
            if (SUCCEEDED(scaler->Initialize(frame, width, height, WICBitmapInterpolationModeFant)))
            {
                source = scaler;
            }
            else if (SUCCEEDED(factory->CreateFormatConverter(&pre_converter)) &&
                     pre_converter != nullptr &&
                     SUCCEEDED(pre_converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                                         WICBitmapDitherTypeNone, nullptr, 0.0,
                                                         WICBitmapPaletteTypeMedianCut)) &&
                     SUCCEEDED(scaler->Initialize(pre_converter, width, height,
                                                  WICBitmapInterpolationModeFant)))
            {
                source = scaler;
            }
        }
    }
    if (source == nullptr)
    {
        width = source_width;
        height = source_height;
        source = frame;
    }

    IWICFormatConverter *converter = nullptr;
    if (FAILED(factory->CreateFormatConverter(&converter)) || converter == nullptr ||
        FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)))
    {
        if (converter != nullptr)
        {
            converter->Release();
        }
        if (scaler != nullptr)
        {
            scaler->Release();
        }
        if (pre_converter != nullptr)
        {
            pre_converter->Release();
        }
        frame->Release();
        decoder->Release();
        return REACH_ERROR;
    }

    IWICBitmapSource *pixels = converter;
    IWICBitmapSource *turned = transform != WICBitmapTransformRotate0
                                   ? reach_image_loader_turn(factory, converter, transform)
                                   : nullptr;
    if (transform != WICBitmapTransformRotate0 && turned == nullptr)
    {
        converter->Release();
        if (scaler != nullptr)
        {
            scaler->Release();
        }
        if (pre_converter != nullptr)
        {
            pre_converter->Release();
        }
        frame->Release();
        decoder->Release();
        return REACH_ERROR;
    }
    if (turned != nullptr)
    {
        pixels = turned;
        (void)turned->GetSize(&width, &height);
    }

    const uint64_t stride64 = (uint64_t)width * 4u;
    const uint64_t size64 = stride64 * (uint64_t)height;
    if (width == 0 || height == 0 || stride64 > UINT_MAX || size64 > UINT_MAX)
    {
        if (turned != nullptr)
        {
            turned->Release();
        }
        converter->Release();
        if (scaler != nullptr)
        {
            scaler->Release();
        }
        if (pre_converter != nullptr)
        {
            pre_converter->Release();
        }
        frame->Release();
        decoder->Release();
        return REACH_ERROR;
    }

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = (LONG)width;
    info.bmiHeader.biHeight = -(LONG)height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    reach_result result = REACH_ERROR;
    if (bitmap != nullptr && bits != nullptr &&
        SUCCEEDED(
            pixels->CopyPixels(nullptr, (UINT)stride64, (UINT)size64, static_cast<BYTE *>(bits))))
    {
        uint64_t image_id = reach_windows_icon_id_from_hbitmap(bitmap);
        if (image_id != 0)
        {
            *out_image_id = image_id;
            result = REACH_OK;
        }
    }

    if (result != REACH_OK && bitmap != nullptr)
    {
        DeleteObject(bitmap);
    }

    if (turned != nullptr)
    {
        turned->Release();
    }
    converter->Release();
    if (scaler != nullptr)
    {
        scaler->Release();
    }
    if (pre_converter != nullptr)
    {
        pre_converter->Release();
    }
    frame->Release();
    decoder->Release();
    return result;
}

static reach_result reach_image_loader_open(const uint16_t *path, int32_t target_width,
                                            int32_t target_height, int32_t upright,
                                            uint64_t *out_image_id)
{
    *out_image_id = 0;

    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory *factory = nullptr;
    reach_result result = REACH_ERROR;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) &&
        factory != nullptr)
    {
        result = reach_image_loader_decode(factory, path, target_width, target_height, upright,
                                           out_image_id);
        factory->Release();
    }
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return result;
}

static reach_result reach_image_loader_load(reach_image_loader *loader, const uint16_t *path,
                                            int32_t target_width, int32_t target_height,
                                            uint64_t *out_image_id)
{
    if (loader == nullptr || path == nullptr || path[0] == 0 || out_image_id == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_image_loader_open(path, target_width, target_height, 0, out_image_id);
}

static void reach_image_loader_release(reach_image_loader *loader, uint64_t image_id)
{
    (void)loader;
    if (image_id != 0)
    {
        reach_windows_icon_id_release(image_id);
    }
}

static void reach_image_loader_destroy(reach_image_loader *loader)
{
    if (loader == nullptr)
    {
        return;
    }
    delete loader;
}

reach_result reach_windows_create_image_loader(reach_image_loader_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};

    reach_image_loader *loader = new (std::nothrow) reach_image_loader();
    if (loader == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->loader = loader;
    out_port->ops.load = reach_image_loader_load;
    out_port->ops.release = reach_image_loader_release;
    out_port->ops.destroy = reach_image_loader_destroy;
    return REACH_OK;
}

static reach_result reach_picture_provider_load(reach_icon_provider *provider,
                                                const reach_icon_request *request,
                                                reach_icon_handle *out_icon)
{
    if (provider == nullptr || request == nullptr || out_icon == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_icon = {};
    const int32_t target_height = std::max(1, request->size_px * 2 / 3);
    return reach_image_loader_open(request->path, request->size_px, target_height, 1,
                                   &out_icon->id);
}

static reach_result reach_picture_provider_release(reach_icon_provider *provider,
                                                   reach_icon_handle icon)
{
    (void)provider;
    reach_windows_icon_id_release(icon.id);
    return REACH_OK;
}

static void reach_picture_provider_watch(reach_icon_provider *provider,
                                         reach_icon_changed_fn changed, void *user)
{
    (void)provider;
    (void)changed;
    (void)user;
}

static void reach_picture_provider_destroy(reach_icon_provider *provider)
{
    delete reinterpret_cast<reach_picture_provider *>(provider);
}

reach_result reach_windows_create_picture_provider(reach_icon_provider_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_picture_provider *provider = new (std::nothrow) reach_picture_provider();
    if (provider == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->provider = reinterpret_cast<reach_icon_provider *>(provider);
    out_port->ops.load = reach_picture_provider_load;
    out_port->ops.release = reach_picture_provider_release;
    out_port->ops.watch = reach_picture_provider_watch;
    out_port->ops.destroy = reach_picture_provider_destroy;
    return REACH_OK;
}
