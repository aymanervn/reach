#include "reach/adapters/windows/system_adapters.h"
#include "reach/ports/clipboard.h"

#include "windows_icon_handle_internal.h"

#include "reach/adapters/windows/diagnostics_log.h"

#include <windows.h>
#include <wincodec.h>

#include <limits.h>
#include <new>
#include <string>
#include <vector>
#include <shellapi.h>
#include <shlobj_core.h>
#include <shobjidl_core.h>
#include <wchar.h>

struct reach_clipboard_payload
{
    uint64_t id;
    reach_clipboard_item_kind kind;
    std::vector<uint8_t> bytes;
    uint64_t thumbnail_id;
    UINT format;
};

struct reach_clipboard_provider
{
    HWND window;
    ATOM window_class;
    reach_clipboard_changed_callback callback;
    void *callback_user;
    uint64_t next_id;
    DWORD suppressed_sequence;
    std::vector<reach_clipboard_payload *> payloads;
    reach_clipboard_save_request *pending_save;
    int32_t save_dialog_open;
    int32_t stopped;
};

static const wchar_t *REACH_CLIPBOARD_WINDOW_CLASS = L"ReachClipboardListenerWindow";
static const UINT REACH_CLIPBOARD_SAVE_MESSAGE = WM_APP + 1;

static void reach_clipboard_process_pending_save(reach_clipboard_provider *provider);

static uint64_t reach_clipboard_hash_bytes(const uint8_t *bytes, size_t size)
{
    uint64_t hash = 1469598103934665603ull;
    for (size_t index = 0; index < size; ++index)
    {
        hash ^= bytes[index];
        hash *= 1099511628211ull;
    }
    return hash;
}

static reach_clipboard_payload *reach_clipboard_find_payload(reach_clipboard_provider *provider,
                                                             uint64_t id)
{
    if (provider == nullptr)
    {
        return nullptr;
    }
    for (reach_clipboard_payload *payload : provider->payloads)
    {
        if (payload != nullptr && payload->id == id)
        {
            return payload;
        }
    }
    return nullptr;
}

