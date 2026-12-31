#include "setup_ui.h"

#include "setup_resources.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wincodec.h>
#include <windowsx.h>

#include <wrl/client.h>

#include <new>
#include <stdint.h>

using Microsoft::WRL::ComPtr;

static const wchar_t REACH_SETUP_UI_CLASS[] = L"ReachSetupUiWindow";
static const int32_t REACH_SETUP_UI_WIDTH_DIP = 460;
static const UINT REACH_SETUP_UI_ANIMATION_TIMER = 1;
static const UINT REACH_SETUP_UI_ANIMATION_MS = 33;
static const DWORD REACH_SETUP_UI_DWM_DARK_MODE = 20;

enum
{
    REACH_SETUP_UI_EVENT_PROGRESS = 1,
    REACH_SETUP_UI_EVENT_STATE = 2
};

struct setup_ui_hit
{
    int32_t element;
    D2D1_RECT_F rect;
};

struct setup_ui_event
{
    int32_t kind;
    int32_t progress;
    std::wstring status;
    reach_setup_ui_state *state;
};

struct setup_ui_impl
{
    reach_setup_ui *api;
    HWND window;
    reach_setup_ui_state state;
    UINT dpi;

    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteFactory> write_factory;
    ComPtr<IWICImagingFactory> wic_factory;

    ComPtr<IDWriteTextFormat> title_format;
    ComPtr<IDWriteTextFormat> subtitle_format;
    ComPtr<IDWriteTextFormat> heading_format;
    ComPtr<IDWriteTextFormat> body_format;
    ComPtr<IDWriteTextFormat> button_format;

    ComPtr<ID2D1SolidColorBrush> background_brush;
    ComPtr<ID2D1SolidColorBrush> card_brush;
    ComPtr<ID2D1SolidColorBrush> card_border_brush;
    ComPtr<ID2D1SolidColorBrush> text_brush;
    ComPtr<ID2D1SolidColorBrush> secondary_text_brush;
    ComPtr<ID2D1SolidColorBrush> muted_text_brush;
    ComPtr<ID2D1SolidColorBrush> error_text_brush;
    ComPtr<ID2D1SolidColorBrush> accent_brush;
    ComPtr<ID2D1SolidColorBrush> accent_hover_brush;
    ComPtr<ID2D1SolidColorBrush> accent_pressed_brush;
    ComPtr<ID2D1SolidColorBrush> disabled_fill_brush;
    ComPtr<ID2D1SolidColorBrush> disabled_text_brush;
    ComPtr<ID2D1SolidColorBrush> secondary_fill_brush;
    ComPtr<ID2D1SolidColorBrush> secondary_hover_brush;
    ComPtr<ID2D1SolidColorBrush> secondary_pressed_brush;
    ComPtr<ID2D1SolidColorBrush> secondary_border_brush;
    ComPtr<ID2D1SolidColorBrush> checkbox_border_brush;
    ComPtr<ID2D1SolidColorBrush> progress_track_brush;
    ComPtr<ID2D1SolidColorBrush> button_text_brush;

    ComPtr<ID2D1Bitmap> app_icon;
    ComPtr<ID2D1Bitmap> retriever_icon;
    ComPtr<ID2D1Bitmap> shield_icon;

    int32_t hover;
    int32_t pressed;
    std::vector<setup_ui_hit> hits;
};

static D2D1_COLOR_F setup_ui_color(int32_t hex)
{
    return D2D1::ColorF(((hex >> 16) & 0xFF) / 255.0f, ((hex >> 8) & 0xFF) / 255.0f,
                        (hex & 0xFF) / 255.0f);
}

static float setup_ui_scale(const setup_ui_impl *impl, int32_t dips)
{
    return (float)MulDiv(dips, (int32_t)impl->dpi, 96);
}

static int32_t setup_ui_layout(setup_ui_impl *impl, int32_t paint);

static void setup_ui_release_render(setup_ui_impl *impl)
{
    impl->app_icon.Reset();
    impl->retriever_icon.Reset();
    impl->shield_icon.Reset();
    impl->background_brush.Reset();
    impl->card_brush.Reset();
    impl->card_border_brush.Reset();
    impl->text_brush.Reset();
    impl->secondary_text_brush.Reset();
    impl->muted_text_brush.Reset();
    impl->error_text_brush.Reset();
    impl->accent_brush.Reset();
    impl->accent_hover_brush.Reset();
    impl->accent_pressed_brush.Reset();
    impl->disabled_fill_brush.Reset();
    impl->disabled_text_brush.Reset();
    impl->secondary_fill_brush.Reset();
    impl->secondary_hover_brush.Reset();
    impl->secondary_pressed_brush.Reset();
    impl->secondary_border_brush.Reset();
    impl->checkbox_border_brush.Reset();
    impl->progress_track_brush.Reset();
    impl->button_text_brush.Reset();
    impl->target.Reset();
}

static void setup_ui_create_brush(setup_ui_impl *impl, int32_t hex, ID2D1SolidColorBrush **out)
{
    if (impl->target != nullptr)
    {
        (void)impl->target->CreateSolidColorBrush(setup_ui_color(hex), out);
    }
}

