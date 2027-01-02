#include "reach/core/theme.h"
#include "reach/support/util.h"
#include "theme_palette.h"

#include <math.h>

#define REACH_SHADOW_AMBIENT                                                                       \
    {.offset_x = 0.0f, .offset_y = 0.0f, .blur = 5.0f, .color = REACH_PURE_BLACK(0.30f)}

#define REACH_DARK_SHADOW_MEDIUM                                                                   \
    {.offset_x = 0.0f, .offset_y = 0.17f, .blur = 5.33f, .color = REACH_PURE_BLACK(0.48f)}
#define REACH_DARK_SHADOW_SEMI_STRONG                                                              \
    {.offset_x = 0.0f, .offset_y = 0.33f, .blur = 5.67f, .color = REACH_PURE_BLACK(0.67f)}
#define REACH_DARK_SHADOW_STRONG                                                                   \
    {.offset_x = 0.0f, .offset_y = 0.5f, .blur = 6.0f, .color = REACH_PURE_BLACK(0.85f)}

#define REACH_LIGHT_SHADOW_MEDIUM                                                                  \
    {.offset_x = 0.0f, .offset_y = 0.17f, .blur = 5.33f, .color = REACH_PURE_WHITE(0.50f)}
#define REACH_LIGHT_SHADOW_SEMI_STRONG                                                             \
    {.offset_x = 0.0f, .offset_y = 0.33f, .blur = 5.67f, .color = REACH_PURE_WHITE(0.70f)}
#define REACH_LIGHT_SHADOW_STRONG                                                                  \
    {.offset_x = 0.0f, .offset_y = 0.5f, .blur = 6.0f, .color = REACH_PURE_WHITE(0.90f)}

static const reach_theme reach_theme_dark = {
    .mode = REACH_THEME_MODE_DARK,
    .glass = {.intensity = REACH_GLASS_INTENSITY_DEFAULT,
              .preset = REACH_GLASS_PRESET_DEFAULT,
              .light = 0},
    .liquid_glass = {.intensity = REACH_GLASS_INTENSITY_DEFAULT,
                     .preset = REACH_GLASS_PRESET_LIQUID,
                     .light = 0},

    .text = {.primary = REACH_DARK_TEXT_PRIMARY,
             .secondary = REACH_DARK_TEXT_SECONDARY,
             .tertiary = REACH_DARK_TEXT_TERTIARY,
             .quaternary = REACH_DARK_TEXT_QUATERNARY,
             .inverse = REACH_LIGHT_TEXT_PRIMARY},
    .surface = {.base = REACH_DARK_SURFACE_BASE(1.0f),
                .base_translucent = REACH_DARK_SURFACE_BASE(REACH_SURFACE_TRANSLUCENT_OPACITY),
                .raised = REACH_DARK_SURFACE_RAISED(1.0f),
                .card = REACH_DARK_SURFACE_ELEVATED(1.0f),
                .item = REACH_DARK_SURFACE_ELEVATED(1.0f),
                .well = REACH_DARK_SURFACE_ELEVATED(1.0f)},
    .fill = {.primary = REACH_FILL(REACH_DARK_FILL_PRIMARY),
             .secondary = REACH_FILL(REACH_DARK_FILL_SECONDARY),
             .tertiary = REACH_FILL(REACH_DARK_FILL_TERTIARY)},
    .status = {.success = REACH_GREEN_BRIGHT(1.0f), .error = REACH_RED_BRIGHT(1.0f)},
    .status_fill = {.success = REACH_GREEN_DEEP(1.0f),
                    .error = REACH_RED_DEEP(1.0f),
                    .warning = REACH_YELLOW_DEEP(1.0f),
                    .info = REACH_BLUE_DEEP(1.0f)},
    .accent = {.fill = REACH_BLUE_DEEP(1.0f),
               .text = REACH_BLUE_BRIGHT(1.0f),
               .tint = REACH_BLUE_DEEP(REACH_ACCENT_TINT),
               .selection = REACH_BLUE_DEEP(REACH_ACCENT_SELECTION),
               .faint = REACH_BLUE_DEEP(REACH_ACCENT_FAINT),
               .text_tint = REACH_BLUE_BRIGHT(REACH_ACCENT_TINT),
               .text_muted = REACH_BLUE_BRIGHT(REACH_ACCENT_MUTED),
               .surface = REACH_DARK_SURFACE_RAISED(1.0f),
               .tint_amount = REACH_ACCENT_TINT},
    .border = REACH_DARK_BORDER(1.0f),
    .divider = REACH_DARK_DIVIDER(1.0f),
    .on_color = REACH_PURE_WHITE(1.0f),
    .danger = REACH_RED_DEEP(1.0f),
    .pressed_overlay = REACH_PURE_BLACK(0.12f),
    .artwork_scrim = REACH_DARK_SURFACE_BASE(0.35f),
    .shadow = REACH_SHADOW_AMBIENT,

    .top_bar_text_shadow = REACH_DARK_SHADOW_MEDIUM,
    .top_bar_transparent_text_secondary = REACH_DARK_TEXT_TOP_BAR_SECONDARY,
    .top_bar_transparent_scrim = REACH_DARK_SURFACE_BASE(0.58f),
    .dock_fallback_icon_background = REACH_PURE_WHITE(0.80f),
    .bar_fallback_icon_text = REACH_LIGHT_TEXT_PRIMARY,
    .widgets_artwork_overlay = REACH_DARK_SURFACE_RAISED(0.48f),
    .screenshot_scrim = REACH_PURE_BLACK(0.45f),
    .screenshot_label_background = REACH_DARK_SURFACE_BASE(0.92f),
    .settings_background = REACH_DARK_SURFACE_BASE(1.0f),
    .settings_window_minimize_hover_background = REACH_YELLOW_BRIGHT(1.0f),
    .settings_avatar_border = REACH_DARK_SURFACE_ELEVATED(1.0f),
};