static HBITMAP reach_clipboard_bitmap_from_dib(const uint8_t *bytes, size_t size,
                                               uint32_t *out_width, uint32_t *out_height)
{
    if (bytes == nullptr || size < sizeof(BITMAPINFOHEADER))
    {
        return nullptr;
    }
    const BITMAPINFOHEADER *header = reinterpret_cast<const BITMAPINFOHEADER *>(bytes);
    if (header->biSize < sizeof(BITMAPINFOHEADER) || header->biSize > size ||
        header->biWidth <= 0 || header->biHeight == 0)
    {
        return nullptr;
    }
    uint64_t width = static_cast<uint64_t>(header->biWidth);
    uint64_t height =
        static_cast<uint64_t>(header->biHeight < 0 ? -header->biHeight : header->biHeight);
    if (width > 32768 || height > 32768)
    {
        return nullptr;
    }

    size_t colors = header->biClrUsed;
    if (colors == 0 && header->biBitCount <= 8)
    {
        colors = (size_t)1u << header->biBitCount;
    }
    size_t pixel_offset = header->biSize + colors * sizeof(RGBQUAD);
    if (header->biCompression == BI_BITFIELDS && header->biSize == sizeof(BITMAPINFOHEADER))
    {
        pixel_offset += 3 * sizeof(DWORD);
    }
    if (pixel_offset > size)
    {
        return nullptr;
    }

    HDC dc = GetDC(nullptr);
    HBITMAP bitmap = CreateDIBitmap(dc, header, CBM_INIT, bytes + pixel_offset,
                                    reinterpret_cast<const BITMAPINFO *>(bytes), DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (bitmap != nullptr)
    {
        *out_width = static_cast<uint32_t>(width);
        *out_height = static_cast<uint32_t>(height);
    }
    return bitmap;
}

static HBITMAP reach_clipboard_scale_bitmap(HBITMAP source, uint32_t width, uint32_t height)
{
    if (source == nullptr || width == 0 || height == 0)
    {
        return nullptr;
    }
    const int32_t limit = 256;
    float scale = width > height ? (float)limit / (float)width : (float)limit / (float)height;
    if (scale > 1.0f)
    {
        scale = 1.0f;
    }
    int target_width = (int)((float)width * scale + 0.5f);
    int target_height = (int)((float)height * scale + 0.5f);
    if (target_width < 1)
        target_width = 1;
    if (target_height < 1)
        target_height = 1;

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = target_width;
    info.bmiHeader.biHeight = -target_height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *pixels = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP thumbnail = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HDC source_dc = CreateCompatibleDC(screen);
    HDC target_dc = CreateCompatibleDC(screen);
    HGDIOBJ old_source = SelectObject(source_dc, source);
    HGDIOBJ old_target = SelectObject(target_dc, thumbnail);
    SetStretchBltMode(target_dc, HALFTONE);
    SetBrushOrgEx(target_dc, 0, 0, nullptr);
    BOOL ok = StretchBlt(target_dc, 0, 0, target_width, target_height, source_dc, 0, 0, (int)width,
                         (int)height, SRCCOPY);

    if (ok && pixels != nullptr)
    {
        uint8_t *pixel_bytes = static_cast<uint8_t *>(pixels);
        const size_t pixel_count = (size_t)target_width * (size_t)target_height;
        for (size_t index = 0; index < pixel_count; ++index)
        {
            pixel_bytes[index * 4u + 3u] = 0xFF;
        }
    }
    SelectObject(source_dc, old_source);
    SelectObject(target_dc, old_target);
    DeleteDC(source_dc);
    DeleteDC(target_dc);
    ReleaseDC(nullptr, screen);
    if (!ok)
    {
        DeleteObject(thumbnail);
        return nullptr;
    }
    return thumbnail;
}

static reach_result reach_clipboard_capture_text(reach_clipboard_provider *provider,
                                                 reach_clipboard_item *out_item)
{
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (handle == nullptr)
    {
        return REACH_ERROR;
    }
    const wchar_t *text = static_cast<const wchar_t *>(GlobalLock(handle));
    if (text == nullptr)
    {
        return REACH_ERROR;
    }
    SIZE_T global_size = GlobalSize(handle);
    size_t capacity = global_size / sizeof(wchar_t);
    if (capacity == 0)
    {
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    size_t length = wcsnlen(text, capacity);
    if (length == capacity)
    {
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    size_t byte_count = (length + 1) * sizeof(wchar_t);
    reach_clipboard_payload *payload = new (std::nothrow) reach_clipboard_payload();
    if (payload == nullptr)
    {
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    try
    {
        payload->bytes.resize(byte_count);
    }
    catch (...)
    {
        delete payload;
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    memcpy(payload->bytes.data(), text, byte_count);
    GlobalUnlock(handle);
    payload->id = ++provider->next_id;
    payload->kind = REACH_CLIPBOARD_ITEM_TEXT;
    payload->thumbnail_id = 0;
    payload->format = CF_UNICODETEXT;
    try
    {
        provider->payloads.push_back(payload);
    }
    catch (...)
    {
        delete payload;
        return REACH_ERROR;
    }

    out_item->id = payload->id;
    out_item->kind = payload->kind;
    out_item->content_hash = reach_clipboard_hash_bytes(payload->bytes.data(), byte_count);
    reach_clipboard_build_text_preview(reinterpret_cast<const uint16_t *>(payload->bytes.data()),
                                       out_item->preview, REACH_CLIPBOARD_PREVIEW_CAPACITY);
    return REACH_OK;
}

static reach_result reach_clipboard_capture_dib(reach_clipboard_provider *provider, UINT format,
                                                reach_clipboard_item *out_item)
{
    HANDLE handle = GetClipboardData(format);
    SIZE_T byte_count = handle != nullptr ? GlobalSize(handle) : 0;
    if (handle == nullptr || byte_count < sizeof(BITMAPINFOHEADER))
    {
        return REACH_ERROR;
    }
    const uint8_t *bytes = static_cast<const uint8_t *>(GlobalLock(handle));
    if (bytes == nullptr)
    {
        return REACH_ERROR;
    }
    reach_clipboard_payload *payload = new (std::nothrow) reach_clipboard_payload();
    if (payload == nullptr)
    {
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    try
    {
        payload->bytes.assign(bytes, bytes + byte_count);
    }
    catch (...)
    {
        delete payload;
        GlobalUnlock(handle);
        return REACH_ERROR;
    }
    GlobalUnlock(handle);

    uint32_t width = 0;
    uint32_t height = 0;
    HBITMAP source = reach_clipboard_bitmap_from_dib(payload->bytes.data(), payload->bytes.size(),
                                                     &width, &height);
    if (source == nullptr)
    {
        delete payload;
        return REACH_ERROR;
    }
    HBITMAP thumbnail = reach_clipboard_scale_bitmap(source, width, height);
    DeleteObject(source);
    if (thumbnail == nullptr)
    {
        delete payload;
        return REACH_ERROR;
    }
    payload->id = ++provider->next_id;
    payload->kind = REACH_CLIPBOARD_ITEM_IMAGE;
    payload->thumbnail_id = reach_windows_icon_id_from_hbitmap(thumbnail);
    payload->format = format;
    if (payload->thumbnail_id == 0)
    {
        delete payload;
        return REACH_ERROR;
    }
    try
    {
        provider->payloads.push_back(payload);
    }
    catch (...)
    {
        reach_windows_icon_id_release(payload->thumbnail_id);
        delete payload;
        return REACH_ERROR;
    }

    out_item->id = payload->id;
    out_item->kind = payload->kind;
    out_item->content_hash =
        reach_clipboard_hash_bytes(payload->bytes.data(), payload->bytes.size());
    out_item->thumbnail_id = payload->thumbnail_id;
    out_item->image_width = width;
    out_item->image_height = height;
    _snwprintf_s(reinterpret_cast<wchar_t *>(out_item->preview), REACH_CLIPBOARD_PREVIEW_CAPACITY,
                 _TRUNCATE, L"%u \u00D7 %u image", width, height);
    return REACH_OK;
}

static reach_result reach_clipboard_capture_bitmap(reach_clipboard_provider *provider,
                                                   reach_clipboard_item *out_item)
{
    HBITMAP bitmap = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
    BITMAP bitmap_info = {};
    if (bitmap == nullptr || GetObjectW(bitmap, sizeof(bitmap_info), &bitmap_info) == 0 ||
        bitmap_info.bmWidth <= 0 || bitmap_info.bmHeight <= 0)
    {
        return REACH_ERROR;
    }
    uint64_t stride = ((uint64_t)bitmap_info.bmWidth * 32u + 31u) / 32u * 4u;
    uint64_t pixel_bytes = stride * (uint64_t)bitmap_info.bmHeight;
    if (pixel_bytes > SIZE_MAX - sizeof(BITMAPINFOHEADER))
    {
        return REACH_ERROR;
    }
    reach_clipboard_payload *payload = new (std::nothrow) reach_clipboard_payload();
    if (payload == nullptr)
    {
        return REACH_ERROR;
    }
    try
    {
        payload->bytes.resize(sizeof(BITMAPINFOHEADER) + (size_t)pixel_bytes);
    }
    catch (...)
    {
        delete payload;
        return REACH_ERROR;
    }
    BITMAPINFOHEADER *header = reinterpret_cast<BITMAPINFOHEADER *>(payload->bytes.data());
    *header = {};
    header->biSize = sizeof(BITMAPINFOHEADER);
    header->biWidth = bitmap_info.bmWidth;
    header->biHeight = bitmap_info.bmHeight;
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = (DWORD)pixel_bytes;
    HDC dc = GetDC(nullptr);
    int copied = GetDIBits(dc, bitmap, 0, (UINT)bitmap_info.bmHeight,
                           payload->bytes.data() + sizeof(BITMAPINFOHEADER),
                           reinterpret_cast<BITMAPINFO *>(header), DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (copied == 0)
    {
        delete payload;
        return REACH_ERROR;
    }
    HBITMAP thumbnail = reach_clipboard_scale_bitmap(bitmap, (uint32_t)bitmap_info.bmWidth,
                                                     (uint32_t)bitmap_info.bmHeight);
    if (thumbnail == nullptr)
    {
        delete payload;
        return REACH_ERROR;
    }
    payload->id = ++provider->next_id;
    payload->kind = REACH_CLIPBOARD_ITEM_IMAGE;
    payload->format = CF_DIB;
    payload->thumbnail_id = reach_windows_icon_id_from_hbitmap(thumbnail);
    if (payload->thumbnail_id == 0)
    {
        delete payload;
        return REACH_ERROR;
    }
    try
    {
        provider->payloads.push_back(payload);
    }
    catch (...)
    {
        reach_windows_icon_id_release(payload->thumbnail_id);
        delete payload;
        return REACH_ERROR;
    }
    out_item->id = payload->id;
    out_item->kind = payload->kind;
    out_item->content_hash =
        reach_clipboard_hash_bytes(payload->bytes.data(), payload->bytes.size());
    out_item->thumbnail_id = payload->thumbnail_id;
    out_item->image_width = (uint32_t)bitmap_info.bmWidth;
    out_item->image_height = (uint32_t)bitmap_info.bmHeight;
    _snwprintf_s(reinterpret_cast<wchar_t *>(out_item->preview), REACH_CLIPBOARD_PREVIEW_CAPACITY,
                 _TRUNCATE, L"%u \u00D7 %u image", out_item->image_width, out_item->image_height);
    return REACH_OK;
}

static int32_t reach_clipboard_is_image_file_path(const wchar_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }

    const wchar_t *extension = wcsrchr(path, L'.');
    if (extension == nullptr)
    {
        return 0;
    }

    return lstrcmpiW(extension, L".png") == 0 || lstrcmpiW(extension, L".jpg") == 0 ||
           lstrcmpiW(extension, L".jpeg") == 0 || lstrcmpiW(extension, L".jfif") == 0 ||
           lstrcmpiW(extension, L".bmp") == 0 || lstrcmpiW(extension, L".gif") == 0 ||
           lstrcmpiW(extension, L".tif") == 0 || lstrcmpiW(extension, L".tiff") == 0 ||
           lstrcmpiW(extension, L".webp") == 0 || lstrcmpiW(extension, L".ico") == 0 ||
           lstrcmpiW(extension, L".heic") == 0 || lstrcmpiW(extension, L".heif") == 0;
}

static const wchar_t *reach_clipboard_file_name_from_path(const wchar_t *path)
{
    if (path == nullptr)
    {
        return L"";
    }

    const wchar_t *slash = wcsrchr(path, L'\\');
    const wchar_t *forward_slash = wcsrchr(path, L'/');
    const wchar_t *separator = slash > forward_slash ? slash : forward_slash;
    return separator != nullptr ? separator + 1 : path;
}

static void reach_clipboard_force_hbitmap_opaque_alpha(HBITMAP bitmap)
{
    if (bitmap == nullptr)
    {
        return;
    }

    BITMAP bitmap_info = {};
    if (GetObject(bitmap, sizeof(bitmap_info), &bitmap_info) != sizeof(bitmap_info))
    {
        return;
    }

    if (bitmap_info.bmBits == nullptr || bitmap_info.bmBitsPixel != 32 ||
        bitmap_info.bmWidth <= 0 || bitmap_info.bmHeight == 0)
    {
        return;
    }

    const size_t width = (size_t)bitmap_info.bmWidth;
    const size_t height =
        (size_t)(bitmap_info.bmHeight < 0 ? -bitmap_info.bmHeight : bitmap_info.bmHeight);
    uint8_t *pixels = static_cast<uint8_t *>(bitmap_info.bmBits);

    for (size_t y = 0; y < height; ++y)
    {
        uint8_t *row = pixels + y * (size_t)bitmap_info.bmWidthBytes;
        for (size_t x = 0; x < width; ++x)
        {
            row[x * 4u + 3u] = 0xFF;
        }
    }
}

static HBITMAP reach_clipboard_thumbnail_from_file_path(const wchar_t *path, uint32_t *out_width,
                                                        uint32_t *out_height)
{
    if (out_width != nullptr)
    {
        *out_width = 0;
    }
    if (out_height != nullptr)
    {
        *out_height = 0;
    }

    if (path == nullptr || path[0] == 0)
    {
        return nullptr;
    }

    IShellItemImageFactory *factory = nullptr;
    HRESULT hr = SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || factory == nullptr)
    {
        return nullptr;
    }

    SIZE size = {};
    size.cx = 256;
    size.cy = 256;

    HBITMAP bitmap = nullptr;
    hr = factory->GetImage(size, SIIGBF_BIGGERSIZEOK, &bitmap);
    factory->Release();

    if (FAILED(hr) || bitmap == nullptr)
    {
        return nullptr;
    }

    BITMAP bitmap_info = {};
    if (GetObject(bitmap, sizeof(bitmap_info), &bitmap_info) == sizeof(bitmap_info))
    {
        if (out_width != nullptr && bitmap_info.bmWidth > 0)
        {
            *out_width = (uint32_t)bitmap_info.bmWidth;
        }
        if (out_height != nullptr && bitmap_info.bmHeight != 0)
        {
            *out_height =
                (uint32_t)(bitmap_info.bmHeight < 0 ? -bitmap_info.bmHeight : bitmap_info.bmHeight);
        }
    }

    reach_clipboard_force_hbitmap_opaque_alpha(bitmap);
    return bitmap;
}

static reach_result reach_clipboard_capture_file_drop(reach_clipboard_provider *provider,
                                                      reach_clipboard_item *out_item)
{
    if (provider == nullptr || out_item == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HGLOBAL handle = static_cast<HGLOBAL>(GetClipboardData(CF_HDROP));
    if (handle == nullptr)
    {
        return REACH_ERROR;
    }

    HDROP drop = static_cast<HDROP>(handle);
    const UINT file_count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
    if (file_count == 0)
    {
        return REACH_ERROR;
    }

    std::vector<wchar_t> selected_path;
    for (UINT file_index = 0; file_index < file_count; ++file_index)
    {
        const UINT path_length = DragQueryFileW(drop, file_index, nullptr, 0);
        if (path_length == 0)
        {
            continue;
        }

        std::vector<wchar_t> candidate;
        try
        {
            candidate.resize((size_t)path_length + 1u);
        }
        catch (...)
        {
            return REACH_ERROR;
        }

        if (DragQueryFileW(drop, file_index, candidate.data(), path_length + 1u) == 0)
        {
            continue;
        }

        if (reach_clipboard_is_image_file_path(candidate.data()))
        {
            selected_path.swap(candidate);
            break;
        }
    }

    if (selected_path.empty())
    {
        return REACH_ERROR;
    }

    uint32_t thumbnail_width = 0;
    uint32_t thumbnail_height = 0;
    HBITMAP thumbnail = reach_clipboard_thumbnail_from_file_path(
        selected_path.data(), &thumbnail_width, &thumbnail_height);
    if (thumbnail == nullptr)
    {
        return REACH_ERROR;
    }

    void *source = GlobalLock(handle);
    if (source == nullptr)
    {
        DeleteObject(thumbnail);
        return REACH_ERROR;
    }

    const SIZE_T byte_count = GlobalSize(handle);
    if (byte_count == 0)
    {
        GlobalUnlock(handle);
        DeleteObject(thumbnail);
        return REACH_ERROR;
    }

    reach_clipboard_payload *payload = new (std::nothrow) reach_clipboard_payload();
    if (payload == nullptr)
    {
        GlobalUnlock(handle);
        DeleteObject(thumbnail);
        return REACH_ERROR;
    }

    try
    {
        payload->bytes.resize((size_t)byte_count);
    }
    catch (...)
    {
        GlobalUnlock(handle);
        DeleteObject(thumbnail);
        delete payload;
        return REACH_ERROR;
    }

    memcpy(payload->bytes.data(), source, (size_t)byte_count);
    GlobalUnlock(handle);

    payload->id = ++provider->next_id;
    payload->kind = REACH_CLIPBOARD_ITEM_IMAGE;
    payload->format = CF_HDROP;
    payload->thumbnail_id = reach_windows_icon_id_from_hbitmap(thumbnail);
    if (payload->thumbnail_id == 0)
    {
        delete payload;
        return REACH_ERROR;
    }

    try
    {
        provider->payloads.push_back(payload);
    }
    catch (...)
    {
        reach_windows_icon_id_release(payload->thumbnail_id);
        delete payload;
        return REACH_ERROR;
    }

    out_item->id = payload->id;
    out_item->kind = payload->kind;
    out_item->content_hash =
        reach_clipboard_hash_bytes(payload->bytes.data(), payload->bytes.size());
    out_item->thumbnail_id = payload->thumbnail_id;
    out_item->image_width = thumbnail_width;
    out_item->image_height = thumbnail_height;

    const wchar_t *file_name = reach_clipboard_file_name_from_path(selected_path.data());
    _snwprintf_s(reinterpret_cast<wchar_t *>(out_item->preview), REACH_CLIPBOARD_PREVIEW_CAPACITY,
                 _TRUNCATE, L"%s", file_name);

    return REACH_OK;
}
static reach_result reach_clipboard_capture_current(reach_clipboard_provider *provider,
                                                    reach_clipboard_item *out_item)
{
    if (provider == nullptr || out_item == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_item = {};
    if (!OpenClipboard(provider->window))
    {
        return REACH_ERROR;
    }
    reach_result result = REACH_ERROR;
    if (IsClipboardFormatAvailable(CF_DIBV5))
    {
        result = reach_clipboard_capture_dib(provider, CF_DIBV5, out_item);
    }
    else if (IsClipboardFormatAvailable(CF_DIB))
    {
        result = reach_clipboard_capture_dib(provider, CF_DIB, out_item);
    }
    else if (IsClipboardFormatAvailable(CF_BITMAP))
    {
        result = reach_clipboard_capture_bitmap(provider, out_item);
    }
    else if (IsClipboardFormatAvailable(CF_HDROP))
    {
        result = reach_clipboard_capture_file_drop(provider, out_item);
    }
    else if (IsClipboardFormatAvailable(CF_UNICODETEXT))
    {
        result = reach_clipboard_capture_text(provider, out_item);
    }
    CloseClipboard();
    return result;
}

static reach_result reach_clipboard_read_text(reach_clipboard_provider *provider,
                                              uint16_t *out_text, size_t capacity)
{
    if (provider == nullptr || out_text == nullptr || capacity == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    out_text[0] = 0;
    if (!OpenClipboard(provider->window))
    {
        return REACH_ERROR;
    }
    const HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    const auto *text =
        handle != nullptr ? static_cast<const wchar_t *>(GlobalLock(handle)) : nullptr;
    if (text != nullptr)
    {
        const size_t length =
            wcsnlen(text, std::min<size_t>(GlobalSize(handle) / sizeof(wchar_t), capacity - 1));
        memcpy(out_text, text, length * sizeof(wchar_t));
        out_text[length] = 0;
        GlobalUnlock(handle);
    }
    CloseClipboard();
    return REACH_OK;
}

static int32_t reach_clipboard_has_files(reach_clipboard_provider *)
{
    return IsClipboardFormatAvailable(CF_HDROP) ||
           IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_SHELLIDLIST)) ||
           IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
}

static reach_result reach_clipboard_restore(reach_clipboard_provider *provider, uint64_t item_id)
{
    reach_clipboard_payload *payload = reach_clipboard_find_payload(provider, item_id);
    if (payload == nullptr || !OpenClipboard(provider->window))
    {
        return REACH_ERROR;
    }
    reach_result result = REACH_ERROR;
    if (EmptyClipboard())
    {
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, payload->bytes.size());
        void *destination = memory != nullptr ? GlobalLock(memory) : nullptr;
        if (destination != nullptr)
        {
            memcpy(destination, payload->bytes.data(), payload->bytes.size());
            GlobalUnlock(memory);
            if (SetClipboardData(payload->format, memory) != nullptr)
            {
                result = REACH_OK;
                memory = nullptr;
            }
        }
        if (memory != nullptr)
        {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
    if (result == REACH_OK)
    {
        provider->suppressed_sequence = GetClipboardSequenceNumber();
    }
    return result;
}

static void reach_clipboard_release(reach_clipboard_provider *provider, uint64_t item_id)
{
    if (provider == nullptr || item_id == 0)
    {
        return;
    }
    for (size_t index = 0; index < provider->payloads.size(); ++index)
    {
        reach_clipboard_payload *payload = provider->payloads[index];
        if (payload != nullptr && payload->id == item_id)
        {
            reach_windows_icon_id_release(payload->thumbnail_id);
            delete payload;
            provider->payloads.erase(provider->payloads.begin() + index);
            return;
        }
    }
}

static LRESULT CALLBACK reach_clipboard_window_proc(HWND window, UINT message, WPARAM wparam,
                                                    LPARAM lparam)
{
    if (message == WM_NCCREATE)
    {
        CREATESTRUCTW *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    reach_clipboard_provider *provider =
        reinterpret_cast<reach_clipboard_provider *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_CLIPBOARDUPDATE && provider != nullptr)
    {
        DWORD sequence = GetClipboardSequenceNumber();
        if (provider->suppressed_sequence != 0 && sequence == provider->suppressed_sequence)
        {
            provider->suppressed_sequence = 0;
            return 0;
        }
        if (provider->callback != nullptr)
        {
            provider->callback(provider->callback_user);
        }
        return 0;
    }
    if (message == REACH_CLIPBOARD_SAVE_MESSAGE && provider != nullptr)
    {
        reach_clipboard_process_pending_save(provider);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static int32_t reach_clipboard_ensure_window(reach_clipboard_provider *provider)
{
    if (provider->window != nullptr)
    {
        return 1;
    }
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = reach_clipboard_window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = REACH_CLIPBOARD_WINDOW_CLASS;
    provider->window_class = RegisterClassW(&window_class);
    if (provider->window_class == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return 0;
    }
    provider->window = CreateWindowExW(0, REACH_CLIPBOARD_WINDOW_CLASS, L"", 0, 0, 0, 0, 0,
                                       HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), provider);
    return provider->window != nullptr;
}

static reach_result reach_clipboard_start(reach_clipboard_provider *provider,
                                          reach_clipboard_changed_callback callback, void *user)
{
    if (provider == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    provider->callback = callback;
    provider->callback_user = user;
    provider->stopped = 0;
    return reach_clipboard_ensure_window(provider) && AddClipboardFormatListener(provider->window)
               ? REACH_OK
               : REACH_ERROR;
}

static HGLOBAL reach_clipboard_dib_from_image(const reach_image_view *image)
{
    size_t row_bytes = (size_t)image->width * 4u;
    size_t pixel_bytes = row_bytes * image->height;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + pixel_bytes);
    uint8_t *destination = memory != nullptr ? static_cast<uint8_t *>(GlobalLock(memory)) : nullptr;
    if (destination == nullptr)
    {
        if (memory != nullptr)
        {
            GlobalFree(memory);
        }
        return nullptr;
    }
    BITMAPINFOHEADER *header = reinterpret_cast<BITMAPINFOHEADER *>(destination);
    *header = {};
    header->biSize = sizeof(BITMAPINFOHEADER);
    header->biWidth = (LONG)image->width;
    header->biHeight = (LONG)image->height;
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = (DWORD)pixel_bytes;
    uint8_t *pixels = destination + sizeof(BITMAPINFOHEADER);
    for (uint32_t row = 0; row < image->height; ++row)
    {
        const uint8_t *source = image->bgra_pixels + (size_t)row * image->stride;
        uint8_t *target = pixels + (size_t)(image->height - 1u - row) * row_bytes;
        memcpy(target, source, row_bytes);
        for (size_t alpha = 3; alpha < row_bytes; alpha += 4)
        {
            target[alpha] = 0xFF;
        }
    }
    GlobalUnlock(memory);
    return memory;
}

static reach_result reach_clipboard_set_image(reach_clipboard_provider *provider,
                                              const reach_image_view *image)
{
    if (provider == nullptr || image == nullptr || image->bgra_pixels == nullptr ||
        image->width == 0 || image->height == 0 || image->width > 32768 || image->height > 32768 ||
        image->stride < (size_t)image->width * 4u)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_clipboard_ensure_window(provider))
    {
        return REACH_ERROR;
    }
    HGLOBAL memory = reach_clipboard_dib_from_image(image);
    if (memory == nullptr)
    {
        return REACH_ERROR;
    }
    if (!OpenClipboard(provider->window))
    {
        GlobalFree(memory);
        return REACH_ERROR;
    }
    reach_result result = REACH_ERROR;
    if (EmptyClipboard() && SetClipboardData(CF_DIB, memory) != nullptr)
    {
        memory = nullptr;
        result = REACH_OK;
    }
    CloseClipboard();
    if (memory != nullptr)
    {
        GlobalFree(memory);
    }
    return result;
}

struct reach_clipboard_save_request
{
    reach_clipboard_item_kind kind;
    UINT format;
    std::vector<uint8_t> bytes;
    std::wstring path;
    reach_clipboard_save_ready_callback ready;
    void *ready_user;
};

static int32_t reach_clipboard_write_file_bytes(const std::wstring &path, const uint8_t *bytes,
                                                size_t size)
{
    if (size > (size_t)0xFFFFFFFFu)
    {
        return 0;
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    DWORD written = 0;
    int32_t ok = size == 0 || (WriteFile(file, bytes, (DWORD)size, &written, nullptr) != 0 &&
                               (size_t)written == size);
    CloseHandle(file);
    return ok;
}

static int32_t reach_clipboard_save_text(const reach_clipboard_save_request *request)
{
    const size_t capacity = request->bytes.size() / sizeof(uint16_t);
    const uint16_t *text = reinterpret_cast<const uint16_t *>(request->bytes.data());
    size_t length = 0;
    while (length < capacity && text[length] != 0)
    {
        ++length;
    }
    if (length > (size_t)INT_MAX)
    {
        return 0;
    }
    std::vector<uint8_t> utf8;
    if (length > 0)
    {
        int converted = WideCharToMultiByte(CP_UTF8, 0, reinterpret_cast<LPCWCH>(text), (int)length,
                                            nullptr, 0, nullptr, nullptr);
        if (converted <= 0)
        {
            return 0;
        }
        try
        {
            utf8.resize((size_t)converted);
        }
        catch (...)
        {
            return 0;
        }
        if (WideCharToMultiByte(CP_UTF8, 0, reinterpret_cast<LPCWCH>(text), (int)length,
                                reinterpret_cast<char *>(utf8.data()), converted, nullptr,
                                nullptr) != converted)
        {
            return 0;
        }
    }
    return reach_clipboard_write_file_bytes(request->path, utf8.data(), utf8.size());
}

static int32_t reach_clipboard_save_png(const std::wstring &path, uint32_t width, uint32_t height,
                                        const uint8_t *pixels)
{
    const uint64_t stride64 = (uint64_t)width * 4ull;
    const uint64_t buffer_size64 = stride64 * (uint64_t)height;
    if (width == 0 || height == 0 || pixels == nullptr || stride64 > UINT32_MAX ||
        buffer_size64 > UINT32_MAX)
    {
        return 0;
    }
    int32_t ok = 0;
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory *factory = nullptr;
    IWICStream *stream = nullptr;
    IWICBitmapEncoder *encoder = nullptr;
    IWICBitmapFrameEncode *frame = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(com))
    {
        return 0;
    }
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)))
    {
        goto done;
    }
    if (FAILED(frame->SetSize(width, height)) || FAILED(frame->SetPixelFormat(&format)) ||
        !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) ||
        FAILED(frame->WritePixels(height, (UINT)stride64, (UINT)buffer_size64,
                                  const_cast<BYTE *>(reinterpret_cast<const BYTE *>(pixels)))))
    {
        goto done;
    }
    if (SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()))
    {
        ok = 1;
    }
done:
    if (frame != nullptr)
    {
        frame->Release();
    }
    if (encoder != nullptr)
    {
        encoder->Release();
    }
    if (stream != nullptr)
    {
        stream->Release();
    }
    if (factory != nullptr)
    {
        factory->Release();
    }
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return ok;
}

static int32_t reach_clipboard_bgra_from_dib32(const std::vector<uint8_t> &dib, uint32_t *out_width,
                                               uint32_t *out_height,
                                               std::vector<uint8_t> *out_pixels)
{
    if (dib.size() < sizeof(BITMAPINFOHEADER))
    {
        return 0;
    }
    const BITMAPINFOHEADER *header = reinterpret_cast<const BITMAPINFOHEADER *>(dib.data());
    if (header->biSize < sizeof(BITMAPINFOHEADER) || header->biSize > dib.size() ||
        header->biWidth <= 0 || header->biHeight == 0 || header->biBitCount != 32)
    {
        return 0;
    }
    const uint64_t width = (uint64_t)header->biWidth;
    const uint64_t height =
        (uint64_t)(header->biHeight < 0 ? -(int64_t)header->biHeight : (int64_t)header->biHeight);
    if (width > 32768 || height > 32768)
    {
        return 0;
    }
    size_t colors = header->biClrUsed;
    size_t pixel_offset = (size_t)header->biSize + colors * sizeof(RGBQUAD);
    int32_t has_alpha_mask = 0;
    if (header->biCompression == BI_BITFIELDS)
    {
        uint32_t red_mask = 0;
        uint32_t green_mask = 0;
        uint32_t blue_mask = 0;
        uint32_t alpha_mask = 0;
        if (header->biSize == sizeof(BITMAPINFOHEADER))
        {
            if (pixel_offset + 3u * sizeof(DWORD) > dib.size())
            {
                return 0;
            }
            const DWORD *masks = reinterpret_cast<const DWORD *>(dib.data() + pixel_offset);
            red_mask = masks[0];
            green_mask = masks[1];
            blue_mask = masks[2];
            pixel_offset += 3u * sizeof(DWORD);
        }
        else if (header->biSize >= sizeof(BITMAPV4HEADER))
        {
            const BITMAPV4HEADER *v4 = reinterpret_cast<const BITMAPV4HEADER *>(dib.data());
            red_mask = v4->bV4RedMask;
            green_mask = v4->bV4GreenMask;
            blue_mask = v4->bV4BlueMask;
            alpha_mask = v4->bV4AlphaMask;
            has_alpha_mask = alpha_mask == 0xFF000000u;
        }
        else
        {
            return 0;
        }
        if (red_mask != 0x00FF0000u || green_mask != 0x0000FF00u || blue_mask != 0x000000FFu ||
            (alpha_mask != 0 && alpha_mask != 0xFF000000u))
        {
            return 0;
        }
    }
    else if (header->biCompression != BI_RGB)
    {
        return 0;
    }
    const uint64_t row_bytes = width * 4ull;
    const uint64_t total_bytes = row_bytes * height;
    if (total_bytes > dib.size() || pixel_offset > dib.size() - (size_t)total_bytes)
    {
        return 0;
    }
    try
    {
        out_pixels->resize((size_t)total_bytes);
    }
    catch (...)
    {
        return 0;
    }
    const uint8_t *source = dib.data() + pixel_offset;
    const int32_t top_down = header->biHeight < 0;
    int32_t any_alpha = 0;
    for (uint64_t y = 0; y < height; ++y)
    {
        const uint64_t src_y = top_down ? y : (height - 1ull - y);
        uint8_t *dst_row = out_pixels->data() + (size_t)(y * row_bytes);
        memcpy(dst_row, source + (size_t)(src_y * row_bytes), (size_t)row_bytes);
        for (size_t index = 3; !any_alpha && index < (size_t)row_bytes; index += 4u)
        {
            if (dst_row[index] != 0)
            {
                any_alpha = 1;
            }
        }
    }
    if (!has_alpha_mask && !any_alpha)
    {
        for (size_t index = 3; index < out_pixels->size(); index += 4u)
        {
            (*out_pixels)[index] = 0xFF;
        }
    }
    *out_width = (uint32_t)width;
    *out_height = (uint32_t)height;
    return 1;
}

static int32_t reach_clipboard_bgra_from_hbitmap(HBITMAP bitmap, uint32_t width, uint32_t height,
                                                 std::vector<uint8_t> *out_pixels)
{
    const uint64_t total_bytes = (uint64_t)width * 4ull * (uint64_t)height;
    if (width == 0 || height == 0 || total_bytes > UINT32_MAX)
    {
        return 0;
    }
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = (LONG)width;
    info.bmiHeader.biHeight = -(LONG)height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    try
    {
        out_pixels->resize((size_t)total_bytes);
    }
    catch (...)
    {
        return 0;
    }
    HDC dc = GetDC(nullptr);
    int copied = GetDIBits(dc, bitmap, 0, height, out_pixels->data(), &info, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (copied == 0)
    {
        return 0;
    }
    for (size_t index = 3; index < out_pixels->size(); index += 4u)
    {
        (*out_pixels)[index] = 0xFF;
    }
    return 1;
}

static int32_t reach_clipboard_save_png_from_dib(const std::vector<uint8_t> &dib,
                                                 const std::wstring &path)
{
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels;
    if (reach_clipboard_bgra_from_dib32(dib, &width, &height, &pixels))
    {
        return reach_clipboard_save_png(path, width, height, pixels.data());
    }
    HBITMAP source = reach_clipboard_bitmap_from_dib(dib.data(), dib.size(), &width, &height);
    if (source == nullptr || width == 0 || height == 0)
    {
        if (source != nullptr)
        {
            DeleteObject(source);
        }
        return 0;
    }
    int32_t ok = reach_clipboard_bgra_from_hbitmap(source, width, height, &pixels);
    DeleteObject(source);
    if (!ok)
    {
        return 0;
    }
    return reach_clipboard_save_png(path, width, height, pixels.data());
}

static int32_t reach_clipboard_hdrop_image_path(const std::vector<uint8_t> &bytes,
                                                std::wstring *out_path)
{
    if (bytes.size() < sizeof(DROPFILES))
    {
        return 0;
    }
    const DROPFILES *files = reinterpret_cast<const DROPFILES *>(bytes.data());
    if ((size_t)files->pFiles >= bytes.size())
    {
        return 0;
    }
    const uint8_t *start = bytes.data() + files->pFiles;
    const size_t remaining = bytes.size() - files->pFiles;
    if (files->fWide)
    {
        const wchar_t *begin = reinterpret_cast<const wchar_t *>(start);
        const size_t max_chars = remaining / sizeof(wchar_t);
        size_t offset = 0;
        while (offset < max_chars && begin[offset] != 0)
        {
            size_t end = offset;
            while (end < max_chars && begin[end] != 0)
            {
                ++end;
            }
            std::wstring candidate;
            try
            {
                candidate.assign(begin + offset, end - offset);
            }
            catch (...)
            {
                return 0;
            }
            if (reach_clipboard_is_image_file_path(candidate.c_str()))
            {
                out_path->swap(candidate);
                return 1;
            }
            offset = end + 1u;
        }
        return 0;
    }
    const char *begin = reinterpret_cast<const char *>(start);
    size_t offset = 0;
    while (offset < remaining && begin[offset] != 0)
    {
        size_t end = offset;
        while (end < remaining && begin[end] != 0)
        {
            ++end;
        }
        const size_t count = end - offset;
        if (count > 0 && count <= (size_t)INT_MAX)
        {
            int length = MultiByteToWideChar(CP_ACP, 0, begin + offset, (int)count, nullptr, 0);
            if (length > 0)
            {
                std::wstring candidate;
                try
                {
                    candidate.resize((size_t)length);
                }
                catch (...)
                {
                    return 0;
                }
                if (MultiByteToWideChar(CP_ACP, 0, begin + offset, (int)count, candidate.data(),
                                        length) == length &&
                    reach_clipboard_is_image_file_path(candidate.c_str()))
                {
                    out_path->swap(candidate);
                    return 1;
                }
            }
        }
        offset = end + 1u;
    }
    return 0;
}

static int32_t reach_clipboard_save_png_from_file(const std::wstring &source_path,
                                                  const std::wstring &path)
{
    int32_t ok = 0;
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory *factory = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *source_frame = nullptr;
    IWICFormatConverter *converter = nullptr;
    IWICStream *stream = nullptr;
    IWICBitmapEncoder *encoder = nullptr;
    IWICBitmapFrameEncode *target_frame = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(com))
    {
        return 0;
    }
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(source_path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &source_frame)) ||
        FAILED(factory->CreateFormatConverter(&converter)))
    {
        goto done;
    }
    if (FAILED(converter->Initialize(source_frame, format, WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&target_frame, nullptr)) ||
        FAILED(target_frame->Initialize(nullptr)) ||
        FAILED(target_frame->SetPixelFormat(&format)) ||
        !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) ||
        FAILED(target_frame->WriteSource(converter, nullptr)))
    {
        goto done;
    }
    if (SUCCEEDED(target_frame->Commit()) && SUCCEEDED(encoder->Commit()))
    {
        ok = 1;
    }
