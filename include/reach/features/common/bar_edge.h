#ifndef REACH_FEATURES_COMMON_BAR_EDGE_H
#define REACH_FEATURES_COMMON_BAR_EDGE_H

#include "reach/core/config.h"
#include "reach/core/theme.h"

static constexpr float reach_bar_pill_padding = 10.0f;

static constexpr float reach_bar_edge_inset(reach_config_top_bar_style style)
{
    return style == REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT ? 0.0f : 8.0f;
}

static constexpr int32_t reach_bar_has_border(reach_config_top_bar_style style)
{
    return style != REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT;
}

static inline float reach_bar_content_edge(reach_config_top_bar_style style,
                                           const reach_theme *theme, float dpi_scale)
{
    float border =
        reach_bar_has_border(style) ? reach_theme_border_thickness(theme, dpi_scale) : 0.0f;
    return (reach_bar_edge_inset(style) + reach_bar_pill_padding) * dpi_scale + border;
}

#endif
