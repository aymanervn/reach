#include "top_bar_internal.h"
#include "top_bar_now_playing.h"

#include "top_bar_metrics.h"
#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include <string.h>
#include <new>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static const float REACH_NOW_PLAYING_IDLE_GLYPH_DP = 14.0f;
static const float REACH_NOW_PLAYING_IDLE_ICON_LEFT_PAD_DP = 8.0f;
static const float REACH_NOW_PLAYING_IDLE_EXPANDED_THRESHOLD_DP = 22.0f;
static const float REACH_NOW_PLAYING_MAX_TEXT_DP = 220.0f;
static const float REACH_NOW_PLAYING_CONTROLS_SLACK_DP = 12.0f;
static const char16_t REACH_NOW_PLAYING_IDLE_LABEL[] = u"Open music app";

struct reach_top_bar_now_playing
{
    reach_top_bar_now_playing_model model;
    reach_top_bar_now_playing_layout layout;
    uint64_t observed_generation;
    int32_t hovered;
    double collapse_deadline;
    reach_motion marquee;
    reach_motion hover_pill_opacity;
};

static reach_rect_f32 reach_top_bar_now_playing_rect(float x, float y, float width, float height)
{
    return {x, y, width, height};
}

static void reach_top_bar_now_playing_push_rect(reach_render_command_buffer *commands,
                                                reach_rect_f32 rect, reach_color color,
                                                float radius)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.color = color;
    command.radius = radius;
    (void)reach_render_command_buffer_push(commands, &command);
}

static void reach_top_bar_now_playing_push_text(reach_render_command_buffer *commands,
                                                reach_rect_f32 rect, const uint16_t *value,
                                                float size, int32_t weight, reach_color color,
                                                int32_t ellipsis)
{
    if (rect.width <= 0.0f || value == nullptr || value[0] == 0)
    {
        return;
    }
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.color = color;
    command.text_size = size;
    command.text_weight = weight;
    command.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
    command.text_ellipsis = ellipsis;
    reach_copy_utf16(command.text, 260, value);
    (void)reach_render_command_buffer_push(commands, &command);
}

static float reach_top_bar_now_playing_measure(const reach_text_measure_port *measure,
                                               const uint16_t *text, float text_size,
                                               int32_t weight)
{
    if (text == nullptr || text[0] == 0)
    {
        return 0.0f;
    }
    return ceilf(reach_text_width_or_estimate(measure, text, text_size, weight,
                                              reach_top_bar_metrics_values.glyph_advance_ratio));
}

static void reach_top_bar_now_playing_measure_runs(const reach_top_bar_now_playing_model *model,
                                                   float dpi_scale,
                                                   const reach_text_measure_port *text_measure,
                                                   float *out_artist, float *out_gap,
                                                   float *out_title, float *out_total)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    float size = metrics.text_size * scale;
    float artist = reach_top_bar_now_playing_measure(text_measure, model->artist, size,
                                                     REACH_TEXT_WEIGHT_DEMIBOLD);
    float title = reach_top_bar_now_playing_measure(text_measure, model->title, size,
                                                    REACH_TEXT_WEIGHT_NORMAL);
    float gap = artist > 0.0f && title > 0.0f ? metrics.now_playing_gap * scale : 0.0f;
    float total = artist + gap + title;
    float max_width = REACH_NOW_PLAYING_MAX_TEXT_DP * scale;
    if (total > max_width)
    {
        total = max_width;
    }
    *out_artist = artist;
    *out_gap = gap;
    *out_title = title;
    *out_total = total;
}

void reach_top_bar_now_playing_model_init(reach_top_bar_now_playing_model *model)
{
    if (model != nullptr)
    {
        *model = {};
        model->playback = REACH_MEDIA_PLAYBACK_UNKNOWN;
    }
}

static float reach_top_bar_now_playing_icon_pad(float height, float icon_size)
{
    return fmaxf(0.0f, (height - icon_size) * 0.5f);
}