done:
    if (target_frame != nullptr)
    {
        target_frame->Release();
    }
    if (encoder != nullptr)
    {
        encoder->Release();
    }
    if (stream != nullptr)
    {
        stream->Release();
    }
    if (converter != nullptr)
    {
        converter->Release();
    }
    if (source_frame != nullptr)
    {
        source_frame->Release();
    }
    if (decoder != nullptr)
    {
        decoder->Release();
    }
    if (factory != nullptr)
    {
        factory->Release();
    }
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return ok;
}

static void reach_clipboard_log_save_failure(const std::wstring &path)
{
    char utf8_path[1024] = {};
    int converted = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8_path,
                                        (int)sizeof(utf8_path), nullptr, nullptr);
    char message[1200] = {};
    if (converted > 0)
    {
        _snprintf_s(message, _TRUNCATE, "clipboard save failed for %s", utf8_path);
    }
    else
    {
        _snprintf_s(message, _TRUNCATE, "clipboard save failed");
    }
    reach_diagnostics_log_write("warn", message);
}

static void reach_clipboard_write_save_on_worker(reach_clipboard_save_request *request)
{
    int32_t ok = 0;
    if (request != nullptr)
    {
        if (request->kind == REACH_CLIPBOARD_ITEM_TEXT)
        {
            ok = reach_clipboard_save_text(request);
        }
        else if (request->format == CF_HDROP)
        {
            std::wstring source;
            ok = reach_clipboard_hdrop_image_path(request->bytes, &source) &&
                 reach_clipboard_save_png_from_file(source, request->path);
        }
        else
        {
            ok = reach_clipboard_save_png_from_dib(request->bytes, request->path);
        }
        if (!ok)
        {
            reach_clipboard_log_save_failure(request->path);
        }
    }
}

