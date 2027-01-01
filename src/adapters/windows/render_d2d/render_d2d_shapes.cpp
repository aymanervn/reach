#include "render_d2d_internal.h"

#include <algorithm>
#include <math.h>
#include <vector>

static float reach_d2d_clamp01(float value)
{
    return std::max(0.0f, std::min(1.0f, value));
}

static float reach_d2d_smoothstep(float edge0, float edge1, float x)
{
    float t = reach_d2d_clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

static reach_color reach_d2d_bevel_paint_color(const reach_render_command *command,
                                               bool glass_paint_only)
{
    if (glass_paint_only && command->border_bevel != 0 && command->glass.intensity != 0 &&
        command->glass.preset == REACH_GLASS_PRESET_DEFAULT)
    {
        return command->glass.light ? reach_color{1.0f, 1.0f, 1.0f, 1.0f}
                                    : reach_color{0.0f, 0.0f, 0.0f, 1.0f};
    }
    return command->color;
}

static uint32_t reach_d2d_pack_bgra8_premul(float r, float g, float b, float a)
{
    float ca = reach_d2d_clamp01(a);
    uint32_t ba = (uint32_t)lroundf(ca * 255.0f);
    uint32_t br = (uint32_t)lroundf(reach_d2d_clamp01(r) * ca * 255.0f);
    uint32_t bg = (uint32_t)lroundf(reach_d2d_clamp01(g) * ca * 255.0f);
    uint32_t bb = (uint32_t)lroundf(reach_d2d_clamp01(b) * ca * 255.0f);
    return (ba << 24) | (br << 16) | (bg << 8) | bb;
}

static void reach_d2d_composite_white_over(float alpha, float &out_r, float &out_g, float &out_b,
                                           float &out_a)
{
    float sa = reach_d2d_clamp01(alpha);
    if (sa <= 0.0f)
    {
        return;
    }
    float inv = 1.0f - sa;
    float da = out_a;
    float next_a = sa + da * inv;
    out_r = sa + out_r * da * inv;
    out_g = sa + out_g * da * inv;
    out_b = sa + out_b * da * inv;
    out_a = next_a;
    if (out_a > 0.0f)
    {
        out_r /= out_a;
        out_g /= out_a;
        out_b /= out_a;
    }
}

static void reach_d2d_bake_bevel_rect(uint32_t *pixels, UINT bw, UINT bh, int32_t bx0, int32_t by0,
                                      const reach_render_command *command, reach_color paint,
                                      bool draw_paint, bool draw_rim, bool mask_rim_by_body)
{
    const float rx = command->rect.x - (float)bx0;
    const float ry = command->rect.y - (float)by0;
    const float rw = command->rect.width;
    const float rh = command->rect.height;
    const float r = std::clamp(command->radius, 0.0f, std::min(rw, rh) * 0.5f);
    const float cx = rx + rw * 0.5f;
    const float cy = ry + rh * 0.5f;
    const float bx = std::max(0.0f, rw * 0.5f - r);
    const float by = std::max(0.0f, rh * 0.5f - r);
    const float border_px = std::max(1.0f, command->border_width);
    const float dpi = std::max(1.0f, command->border_dpi_scale);
    const float bevel_depth = 5.5f * dpi;
    const float rim_w = border_px * 1.05f;
    const float bevel_falloff_denom = 1.85f * dpi;
    const float margin = ceilf(std::max(r, bevel_depth)) + 2.0f;
    const bool has_fast_interior = bw > 64 && bh > 64 && rw > margin * 2.0f && rh > margin * 2.0f;
    const int32_t ix0 = has_fast_interior ? std::max<int32_t>(0, (int32_t)ceilf(rx + margin)) : 0;
    const int32_t ix1 =
        has_fast_interior ? std::min<int32_t>((int32_t)bw, (int32_t)floorf(rx + rw - margin)) : 0;
    const int32_t iy0 = has_fast_interior ? std::max<int32_t>(0, (int32_t)ceilf(ry + margin)) : 0;
    const int32_t iy1 =
        has_fast_interior ? std::min<int32_t>((int32_t)bh, (int32_t)floorf(ry + rh - margin)) : 0;
    const uint32_t solid_paint =
        draw_paint ? reach_d2d_pack_bgra8_premul(paint.r, paint.g, paint.b, paint.a) : 0;
    for (UINT py = 0; py < bh; ++py)
    {
        uint32_t *row = pixels + (size_t)py * bw;
        const bool in_interior_y = has_fast_interior && (int32_t)py >= iy0 && (int32_t)py < iy1;
        for (UINT px = 0; px < bw; ++px)
        {
            if (in_interior_y && (int32_t)px == ix0 && ix1 > ix0)
            {
                if (draw_paint)
                {
                    std::fill(row + ix0, row + ix1, solid_paint);
                }
                px = (UINT)ix1 - 1;
                continue;
            }
            const float x = (float)px + 0.5f - cx;
            const float y = (float)py + 0.5f - cy;
            const float qx = fabsf(x) - bx;
            const float qy = fabsf(y) - by;
            const float ox = std::max(qx, 0.0f);
            const float oy = std::max(qy, 0.0f);
            const float sdf = hypotf(ox, oy) + std::min(std::max(qx, qy), 0.0f) - r;
            const float body_cov = 1.0f - reach_d2d_smoothstep(-0.5f, 0.5f, sdf);
            if (mask_rim_by_body && body_cov <= 0.0f)
            {
                continue;
            }
            if (!mask_rim_by_body && !draw_paint && draw_rim &&
                (sdf > 1.5f || -sdf >= std::max(bevel_depth, rim_w + 1.0f)))
            {
                continue;
            }
            float out_r = 0.0f;
            float out_g = 0.0f;
            float out_b = 0.0f;
            float out_a = 0.0f;
            if (draw_paint)
            {
                out_r = paint.r;
                out_g = paint.g;
                out_b = paint.b;
                out_a = paint.a;
            }
            if (draw_rim)
            {
                const float d = -sdf;
                float nx = 0.0f;
                float ny = 0.0f;
                if (ox > 0.0f || oy > 0.0f)
                {
                    const float len = hypotf(ox, oy);
                    if (len > 0.0f)
                    {
                        nx = copysignf(ox / len, x);
                        ny = copysignf(oy / len, y);
                    }
                }
                else if (qx > qy)
                {
                    nx = x >= 0.0f ? 1.0f : -1.0f;
                }
                else
                {
                    ny = y >= 0.0f ? 1.0f : -1.0f;
                }
                const float top_w = std::max(0.0f, -ny);
                const float bot_w = std::max(0.0f, ny);
                const float bl_w = std::max(0.0f, -nx * 0.72f + ny * 0.69f);
                const float tr_w = std::max(0.0f, nx * 0.72f - ny * 0.69f);
                if (d >= 0.0f && d < bevel_depth)
                {
                    const float falloff = expf(-d / bevel_falloff_denom);
                    const float bev_a = (0.14f * powf(top_w, 1.3f) + 0.11f * powf(bot_w, 1.4f) +
                                         0.12f * powf(bl_w, 2.2f) + 0.08f * powf(tr_w, 2.2f)) *
                                        falloff * 1.00f;
                    reach_d2d_composite_white_over(bev_a, out_r, out_g, out_b, out_a);
                }
                const float rim_band = 1.0f - reach_d2d_smoothstep(rim_w - 0.35f, rim_w + 0.65f, d);
                const float rim_dir = 0.08f + 0.42f * powf(top_w, 1.25f) +
                                      0.36f * powf(bot_w, 1.30f) + 0.38f * powf(bl_w, 2.0f) +
                                      0.24f * powf(tr_w, 2.0f);
                reach_d2d_composite_white_over(rim_band * rim_dir * 0.40f, out_r, out_g, out_b,
                                               out_a);
            }
            if (mask_rim_by_body)
            {
                out_a *= body_cov;
            }
            row[px] = reach_d2d_pack_bgra8_premul(out_r, out_g, out_b, out_a);
        }
    }
}

static reach_result reach_d2d_draw_notched_bevel_rim(ID2D1RenderTarget *target,
                                                     ID2D1PathGeometry *geometry,
                                                     const reach_render_command *command,
                                                     bool mask_to_geometry)
{
    const float border_px = std::max(1.0f, command->border_width);
    const float dpi = std::max(1.0f, command->border_dpi_scale);
    D2D1_RECT_F bounds =
        D2D1::RectF(command->rect.x, command->rect.y, command->rect.x + command->rect.width,
                    command->rect.y + command->rect.height);
    D2D1_GRADIENT_STOP bevel_stops[3] = {
        {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f)},
        {0.5f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
        {1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.06f)},
    };
    D2D1_GRADIENT_STOP rim_stops[3] = {
        {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f)},
        {0.5f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.05f)},
        {1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f)},
    };
    ComPtr<ID2D1GradientStopCollection> bevel_collection;
    ComPtr<ID2D1GradientStopCollection> rim_collection;
    ComPtr<ID2D1LinearGradientBrush> bevel_brush;
    ComPtr<ID2D1LinearGradientBrush> rim_brush;
    HRESULT hr = target->CreateGradientStopCollection(bevel_stops, 3, &bevel_collection);
    if (SUCCEEDED(hr))
        hr = target->CreateGradientStopCollection(rim_stops, 3, &rim_collection);
    if (SUCCEEDED(hr))
        hr = target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(bounds.left, bounds.top),
                                                D2D1::Point2F(bounds.left, bounds.bottom)),
            bevel_collection.Get(), &bevel_brush);
    if (SUCCEEDED(hr))
        hr = target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(bounds.left, bounds.top),
                                                D2D1::Point2F(bounds.left, bounds.bottom)),
            rim_collection.Get(), &rim_brush);
    if (FAILED(hr))
        return REACH_ERROR;
    ComPtr<ID2D1Layer> layer;
    if (mask_to_geometry)
    {
        hr = target->CreateLayer(nullptr, &layer);
        if (FAILED(hr))
            return REACH_ERROR;
        target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), geometry), layer.Get());
    }
    target->DrawGeometry(geometry, bevel_brush.Get(), 5.0f * dpi);
    target->DrawGeometry(geometry, rim_brush.Get(), border_px * 2.0f);
    if (mask_to_geometry)
    {
        target->PopLayer();
    }
    return REACH_OK;
}

