#ifndef REACH_THEME_H
#define REACH_THEME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_color
    {
        float r;
        float g;
        float b;
        float a;
    } reach_color;

    typedef enum reach_theme_mode
    {
        REACH_THEME_MODE_DARK = 0,
        REACH_THEME_MODE_LIGHT = 1,
    } reach_theme_mode;

    typedef struct reach_shadow
    {
        float offset_x;
        float offset_y;
        float blur;
        reach_color color;
    } reach_shadow;

    typedef struct reach_shadow_pad
    {
        float left;
        float top;
        float right;
        float bottom;
    } reach_shadow_pad;

    typedef enum reach_accent_preset
    {
        REACH_ACCENT_PRESET_BLUE = 0,
        REACH_ACCENT_PRESET_CYAN,
        REACH_ACCENT_PRESET_TEAL,
        REACH_ACCENT_PRESET_GREEN,
        REACH_ACCENT_PRESET_PURPLE,
        REACH_ACCENT_PRESET_LAVENDER,
        REACH_ACCENT_PRESET_ORANGE,
        REACH_ACCENT_PRESET_RED,
        REACH_ACCENT_PRESET_COUNT,
    } reach_accent_preset;

#define REACH_ACCENT_PRESET_DEFAULT REACH_ACCENT_PRESET_GREEN

    typedef struct reach_accent_pair
    {
        reach_color deep;
        reach_color bright;
    } reach_accent_pair;

#define REACH_GLASS_INTENSITY_MAX 100
#define REACH_GLASS_INTENSITY_DEFAULT 64

    typedef enum reach_glass_preset
    {
        REACH_GLASS_PRESET_DEFAULT = 0,
        REACH_GLASS_PRESET_LIQUID = 1
    } reach_glass_preset;

    typedef struct reach_glass
    {
        int32_t intensity;
        reach_glass_preset preset;
        int32_t light;
    } reach_glass;

    typedef struct reach_glass_properties
    {
        float luma_scale;
        float chroma_scale;
        float offset;
        float backdrop_weight;
    } reach_glass_properties;

    reach_glass_properties reach_glass_resolve_properties(reach_glass glass);

    typedef struct reach_theme_surfaces
    {
        reach_color base;
        reach_color base_translucent;
        reach_color raised;
        reach_color card;
        reach_color item;
        reach_color well;
    } reach_theme_surfaces;

    typedef struct reach_theme_text
    {
        reach_color primary;
        reach_color secondary;
        reach_color tertiary;
        reach_color quaternary;
        reach_color inverse;
    } reach_theme_text;

    typedef struct reach_theme_fills
    {
        reach_color primary;
        reach_color secondary;
        reach_color tertiary;
    } reach_theme_fills;

    typedef struct reach_theme_status
    {
        reach_color success;
        reach_color error;
    } reach_theme_status;

    typedef struct reach_theme_status_fills
    {
        reach_color success;
        reach_color error;
        reach_color warning;
        reach_color info;
    } reach_theme_status_fills;

    typedef struct reach_theme_accent
    {
        reach_color fill;
        reach_color text;
        reach_color tint;
        reach_color selection;
        reach_color faint;
        reach_color text_tint;
        reach_color text_muted;
        reach_color surface;
        float tint_amount;
    } reach_theme_accent;

    typedef struct reach_theme
    {
        reach_theme_mode mode;
        reach_glass glass;
        reach_glass liquid_glass;

        reach_theme_surfaces surface;
        reach_theme_text text;
        reach_theme_fills fill;
        reach_color border;
        reach_color divider;
        reach_color on_color;
        reach_color danger;
        reach_color pressed_overlay;
        reach_color artwork_scrim;
        reach_theme_status status;
        reach_theme_status_fills status_fill;
        reach_theme_accent accent;
        reach_shadow shadow;

        reach_shadow top_bar_text_shadow;
        reach_color top_bar_transparent_text_secondary;
        reach_color top_bar_transparent_scrim;
        reach_color dock_fallback_icon_background;
        reach_color bar_fallback_icon_text;
        reach_color widgets_artwork_overlay;
        reach_color screenshot_scrim;
        reach_color screenshot_label_background;
        reach_color settings_background;
        reach_color settings_window_minimize_hover_background;
        reach_color settings_avatar_border;

    } reach_theme;

    const reach_theme *reach_theme_for_mode(reach_theme_mode mode);
    reach_accent_preset reach_accent_preset_clamp(int32_t preset);
    reach_accent_pair reach_accent_preset_pair(reach_accent_preset preset);
    void reach_theme_resolve(reach_theme_mode mode, const reach_accent_pair *accent,
                             reach_theme *out_theme);
    reach_color reach_theme_color_alpha(reach_color color, float alpha);
    static inline int32_t reach_glass_equal(reach_glass first, reach_glass second)
    {
        return first.intensity == second.intensity && first.preset == second.preset &&
               first.light == second.light;
    }
    int32_t reach_theme_is_neutral_border(reach_color color);
    float reach_glass_backdrop_weight(reach_glass glass);
    reach_color reach_theme_color_mix(reach_color from, reach_color to, float t);
    float reach_theme_shadow_extent(const reach_shadow *shadow, float dpi_scale);
    float reach_theme_shadow_visible_extent(const reach_shadow *shadow, float dpi_scale);
    reach_shadow_pad reach_theme_shadow_pad(const reach_shadow *shadow, float dpi_scale);
    reach_shadow_pad reach_ambient_shadow_pad(float dpi_scale);

#ifdef __cplusplus
}
#endif

#endif