static int32_t reach_clipboard_prompt_save_path(int32_t is_text, std::wstring *out_path)
{
    const wchar_t *extension = is_text ? L"txt" : L"png";
    SYSTEMTIME stamp = {};
    GetLocalTime(&stamp);
    wchar_t name[80] = {};
    _snwprintf_s(name, _TRUNCATE, L"clipboard-%04u-%02u-%02u-%02u%02u%02u.%s", stamp.wYear,
                 stamp.wMonth, stamp.wDay, stamp.wHour, stamp.wMinute, stamp.wSecond, extension);
    COMDLG_FILTERSPEC filter = {};
    filter.pszName = is_text ? L"Text Document" : L"PNG Image";
    filter.pszSpec = is_text ? L"*.txt" : L"*.png";
    IFileSaveDialog *dialog = nullptr;
    HRESULT com = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog));
    if (FAILED(com) || dialog == nullptr)
    {
        return 0;
    }
    FILEOPENDIALOGOPTIONS options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options)))
    {
        (void)dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT |
                                 FOS_PATHMUSTEXIST);
    }
    (void)dialog->SetFileTypes(1, &filter);
    (void)dialog->SetDefaultExtension(extension);
    (void)dialog->SetFileName(name);
    HWND owner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0,
                                 0, 0, nullptr, nullptr, nullptr, nullptr);
    HRESULT shown = dialog->Show(owner);
    if (owner != nullptr)
    {
        DestroyWindow(owner);
    }
    int32_t accepted = 0;
    if (SUCCEEDED(shown))
    {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item != nullptr)
        {
            PWSTR selected = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &selected)) &&
                selected != nullptr)
            {
                try
                {
                    out_path->assign(selected);
                    accepted = !out_path->empty();
                }
                catch (...)
                {
                    accepted = 0;
                }
                CoTaskMemFree(selected);
            }
            item->Release();
        }
    }
    dialog->Release();
    return accepted;
}