static float reach_d2d_notch_mirror_y(float value, float y, float h, int32_t mirrored)
{
    return mirrored ? (2.0f * y + h - value) : value;
}

reach_result reach_d2d_create_notched_rounded_rect_geometry(ID2D1Factory *factory,
                                                            const reach_render_command *command,
                                                            ID2D1PathGeometry **out_geometry)
{
    if (factory == nullptr || command == nullptr || out_geometry == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    float x = command->rect.x;
    float y = command->rect.y;
    float w = command->rect.width;
    float h = command->rect.height;
    float r = command->radius;
    float notch_width = command->notch_width;
    float notch_height = command->notch_height;
    float notch_center = command->notch_center_x;
    float body_bottom = y + h - notch_height;

    if (r < 0.0f)
    {
        r = 0.0f;
    }
    if (r > w * 0.5f)
    {
        r = w * 0.5f;
    }
    if (r > (h - notch_height) * 0.5f)
    {
        r = (h - notch_height) * 0.5f;
    }
    if (notch_width < 0.0f)
    {
        notch_width = 0.0f;
    }
    if (notch_height < 0.0f)
    {
        notch_height = 0.0f;
    }

    float notch_left = notch_center - notch_width * 0.5f;
    float notch_right = notch_center + notch_width * 0.5f;

    if (notch_left < x + r)
    {
        notch_left = x + r;
    }
    if (notch_right > x + w - r)
    {
        notch_right = x + w - r;
    }

    notch_center = (notch_left + notch_right) * 0.5f;

    const int32_t side_notch = command->notch_side == REACH_NOTCH_SIDE_LEFT ||
                               command->notch_side == REACH_NOTCH_SIDE_RIGHT;
    float body_edge = w;
    if (side_notch)
    {
        float local_center = command->notch_center_x - y;
        if (r > h * 0.5f)
        {
            r = h * 0.5f;
        }
        if (r > (w - notch_height) * 0.5f)
        {
            r = (w - notch_height) * 0.5f;
        }
        float notch_top = local_center - notch_width * 0.5f;
        float notch_bottom = local_center + notch_width * 0.5f;
        if (notch_top < r)
        {
            notch_top = r;
        }
        if (notch_bottom > h - r)
        {
            notch_bottom = h - r;
        }
        if (notch_top > notch_bottom)
        {
            notch_top = notch_bottom = h * 0.5f;
        }
        local_center = (notch_top + notch_bottom) * 0.5f;
        body_edge = w - notch_height;
        notch_left = notch_top;
        notch_right = notch_bottom;
        notch_center = local_center;
    }

    ID2D1PathGeometry *geometry = nullptr;
    ID2D1GeometrySink *sink = nullptr;

    HRESULT hr = factory->CreatePathGeometry(&geometry);

    if (SUCCEEDED(hr))
    {
        hr = geometry->Open(&sink);
    }

    if (SUCCEEDED(hr) && side_notch)
    {
        const int32_t right = command->notch_side == REACH_NOTCH_SIDE_RIGHT;
        auto fx = [&](float value) { return right ? (x + value) : (x + w - value); };
        auto fy = [&](float value) { return y + value; };

        sink->BeginFigure(D2D1::Point2F(fx(0.0f), fy(r)), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(fx(0.0f), fy(h - r)));

        D2D1_ARC_SEGMENT arc = {};
        arc.size = D2D1::SizeF(r, r);
        arc.rotationAngle = 0.0f;
        arc.sweepDirection =
            right ? D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE : D2D1_SWEEP_DIRECTION_CLOCKWISE;
        arc.arcSize = D2D1_ARC_SIZE_SMALL;

        arc.point = D2D1::Point2F(fx(r), fy(h));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(fx(body_edge - r), fy(h)));

        arc.point = D2D1::Point2F(fx(body_edge), fy(h - r));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(fx(body_edge), fy(notch_right)));
        sink->AddLine(D2D1::Point2F(fx(w), fy(notch_center)));
        sink->AddLine(D2D1::Point2F(fx(body_edge), fy(notch_left)));
        sink->AddLine(D2D1::Point2F(fx(body_edge), fy(r)));

        arc.point = D2D1::Point2F(fx(body_edge - r), fy(0.0f));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(fx(r), fy(0.0f)));

        arc.point = D2D1::Point2F(fx(0.0f), fy(r));
        sink->AddArc(arc);

        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        hr = sink->Close();
    }

    if (SUCCEEDED(hr) && !side_notch)
    {
        const int32_t mirrored = command->notch_side == REACH_NOTCH_SIDE_TOP;
        auto fy = [&](float value) { return reach_d2d_notch_mirror_y(value, y, h, mirrored); };

        sink->BeginFigure(D2D1::Point2F(x + r, fy(y)), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(x + w - r, fy(y)));

        D2D1_ARC_SEGMENT arc = {};
        arc.size = D2D1::SizeF(r, r);
        arc.rotationAngle = 0.0f;
        arc.sweepDirection =
            mirrored ? D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE : D2D1_SWEEP_DIRECTION_CLOCKWISE;
        arc.arcSize = D2D1_ARC_SIZE_SMALL;

        arc.point = D2D1::Point2F(x + w, fy(y + r));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(x + w, fy(body_bottom - r)));

        arc.point = D2D1::Point2F(x + w - r, fy(body_bottom));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(notch_right, fy(body_bottom)));
        sink->AddLine(D2D1::Point2F(notch_center, fy(body_bottom + notch_height)));
        sink->AddLine(D2D1::Point2F(notch_left, fy(body_bottom)));
        sink->AddLine(D2D1::Point2F(x + r, fy(body_bottom)));

        arc.point = D2D1::Point2F(x, fy(body_bottom - r));
        sink->AddArc(arc);

        sink->AddLine(D2D1::Point2F(x, fy(y + r)));

        arc.point = D2D1::Point2F(x + r, fy(y));
        sink->AddArc(arc);

        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        hr = sink->Close();
    }

    if (sink != nullptr)
    {
        sink->Release();
    }

    if (FAILED(hr))
    {
        if (geometry != nullptr)
        {
            geometry->Release();
        }
        return REACH_ERROR;
    }

    *out_geometry = geometry;
    return REACH_OK;
}

