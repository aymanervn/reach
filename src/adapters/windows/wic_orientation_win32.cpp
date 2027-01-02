#include "wic_orientation_win32.h"

WICBitmapTransformOptions reach_wic_exif_transform(IWICBitmapFrameDecode *frame)
{
    if (frame == nullptr)
    {
        return WICBitmapTransformRotate0;
    }

    IWICMetadataQueryReader *reader = nullptr;
    if (FAILED(frame->GetMetadataQueryReader(&reader)) || reader == nullptr)
    {
        return WICBitmapTransformRotate0;
    }

    PROPVARIANT value;
    PropVariantInit(&value);
    HRESULT hr = reader->GetMetadataByName(L"System.Photo.Orientation", &value);
    if (FAILED(hr))
    {
        PropVariantClear(&value);
        hr = reader->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value);
    }

    uint16_t orientation = 1;
    if (SUCCEEDED(hr))
    {
        if (value.vt == VT_UI2)
        {
            orientation = value.uiVal;
        }
        else if (value.vt == VT_UI4)
        {
            orientation = (uint16_t)value.ulVal;
        }
        else if (value.vt == VT_I2 && value.iVal > 0)
        {
            orientation = (uint16_t)value.iVal;
        }
        else if (value.vt == VT_I4 && value.lVal > 0)
        {
            orientation = (uint16_t)value.lVal;
        }
    }

    PropVariantClear(&value);
    reader->Release();

    switch (orientation)
    {
    case 2:
        return WICBitmapTransformFlipHorizontal;
    case 3:
        return WICBitmapTransformRotate180;
    case 4:
        return WICBitmapTransformFlipVertical;
    case 5:
        return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 |
                                                      WICBitmapTransformFlipHorizontal);
    case 6:
        return WICBitmapTransformRotate90;
    case 7:
        return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 |
                                                      WICBitmapTransformFlipHorizontal);
    case 8:
        return WICBitmapTransformRotate270;
    default:
        return WICBitmapTransformRotate0;
    }
}

int32_t reach_wic_transform_swaps_size(WICBitmapTransformOptions transform)
{
    return (transform & WICBitmapTransformRotate90) != 0;
}