static void reach_clipboard_process_pending_save(reach_clipboard_provider *provider)
{
    if (provider == nullptr)
    {
        return;
    }
    reach_clipboard_save_request *request = provider->pending_save;
    provider->pending_save = nullptr;
    if (request == nullptr || provider->save_dialog_open)
    {
        delete request;
        return;
    }
    provider->save_dialog_open = 1;
    std::wstring path;
    int32_t accepted =
        reach_clipboard_prompt_save_path(request->kind == REACH_CLIPBOARD_ITEM_TEXT, &path);
    provider->save_dialog_open = 0;
    if (!accepted || provider->stopped)
    {
        delete request;
        return;
    }
    request->path.swap(path);
    request->ready(request->ready_user, request);
}

static void reach_clipboard_destroy_save_any_thread(reach_clipboard_save_request *request)
{
    delete request;
}

static reach_result reach_clipboard_save_item(reach_clipboard_provider *provider, uint64_t item_id,
                                              reach_clipboard_save_ready_callback ready, void *user)
{
    if (provider == nullptr || item_id == 0 || ready == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (provider->save_dialog_open || provider->pending_save != nullptr)
    {
        return REACH_OK;
    }
    reach_clipboard_payload *payload = reach_clipboard_find_payload(provider, item_id);
    if (payload == nullptr || !reach_clipboard_ensure_window(provider))
    {
        return REACH_ERROR;
    }
    reach_clipboard_save_request *request = new (std::nothrow) reach_clipboard_save_request();
    if (request == nullptr)
    {
        return REACH_ERROR;
    }
    try
    {
        request->kind = payload->kind;
        request->format = payload->format;
        request->bytes = payload->bytes;
        request->ready = ready;
        request->ready_user = user;
    }
    catch (...)
    {
        delete request;
        return REACH_ERROR;
    }
    provider->pending_save = request;
    if (!PostMessageW(provider->window, REACH_CLIPBOARD_SAVE_MESSAGE, 0, 0))
    {
        provider->pending_save = nullptr;
        delete request;
        return REACH_ERROR;
    }
    return REACH_OK;
}

static reach_result reach_clipboard_stop(reach_clipboard_provider *provider)
{
    if (provider == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (provider->window != nullptr)
    {
        RemoveClipboardFormatListener(provider->window);
    }
    provider->callback = nullptr;
    provider->callback_user = nullptr;
    provider->stopped = 1;
    delete provider->pending_save;
    provider->pending_save = nullptr;
    return REACH_OK;
}

static void reach_clipboard_destroy(reach_clipboard_provider *provider)
{
    if (provider == nullptr)
    {
        return;
    }
    reach_clipboard_stop(provider);
    delete provider->pending_save;
    provider->pending_save = nullptr;
    while (!provider->payloads.empty())
    {
        reach_clipboard_release(provider, provider->payloads.back()->id);
    }
    if (provider->window != nullptr)
    {
        DestroyWindow(provider->window);
    }
    delete provider;
}

extern "C" reach_result reach_windows_create_clipboard_provider(reach_clipboard_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_clipboard_provider *provider = new (std::nothrow) reach_clipboard_provider();
    if (provider == nullptr)
    {
        return REACH_ERROR;
    }
    provider->next_id = 0;
    out_port->provider = provider;
    out_port->ops.start = reach_clipboard_start;
    out_port->ops.stop = reach_clipboard_stop;
    out_port->ops.capture_current = reach_clipboard_capture_current;
    out_port->ops.read_text = reach_clipboard_read_text;
    out_port->ops.has_files = reach_clipboard_has_files;
    out_port->ops.restore = reach_clipboard_restore;
    out_port->ops.release = reach_clipboard_release;
    out_port->ops.destroy = reach_clipboard_destroy;
    out_port->ops.set_image = reach_clipboard_set_image;
    out_port->ops.save_item = reach_clipboard_save_item;
    out_port->ops.write_save_on_worker = reach_clipboard_write_save_on_worker;
    out_port->ops.destroy_save_any_thread = reach_clipboard_destroy_save_any_thread;
    return REACH_OK;
}