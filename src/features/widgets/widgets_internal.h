#ifndef REACH_FEATURES_WIDGETS_INTERNAL_H
#define REACH_FEATURES_WIDGETS_INTERNAL_H

#include "reach/features/widgets.h"

#ifdef __cplusplus
extern "C"
{
#endif

    void reach_widgets_touch_icons(reach_widgets *widgets, float dpi_scale);
    int32_t reach_widgets_set_stats(reach_widgets *widgets,
                                    const reach_system_stats_snapshot *stats);
    int32_t reach_widgets_refresh_media(reach_widgets *widgets);
    int32_t reach_widgets_set_placement(reach_widgets *widgets, size_t index,
                                        reach_config_widget_placement placement);
    int32_t reach_widgets_set_enabled(reach_widgets *widgets, uint32_t mask);
    int32_t reach_widgets_set_glass(reach_widgets *widgets, uint32_t mask);
    int32_t reach_widgets_set_free_size(reach_widgets *widgets, int32_t free_size);
    int32_t reach_widgets_set_top_bar_style(reach_widgets *widgets,
                                            reach_config_top_bar_style style);
    int32_t reach_widgets_arrange_desktop(reach_widgets *widgets, reach_rect_f32 monitor,
                                          reach_rect_f32 available, const reach_theme *theme,
                                          float dpi_scale);
    reach_result reach_widgets_render_desktop(const reach_widgets *widgets,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure,
                                              reach_render_command_buffer *commands);

#ifdef __cplusplus
}
#endif

#endif