static const reach_theme reach_theme_light = {
    .mode = REACH_THEME_MODE_LIGHT,
    .glass = {.intensity = REACH_GLASS_INTENSITY_DEFAULT,
              .preset = REACH_GLASS_PRESET_DEFAULT,
              .light = 1},
    .liquid_glass = {.intensity = REACH_GLASS_INTENSITY_DEFAULT,
                     .preset = REACH_GLASS_PRESET_LIQUID,
                     .light = 1},

    .text = {.primary = REACH_LIGHT_TEXT_PRIMARY,
             .secondary = REACH_LIGHT_TEXT_SECONDARY,
             .tertiary = REACH_LIGHT_TEXT_TERTIARY,
             .quaternary = REACH_LIGHT_TEXT_QUATERNARY,
             .inverse = REACH_DARK_TEXT_PRIMARY},
    .surface = {.base = REACH_LIGHT_SURFACE_BASE(1.0f),
                .base_translucent = REACH_LIGHT_SURFACE_BASE(REACH_SURFACE_TRANSLUCENT_OPACITY),
                .raised = REACH_LIGHT_SURFACE_BASE(1.0f),
                .card = REACH_LIGHT_SURFACE_BASE(1.0f),
                .item = REACH_LIGHT_SURFACE_RAISED(1.0f),
                .well = REACH_LIGHT_SURFACE_ELEVATED(1.0f)},
    .fill = {.primary = REACH_FILL(REACH_LIGHT_FILL_PRIMARY),
             .secondary = REACH_FILL(REACH_LIGHT_FILL_SECONDARY),
             .tertiary = REACH_FILL(REACH_LIGHT_FILL_TERTIARY)},
    .status = {.success = REACH_GREEN_INK(1.0f), .error = REACH_RED_INK(1.0f)},
    .status_fill = {.success = REACH_GREEN_BRIGHT(1.0f),
                    .error = REACH_RED_BRIGHT(1.0f),
                    .warning = REACH_YELLOW_BRIGHT(1.0f),
                    .info = REACH_BLUE_BRIGHT(1.0f)},
    .accent = {.fill = REACH_BLUE_BRIGHT(1.0f),
               .text = REACH_BLUE_DEEP(1.0f),
               .tint = REACH_BLUE_BRIGHT(REACH_ACCENT_TINT),
               .selection = REACH_BLUE_BRIGHT(REACH_ACCENT_SELECTION),
               .faint = REACH_BLUE_BRIGHT(REACH_ACCENT_FAINT),
               .text_tint = REACH_BLUE_DEEP(REACH_ACCENT_TINT),
               .text_muted = REACH_BLUE_DEEP(REACH_ACCENT_MUTED),
               .surface = REACH_LIGHT_SURFACE_BASE(1.0f),
               .tint_amount = REACH_ACCENT_TINT},
    .border = REACH_LIGHT_BORDER(1.0f),
    .divider = REACH_LIGHT_DIVIDER(1.0f),
    .on_color = REACH_PURE_WHITE(1.0f),
    .danger = REACH_RED_DEEP(1.0f),
    .pressed_overlay = REACH_PURE_BLACK(0.12f),
    .artwork_scrim = REACH_LIGHT_SURFACE_RAISED(0.35f),
    .shadow = REACH_SHADOW_AMBIENT,

    .top_bar_text_shadow = REACH_LIGHT_SHADOW_MEDIUM,
    .top_bar_transparent_text_secondary = REACH_LIGHT_TEXT_TOP_BAR_SECONDARY,
    .top_bar_transparent_scrim = REACH_LIGHT_SURFACE_BASE(0.58f),
    .dock_fallback_icon_background = REACH_LIGHT_SURFACE_RAISED(0.80f),
    .bar_fallback_icon_text = REACH_LIGHT_TEXT_PRIMARY,
    .widgets_artwork_overlay = REACH_LIGHT_SURFACE_BASE(0.48f),
    .screenshot_scrim = REACH_PURE_BLACK(0.45f),
    .screenshot_label_background = REACH_LIGHT_SURFACE_BASE(0.92f),
    .settings_background = REACH_LIGHT_SURFACE_RAISED(1.0f),
    .settings_window_minimize_hover_background = REACH_YELLOW_DEEP(1.0f),
    .settings_avatar_border = REACH_LIGHT_SURFACE_BASE(1.0f),
};

