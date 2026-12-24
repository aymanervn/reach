#ifndef REACH_FEATURES_WIDGETS_H
#define REACH_FEATURES_WIDGETS_H

#include "reach/core/render_commands.h"
#include "reach/core/config.h"
#include "reach/core/theme.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/ports/text_measure.h"
#include "reach/services/clock.h"
#include "reach/services/icon_service.h"
#include "reach/services/now_playing.h"
#include "reach/services/system_stats.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_widgets reach_widgets;

    typedef struct reach_widget_placement_intent
    {
        size_t index;
        reach_config_widget_placement placement;
    } reach_widget_placement_intent;

    typedef reach_result reach_widget_placement_submit(void *context,
                                                       const reach_widget_placement_intent *intent);

    typedef struct reach_widget_placement_writer
    {
        void *context;
        reach_widget_placement_submit *submit;
    } reach_widget_placement_writer;

    void reach_widgets_bind_placement_writer(reach_widgets *widgets,
                                             reach_widget_placement_writer writer);
    reach_result reach_widgets_commit_placement(reach_widgets *widgets);
    reach_result reach_widgets_create(reach_widgets **out_widgets);
    void reach_widgets_destroy(reach_widgets *widgets);
    void reach_widgets_attach_services(reach_widgets *widgets, reach_system_stats *stats,
                                       reach_now_playing_service *now_playing, reach_clock *clock,
                                       reach_icon_service *icons);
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
    int32_t reach_widgets_set_desktop_hidden(reach_widgets *widgets, int32_t hidden,
                                             const reach_theme *theme);

    const reach_feature_capsule_ops *reach_widgets_desktop_capsule_ops(void);

    int32_t reach_widgets_arrange_desktop(reach_widgets *widgets, reach_rect_f32 monitor,
                                          reach_rect_f32 available, const reach_theme *theme,
                                          float dpi_scale);
    reach_result reach_widgets_render_desktop(const reach_widgets *widgets,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure,
                                              reach_render_command_buffer *commands);

    const reach_feature_control_ops *reach_widgets_control_ops(void);
    const reach_feature_surface_ops *reach_widgets_desktop_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