static void setup_ui_create_brushes(setup_ui_impl *impl)
{
    setup_ui_create_brush(impl, 0x1C1C1F, &impl->background_brush);
    setup_ui_create_brush(impl, 0x252529, &impl->card_brush);
    setup_ui_create_brush(impl, 0x36363D, &impl->card_border_brush);
    setup_ui_create_brush(impl, 0xF3F3F5, &impl->text_brush);
    setup_ui_create_brush(impl, 0xA8A8B3, &impl->secondary_text_brush);
    setup_ui_create_brush(impl, 0x82828D, &impl->muted_text_brush);
    setup_ui_create_brush(impl, 0xF27474, &impl->error_text_brush);
    setup_ui_create_brush(impl, 0x0078D4, &impl->accent_brush);
    setup_ui_create_brush(impl, 0x1A86DB, &impl->accent_hover_brush);
    setup_ui_create_brush(impl, 0x0063B1, &impl->accent_pressed_brush);
    setup_ui_create_brush(impl, 0x2D2D33, &impl->disabled_fill_brush);
    setup_ui_create_brush(impl, 0x6E6E78, &impl->disabled_text_brush);
    setup_ui_create_brush(impl, 0x2B2B31, &impl->secondary_fill_brush);
    setup_ui_create_brush(impl, 0x35353D, &impl->secondary_hover_brush);
    setup_ui_create_brush(impl, 0x232328, &impl->secondary_pressed_brush);
    setup_ui_create_brush(impl, 0x42424B, &impl->secondary_border_brush);
    setup_ui_create_brush(impl, 0x5A5A66, &impl->checkbox_border_brush);
    setup_ui_create_brush(impl, 0x2E2E35, &impl->progress_track_brush);
    setup_ui_create_brush(impl, 0xFFFFFF, &impl->button_text_brush);
}

static void setup_ui_create_formats(setup_ui_impl *impl)
{
    auto make = [impl](float dips, DWRITE_FONT_WEIGHT weight)
    {
        ComPtr<IDWriteTextFormat> format;
        float size = dips * (float)impl->dpi / 96.0f;
        if (FAILED(impl->write_factory->CreateTextFormat(
                L"Segoe UI Variable Text", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &format)) ||
            format == nullptr)
        {
            (void)impl->write_factory->CreateTextFormat(
                L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"en-us", &format);
        }
        if (format != nullptr)
        {
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        }
        return format;
    };

    impl->title_format = make(20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    impl->subtitle_format = make(12.0f, DWRITE_FONT_WEIGHT_NORMAL);
    impl->heading_format = make(14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    impl->body_format = make(13.0f, DWRITE_FONT_WEIGHT_NORMAL);
    impl->button_format = make(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

static ComPtr<ID2D1Bitmap> setup_ui_bitmap_from_wic(setup_ui_impl *impl, IWICBitmap *wic)
{
    ComPtr<ID2D1Bitmap> bitmap;
    if (impl->target != nullptr && wic != nullptr &&
        FAILED(impl->target->CreateBitmapFromWicBitmap(wic, nullptr, &bitmap)))
    {
        return nullptr;
    }
    return bitmap;
}

static void setup_ui_create_icons(setup_ui_impl *impl)
{
    int32_t icon_size = (int32_t)setup_ui_scale(impl, 32);
    if (icon_size <= 0)
    {
        icon_size = 32;
    }

    HINSTANCE module = impl->api != nullptr ? impl->api->instance : GetModuleHandleW(nullptr);
    HICON app_hicon =
        reinterpret_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(REACH_SETUP_IDI_APP),
                                           IMAGE_ICON, icon_size, icon_size, LR_SHARED));
    if (app_hicon != nullptr && impl->wic_factory != nullptr)
    {
        ComPtr<IWICBitmap> wic;
        if (SUCCEEDED(impl->wic_factory->CreateBitmapFromHICON(app_hicon, &wic)))
        {
            impl->app_icon = setup_ui_bitmap_from_wic(impl, wic.Get());
        }
    }

    HICON retriever_hicon =
        reinterpret_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(REACH_SETUP_IDI_RETRIEVER),
                                           IMAGE_ICON, icon_size, icon_size, LR_SHARED));
    if (retriever_hicon != nullptr && impl->wic_factory != nullptr)
    {
        ComPtr<IWICBitmap> wic;
        if (SUCCEEDED(impl->wic_factory->CreateBitmapFromHICON(retriever_hicon, &wic)))
        {
            impl->retriever_icon = setup_ui_bitmap_from_wic(impl, wic.Get());
        }
    }

    SHSTOCKICONINFO stock = {};
    stock.cbSize = sizeof(stock);
    if (SUCCEEDED(SHGetStockIconInfo(SIID_SHIELD, SHGSI_ICON | SHGSI_SMALLICON, &stock)) &&
        stock.hIcon != nullptr && impl->wic_factory != nullptr)
    {
        ComPtr<IWICBitmap> wic;
        if (SUCCEEDED(impl->wic_factory->CreateBitmapFromHICON(stock.hIcon, &wic)))
        {
            impl->shield_icon = setup_ui_bitmap_from_wic(impl, wic.Get());
        }
        DestroyIcon(stock.hIcon);
    }
}

static void setup_ui_create_target(setup_ui_impl *impl)
{
    RECT client = {};
    GetClientRect(impl->window, &client);
    UINT32 width = (UINT32)(client.right - client.left);
    UINT32 height = (UINT32)(client.bottom - client.top);
    if (width == 0 || height == 0)
    {
        return;
    }

    if (impl->d2d_factory == nullptr)
    {
        ID2D1Factory *factory = nullptr;
        if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)))
        {
            impl->d2d_factory.Attach(factory);
        }
    }
    if (impl->d2d_factory == nullptr)
    {
        return;
    }

    D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties();
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwnd_properties =
        D2D1::HwndRenderTargetProperties(impl->window, D2D1::SizeU(width, height));
    if (FAILED(impl->d2d_factory->CreateHwndRenderTarget(properties, hwnd_properties,
                                                         &impl->target)) ||
        impl->target == nullptr)
    {
        return;
    }

    impl->target->SetDpi(96.0f, 96.0f);
    setup_ui_create_brushes(impl);
    setup_ui_create_icons(impl);
}