reach_result reach_d2d_fill_notched_rounded_rect(ID2D1RenderTarget *target,
                                                 const reach_render_command *command,
                                                 bool glass_paint_only)
{
    if (target == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    ID2D1Factory *factory = nullptr;
    target->GetFactory(&factory);
    if (factory == nullptr)
    {
        return REACH_ERROR;
    }

    ID2D1PathGeometry *geometry = nullptr;
    reach_result result =
        reach_d2d_create_notched_rounded_rect_geometry(factory, command, &geometry);
    factory->Release();

    if (result != REACH_OK)
    {
        return result;
    }

    reach_color paint = reach_d2d_bevel_paint_color(command, glass_paint_only);
    ID2D1SolidColorBrush *brush = nullptr;
    HRESULT hr = target->CreateSolidColorBrush(reach_d2d_color(paint), &brush);

    if (SUCCEEDED(hr))
    {
        target->FillGeometry(geometry, brush);
        if (command->border_bevel != 0 && !glass_paint_only)
        {
            result = reach_d2d_draw_notched_bevel_rim(target, geometry, command, true);
        }
    }

    if (brush != nullptr)
    {
        brush->Release();
    }
    geometry->Release();

    if (FAILED(hr))
    {
        return REACH_ERROR;
    }
    return result;
}

reach_result reach_d2d_draw_triangle(ID2D1RenderTarget *target, const reach_render_command *command)
{
    if (target == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    ID2D1SolidColorBrush *brush = nullptr;
    ID2D1Factory *factory = nullptr;
    ID2D1PathGeometry *geometry = nullptr;
    ID2D1GeometrySink *sink = nullptr;

    HRESULT hr = target->CreateSolidColorBrush(reach_d2d_color(command->color), &brush);

    if (SUCCEEDED(hr))
    {
        target->GetFactory(&factory);
        hr = factory != nullptr ? factory->CreatePathGeometry(&geometry) : E_FAIL;
    }

    if (SUCCEEDED(hr))
    {
        hr = geometry->Open(&sink);
    }

    if (SUCCEEDED(hr))
    {
        float x = command->rect.x;
        float y = command->rect.y;
        float w = command->rect.width;
        float h = command->rect.height;

        sink->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(x + w, y));
        sink->AddLine(D2D1::Point2F(x + w * 0.5f, y + h));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);

        hr = sink->Close();
    }

    if (SUCCEEDED(hr))
    {
        target->FillGeometry(geometry, brush);
    }

    if (sink != nullptr)
    {
        sink->Release();
    }
    if (geometry != nullptr)
    {
        geometry->Release();
    }
    if (factory != nullptr)
    {
        factory->Release();
    }
    if (brush != nullptr)
    {
        brush->Release();
    }

    return SUCCEEDED(hr) ? REACH_OK : REACH_ERROR;
}