static float reach_theme_min(float a, float b)
{
    return a < b ? a : b;
}

const reach_theme *reach_theme_for_mode(reach_theme_mode mode)
{
    return mode == REACH_THEME_MODE_LIGHT ? &reach_theme_light : &reach_theme_dark;
}

static const reach_accent_pair reach_accent_presets[REACH_ACCENT_PRESET_COUNT] = {
    [REACH_ACCENT_PRESET_BLUE] = {REACH_BLUE_DEEP(1.0f), REACH_BLUE_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_CYAN] = {REACH_CYAN_DEEP(1.0f), REACH_CYAN_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_TEAL] = {REACH_TEAL_DEEP(1.0f), REACH_TEAL_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_GREEN] = {REACH_GREEN_DEEP(1.0f), REACH_GREEN_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_PURPLE] = {REACH_PURPLE_DEEP(1.0f), REACH_PURPLE_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_LAVENDER] = {REACH_LAVENDER_DEEP(1.0f), REACH_LAVENDER_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_ORANGE] = {REACH_ORANGE_DEEP(1.0f), REACH_ORANGE_BRIGHT(1.0f)},
    [REACH_ACCENT_PRESET_RED] = {REACH_RED_DEEP(1.0f), REACH_RED_BRIGHT(1.0f)},
};

reach_accent_preset reach_accent_preset_clamp(int32_t preset)
{
    return preset >= 0 && preset < REACH_ACCENT_PRESET_COUNT ? (reach_accent_preset)preset
                                                             : REACH_ACCENT_PRESET_DEFAULT;
}

reach_accent_pair reach_accent_preset_pair(reach_accent_preset preset)
{
    return reach_accent_presets[reach_accent_preset_clamp((int32_t)preset)];
}

static float reach_theme_linear_channel(float channel)
{
    return channel <= 0.04045f ? channel / 12.92f : powf((channel + 0.055f) / 1.055f, 2.4f);
}

static float reach_theme_luminance(reach_color color)
{
    return 0.2126f * reach_theme_linear_channel(color.r) +
           0.7152f * reach_theme_linear_channel(color.g) +
           0.0722f * reach_theme_linear_channel(color.b);
}

static float reach_theme_contrast(reach_color a, reach_color b)
{
    float first = reach_theme_luminance(a) + 0.05f;
    float second = reach_theme_luminance(b) + 0.05f;
    return first > second ? first / second : second / first;
}

static int32_t reach_theme_contrast_met(reach_color color, reach_color reference)
{
    return reach_theme_contrast(color, reference) >= REACH_THEME_ACCENT_CONTRAST;
}