static void setup_ui_ensure_resources(setup_ui_impl *impl)
{
    if (impl->target != nullptr)
    {
        return;
    }
    setup_ui_release_render(impl);
    if (impl->title_format == nullptr)
    {
        setup_ui_create_formats(impl);
    }
    setup_ui_create_target(impl);
}

static void setup_ui_resize_window(setup_ui_impl *impl, int32_t center)
{
    int32_t client_width = MulDiv(REACH_SETUP_UI_WIDTH_DIP, (int32_t)impl->dpi, 96);
    int32_t client_height = setup_ui_layout(impl, 0);
    if (client_height <= 0)
    {
        client_height = MulDiv(380, (int32_t)impl->dpi, 96);
    }

    RECT adjusted = {0, 0, client_width, client_height};
    DWORD style = (DWORD)GetWindowLongPtrW(impl->window, GWL_STYLE);
    DWORD ex_style = (DWORD)GetWindowLongPtrW(impl->window, GWL_EXSTYLE);
    AdjustWindowRectExForDpi(&adjusted, style, FALSE, ex_style, impl->dpi);
    int32_t outer_width = adjusted.right - adjusted.left;
    int32_t outer_height = adjusted.bottom - adjusted.top;

    if (center != 0)
    {
        RECT work_area = {};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0))
        {
            SetWindowPos(impl->window, nullptr,
                         work_area.left + ((work_area.right - work_area.left) - outer_width) / 2,
                         work_area.top + ((work_area.bottom - work_area.top) - outer_height) / 2,
                         outer_width, outer_height, SWP_NOZORDER);
            return;
        }
    }

    SetWindowPos(impl->window, nullptr, 0, 0, outer_width, outer_height, SWP_NOMOVE | SWP_NOZORDER);
}

static float setup_ui_text_width(setup_ui_impl *impl, IDWriteTextFormat *format,
                                 const std::wstring &text)
{
    ComPtr<IDWriteTextLayout> layout;
    if (impl->write_factory == nullptr || format == nullptr ||
        FAILED(impl->write_factory->CreateTextLayout(text.c_str(), (UINT32)text.size(), format,
                                                     10000.0f, 10000.0f, &layout)) ||
        layout == nullptr)
    {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics = {};
    layout->GetMetrics(&metrics);
    return metrics.width;
}

static float setup_ui_text_height(setup_ui_impl *impl, IDWriteTextFormat *format,
                                  const std::wstring &text, float max_width)
{
    ComPtr<IDWriteTextLayout> layout;
    if (impl->write_factory == nullptr || format == nullptr || max_width <= 0.0f ||
        FAILED(impl->write_factory->CreateTextLayout(text.c_str(), (UINT32)text.size(), format,
                                                     max_width, 10000.0f, &layout)) ||
        layout == nullptr)
    {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics = {};
    layout->GetMetrics(&metrics);
    return metrics.height;
}

static void setup_ui_draw_text(setup_ui_impl *impl, IDWriteTextFormat *format,
                               const std::wstring &text, float x, float y, float max_width,
                               ID2D1Brush *brush)
{
    if (impl->target == nullptr || format == nullptr || brush == nullptr)
    {
        return;
    }
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(impl->write_factory->CreateTextLayout(text.c_str(), (UINT32)text.size(), format,
                                                     max_width, 10000.0f, &layout)) ||
        layout == nullptr)
    {
        return;
    }
    impl->target->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), brush);
}

static void setup_ui_fill_round(setup_ui_impl *impl, ID2D1Brush *brush, D2D1_RECT_F rect,
                                float radius)
{
    D2D1_ROUNDED_RECT rounded = {rect, radius, radius};
    impl->target->FillRoundedRectangle(rounded, brush);
}

static void setup_ui_stroke_round(setup_ui_impl *impl, ID2D1Brush *brush, D2D1_RECT_F rect,
                                  float radius, float width)
{
    D2D1_ROUNDED_RECT rounded = {rect, radius, radius};
    impl->target->DrawRoundedRectangle(rounded, brush, width);
}