static HRESULT reach_d2d_create_eased_fade_down_brush(ID2D1RenderTarget *target, D2D1_RECT_F bounds,
                                                      reach_color color, ID2D1Brush **out_brush)
{
    static const float curve[][2] = {{0.000f, 1.000f}, {0.035f, 0.990f}, {0.070f, 0.920f},
                                     {0.303f, 0.720f}, {0.535f, 0.420f}, {0.740f, 0.180f},
                                     {0.888f, 0.060f}, {1.000f, 0.000f}};
    D2D1_GRADIENT_STOP stops[sizeof(curve) / sizeof(curve[0])] = {};
    for (size_t index = 0; index < sizeof(curve) / sizeof(curve[0]); ++index)
    {
        stops[index].position = curve[index][0];
        stops[index].color = D2D1::ColorF(color.r, color.g, color.b, color.a * curve[index][1]);
    }
    ComPtr<ID2D1GradientStopCollection> collection;
    HRESULT hr =
        target->CreateGradientStopCollection(stops, sizeof(curve) / sizeof(curve[0]), &collection);
    ID2D1LinearGradientBrush *brush = nullptr;
    if (SUCCEEDED(hr))
        hr = target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(bounds.left, bounds.top),
                                                D2D1::Point2F(bounds.left, bounds.bottom)),
            collection.Get(), &brush);
    *out_brush = brush;
    return hr;
}