float reach_top_bar_now_playing_model_desired_width(const reach_top_bar_now_playing_model *model,
                                                    const reach_theme *theme, float dpi_scale,
                                                    int32_t hovered,
                                                    const reach_text_measure_port *text_measure)
{
    (void)theme;
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    if (model == nullptr || !model->visible)
    {
        float icon_size = metrics.now_playing_icon_size * scale;
        float left_pad = REACH_NOW_PLAYING_IDLE_ICON_LEFT_PAD_DP * scale;
        float icon_pad =
            reach_top_bar_now_playing_icon_pad(metrics.now_playing_height * scale, icon_size);
        float text_offset = left_pad + icon_size + metrics.now_playing_gap * scale;
        if (!hovered)
        {
            return REACH_NOW_PLAYING_IDLE_GLYPH_DP * scale;
        }
        float label_w = reach_top_bar_now_playing_measure(
            text_measure, reinterpret_cast<const uint16_t *>(REACH_NOW_PLAYING_IDLE_LABEL),
            metrics.text_size * scale, REACH_TEXT_WEIGHT_NORMAL);
        return text_offset + icon_pad + label_w;
    }
    float artist_w = 0.0f;
    float gap_w = 0.0f;
    float title_w = 0.0f;
    float text_w = 0.0f;
    reach_top_bar_now_playing_measure_runs(model, scale, text_measure, &artist_w, &gap_w, &title_w,
                                           &text_w);
    float content = metrics.now_playing_pill_padding * 2.0f * scale +
                    (metrics.now_playing_icon_size + metrics.now_playing_gap) * scale + text_w;
    if (hovered)
    {
        content +=
            3.0f * (metrics.now_playing_controls_gap + metrics.now_playing_controls_size) * scale;
    }
    return content;
}