static void setup_ui_draw_icon(setup_ui_impl *impl, ID2D1Bitmap *bitmap, D2D1_RECT_F rect)
{
    if (bitmap != nullptr)
    {
        impl->target->DrawBitmap(bitmap, rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
}

static void setup_ui_draw_checkbox(setup_ui_impl *impl, D2D1_RECT_F box, int32_t checked)
{
    float radius = setup_ui_scale(impl, 4);
    if (checked != 0)
    {
        setup_ui_fill_round(impl, impl->accent_brush.Get(), box, radius);
        D2D1_POINT_2F start = {box.left + (box.right - box.left) * 0.27f,
                               box.top + (box.bottom - box.top) * 0.52f};
        D2D1_POINT_2F bend = {box.left + (box.right - box.left) * 0.44f,
                              box.top + (box.bottom - box.top) * 0.70f};
        D2D1_POINT_2F end = {box.left + (box.right - box.left) * 0.75f,
                             box.top + (box.bottom - box.top) * 0.32f};
        impl->target->DrawLine(start, bend, impl->button_text_brush.Get(), setup_ui_scale(impl, 2));
        impl->target->DrawLine(bend, end, impl->button_text_brush.Get(), setup_ui_scale(impl, 2));
    }
    else
    {
        setup_ui_fill_round(impl, impl->secondary_fill_brush.Get(), box, radius);
        setup_ui_stroke_round(impl, impl->checkbox_border_brush.Get(), box, radius, 1.0f);
    }
}

static int32_t setup_ui_element_enabled(const setup_ui_impl *impl, int32_t element)
{
    if (impl->state.busy != 0)
    {
        return 0;
    }
    if (element == REACH_SETUP_UI_ELEMENT_PRIMARY)
    {
        return impl->state.primary_enabled != 0;
    }
    if (element == REACH_SETUP_UI_ELEMENT_SECONDARY)
    {
        return impl->state.secondary_enabled != 0;
    }
    return 1;
}

static int32_t setup_ui_hit_test(const setup_ui_impl *impl, POINT point)
{
    for (const setup_ui_hit &hit : impl->hits)
    {
        if (point.x >= hit.rect.left && point.x < hit.rect.right && point.y >= hit.rect.top &&
            point.y < hit.rect.bottom)
        {
            return hit.element;
        }
    }
    return REACH_SETUP_UI_ELEMENT_NONE;
}

static void setup_ui_draw_progress(setup_ui_impl *impl, D2D1_RECT_F track)
{
    setup_ui_fill_round(impl, impl->progress_track_brush.Get(), track, 3.0f);
    float track_width = track.right - track.left;
    if (impl->state.progress < 0)
    {
        ULONGLONG tick = GetTickCount64();
        float phase = (float)(tick % 1400) / 1400.0f;
        float fill_width = track_width * 0.35f;
        float x = track.left - fill_width + phase * (track_width + fill_width);
        if (x < track.left)
        {
            fill_width -= track.left - x;
            x = track.left;
        }
        if (x + fill_width > track.right)
        {
            fill_width = track.right - x;
        }
        if (fill_width > 1.0f)
        {
            D2D1_RECT_F fill = {x, track.top, x + fill_width, track.bottom};
            setup_ui_fill_round(impl, impl->accent_brush.Get(), fill, 3.0f);
        }
        return;
    }

    int32_t percent =
        impl->state.progress > 100 ? 100 : (impl->state.progress < 0 ? 0 : impl->state.progress);
    float width = track_width * percent / 100.0f;
    if (width > 1.0f)
    {
        D2D1_RECT_F fill = {track.left, track.top, track.left + width, track.bottom};
        setup_ui_fill_round(impl, impl->accent_brush.Get(), fill, 3.0f);
    }
}

static float setup_ui_measure_button(setup_ui_impl *impl, IDWriteTextFormat *format,
                                     const std::wstring &text, int32_t shield)
{
    float label = setup_ui_text_width(impl, format, text);
    float width = label + setup_ui_scale(impl, 32);
    if (shield != 0 && impl->shield_icon != nullptr)
    {
        width += setup_ui_scale(impl, 20);
    }
    if (width < setup_ui_scale(impl, 96))
    {
        width = setup_ui_scale(impl, 96);
    }
    return width;
}

static void setup_ui_draw_button(setup_ui_impl *impl, int32_t element, D2D1_RECT_F rect,
                                 const std::wstring &text, int32_t enabled, int32_t primary,
                                 int32_t shield)
{
    float radius = setup_ui_scale(impl, 6);
    if (primary != 0)
    {
        ID2D1Brush *fill = impl->accent_brush.Get();
        if (!enabled)
        {
            fill = impl->disabled_fill_brush.Get();
        }
        else if (impl->pressed == element)
        {
            fill = impl->accent_pressed_brush.Get();
        }
        else if (impl->hover == element)
        {
            fill = impl->accent_hover_brush.Get();
        }
        setup_ui_fill_round(impl, fill, rect, radius);
    }
    else
    {
        ID2D1Brush *fill = impl->secondary_fill_brush.Get();
        if (impl->pressed == element)
        {
            fill = impl->secondary_pressed_brush.Get();
        }
        else if (impl->hover == element)
        {
            fill = impl->secondary_hover_brush.Get();
        }
        setup_ui_fill_round(impl, fill, rect, radius);
        setup_ui_stroke_round(impl, impl->secondary_border_brush.Get(), rect, radius, 1.0f);
    }

    ID2D1Brush *text_brush =
        enabled ? impl->button_text_brush.Get() : impl->disabled_text_brush.Get();
    float label_width = setup_ui_text_width(impl, impl->button_format.Get(), text);
    float total = label_width;
    if (shield != 0 && impl->shield_icon != nullptr)
    {
        total += setup_ui_scale(impl, 20);
    }
    float label_x = rect.left + ((rect.right - rect.left) - total) / 2.0f;
    float center_y = (rect.top + rect.bottom) / 2.0f;
    float text_height =
        setup_ui_text_height(impl, impl->button_format.Get(), text, rect.right - rect.left);
    if (shield != 0 && impl->shield_icon != nullptr)
    {
        float icon = setup_ui_scale(impl, 14);
        D2D1_RECT_F icon_rect = {label_x, center_y - icon / 2.0f, label_x + icon,
                                 center_y + icon / 2.0f};
        setup_ui_draw_icon(impl, impl->shield_icon.Get(), icon_rect);
        label_x += setup_ui_scale(impl, 20);
    }
    setup_ui_draw_text(impl, impl->button_format.Get(), text, label_x,
                       center_y - text_height / 2.0f, rect.right - rect.left, text_brush);
}

static int32_t setup_ui_layout(setup_ui_impl *impl, int32_t paint)
{
    if (paint != 0)
    {
        impl->hits.clear();
    }
    if (impl->write_factory == nullptr)
    {
        return 0;
    }

    float width = setup_ui_scale(impl, REACH_SETUP_UI_WIDTH_DIP);
    float margin = setup_ui_scale(impl, 24);
    float y = margin;
    float content_right = width - margin;

    float icon = setup_ui_scale(impl, 32);
    float text_left = margin + icon + setup_ui_scale(impl, 12);
    float header_text_width = content_right - text_left;

    float title_height =
        setup_ui_text_height(impl, impl->title_format.Get(), impl->state.title, header_text_width);
    float subtitle_height = 0.0f;
    if (!impl->state.subtitle.empty())
    {
        subtitle_height = setup_ui_text_height(impl, impl->subtitle_format.Get(),
                                               impl->state.subtitle, header_text_width) +
                          setup_ui_scale(impl, 2);
    }

    if (paint != 0)
    {
        D2D1_RECT_F icon_rect = {margin, y, margin + icon, y + icon};
        setup_ui_draw_icon(impl, impl->app_icon.Get(), icon_rect);
        setup_ui_draw_text(impl, impl->title_format.Get(), impl->state.title, text_left, y,
                           header_text_width, impl->text_brush.Get());
        if (!impl->state.subtitle.empty())
        {
            setup_ui_draw_text(impl, impl->subtitle_format.Get(), impl->state.subtitle, text_left,
                               y + title_height + setup_ui_scale(impl, 2), header_text_width,
                               impl->muted_text_brush.Get());
        }
    }

    float header_height = title_height + subtitle_height;
    if (header_height < icon)
    {
        header_height = icon;
    }
    y += header_height + setup_ui_scale(impl, 20);

    float card_radius = setup_ui_scale(impl, 10);
    float card_pad = setup_ui_scale(impl, 16);
    float box = setup_ui_scale(impl, 18);
    float component_icon = setup_ui_scale(impl, 28);

    for (size_t index = 0; index < impl->state.components.size(); ++index)
    {
        const reach_setup_component &component = impl->state.components[index];
        float row_left = margin + card_pad;
        float check_x = row_left;
        float heading_x = row_left + box + setup_ui_scale(impl, 10);
        if (component.icon != 0 && impl->retriever_icon != nullptr)
        {
            heading_x += component_icon + setup_ui_scale(impl, 10);
        }
        float heading_width = content_right - card_pad - heading_x;
        float heading_height = setup_ui_text_height(impl, impl->heading_format.Get(),
                                                    component.heading, heading_width);
        float desc_x = row_left;
        float desc_width = content_right - card_pad - row_left;
        float desc_height = component.description.empty()
                                ? 0.0f
                                : setup_ui_text_height(impl, impl->body_format.Get(),
                                                       component.description, desc_width);
        float row_height = heading_height;
        if (component.icon != 0 && impl->retriever_icon != nullptr && component_icon > row_height)
        {
            row_height = component_icon;
        }
        if (box > row_height)
        {
            row_height = box;
        }
        float card_height = card_pad + row_height +
                            (desc_height > 0.0f ? setup_ui_scale(impl, 6) + desc_height : 0.0f) +
                            card_pad;

        if (paint != 0)
        {
            D2D1_RECT_F card = {margin, y, content_right, y + card_height};
            setup_ui_fill_round(impl, impl->card_brush.Get(), card, card_radius);
            setup_ui_stroke_round(impl, impl->card_border_brush.Get(), card, card_radius, 1.0f);

            float check_top = y + card_pad + (row_height - box) / 2.0f;
            D2D1_RECT_F check = {check_x, check_top, check_x + box, check_top + box};
            setup_ui_draw_checkbox(impl, check, component.checked != 0);

            if (component.icon != 0 && impl->retriever_icon != nullptr)
            {
                float icon_top = y + card_pad + (row_height - component_icon) / 2.0f;
                D2D1_RECT_F icon_rect = {row_left + box + setup_ui_scale(impl, 10), icon_top,
                                         row_left + box + setup_ui_scale(impl, 10) + component_icon,
                                         icon_top + component_icon};
                setup_ui_draw_icon(impl, impl->retriever_icon.Get(), icon_rect);
            }

            float heading_top = y + card_pad + (row_height - heading_height) / 2.0f;
            setup_ui_draw_text(impl, impl->heading_format.Get(), component.heading, heading_x,
                               heading_top, heading_width, impl->text_brush.Get());
            if (desc_height > 0.0f)
            {
                setup_ui_draw_text(impl, impl->body_format.Get(), component.description, desc_x,
                                   y + card_pad + row_height + setup_ui_scale(impl, 6), desc_width,
                                   impl->secondary_text_brush.Get());
            }
            impl->hits.push_back({REACH_SETUP_UI_ELEMENT_COMPONENT_BASE + (int32_t)index,
                                  {margin, y, content_right, y + card_height}});
        }

        y += card_height + setup_ui_scale(impl, 12);
    }

    for (size_t index = 0; index < impl->state.cards.size(); ++index)
    {
        const reach_setup_card &card = impl->state.cards[index];
        float body_width = content_right - margin - card_pad * 2;
        float heading_height =
            card.heading.empty()
                ? 0.0f
                : setup_ui_text_height(impl, impl->heading_format.Get(), card.heading, body_width);
        float body_height = card.body.empty() ? 0.0f
                                              : setup_ui_text_height(impl, impl->body_format.Get(),
                                                                     card.body, body_width);
        float heading_gap =
            heading_height > 0.0f && body_height > 0.0f ? setup_ui_scale(impl, 6) : 0.0f;
        float card_height = card_pad + heading_height + heading_gap + body_height + card_pad;

        if (paint != 0)
        {
            D2D1_RECT_F rect = {margin, y, content_right, y + card_height};
            setup_ui_fill_round(impl, impl->card_brush.Get(), rect, card_radius);
            setup_ui_stroke_round(impl, impl->card_border_brush.Get(), rect, card_radius, 1.0f);
            if (heading_height > 0.0f)
            {
                setup_ui_draw_text(impl, impl->heading_format.Get(), card.heading,
                                   margin + card_pad, y + card_pad, body_width,
                                   impl->text_brush.Get());
            }
            if (body_height > 0.0f)
            {
                setup_ui_draw_text(impl, impl->body_format.Get(), card.body, margin + card_pad,
                                   y + card_pad + heading_height + heading_gap, body_width,
                                   impl->secondary_text_brush.Get());
            }
        }

        y += card_height + setup_ui_scale(impl, 12);
    }

    if (impl->state.progress_visible != 0)
    {
        D2D1_RECT_F track = {margin, y, content_right, y + setup_ui_scale(impl, 6)};
        if (paint != 0)
        {
            setup_ui_draw_progress(impl, track);
        }
        y = track.bottom + setup_ui_scale(impl, 16);
    }

    if (!impl->state.status.empty())
    {
        float status_width = content_right - margin;
        float status_height =
            setup_ui_text_height(impl, impl->body_format.Get(), impl->state.status, status_width);
        if (paint != 0)
        {
            setup_ui_draw_text(impl, impl->body_format.Get(), impl->state.status, margin, y,
                               status_width,
                               impl->state.status_error != 0 ? impl->error_text_brush.Get()
                                                             : impl->secondary_text_brush.Get());
        }
        y += status_height + setup_ui_scale(impl, 16);
    }

    y += setup_ui_scale(impl, 4);
    float button_height = setup_ui_scale(impl, 34);
    float right = content_right;

    if (!impl->state.primary_text.empty())
    {
        float button_width = setup_ui_measure_button(
            impl, impl->button_format.Get(), impl->state.primary_text, impl->state.primary_shield);
        D2D1_RECT_F rect = {right - button_width, y, right, y + button_height};
        if (paint != 0)
        {
            setup_ui_draw_button(impl, REACH_SETUP_UI_ELEMENT_PRIMARY, rect,
                                 impl->state.primary_text, impl->state.primary_enabled != 0, 1,
                                 impl->state.primary_shield);
            impl->hits.push_back({REACH_SETUP_UI_ELEMENT_PRIMARY, rect});
        }
    }

    if (!impl->state.secondary_text.empty())
    {
        float button_width =
            setup_ui_measure_button(impl, impl->button_format.Get(), impl->state.secondary_text, 0);
        D2D1_RECT_F rect = {margin, y, margin + button_width, y + button_height};
        if (paint != 0)
        {
            setup_ui_draw_button(impl, REACH_SETUP_UI_ELEMENT_SECONDARY, rect,
                                 impl->state.secondary_text, impl->state.secondary_enabled != 0, 0,
                                 0);
            impl->hits.push_back({REACH_SETUP_UI_ELEMENT_SECONDARY, rect});
        }
    }

    y += button_height;
    return (int32_t)(y + margin);
}

static void setup_ui_update_animation_timer(setup_ui_impl *impl)
{
    if (impl->state.progress_visible != 0 && impl->state.progress < 0)
    {
        SetTimer(impl->window, REACH_SETUP_UI_ANIMATION_TIMER, REACH_SETUP_UI_ANIMATION_MS,
                 nullptr);
    }
    else
    {
        KillTimer(impl->window, REACH_SETUP_UI_ANIMATION_TIMER);
    }
}

static void setup_ui_render(setup_ui_impl *impl)
{
    for (int32_t attempt = 0; attempt < 2; ++attempt)
    {
        setup_ui_ensure_resources(impl);
        if (impl->target == nullptr)
        {
            return;
        }

        impl->target->BeginDraw();
        impl->target->Clear(setup_ui_color(0x1C1C1F));
        (void)setup_ui_layout(impl, 1);
        HRESULT status = impl->target->EndDraw();
        if (status == D2DERR_RECREATE_TARGET)
        {
            setup_ui_release_render(impl);
            continue;
        }
        return;
    }
}

static void setup_ui_apply_state(setup_ui_impl *impl)
{
    setup_ui_update_animation_timer(impl);
    setup_ui_resize_window(impl, 0);
    InvalidateRect(impl->window, nullptr, TRUE);
}

static void setup_ui_activate(setup_ui_impl *impl, int32_t element)
{
    if (element >= REACH_SETUP_UI_ELEMENT_COMPONENT_BASE)
    {
        size_t index = (size_t)(element - REACH_SETUP_UI_ELEMENT_COMPONENT_BASE);
        if (index < impl->state.components.size())
        {
            impl->state.components[index].checked =
                impl->state.components[index].checked == 0 ? 1 : 0;
            InvalidateRect(impl->window, nullptr, TRUE);
        }
        if (impl->api->on_click != nullptr)
        {
            impl->api->on_click(impl->api, element, impl->api->user);
        }
        return;
    }

    if (impl->api->on_click != nullptr)
    {
        impl->api->on_click(impl->api, element, impl->api->user);
    }
}

static LRESULT CALLBACK setup_ui_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    setup_ui_impl *impl = reinterpret_cast<setup_ui_impl *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (message)
    {
    case WM_CREATE:
    {
        CREATESTRUCTW *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
        impl = reinterpret_cast<setup_ui_impl *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl));
        impl->window = hwnd;
        impl->api->window = hwnd;
        impl->dpi = GetDpiForWindow(hwnd);
        if (impl->dpi == 0)
        {
            impl->dpi = 96;
        }

        BOOL dark = TRUE;
        (void)DwmSetWindowAttribute(hwnd, REACH_SETUP_UI_DWM_DARK_MODE, &dark, sizeof(dark));

        HICON icon = reinterpret_cast<HICON>(LoadImageW(impl->api->instance,
                                                        MAKEINTRESOURCEW(REACH_SETUP_IDI_APP),
                                                        IMAGE_ICON, 0, 0, LR_SHARED));
        if (icon != nullptr)
        {
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        }

        if (impl->write_factory == nullptr)
        {
            ComPtr<IDWriteFactory> factory;
            (void)DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown **>(factory.ReleaseAndGetAddressOf()));
            impl->write_factory = factory;
        }
        if (impl->wic_factory == nullptr)
        {
            ComPtr<IWICImagingFactory> factory;
            (void)CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   __uuidof(IWICImagingFactory),
                                   reinterpret_cast<void **>(factory.ReleaseAndGetAddressOf()));
            impl->wic_factory = factory;
        }
        setup_ui_create_formats(impl);
        setup_ui_resize_window(impl, 1);
        return 0;
    }
    case WM_DPICHANGED:
    {
        if (impl == nullptr)
        {
            break;
        }
        impl->dpi = LOWORD(wparam);
        setup_ui_release_render(impl);
        impl->title_format.Reset();
        impl->subtitle_format.Reset();
        impl->heading_format.Reset();
        impl->body_format.Reset();
        impl->button_format.Reset();
        setup_ui_create_formats(impl);

        const RECT *suggested = reinterpret_cast<const RECT *>(lparam);
        if (suggested != nullptr)
        {
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER);
        }
        setup_ui_apply_state(impl);
        setup_ui_create_target(impl);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_SIZE:
    {
        if (impl != nullptr && impl->target != nullptr)
        {
            impl->target->Resize(D2D1::SizeU(LOWORD(lparam), HIWORD(lparam)));
        }
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        if (impl == nullptr)
        {
            break;
        }
        PAINTSTRUCT paint = {};
        BeginPaint(hwnd, &paint);
        setup_ui_render(impl);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_TIMER:
    {
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_SETCURSOR:
    {
        if (impl == nullptr)
        {
            break;
        }
        if (LOWORD(lparam) == HTCLIENT)
        {
            POINT point = {};
            GetCursorPos(&point);
            ScreenToClient(hwnd, &point);
            int32_t element = setup_ui_hit_test(impl, point);
            if (element != REACH_SETUP_UI_ELEMENT_NONE &&
                setup_ui_element_enabled(impl, element) != 0)
            {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    }
    case WM_MOUSEMOVE:
    {
        if (impl == nullptr)
        {
            break;
        }
        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        int32_t element = setup_ui_hit_test(impl, point);
        if (impl->state.busy == 0 && element != REACH_SETUP_UI_ELEMENT_NONE &&
            setup_ui_element_enabled(impl, element) == 0)
        {
            element = REACH_SETUP_UI_ELEMENT_NONE;
        }
        if (element != impl->hover)
        {
            impl->hover = element;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        TRACKMOUSEEVENT track = {};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = hwnd;
        (void)TrackMouseEvent(&track);
        return 0;
    }
    case WM_MOUSELEAVE:
    {
        if (impl != nullptr && impl->hover != REACH_SETUP_UI_ELEMENT_NONE)
        {
            impl->hover = REACH_SETUP_UI_ELEMENT_NONE;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        if (impl == nullptr)
        {
            break;
        }
        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        int32_t element = setup_ui_hit_test(impl, point);
        if (element != REACH_SETUP_UI_ELEMENT_NONE && setup_ui_element_enabled(impl, element) != 0)
        {
            impl->pressed = element;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    {
        if (impl == nullptr)
        {
            break;
        }
        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (GetCapture() == hwnd)
        {
            ReleaseCapture();
        }
        int32_t pressed = impl->pressed;
        impl->pressed = REACH_SETUP_UI_ELEMENT_NONE;
        int32_t element = setup_ui_hit_test(impl, point);
        if (pressed != REACH_SETUP_UI_ELEMENT_NONE && element == pressed &&
            setup_ui_element_enabled(impl, element) != 0)
        {
            setup_ui_activate(impl, element);
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_KEYDOWN:
    {
        if (impl == nullptr)
        {
            break;
        }
        if (wparam == VK_ESCAPE && impl->state.busy == 0)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        if (wparam == VK_RETURN && impl->state.busy == 0 && impl->state.primary_enabled != 0 &&
            !impl->state.primary_text.empty())
        {
            setup_ui_activate(impl, REACH_SETUP_UI_ELEMENT_PRIMARY);
            return 0;
        }
        break;
    }
    case WM_APP:
    {
        if (impl == nullptr)
        {
            break;
        }
        setup_ui_event *event = reinterpret_cast<setup_ui_event *>(lparam);
        if (event != nullptr)
        {
            if (event->kind == REACH_SETUP_UI_EVENT_PROGRESS)
            {
                int32_t status_changed = impl->state.status != event->status;
                impl->state.progress_visible = 1;
                impl->state.progress = event->progress;
                impl->state.status = event->status;
                delete event;
                setup_ui_update_animation_timer(impl);
                if (status_changed != 0)
                {
                    setup_ui_resize_window(impl, 0);
                }
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            else if (event->kind == REACH_SETUP_UI_EVENT_STATE)
            {
                reach_setup_ui_state *state = event->state;
                if (state != nullptr)
                {
                    impl->state = *state;
                    if (impl->api != nullptr)
                    {
                        impl->api->phase = impl->state.phase;
                    }
                    delete state;
                }
                delete event;
                setup_ui_apply_state(impl);
                if (impl->state.close_when_set != 0)
                {
                    DestroyWindow(hwnd);
                }
            }
            else
            {
                delete event;
            }
        }
        return 0;
    }
    case WM_CLOSE:
    {
        if (impl != nullptr && impl->state.busy != 0)
        {
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_DESTROY:
    {
        if (impl != nullptr)
        {
            KillTimer(hwnd, REACH_SETUP_UI_ANIMATION_TIMER);
            if (impl->api != nullptr)
            {
                impl->api->window = nullptr;
            }
            setup_ui_release_render(impl);
            delete impl;
        }
        PostQuitMessage(0);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

int32_t reach_setup_ui_run(reach_setup_ui *ui)
{
    if (ui == nullptr || ui->initial_state == nullptr)
    {
        return 1;
    }

    BOOL com_initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));

    setup_ui_impl *impl = new (std::nothrow) setup_ui_impl();
    if (impl == nullptr)
    {
        if (com_initialized)
        {
            CoUninitialize();
        }
        return 1;
    }
    impl->api = ui;
    impl->dpi = 96;
    impl->hover = REACH_SETUP_UI_ELEMENT_NONE;
    impl->pressed = REACH_SETUP_UI_ELEMENT_NONE;
    impl->state = *ui->initial_state;
    ui->phase = impl->state.phase;

    HICON class_icon = reinterpret_cast<HICON>(LoadImageW(
        ui->instance, MAKEINTRESOURCEW(REACH_SETUP_IDI_APP), IMAGE_ICON, 0, 0, LR_SHARED));

    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = setup_ui_window_proc;
    window_class.hInstance = ui->instance;
    window_class.hIcon = class_icon != nullptr ? class_icon : LoadIconW(nullptr, IDI_APPLICATION);
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hbrBackground = nullptr;
    window_class.lpszClassName = REACH_SETUP_UI_CLASS;
    if (RegisterClassExW(&window_class) == 0)
    {
        delete impl;
        if (com_initialized)
        {
            CoUninitialize();
        }
        return 1;
    }

    HWND hwnd = CreateWindowExW(0, window_class.lpszClassName, L"Reach",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT,
                                CW_USEDEFAULT, 0, 0, nullptr, nullptr, ui->instance, impl);
    if (hwnd == nullptr)
    {
        UnregisterClassW(window_class.lpszClassName, ui->instance);
        delete impl;
        if (com_initialized)
        {
            CoUninitialize();
        }
        return 1;
    }

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG message = {};
    while (message.message != WM_QUIT)
    {
        if (!GetMessageW(&message, nullptr, 0, 0))
        {
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (com_initialized)
    {
        CoUninitialize();
    }
    UnregisterClassW(window_class.lpszClassName, ui->instance);
    return 0;
}

void reach_setup_ui_set_state(reach_setup_ui *ui, const reach_setup_ui_state *state)
{
    if (ui == nullptr || ui->window == nullptr || state == nullptr)
    {
        return;
    }
    setup_ui_event *event = new (std::nothrow) setup_ui_event();
    if (event == nullptr)
    {
        return;
    }
    event->kind = REACH_SETUP_UI_EVENT_STATE;
    event->state = new (std::nothrow) reach_setup_ui_state(*state);
    if (event->state == nullptr)
    {
        delete event;
        return;
    }
    if (!PostMessageW(ui->window, WM_APP, 0, reinterpret_cast<LPARAM>(event)))
    {
        delete event->state;
        delete event;
    }
}

void reach_setup_ui_post_progress(reach_setup_ui *ui, int32_t percent, const wchar_t *status)
{
    if (ui == nullptr || ui->window == nullptr)
    {
        return;
    }
    setup_ui_event *event = new (std::nothrow) setup_ui_event();
    if (event == nullptr)
    {
        return;
    }
    event->kind = REACH_SETUP_UI_EVENT_PROGRESS;
    event->progress = percent;
    if (status != nullptr)
    {
        event->status = status;
    }
    if (!PostMessageW(ui->window, WM_APP, 0, reinterpret_cast<LPARAM>(event)))
    {
        delete event;
    }
}

void reach_setup_ui_post_state(reach_setup_ui *ui, reach_setup_ui_state *state)
{
    if (ui == nullptr || ui->window == nullptr || state == nullptr)
    {
        return;
    }
    reach_setup_ui_set_state(ui, state);
    delete state;
}