static reach_color reach_theme_meet_contrast(reach_color color, reach_color reference,
                                             reach_color toward)
{
    color.a = 1.0f;
    if (reach_theme_contrast_met(color, reference))
    {
        return color;
    }
    float low = 0.0f;
    float high = 1.0f;
    for (int32_t step = 0; step < 24; ++step)
    {
        float middle = (low + high) * 0.5f;
        if (reach_theme_contrast_met(reach_theme_color_mix(color, toward, middle), reference))
        {
            high = middle;
        }
        else
        {
            low = middle;
        }
    }
    return reach_theme_color_mix(color, toward, high);
}

static int32_t reach_theme_color_close(reach_color a, reach_color b)
{
    const float tolerance = 0.5f / 255.0f;
    return fabsf(a.r - b.r) <= tolerance && fabsf(a.g - b.g) <= tolerance &&
           fabsf(a.b - b.b) <= tolerance && fabsf(a.a - b.a) <= tolerance;
}

int32_t reach_theme_is_neutral_border(reach_color color)
{
    if (color.a <= 0.0f)
    {
        return 0;
    }
    const reach_color opaque = {color.r, color.g, color.b, 1.0f};
    return reach_theme_color_close(opaque, (reach_color)REACH_DARK_BORDER(1.0f)) ||
           reach_theme_color_close(opaque, (reach_color)REACH_LIGHT_BORDER(1.0f));
}

void reach_theme_resolve(reach_theme_mode mode, const reach_accent_pair *accent,
                         reach_theme *out_theme)
{
    if (out_theme == 0)
    {
        return;
    }
    *out_theme = *reach_theme_for_mode(mode);
    reach_accent_pair pair =
        accent != 0 ? *accent : reach_accent_preset_pair(REACH_ACCENT_PRESET_DEFAULT);
    const reach_color black = REACH_PURE_BLACK(1.0f);
    const reach_color white = REACH_PURE_WHITE(1.0f);
    const int32_t light = mode == REACH_THEME_MODE_LIGHT;
    const reach_color surface = light ? (reach_color)REACH_LIGHT_SURFACE_ELEVATED(1.0f)
                                      : (reach_color)REACH_DARK_SURFACE_ELEVATED(1.0f);
    reach_color fill = reach_theme_meet_contrast(light ? pair.bright : pair.deep,
                                                 out_theme->text.primary, light ? white : black);
    reach_color text =
        reach_theme_meet_contrast(light ? pair.deep : pair.bright, surface, light ? black : white);
    reach_theme_accent *resolved = &out_theme->accent;
    resolved->fill = fill;
    resolved->text = text;
    resolved->tint = reach_theme_color_alpha(fill, REACH_ACCENT_TINT);
    resolved->selection = reach_theme_color_alpha(fill, REACH_ACCENT_SELECTION);
    resolved->faint = reach_theme_color_alpha(fill, REACH_ACCENT_FAINT);
    resolved->text_tint = reach_theme_color_alpha(text, REACH_ACCENT_TINT);
    resolved->text_muted = reach_theme_color_alpha(text, REACH_ACCENT_MUTED);
    resolved->surface = reach_theme_color_mix(out_theme->surface.raised, fill, REACH_ACCENT_FAINT);
    out_theme->settings_avatar_border =
        reach_theme_color_mix(out_theme->surface.card, text, REACH_ACCENT_MUTED);
    const reach_accent_pair blue = reach_accent_preset_pair(REACH_ACCENT_PRESET_BLUE);
    const reach_theme_accent *base = &reach_theme_for_mode(mode)->accent;
    REACH_ASSERT(!reach_theme_color_close(pair.deep, blue.deep) ||
                 !reach_theme_color_close(pair.bright, blue.bright) ||
                 (reach_theme_color_close(resolved->fill, base->fill) &&
                  reach_theme_color_close(resolved->text, base->text) &&
                  reach_theme_color_close(resolved->tint, base->tint) &&
                  reach_theme_color_close(resolved->selection, base->selection) &&
                  reach_theme_color_close(resolved->faint, base->faint) &&
                  reach_theme_color_close(resolved->text_tint, base->text_tint) &&
                  reach_theme_color_close(resolved->text_muted, base->text_muted)));
    out_theme->glass.light = light ? 1 : 0;
    out_theme->liquid_glass.light = light ? 1 : 0;
}