reach_top_bar_now_playing_layout reach_top_bar_now_playing_compute_layout(
    const reach_top_bar_now_playing_model *model, const reach_theme *theme, reach_rect_f32 bounds,
    float dpi_scale, const reach_text_measure_port *text_measure)
{
    (void)theme;
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_top_bar_now_playing_layout layout = {};
    if (model == nullptr || bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return layout;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    layout.bounds = bounds;

    if (!model->visible)
    {
        float expanded_threshold = REACH_NOW_PLAYING_IDLE_EXPANDED_THRESHOLD_DP * scale;
        if (bounds.width <= expanded_threshold)
        {
            float glyph = REACH_NOW_PLAYING_IDLE_GLYPH_DP * scale;
            layout.cover = reach_top_bar_now_playing_rect(bounds.x + (bounds.width - glyph) * 0.5f,
                                                          bounds.y + (bounds.height - glyph) * 0.5f,
                                                          glyph, glyph);
            return layout;
        }
        float glyph = metrics.now_playing_icon_size * scale;
        float left_pad = REACH_NOW_PLAYING_IDLE_ICON_LEFT_PAD_DP * scale;
        float icon_pad = reach_top_bar_now_playing_icon_pad(bounds.height, glyph);
        layout.cover =
            reach_top_bar_now_playing_rect(bounds.x + left_pad, bounds.y + icon_pad, glyph, glyph);
        float text_offset = left_pad + glyph + metrics.now_playing_gap * scale;
        float text_x = bounds.x + text_offset;
        float text_w = bounds.width - text_offset - icon_pad;
        if (text_w > 0.0f)
        {
            layout.text = reach_top_bar_now_playing_rect(text_x, bounds.y, text_w, bounds.height);
        }
        return layout;
    }

    float pad = metrics.now_playing_pill_padding * scale;
    float icon_size = metrics.now_playing_icon_size * scale;
    float icon_pad = reach_top_bar_now_playing_icon_pad(bounds.height, icon_size);
    layout.cover =
        reach_top_bar_now_playing_rect(bounds.x + pad, bounds.y + icon_pad, icon_size, icon_size);
    float text_offset = pad + icon_size + metrics.now_playing_gap * scale;
    float artist_w = 0.0f;
    float gap_w = 0.0f;
    float title_w = 0.0f;
    float text_w = 0.0f;
    reach_top_bar_now_playing_measure_runs(model, scale, text_measure, &artist_w, &gap_w, &title_w,
                                           &text_w);
    layout.artist_width = artist_w;
    layout.text_gap_width = gap_w;
    layout.title_width = title_w;
    layout.text_advance = text_w;
    layout.resting_width = pad * 2.0f + icon_size + metrics.now_playing_gap * scale + text_w;

    float text_x = bounds.x + text_offset;
    float max_avail = bounds.width - text_offset - pad;
    float clamped_text_w = text_w < max_avail ? text_w : (max_avail > 0.0f ? max_avail : 0.0f);
    layout.text = reach_top_bar_now_playing_rect(text_x, bounds.y, clamped_text_w, bounds.height);

    if (bounds.width > layout.resting_width + REACH_NOW_PLAYING_CONTROLS_SLACK_DP * scale)
    {
        layout.controls_visible = 1;
        float control_size = metrics.now_playing_controls_size * scale;
        float control_gap = metrics.now_playing_controls_gap * scale;
        float controls_x = text_x + text_w + control_gap;
        float controls_y = bounds.y + (bounds.height - control_size) * 0.5f;
        layout.previous_button =
            reach_top_bar_now_playing_rect(controls_x, controls_y, control_size, control_size);
        controls_x += control_size + control_gap;
        layout.play_pause_button =
            reach_top_bar_now_playing_rect(controls_x, controls_y, control_size, control_size);
        controls_x += control_size + control_gap;
        layout.next_button =
            reach_top_bar_now_playing_rect(controls_x, controls_y, control_size, control_size);
    }
    return layout;
}

static reach_rect_f32 reach_top_bar_now_playing_hit_box(reach_rect_f32 glyph, reach_rect_f32 bounds)
{
    if (glyph.width <= 0.0f)
    {
        return {};
    }
    float pad = glyph.width * 0.35f;
    return {glyph.x - pad, bounds.y, glyph.width + pad * 2.0f, bounds.height};
}

reach_now_playing_action
reach_top_bar_now_playing_hit_test(const reach_top_bar_now_playing_model *model,
                                   const reach_top_bar_now_playing_layout *layout, int32_t x,
                                   int32_t y)
{
    if (model == nullptr || layout == nullptr || !model->visible || !layout->controls_visible ||
        !reach_rect_contains_inclusive(layout->bounds, (float)x, (float)y))
    {
        return REACH_NOW_PLAYING_ACTION_NONE;
    }
    if (model->previous_enabled &&
        reach_rect_contains_inclusive(
            reach_top_bar_now_playing_hit_box(layout->previous_button, layout->bounds), (float)x,
            (float)y))
    {
        return REACH_NOW_PLAYING_ACTION_PREVIOUS;
    }
    if (model->play_pause_enabled &&
        reach_rect_contains_inclusive(
            reach_top_bar_now_playing_hit_box(layout->play_pause_button, layout->bounds), (float)x,
            (float)y))
    {
        return REACH_NOW_PLAYING_ACTION_PLAY_PAUSE;
    }
    if (model->next_enabled &&
        reach_rect_contains_inclusive(
            reach_top_bar_now_playing_hit_box(layout->next_button, layout->bounds), (float)x,
            (float)y))
    {
        return REACH_NOW_PLAYING_ACTION_NEXT;
    }
    return REACH_NOW_PLAYING_ACTION_NONE;
}

static const uint64_t REACH_TOP_BAR_NOW_PLAYING_BG_GROUP_ID = UINT64_C(0x4000000000000030);

static reach_result
reach_top_bar_now_playing_push_chip_bg(const reach_top_bar_now_playing_render_input *input,
                                       reach_render_command_buffer *out_commands)
{
    const reach_theme *theme = input->theme;
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float radius = input->layout->bounds.height * 0.5f;
    if (input->has_width_motion)
    {
        if (input->surface_chip_background)
        {
            return reach_ui_motion_background_render(
                out_commands, &input->width_bounds, radius, reach_border_thickness(scale),
                theme->surface.base, theme->border, &theme->shadow, scale,
                REACH_TOP_BAR_NOW_PLAYING_BG_GROUP_ID, 0, theme->glass);
        }
        reach_render_group source = {};
        source.id = REACH_TOP_BAR_NOW_PLAYING_BG_GROUP_ID;
        source.bounds = {0.0f, 0.0f, ceilf(fmaxf(1.0f, input->layout->bounds.width)),
                         ceilf(fmaxf(1.0f, input->layout->bounds.height))};
        return reach_render_push_rect_motion(out_commands, &source, &input->width_bounds, radius,
                                             theme->fill.secondary);
    }
    if (input->surface_chip_background)
    {
        reach_render_command shape = {};
        shape.type = REACH_RENDER_COMMAND_RECT;
        shape.rect = input->layout->bounds;
        shape.radius = radius;
        shape.glass = theme->glass;
        return reach_render_push_bordered_background(out_commands, &shape, theme->surface.base,
                                                     theme->border, reach_border_thickness(scale),
                                                     &theme->shadow, scale);
    }
    reach_top_bar_now_playing_push_rect(out_commands, input->layout->bounds, theme->fill.secondary,
                                        radius);
    return REACH_OK;
}

reach_result
reach_top_bar_now_playing_build_render_commands(const reach_top_bar_now_playing_render_input *input,
                                                reach_render_command_buffer *out_commands)
{
    if (input == nullptr || input->theme == nullptr || input->model == nullptr ||
        input->layout == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (input->layout->bounds.width <= 0.0f || input->layout->bounds.height <= 0.0f)
    {
        return REACH_OK;
    }

    const reach_theme *theme = input->theme;
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;

    if (!input->model->visible)
    {
        float expanded_threshold = REACH_NOW_PLAYING_IDLE_EXPANDED_THRESHOLD_DP * scale;
        if (!input->has_width_motion && input->layout->bounds.width <= expanded_threshold)
        {
            const reach_theme *idle_theme =
                input->idle_theme != nullptr ? input->idle_theme : theme;
            reach_render_command glyph = {};
            glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
            glyph.rect = input->layout->cover;
            glyph.icon_id = REACH_VECTOR_ICON_MUSIC_NOTE;
            glyph.color = idle_theme->text.secondary;
            return reach_render_command_buffer_push(out_commands, &glyph);
        }
        reach_result bg = reach_top_bar_now_playing_push_chip_bg(input, out_commands);
        if (bg != REACH_OK)
        {
            return bg;
        }
        reach_render_group group = {};
        group.id = UINT64_C(0x4000000000000001);
        group.bounds = input->layout->bounds;
        group.has_clip = 1;
        group.clip = input->layout->bounds;
        if (input->has_width_motion)
        {
            group.clip_insets[REACH_RENDER_CLIP_RIGHT] =
                reach_motion_affine(&input->width_bounds.width, -1.0f, input->layout->bounds.width);
        }
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_render_command glyph = {};
        glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
        glyph.rect = input->layout->cover;
        glyph.icon_id = REACH_VECTOR_ICON_MUSIC_NOTE;
        glyph.color = theme->text.primary;
        (void)reach_render_command_buffer_push(out_commands, &glyph);
        reach_top_bar_now_playing_push_text(
            out_commands, input->layout->text,
            reinterpret_cast<const uint16_t *>(REACH_NOW_PLAYING_IDLE_LABEL),
            reach_top_bar_metrics_values.text_size * scale, REACH_TEXT_WEIGHT_NORMAL,
            theme->text.secondary, 1);
        reach_render_command_buffer_end_group(out_commands);
        return REACH_OK;
    }

    int32_t has_hover_opacity = input->hover_pill_opacity.generation != 0;
    int32_t draw_hover_pill =
        !input->shadow_only &&
        (has_hover_opacity ? (reach_motion_active(&input->hover_pill_opacity) ||
                              reach_motion_value(&input->hover_pill_opacity) > 0.0f)
                           : (input->layout->controls_visible || input->has_width_motion));
    if (draw_hover_pill)
    {
        float radius = input->layout->bounds.height * 0.5f;
        reach_color pill_color =
            input->surface_chip_background ? theme->fill.primary : theme->fill.secondary;
        if (input->has_width_motion)
        {
            reach_render_group source = {};
            source.id = REACH_TOP_BAR_NOW_PLAYING_BG_GROUP_ID;
            source.bounds = {0.0f, 0.0f, ceilf(fmaxf(1.0f, input->layout->bounds.width)),
                             ceilf(fmaxf(1.0f, input->layout->bounds.height))};
            if (has_hover_opacity)
            {
                source.opacity = input->hover_pill_opacity;
            }
            reach_result bg = reach_render_push_rect_motion(
                out_commands, &source, &input->width_bounds, radius, pill_color);
            if (bg != REACH_OK)
            {
                return bg;
            }
        }
        else if (has_hover_opacity)
        {
            reach_render_group bg_group = {};
            bg_group.id = REACH_TOP_BAR_NOW_PLAYING_BG_GROUP_ID;
            bg_group.bounds = input->layout->bounds;
            bg_group.opacity = input->hover_pill_opacity;
            reach_result bg = reach_render_command_buffer_begin_group(out_commands, &bg_group);
            if (bg != REACH_OK)
            {
                return bg;
            }
            reach_top_bar_now_playing_push_rect(out_commands, input->layout->bounds, pill_color,
                                                radius);
            reach_render_command_buffer_end_group(out_commands);
        }
        else
        {
            reach_top_bar_now_playing_push_rect(out_commands, input->layout->bounds, pill_color,
                                                radius);
        }
    }

    reach_render_group content_group = {};
    content_group.id = UINT64_C(0x4000000000000001) + input->group_id_offset;
    content_group.parent_id = input->parent_id;
    content_group.bounds = input->layout->bounds;
    content_group.has_clip = 1;
    content_group.clip = input->layout->bounds;
    if (input->has_width_motion)
    {
        content_group.clip_insets[REACH_RENDER_CLIP_RIGHT] =
            reach_motion_affine(&input->width_bounds.width, -1.0f, input->layout->bounds.width);
    }
    reach_render_command_buffer_begin_group(out_commands, &content_group);

    if (input->app_icon_id != 0)
    {
        reach_render_command icon = {};
        icon.type = input->shadow_only ? REACH_RENDER_COMMAND_ICON : REACH_RENDER_COMMAND_ICON_TINT;
        icon.rect = input->layout->cover;
        icon.icon_id = input->app_icon_id;
        if (input->shadow_only)
        {
            icon.color.a = 1.0f;
        }
        else
        {
            icon.color = theme->text.primary;
        }
        (void)reach_render_command_buffer_push(out_commands, &icon);
    }
    else
    {
        reach_render_command glyph = {};
        glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
        glyph.rect = input->layout->cover;
        glyph.icon_id = REACH_VECTOR_ICON_MUSIC_NOTE;
        glyph.color = theme->text.primary;
        (void)reach_render_command_buffer_push(out_commands, &glyph);
    }

    float text_size = reach_top_bar_metrics_values.text_size * scale;
    float cursor_x = input->layout->text.x;
    float remaining = input->layout->text.width;
    if (input->model->artist[0] != 0 && remaining > 0.0f)
    {
        float w = input->layout->artist_width < remaining ? input->layout->artist_width : remaining;
        int32_t cut = input->layout->artist_width > remaining ? 1 : 0;
        reach_top_bar_now_playing_push_text(
            out_commands,
            reach_top_bar_now_playing_rect(cursor_x, input->layout->text.y, w,
                                           input->layout->text.height),
            input->model->artist, text_size, REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary, cut);
        cursor_x += w;
        remaining -= w;
    }
    if (input->layout->text_gap_width > 0.0f && remaining > 0.0f)
    {
        float w =
            input->layout->text_gap_width < remaining ? input->layout->text_gap_width : remaining;
        cursor_x += w;
        remaining -= w;
    }
    if (input->model->title[0] != 0 && remaining > 0.0f)
    {
        reach_top_bar_now_playing_push_text(
            out_commands,
            reach_top_bar_now_playing_rect(cursor_x, input->layout->text.y, remaining,
                                           input->layout->text.height),
            input->model->title, text_size, REACH_TEXT_WEIGHT_NORMAL, theme->text.secondary, 1);
    }

    if (input->layout->controls_visible)
    {
        const reach_rect_f32 buttons[3] = {input->layout->previous_button,
                                           input->layout->play_pause_button,
                                           input->layout->next_button};
        const reach_vector_icon_id icons[3] = {
            REACH_VECTOR_ICON_PREVIOUS,
            input->model->playback == REACH_MEDIA_PLAYBACK_PLAYING ? REACH_VECTOR_ICON_PAUSE
                                                                   : REACH_VECTOR_ICON_PLAY,
            REACH_VECTOR_ICON_NEXT};
        const int32_t enabled[3] = {input->model->previous_enabled,
                                    input->model->play_pause_enabled, input->model->next_enabled};
        const reach_now_playing_action actions[3] = {REACH_NOW_PLAYING_ACTION_PREVIOUS,
                                                     REACH_NOW_PLAYING_ACTION_PLAY_PAUSE,
                                                     REACH_NOW_PLAYING_ACTION_NEXT};
        for (size_t index = 0; index < 3; ++index)
        {
            if (enabled[index] && input->hovered_action == actions[index])
            {
                const reach_rect_f32 box =
                    reach_top_bar_now_playing_hit_box(buttons[index], input->layout->bounds);
                const float extent = fminf(box.width, box.height);
                reach_top_bar_now_playing_push_rect(
                    out_commands,
                    reach_top_bar_now_playing_rect(box.x + (box.width - extent) * 0.5f,
                                                   box.y + (box.height - extent) * 0.5f, extent,
                                                   extent),
                    theme->accent.tint, extent * 0.5f);
            }
            reach_render_command icon = {};
            icon.type = REACH_RENDER_COMMAND_VECTOR_ICON;
            icon.rect = buttons[index];
            icon.icon_id = icons[index];
            icon.color = enabled[index] ? theme->text.primary : theme->text.tertiary;
            (void)reach_render_command_buffer_push(out_commands, &icon);
        }
    }

    reach_render_command_buffer_end_group(out_commands);
    return REACH_OK;
}

reach_result reach_top_bar_now_playing_create(reach_top_bar_now_playing **out_now_playing)
{
    if (out_now_playing == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_top_bar_now_playing *now_playing = new (std::nothrow) reach_top_bar_now_playing();
    if (now_playing == nullptr)
    {
        return REACH_ERROR;
    }
    reach_top_bar_now_playing_reset(now_playing);
    *out_now_playing = now_playing;
    return REACH_OK;
}

void reach_top_bar_now_playing_destroy(reach_top_bar_now_playing *now_playing)
{
    delete now_playing;
}

void reach_top_bar_now_playing_reset(reach_top_bar_now_playing *now_playing)
{
    if (now_playing == nullptr)
    {
        return;
    }
    reach_top_bar_now_playing_model_init(&now_playing->model);
    now_playing->layout = {};
    now_playing->observed_generation = 0;
    now_playing->hovered = 0;
    now_playing->collapse_deadline = 0.0;
    reach_motion_set(&now_playing->marquee, 0);
    reach_motion_set(&now_playing->hover_pill_opacity, 0.0f);
}

void reach_top_bar_now_playing_sync(reach_top_bar_now_playing *now_playing,
                                    reach_now_playing_service *service,
                                    reach_top_bar_now_playing_update_result *out)
{
    if (out != nullptr)
    {
        *out = {};
    }
    if (now_playing == nullptr || service == nullptr || out == nullptr)
    {
        return;
    }
    reach_now_playing_snapshot snapshot = {};
    reach_now_playing_service_snapshot(service, &snapshot);
    if (snapshot.generation == now_playing->observed_generation)
    {
        return;
    }

    int32_t was_visible = now_playing->model.visible;
    int32_t track_changed = was_visible && snapshot.has_session &&
                            (!reach_utf16_equal(now_playing->model.title, snapshot.title) ||
                             !reach_utf16_equal(now_playing->model.artist, snapshot.artist) ||
                             !reach_utf16_equal(now_playing->model.source_app_user_model_id,
                                                snapshot.source_app_user_model_id));
    reach_top_bar_now_playing_model next = {};
    next.visible = snapshot.has_session;
    reach_copy_utf16(next.title, 260, snapshot.title);
    reach_copy_utf16(next.artist, 260, snapshot.artist);
    reach_copy_utf16(next.source_app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                     snapshot.source_app_user_model_id);
    reach_copy_utf16(next.icon_ref, REACH_APPLICATION_TEXT_CAPACITY, snapshot.icon_ref);
    next.cover_image_id = snapshot.cover_image_id;
    next.cover_accent = snapshot.cover_accent;
    next.playback = snapshot.playback;
    next.previous_enabled = snapshot.previous_enabled;
    next.play_pause_enabled = snapshot.play_pause_enabled;
    next.next_enabled = snapshot.next_enabled;
    now_playing->model = next;
    now_playing->observed_generation = snapshot.generation;
    if (!next.visible)
    {
        reach_motion_set(&now_playing->hover_pill_opacity, 0.0f);
    }
    out->changed = 1;
    out->visibility_changed = was_visible != next.visible;
    out->track_changed = track_changed;
}

int32_t reach_top_bar_now_playing_set_hovered(reach_top_bar_now_playing *now_playing,
                                              int32_t hovered)
{
    hovered = hovered ? 1 : 0;
    if (now_playing == nullptr || now_playing->hovered == hovered)
    {
        return 0;
    }
    double now = reach_motion_now_seconds();
    now_playing->hovered = hovered;
    now_playing->collapse_deadline =
        hovered ? 0.0 : now + reach_top_bar_metrics_values.now_playing_collapse_delay_seconds;
    if (hovered && now_playing->model.visible)
    {
        reach_motion_animate_spec_to_at(&now_playing->hover_pill_opacity, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
    }
    return 1;
}

int32_t reach_top_bar_now_playing_collapse_due(reach_top_bar_now_playing *now_playing,
                                               double now_seconds)
{
    if (now_playing == nullptr || now_playing->collapse_deadline <= 0.0 ||
        now_seconds < now_playing->collapse_deadline)
    {
        return 0;
    }
    now_playing->collapse_deadline = 0.0;
    reach_motion_animate_spec_to_at(&now_playing->hover_pill_opacity, 0.0f,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY),
                                    now_seconds);
    return 1;
}

double reach_top_bar_now_playing_collapse_deadline(const reach_top_bar_now_playing *now_playing)
{
    return now_playing != nullptr ? now_playing->collapse_deadline : 0.0;
}

float reach_top_bar_now_playing_desired_width(const reach_top_bar_now_playing *now_playing,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure)
{
    if (now_playing == nullptr)
    {
        return 0.0f;
    }
    const int32_t expanded = now_playing->hovered || now_playing->collapse_deadline > 0.0;
    return reach_top_bar_now_playing_model_desired_width(&now_playing->model, theme, dpi_scale,
                                                         expanded, text_measure);
}

float reach_top_bar_now_playing_resting_width(const reach_top_bar_now_playing *now_playing,
                                              const reach_theme *theme, float dpi_scale,
                                              const reach_text_measure_port *text_measure)
{
    if (now_playing == nullptr)
    {
        return 0.0f;
    }
    return reach_top_bar_now_playing_model_desired_width(&now_playing->model, theme, dpi_scale, 0,
                                                         text_measure);
}

float reach_top_bar_now_playing_bounds_height(const reach_top_bar_now_playing *now_playing,
                                              float dpi_scale)
{
    (void)now_playing;
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    return reach_top_bar_metrics_values.now_playing_height * scale;
}

int32_t reach_top_bar_now_playing_visible(const reach_top_bar_now_playing *now_playing)
{
    return now_playing != nullptr && now_playing->model.visible ? 1 : 0;
}

void reach_top_bar_now_playing_relayout(reach_top_bar_now_playing *now_playing,
                                        const reach_theme *theme, reach_rect_f32 bounds,
                                        float dpi_scale,
                                        const reach_text_measure_port *text_measure)
{
    if (now_playing == nullptr)
    {
        return;
    }
    now_playing->layout = reach_top_bar_now_playing_compute_layout(&now_playing->model, theme,
                                                                   bounds, dpi_scale, text_measure);
}

reach_now_playing_action
reach_top_bar_now_playing_action_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                    int32_t y)
{
    if (now_playing == nullptr)
    {
        return REACH_NOW_PLAYING_ACTION_NONE;
    }
    return reach_top_bar_now_playing_hit_test(&now_playing->model, &now_playing->layout, x, y);
}

static int32_t
reach_top_bar_now_playing_on_any_control(const reach_top_bar_now_playing_layout *layout, int32_t x,
                                         int32_t y)
{
    if (layout == nullptr || !layout->controls_visible)
    {
        return 0;
    }
    return reach_rect_contains_inclusive(
               reach_top_bar_now_playing_hit_box(layout->previous_button, layout->bounds), (float)x,
               (float)y) ||
           reach_rect_contains_inclusive(
               reach_top_bar_now_playing_hit_box(layout->play_pause_button, layout->bounds),
               (float)x, (float)y) ||
           reach_rect_contains_inclusive(
               reach_top_bar_now_playing_hit_box(layout->next_button, layout->bounds), (float)x,
               (float)y);
}

int32_t reach_top_bar_now_playing_source_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                            int32_t y)
{
    if (now_playing == nullptr || !now_playing->model.visible ||
        now_playing->model.source_app_user_model_id[0] == 0 ||
        !reach_rect_contains_inclusive(now_playing->layout.bounds, (float)x, (float)y))
    {
        return 0;
    }
    return !reach_top_bar_now_playing_on_any_control(&now_playing->layout, x, y);
}

int32_t reach_top_bar_now_playing_idle_at(const reach_top_bar_now_playing *now_playing, int32_t x,
                                          int32_t y)
{
    return now_playing != nullptr && !now_playing->model.visible &&
           reach_rect_contains_inclusive(now_playing->layout.bounds, (float)x, (float)y);
}

int32_t reach_top_bar_now_playing_idle_glyph_rect(const reach_top_bar_now_playing *now_playing,
                                                  float dpi_scale, reach_rect_f32 *out_rect)
{
    if (now_playing == nullptr || now_playing->model.visible || out_rect == nullptr ||
        now_playing->layout.bounds.width <= 0.0f || now_playing->layout.bounds.height <= 0.0f)
    {
        return 0;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    float expanded_threshold = REACH_NOW_PLAYING_IDLE_EXPANDED_THRESHOLD_DP * scale;
    if (now_playing->layout.bounds.width > expanded_threshold)
    {
        return 0;
    }
    *out_rect = now_playing->layout.cover;
    return 1;
}

const uint16_t *
reach_top_bar_now_playing_source_app_user_model_id(const reach_top_bar_now_playing *now_playing)
{
    return now_playing != nullptr && now_playing->model.source_app_user_model_id[0] != 0
               ? now_playing->model.source_app_user_model_id
               : nullptr;
}

const uint16_t *reach_top_bar_now_playing_icon_ref(const reach_top_bar_now_playing *now_playing)
{
    return now_playing != nullptr && now_playing->model.icon_ref[0] != 0
               ? now_playing->model.icon_ref
               : nullptr;
}

reach_result reach_top_bar_now_playing_append_render_commands(
    reach_top_bar_now_playing *now_playing, const reach_top_bar_now_playing_render_context *ctx,
    reach_render_command_buffer *out_commands)
{
    if (now_playing == nullptr || ctx == nullptr || ctx->theme == nullptr ||
        out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_top_bar_now_playing_model model = now_playing->model;
    reach_top_bar_now_playing_render_input input = {};
    input.theme = ctx->theme;
    input.idle_theme = ctx->idle_theme;
    input.model = &model;
    input.layout = &now_playing->layout;
    input.dpi_scale = ctx->dpi_scale;
    input.animate_text = ctx->animate_text;
    input.surface_chip_background = ctx->surface_chip_background;
    input.hovered = now_playing->hovered;
    input.hovered_action = ctx->hovered_action;
    input.app_icon_id = ctx->app_icon_id;
    input.marquee = now_playing->marquee;
    input.hover_pill_opacity = now_playing->hover_pill_opacity;
    input.has_width_motion = ctx->has_width_motion;
    input.width_bounds = ctx->width_bounds;
    input.shadow_only = ctx->shadow_only;
    input.parent_id = ctx->parent_id;
    input.group_id_offset = ctx->group_id_offset;
    return reach_top_bar_now_playing_build_render_commands(&input, out_commands);
}