reach_result reach_d2d_fill_rect_or_rounded_rect(ID2D1RenderTarget *target,
                                                 const reach_render_command *command,
                                                 bool glass_paint_only)
{
    if (target == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (command->border_bevel != 0 && command->fill_gradient == REACH_RENDER_FILL_SOLID &&
        (command->corner_mask == 0 || command->corner_mask == REACH_RENDER_CORNER_ALL))
    {
        const int32_t bx0 = (int32_t)floorf(command->rect.x);
        const int32_t by0 = (int32_t)floorf(command->rect.y);
        const int32_t bx1 = (int32_t)ceilf(command->rect.x + command->rect.width);
        const int32_t by1 = (int32_t)ceilf(command->rect.y + command->rect.height);
        if (bx1 <= bx0 || by1 <= by0)
        {
            return REACH_OK;
        }
        const UINT bw = (UINT)(bx1 - bx0);
        const UINT bh = (UINT)(by1 - by0);
        if ((float)bw > REACH_D2D_MAX_SURFACE_DIMENSION ||
            (float)bh > REACH_D2D_MAX_SURFACE_DIMENSION)
        {
            return REACH_ERROR;
        }
        std::vector<uint32_t> pixels((size_t)bw * bh, 0);
        reach_color paint = reach_d2d_bevel_paint_color(command, glass_paint_only);
        reach_d2d_bake_bevel_rect(pixels.data(), bw, bh, bx0, by0, command, paint, true,
                                  !glass_paint_only, true);
        D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        ComPtr<ID2D1Bitmap> bitmap;
        HRESULT hr =
            target->CreateBitmap(D2D1::SizeU(bw, bh), pixels.data(), bw * 4, props, &bitmap);
        if (FAILED(hr))
        {
            return REACH_ERROR;
        }
        D2D1_RECT_F dest = D2D1::RectF((float)bx0, (float)by0, (float)(bx0 + (int32_t)bw),
                                       (float)(by0 + (int32_t)bh));
        target->DrawBitmap(bitmap.Get(), &dest, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        return REACH_OK;
    }

    D2D1_RECT_F bounds =
        D2D1::RectF(command->rect.x, command->rect.y, command->rect.x + command->rect.width,
                    command->rect.y + command->rect.height);

    ID2D1Brush *brush = nullptr;
    HRESULT hr = S_OK;
    if (command->fill_gradient == REACH_RENDER_FILL_EASED_FADE_DOWN)
    {
        hr = reach_d2d_create_eased_fade_down_brush(target, bounds, command->color, &brush);
    }
    else
    {
        ID2D1SolidColorBrush *solid = nullptr;
        hr = target->CreateSolidColorBrush(reach_d2d_color(command->color), &solid);
        brush = solid;
    }

    if (FAILED(hr) || brush == nullptr)
    {
        return REACH_ERROR;
    }

    if (command->fill_gradient == REACH_RENDER_FILL_BORDER_RING)
    {
        ComPtr<ID2D1Factory> factory;
        target->GetFactory(&factory);
        if (factory == nullptr)
        {
            brush->Release();
            return REACH_ERROR;
        }
        D2D1_ROUNDED_RECT outer_rect = D2D1::RoundedRect(bounds, command->radius, command->radius);
        D2D1_ROUNDED_RECT inner_rect =
            D2D1::RoundedRect(D2D1::RectF(command->clip_rect.x, command->clip_rect.y,
                                          command->clip_rect.x + command->clip_rect.width,
                                          command->clip_rect.y + command->clip_rect.height),
                              command->clip_radius, command->clip_radius);
        ComPtr<ID2D1RoundedRectangleGeometry> outer_geometry;
        ComPtr<ID2D1RoundedRectangleGeometry> inner_geometry;
        ComPtr<ID2D1PathGeometry> ring_geometry;
        ComPtr<ID2D1GeometrySink> sink;
        hr = factory->CreateRoundedRectangleGeometry(outer_rect, &outer_geometry);
        if (SUCCEEDED(hr))
            hr = factory->CreateRoundedRectangleGeometry(inner_rect, &inner_geometry);
        if (SUCCEEDED(hr))
            hr = factory->CreatePathGeometry(&ring_geometry);
        if (SUCCEEDED(hr))
            hr = ring_geometry->Open(&sink);
        if (SUCCEEDED(hr))
            hr = outer_geometry->CombineWithGeometry(
                inner_geometry.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.Get());
        if (SUCCEEDED(hr))
            hr = sink->Close();
        if (SUCCEEDED(hr))
            target->FillGeometry(ring_geometry.Get(), brush);
        brush->Release();
        return SUCCEEDED(hr) ? REACH_OK : REACH_ERROR;
    }

    if (command->corner_mask != 0 && command->corner_mask != REACH_RENDER_CORNER_ALL)
    {
        ID2D1Geometry *geometry = nullptr;
        reach_d2d_create_corner_geometry(target, bounds, command->radius, command->corner_mask,
                                         &geometry);
        if (geometry != nullptr)
        {
            target->FillGeometry(geometry, brush);
            geometry->Release();
            brush->Release();
            return REACH_OK;
        }
    }

    D2D1_ROUNDED_RECT rect = D2D1::RoundedRect(bounds, command->radius, command->radius);
    target->FillRoundedRectangle(rect, brush);

    brush->Release();

    return REACH_OK;
}

reach_result reach_d2d_draw_arc_stroke(ID2D1RenderTarget *target,
                                       const reach_render_command *command)
{
    if (target == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    float sweep = command->arc_sweep;
    if (sweep <= 0.0f)
    {
        return REACH_OK;
    }

    float stroke_width = command->stroke_width > 0.0f ? command->stroke_width : 1.0f;
    float rx = command->rect.width * 0.5f;
    float ry = command->rect.height * 0.5f;
    float cx = command->rect.x + rx;
    float cy = command->rect.y + ry;

    ID2D1SolidColorBrush *brush = nullptr;
    HRESULT hr = target->CreateSolidColorBrush(reach_d2d_color(command->color), &brush);
    if (FAILED(hr) || brush == nullptr)
    {
        return REACH_ERROR;
    }

    if (sweep >= 0.999f)
    {
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush, stroke_width);
        brush->Release();
        return REACH_OK;
    }

    ID2D1Factory *factory = nullptr;
    ID2D1PathGeometry *geometry = nullptr;
    ID2D1GeometrySink *sink = nullptr;
    ID2D1StrokeStyle *stroke_style = nullptr;

    target->GetFactory(&factory);
    hr = factory != nullptr ? factory->CreatePathGeometry(&geometry) : E_FAIL;

    if (SUCCEEDED(hr))
    {
        hr = geometry->Open(&sink);
    }

    if (SUCCEEDED(hr))
    {
        const float two_pi = 6.28318530718f;
        float angle = sweep * two_pi;
        D2D1_POINT_2F start = D2D1::Point2F(cx, cy - ry);
        D2D1_POINT_2F end = D2D1::Point2F(cx + rx * sinf(angle), cy - ry * cosf(angle));

        sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);

        D2D1_ARC_SEGMENT arc = {};
        arc.point = end;
        arc.size = D2D1::SizeF(rx, ry);
        arc.rotationAngle = 0.0f;
        arc.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
        arc.arcSize = sweep > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;

        sink->AddArc(arc);
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        hr = sink->Close();
    }

    if (SUCCEEDED(hr))
    {
        D2D1_STROKE_STYLE_PROPERTIES properties = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
        (void)factory->CreateStrokeStyle(properties, nullptr, 0, &stroke_style);
        target->DrawGeometry(geometry, brush, stroke_width, stroke_style);
    }

    if (stroke_style != nullptr)
    {
        stroke_style->Release();
    }
    if (sink != nullptr)
    {
        sink->Release();
    }
    if (geometry != nullptr)
    {
        geometry->Release();
    }
    if (factory != nullptr)
    {
        factory->Release();
    }
    if (brush != nullptr)
    {
        brush->Release();
    }

    return SUCCEEDED(hr) ? REACH_OK : REACH_ERROR;
}

reach_result reach_d2d_draw_clipped_rounded_rect(ID2D1RenderTarget *target,
                                                 const reach_render_command *command)
{
    if (target == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    ID2D1SolidColorBrush *brush = nullptr;
    HRESULT hr = target->CreateSolidColorBrush(reach_d2d_color(command->color), &brush);
    if (FAILED(hr) || brush == nullptr)
    {
        return REACH_ERROR;
    }

    ID2D1Factory *factory = nullptr;
    ID2D1RoundedRectangleGeometry *clip_geometry = nullptr;
    ID2D1Layer *layer = nullptr;

    target->GetFactory(&factory);
    if (factory == nullptr)
    {
        brush->Release();
        return REACH_ERROR;
    }

    D2D1_ROUNDED_RECT clip_rect =
        D2D1::RoundedRect(D2D1::RectF(command->clip_rect.x, command->clip_rect.y,
                                      command->clip_rect.x + command->clip_rect.width,
                                      command->clip_rect.y + command->clip_rect.height),
                          command->clip_radius, command->clip_radius);

    hr = factory->CreateRoundedRectangleGeometry(clip_rect, &clip_geometry);
    if (SUCCEEDED(hr))
    {
        hr = target->CreateLayer(nullptr, &layer);
    }

    if (SUCCEEDED(hr))
    {
        D2D1_LAYER_PARAMETERS parameters =
            D2D1::LayerParameters(D2D1::RectF(command->clip_rect.x, command->clip_rect.y,
                                              command->clip_rect.x + command->clip_rect.width,
                                              command->clip_rect.y + command->clip_rect.height),
                                  clip_geometry);

        target->PushLayer(parameters, layer);

        D2D1_ROUNDED_RECT rect = D2D1::RoundedRect(
            D2D1::RectF(command->rect.x, command->rect.y, command->rect.x + command->rect.width,
                        command->rect.y + command->rect.height),
            command->radius, command->radius);
        target->FillRoundedRectangle(rect, brush);
        target->PopLayer();
    }

    if (layer != nullptr)
    {
        layer->Release();
    }
    if (clip_geometry != nullptr)
    {
        clip_geometry->Release();
    }
    if (factory != nullptr)
    {
        factory->Release();
    }
    if (brush != nullptr)
    {
        brush->Release();
    }

    return SUCCEEDED(hr) ? REACH_OK : REACH_ERROR;
}

reach_result reach_d2d_draw_bevel_rim(ID2D1DeviceContext *context,
                                      const reach_render_command *commands, size_t count,
                                      UINT width, UINT height)
{
    if (context == nullptr || (count > 0 && commands == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }
    context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    if (width == 0 || height == 0)
    {
        return REACH_OK;
    }
    ComPtr<ID2D1Factory> factory;
    context->GetFactory(&factory);
    for (size_t index = 0; index < count; ++index)
    {
        const reach_render_command &command = commands[index];
        if (command.border_bevel == 0)
        {
            continue;
        }
        if (command.type == REACH_RENDER_COMMAND_RECT)
        {
            const int32_t bx0 = std::max<int32_t>(0, (int32_t)floorf(command.rect.x));
            const int32_t by0 = std::max<int32_t>(0, (int32_t)floorf(command.rect.y));
            const int32_t bx1 = std::min<int32_t>(
                (int32_t)width, (int32_t)ceilf(command.rect.x + command.rect.width));
            const int32_t by1 = std::min<int32_t>(
                (int32_t)height, (int32_t)ceilf(command.rect.y + command.rect.height));
            if (bx1 <= bx0 || by1 <= by0)
            {
                continue;
            }
            const UINT bw = (UINT)(bx1 - bx0);
            const UINT bh = (UINT)(by1 - by0);
            std::vector<uint32_t> pixels((size_t)bw * bh, 0);
            reach_d2d_bake_bevel_rect(pixels.data(), bw, bh, bx0, by0, &command, {0, 0, 0, 0},
                                      false, true, false);
            D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            ComPtr<ID2D1Bitmap> bitmap;
            HRESULT hr =
                context->CreateBitmap(D2D1::SizeU(bw, bh), pixels.data(), bw * 4, props, &bitmap);
            if (FAILED(hr))
            {
                return REACH_ERROR;
            }
            D2D1_RECT_F dest = D2D1::RectF((float)bx0, (float)by0, (float)bx1, (float)by1);
            context->DrawBitmap(bitmap.Get(), &dest, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        else if (command.type == REACH_RENDER_COMMAND_NOTCHED_ROUNDED_RECT && factory != nullptr)
        {
            ID2D1PathGeometry *geometry = nullptr;
            reach_result result =
                reach_d2d_create_notched_rounded_rect_geometry(factory.Get(), &command, &geometry);
            if (result != REACH_OK)
            {
                return result;
            }
            result = reach_d2d_draw_notched_bevel_rim(context, geometry, &command, false);
            geometry->Release();
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }
    return REACH_OK;
}

reach_result reach_d2d_draw_line(ID2D1RenderTarget *target, const reach_render_command *command)
{
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(reach_d2d_color(command->color), &brush)))
        return REACH_ERROR;
    ComPtr<ID2D1StrokeStyle> stroke_style;
    if (command->stroke_cap == REACH_RENDER_STROKE_CAP_ROUND)
    {
        ComPtr<ID2D1Factory> factory;
        target->GetFactory(&factory);
        if (factory == nullptr ||
            FAILED(factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,
                                                                          D2D1_CAP_STYLE_ROUND,
                                                                          D2D1_CAP_STYLE_ROUND),
                                              nullptr, 0, &stroke_style)))
            return REACH_ERROR;
    }
    target->DrawLine(D2D1::Point2F(command->rect.x, command->rect.y),
                     D2D1::Point2F(command->rect.x + command->rect.width,
                                   command->rect.y + command->rect.height),
                     brush.Get(), command->stroke_width, stroke_style.Get());
    return REACH_OK;
}