reach_glass_properties reach_glass_resolve_properties(reach_glass glass)
{
    reach_glass_properties props = {1.0f, 1.0f, 0.0f, 0.0f};
    if (glass.intensity <= 0)
    {
        return props;
    }
    const int32_t light = glass.light != 0;
    if (glass.preset == REACH_GLASS_PRESET_LIQUID)
    {
        props.luma_scale = light ? 0.30f : 1.00f;
        props.chroma_scale = light ? 1.45f : 1.65f;
        props.offset = light ? 0.70f : 0.00f;
        props.backdrop_weight = 1.0f;
        return props;
    }
    props.luma_scale = light ? 0.28f : 0.30f;
    props.chroma_scale = light ? 1.60f : 1.55f;
    props.offset = light ? 0.72f : 0.00f;
    const float default_weight = light ? 0.52f : 0.58f;
    const float maximum_weight = light ? 0.65f : 0.72f;
    const float default_intensity = (float)REACH_GLASS_INTENSITY_DEFAULT;
    const float intensity_span = (float)(REACH_GLASS_INTENSITY_MAX - REACH_GLASS_INTENSITY_DEFAULT);
    float intensity = (float)glass.intensity;
    if (intensity > (float)REACH_GLASS_INTENSITY_MAX)
    {
        intensity = (float)REACH_GLASS_INTENSITY_MAX;
    }
    props.backdrop_weight = intensity <= default_intensity
                                ? default_weight * intensity / default_intensity
                                : default_weight + (maximum_weight - default_weight) *
                                                       (intensity - default_intensity) /
                                                       intensity_span;
    return props;
}

float reach_glass_backdrop_weight(reach_glass glass)
{
    return reach_glass_resolve_properties(glass).backdrop_weight;
}

reach_color reach_theme_color_alpha(reach_color color, float alpha)
{
    color.a = alpha;
    return color;
}

reach_color reach_theme_color_mix(reach_color from, reach_color to, float t)
{
    reach_color color;
    color.r = from.r + (to.r - from.r) * t;
    color.g = from.g + (to.g - from.g) * t;
    color.b = from.b + (to.b - from.b) * t;
    color.a = from.a + (to.a - from.a) * t;
    return color;
}

static float reach_shadow_ceil(float value)
{
    float truncated = (float)(int)value;
    return value > truncated ? truncated + 1.0f : truncated;
}

static float reach_shadow_edge(float extent, float offset)
{
    float edge = extent - offset;
    return edge > 0.0f ? reach_shadow_ceil(edge) : 0.0f;
}

float reach_theme_shadow_extent(const reach_shadow *shadow, float dpi_scale)
{
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    float sigma = (shadow != 0 ? shadow->blur : 0.0f) * scale * 0.5f;
    return sigma * 3.0f;
}

float reach_theme_shadow_visible_extent(const reach_shadow *shadow, float dpi_scale)
{
    float extent = reach_theme_shadow_extent(shadow, dpi_scale);
    if (shadow == 0 || extent <= 0.0f || shadow->color.a * 0.5f <= 1.0f / 255.0f)
    {
        return 0.0f;
    }
    float spread = extent / 3.0f * 1.41421356f;
    float visible = 0.0f;
    float hidden = extent;
    for (int32_t step = 0; step < 24; ++step)
    {
        float distance = (visible + hidden) * 0.5f;
        if (shadow->color.a * 0.5f * erfcf(distance / spread) > 1.0f / 255.0f)
        {
            visible = distance;
        }
        else
        {
            hidden = distance;
        }
    }
    return hidden;
}

reach_shadow_pad reach_theme_shadow_pad(const reach_shadow *shadow, float dpi_scale)
{
    reach_shadow_pad pad = {0.0f, 0.0f, 0.0f, 0.0f};
    if (shadow == 0 || shadow->color.a <= 0.0f)
    {
        return pad;
    }

    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    float extent = reach_theme_shadow_extent(shadow, dpi_scale);
    float offset_x = shadow->offset_x * scale;
    float offset_y = shadow->offset_y * scale;

    pad.left = reach_shadow_edge(extent, offset_x);
    pad.right = reach_shadow_edge(extent, -offset_x);
    pad.top = reach_shadow_edge(extent, offset_y);
    pad.bottom = reach_shadow_edge(extent, -offset_y);
    return pad;
}

reach_shadow_pad reach_ambient_shadow_pad(float dpi_scale)
{
    static const reach_shadow ambient = REACH_SHADOW_AMBIENT;
    return reach_theme_shadow_pad(&ambient, dpi_scale);
}
