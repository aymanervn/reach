#ifndef REACH_FEATURES_TOP_BAR_NOW_PLAYING_H
#define REACH_FEATURES_TOP_BAR_NOW_PLAYING_H

#include "reach/core/render_commands.h"
#include "reach/ports/text_measure.h"
#include "reach/services/now_playing.h"

typedef struct reach_top_bar_now_playing reach_top_bar_now_playing;

typedef struct reach_top_bar_now_playing_model
{
    int32_t visible;
    uint16_t title[260];
    uint16_t artist[260];
    uint16_t line[260];
    uint16_t source_app_user_model_id[REACH_APPLICATION_TEXT_CAPACITY];
    uint16_t icon_ref[REACH_APPLICATION_TEXT_CAPACITY];
    uint64_t cover_image_id;
    reach_color cover_accent;
    reach_media_playback_state playback;
    int32_t previous_enabled;
    int32_t play_pause_enabled;
    int32_t next_enabled;
} reach_top_bar_now_playing_model;

typedef struct reach_top_bar_now_playing_layout
{
    reach_rect_f32 bounds;
    reach_rect_f32 cover;
    reach_rect_f32 text;
    float text_advance;
    float resting_width;
    float artist_width;
    float text_gap_width;
    float title_width;
    int32_t controls_visible;
    reach_rect_f32 previous_button;
    reach_rect_f32 play_pause_button;
    reach_rect_f32 next_button;
} reach_top_bar_now_playing_layout;

typedef struct reach_top_bar_now_playing_update_result
{
    int32_t changed;
    int32_t visibility_changed;
    int32_t track_changed;
} reach_top_bar_now_playing_update_result;

typedef struct reach_top_bar_now_playing_render_input
{
    const reach_theme *theme;
    const reach_theme *idle_theme;
    const reach_top_bar_now_playing_model *model;
    const reach_top_bar_now_playing_layout *layout;
    float dpi_scale;
    int32_t animate_text;
    int32_t surface_chip_background;
    int32_t hovered;
    reach_now_playing_action hovered_action;
    uint64_t app_icon_id;
    reach_motion marquee;
    reach_motion hover_pill_opacity;
    int32_t has_width_motion;
    reach_rect_motion width_bounds;
    int32_t shadow_only;
    uint64_t parent_id;
    uint64_t group_id_offset;
} reach_top_bar_now_playing_render_input;

typedef struct reach_top_bar_now_playing_render_context
{
    const reach_theme *theme;
    const reach_theme *idle_theme;
    float dpi_scale;
    int32_t animate_text;
    int32_t surface_chip_background;
    reach_now_playing_action hovered_action;
    uint64_t app_icon_id;
    int32_t has_width_motion;
    reach_rect_motion width_bounds;
    int32_t shadow_only;
    uint64_t parent_id;
    uint64_t group_id_offset;
} reach_top_bar_now_playing_render_context;

reach_result reach_top_bar_now_playing_create(reach_top_bar_now_playing **out_now_playing);
void reach_top_bar_now_playing_destroy(reach_top_bar_now_playing *now_playing);
void reach_top_bar_now_playing_reset(reach_top_bar_now_playing *now_playing);

void reach_top_bar_now_playing_model_init(reach_top_bar_now_playing_model *model);
float reach_top_bar_now_playing_model_desired_width(const reach_top_bar_now_playing_model *model,
                                                    const reach_theme *theme, float dpi_scale,
                                                    int32_t hovered,
                                                    const reach_text_measure_port *text_measure);
reach_top_bar_now_playing_layout reach_top_bar_now_playing_compute_layout(
    const reach_top_bar_now_playing_model *model, const reach_theme *theme, reach_rect_f32 bounds,
    float dpi_scale, const reach_text_measure_port *text_measure);
reach_now_playing_action
reach_top_bar_now_playing_hit_test(const reach_top_bar_now_playing_model *model,
                                   const reach_top_bar_now_playing_layout *layout, int32_t x,
                                   int32_t y);
reach_result
reach_top_bar_now_playing_build_render_commands(const reach_top_bar_now_playing_render_input *input,
                                                reach_render_command_buffer *out_commands);

void reach_top_bar_now_playing_sync(reach_top_bar_now_playing *now_playing,
                                    reach_now_playing_service *service,
                                    reach_top_bar_now_playing_update_result *out);
int32_t reach_top_bar_now_playing_set_hovered(reach_top_bar_now_playing *now_playing,
                                              int32_t hovered);
int32_t reach_top_bar_now_playing_collapse_due(reach_top_bar_now_playing *now_playing,
                                               double now_seconds);
double reach_top_bar_now_playing_collapse_deadline(const reach_top_bar_now_playing *now_playing);
float reach_top_bar_now_playing_desired_width(const reach_top_bar_now_playing *now_playing,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure);
float reach_top_bar_now_playing_resting_width(const reach_top_bar_now_playing *now_playing,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure);
float reach_top_bar_now_playing_bounds_height(const reach_top_bar_now_playing *now_playing,
                                              float dpi_scale);
int32_t reach_top_bar_now_playing_visible(const reach_top_bar_now_playing *now_playing);
void reach_top_bar_now_playing_relayout(reach_top_bar_now_playing *now_playing,
                                        const reach_theme *theme, reach_rect_f32 bounds,
                                        float dpi_scale,
                                        const reach_text_measure_port *text_measure);

reach_now_playing_action
reach_top_bar_now_playing_action_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                    int32_t y);
int32_t reach_top_bar_now_playing_source_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                            int32_t y);
int32_t reach_top_bar_now_playing_idle_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                          int32_t y);
int32_t reach_top_bar_now_playing_idle_glyph_rect(const reach_top_bar_now_playing *now_playing,
                                                  float dpi_scale, reach_rect_f32 *out_rect);
const uint16_t *
reach_top_bar_now_playing_source_app_user_model_id(const reach_top_bar_now_playing *now_playing);
const uint16_t *reach_top_bar_now_playing_icon_ref(const reach_top_bar_now_playing *now_playing);

reach_result reach_top_bar_now_playing_append_render_commands(
    reach_top_bar_now_playing *now_playing, const reach_top_bar_now_playing_render_context *ctx,
    reach_render_command_buffer *out_commands);

#endif
