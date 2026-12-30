#include "settings_pages_internal.h"
#include "settings_render_internal.h"

#include "reach/core/metrics.h"
#include "reach/core/typography.h"

static constexpr size_t REACH_SETTINGS_SCREEN_TIME_TODAY = REACH_SETTINGS_SCREEN_TIME_DAY_COUNT - 1;
static constexpr size_t REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY = 96;

static const char *const REACH_SETTINGS_SCREEN_TIME_MONTHS[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const REACH_SETTINGS_SCREEN_TIME_WEEKDAYS[] = {"Sun", "Mon", "Tue", "Wed",
                                                                  "Thu", "Fri", "Sat"};
static const uint16_t *const REACH_SETTINGS_SCREEN_TIME_UNUSED = (const uint16_t *)u"\u2013";

static void reach_settings_format_duration(uint16_t *text, size_t capacity, uint32_t milliseconds)
{
    const uint32_t seconds = milliseconds / 1000u;
    const uint32_t minutes = seconds / 60u;
    if (seconds > 0 && minutes == 0)
    {
        (void)reach_format_utf16(text, capacity, "%us", seconds);
    }
    else if (minutes < 60)
    {
        (void)reach_format_utf16(text, capacity, "%um", minutes);
    }
    else
    {
        (void)reach_format_utf16(text, capacity, "%uh %02um", minutes / 60, minutes % 60);
    }
}

static void reach_settings_append_duration(uint16_t *text, size_t capacity, uint32_t milliseconds)
{
    uint16_t duration[32] = {};
    reach_settings_format_duration(duration, 32, milliseconds);
    (void)reach_append_utf16(text, capacity, duration);
}

static void reach_settings_format_screen_time_day(uint16_t *text, size_t capacity,
                                                  const reach_settings_screen_time_day *day)
{
    (void)reach_format_utf16(text, capacity, "%s %d %s",
                             REACH_SETTINGS_SCREEN_TIME_WEEKDAYS[day->weekday], day->day,
                             REACH_SETTINGS_SCREEN_TIME_MONTHS[day->month - 1]);
}

static void reach_settings_push_screen_time_text(const reach_settings_render_input *input,
                                                 reach_render_command_buffer *commands,
                                                 reach_rect_f32 rect, const uint16_t *text,
                                                 int32_t weight, int32_t alignment,
                                                 reach_color color)
{
    reach_settings_push_text(commands, rect, text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL), weight, alignment,
                             color, 1);
}

static void reach_settings_render_screen_time_highlight(const reach_settings_render_input *input,
                                                        reach_render_command_buffer *commands,
                                                        uint64_t id, reach_rect_f32 bounds,
                                                        int32_t corners, const reach_motion *x,
                                                        const reach_motion *y)
{
    reach_render_group viewport = {};
    viewport.id = id;
    viewport.bounds = input->layout->screen_time_viewport;
    viewport.has_clip = 1;
    viewport.clip = input->layout->screen_time_viewport;
    if (reach_render_command_buffer_begin_group(commands, &viewport) != REACH_OK)
    {
        return;
    }
    reach_render_command_buffer_end_group(commands);
    reach_render_command_buffer_clear_scissor(commands);
    reach_render_group highlight = {};
    highlight.id = id + 1;
    highlight.parent_id = id;
    highlight.bounds = bounds;
    if (x != nullptr)
    {
        highlight.x = *x;
    }
    if (y != nullptr)
    {
        highlight.y = *y;
    }
    if (reach_render_command_buffer_begin_group(commands, &highlight) == REACH_OK)
    {
        reach_settings_push_masked_rect(commands, bounds,
                                        reach_settings_scale(input, REACH_RADIUS_SMALL), corners,
                                        input->theme->accent.faint);
        reach_render_command_buffer_end_group(commands);
    }
    reach_render_command_buffer_set_scissor(commands, input->layout->screen_time_viewport);
}

static void reach_settings_render_screen_time_share(const reach_settings_render_input *input,
                                                    reach_render_command_buffer *commands,
                                                    uint64_t id, reach_rect_f32 bounds,
                                                    reach_render_clip_edge edge, float from,
                                                    float to)
{
    if (from <= 0.0f && to <= 0.0f)
    {
        return;
    }
    const float extent = edge == REACH_RENDER_CLIP_TOP ? bounds.height : bounds.width;
    const float minimum = reach_settings_scale(input, 3.0f);
    const float start = from > 0.0f ? fmaxf(from * extent, minimum) : 0.0f;
    const float end = to > 0.0f ? fmaxf(to * extent, minimum) : 0.0f;
    reach_render_group group = {};
    group.id = id;
    group.bounds = bounds;
    group.has_clip = 1;
    group.clip = bounds;
    group.clip_radius =
        fminf(reach_settings_scale(input, 4.0f), fminf(bounds.width, bounds.height) * 0.5f);
    group.clip_insets[edge] =
        reach_motion_affine(&input->model->screen_time_shares, start - end, extent - start);
    if (reach_render_command_buffer_begin_group(commands, &group) == REACH_OK)
    {
        reach_settings_push_rect(commands, bounds, 0.0f, input->theme->accent.text);
        reach_render_command_buffer_end_group(commands);
    }
}

static void reach_settings_render_screen_time_track(const reach_settings_render_input *input,
                                                    reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_theme *theme = input->theme;
    reach_settings_push_rect(commands, layout->screen_time_toggle_card,
                             reach_settings_scale(input, REACH_RADIUS_SMALL), theme->surface.card);
    reach_settings_push_text(
        commands, layout->screen_time_title, (const uint16_t *)u"Track screen time",
        reach_settings_scale(input,
                             model->screen_time ? REACH_TEXT_SIZE_SMALL : REACH_TEXT_SIZE_MEDIUM),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, theme->text.primary, 1);
    reach_rect_f32 line = layout->screen_time_subtitle;
    reach_settings_push_screen_time_text(
        input, commands, line,
        model->screen_time
            ? (const uint16_t *)u"App names and times stay on this PC"
            : (const uint16_t *)u"Nothing is being recorded. When this is on, app names and",
        REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, theme->text.secondary);
    if (!model->screen_time)
    {
        line.y += line.height;
        reach_settings_push_screen_time_text(
            input, commands, line,
            model->screen_time_row_count > 0
                ? (const uint16_t *)u"times stay on this PC for 90 days. Saved days are below."
                : (const uint16_t *)u"times stay on this PC for 90 days.",
            REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, theme->text.secondary);
    }
    const reach_ui_toggle_style style = {theme->text.tertiary, theme->accent.fill, theme->on_color};
    (void)reach_ui_toggle_motion_render(
        commands, layout->screen_time_toggle, &style,
        reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_TOGGLE, 0),
        &model->screen_time_toggle);
}

static void reach_settings_render_screen_time_app_card(const reach_settings_render_input *input,
                                                       reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_theme *theme = input->theme;
    const reach_rect_f32 card = input->layout->screen_time_app_card;
    const reach_settings_screen_time_row *app = &model->screen_time_rows[model->screen_time_chosen];
    const uint32_t value = app->days[model->screen_time_selected_day];
    uint16_t first[REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY] = {};
    uint16_t second[REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY] = {};
    uint16_t week[REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY] = {};
    reach_settings_append_duration(week, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, app->week);
    (void)reach_append_utf16(week, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                             (const uint16_t *)u" in 7 days");
    if (model->screen_time_view == REACH_SETTINGS_SCREEN_TIME_VIEW_WEEK)
    {
        uint32_t used = 0;
        for (const uint32_t milliseconds : app->days)
        {
            used += milliseconds > 0 ? 1 : 0;
        }
        (void)reach_copy_utf16(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, week);
        (void)reach_format_utf16(second, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                 used == 1 ? "Used on %u day" : "Used on %u days", used);
    }
    else
    {
        if (value > 0)
        {
            reach_settings_append_duration(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, value);
        }
        else
        {
            (void)reach_copy_utf16(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                   (const uint16_t *)u"Not used");
        }
        if (model->screen_time_selected_day == REACH_SETTINGS_SCREEN_TIME_TODAY)
        {
            (void)reach_append_utf16(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                     (const uint16_t *)u" today");
        }
        else
        {
            uint16_t day[32] = {};
            reach_settings_format_screen_time_day(
                day, 32, &model->screen_time_days[model->screen_time_selected_day]);
            (void)reach_append_utf16(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                     (const uint16_t *)u" on ");
            (void)reach_append_utf16(first, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, day);
        }
        (void)reach_copy_utf16(second, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, week);
    }

    reach_settings_push_rect(commands, card, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             theme->accent.faint);
    const float padding = reach_settings_scale(input, 9.0f);
    reach_rect_f32 line = {card.x + padding, card.y + reach_settings_scale(input, 6.0f),
                           card.width - padding * 2.0f, reach_settings_scale(input, 14.0f)};
    reach_settings_push_screen_time_text(input, commands, line, app->name,
                                         REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                         theme->text.primary);
    line.y += line.height;
    reach_settings_push_screen_time_text(input, commands, line, first, REACH_TEXT_WEIGHT_BOLD,
                                         input->text_alignment_leading, theme->text.primary);
    line.y += line.height;
    reach_settings_push_screen_time_text(input, commands, line, second, REACH_TEXT_WEIGHT_NORMAL,
                                         input->text_alignment_leading, theme->text.secondary);
}

static void reach_settings_render_screen_time_summary(const reach_settings_render_input *input,
                                                      reach_render_command_buffer *commands)
{
    static const uint16_t *const views[] = {(const uint16_t *)u"One day",
                                            (const uint16_t *)u"7 days"};
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_theme *theme = input->theme;
    const reach_settings_screen_time_day *days = model->screen_time_days;
    const reach_settings_screen_time_day *today = &days[REACH_SETTINGS_SCREEN_TIME_TODAY];
    const reach_settings_screen_time_day *selected = &days[model->screen_time_selected_day];
    const int32_t week = model->screen_time_view == REACH_SETTINGS_SCREEN_TIME_VIEW_WEEK;
    uint16_t text[REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY] = {};

    if (days[0].month == today->month)
    {
        (void)reach_format_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, "%d \u2013 %d %s",
                                 days[0].day, today->day,
                                 REACH_SETTINGS_SCREEN_TIME_MONTHS[today->month - 1]);
    }
    else
    {
        (void)reach_format_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                 "%d %s \u2013 %d %s", days[0].day,
                                 REACH_SETTINGS_SCREEN_TIME_MONTHS[days[0].month - 1], today->day,
                                 REACH_SETTINGS_SCREEN_TIME_MONTHS[today->month - 1]);
    }
    reach_settings_push_screen_time_text(input, commands, layout->screen_time_range, text,
                                         REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_TRAILING,
                                         theme->text.secondary);

    uint64_t total = 0;
    for (const reach_settings_screen_time_day &day : model->screen_time_days)
    {
        total += day.milliseconds;
    }
    if (week)
    {
        (void)reach_copy_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                               (const uint16_t *)u"Total, 7 days");
    }
    else
    {
        uint16_t day[32] = {};
        reach_settings_format_screen_time_day(day, 32, selected);
        (void)reach_copy_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                               selected == today ? (const uint16_t *)u"Today, "
                                                 : (const uint16_t *)u"");
        (void)reach_append_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY, day);
    }
    reach_settings_push_screen_time_text(input, commands, layout->screen_time_day_label, text,
                                         REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                         theme->text.secondary);
    reach_settings_format_duration(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                   week ? (uint32_t)total : selected->milliseconds);
    reach_settings_push_text(commands, layout->screen_time_total, text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_HEADING),
                             REACH_TEXT_WEIGHT_BOLD, input->text_alignment_leading,
                             theme->text.primary, 1);

    reach_rect_f32 usual = layout->screen_time_usual;
    if (model->screen_time_usual_day > 0)
    {
        const float dash = reach_settings_scale(input, 14.0f);
        const float indent = dash + reach_settings_scale(input, 6.0f);
        (void)reach_ui_separator_render(
            commands,
            reach_ui_horizontal_separator_bounds(usual.x, usual.y + usual.height * 0.5f, dash),
            theme->text.secondary);
        usual.x += indent;
        usual.width -= indent;
        (void)reach_copy_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                               (const uint16_t *)u"Usual day ");
        reach_settings_append_duration(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                                       model->screen_time_usual_day);
    }
    else
    {
        (void)reach_copy_utf16(text, REACH_SETTINGS_SCREEN_TIME_TEXT_CAPACITY,
                               model->screen_time_row_count > 0
                                   ? (const uint16_t *)u"Usual day: after two full days"
                                   : (const uint16_t *)u"");
    }
    reach_settings_push_screen_time_text(input, commands, usual, text, REACH_TEXT_WEIGHT_NORMAL,
                                         input->text_alignment_leading, theme->text.secondary);
    if (model->screen_time_row_count > 0)
    {
        reach_settings_render_screen_time_app_card(input, commands);
    }

    reach_ui_segmented_control_style style = {};
    style.track = theme->settings_background;
    style.selection = theme->surface.card;
    style.text = theme->text.secondary;
    style.selected_text = theme->text.primary;
    style.selection_inset = reach_settings_scale(input, 3.0f);
    style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    style.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    (void)reach_ui_segmented_control_motion_render(
        commands, layout->screen_time_view_selector, views, REACH_SETTINGS_SCREEN_TIME_VIEW_COUNT,
        &style, reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_VIEW, 0),
        &model->screen_time_view_selection);
}

static void reach_settings_render_screen_time_day_labels(const reach_settings_render_input *input,
                                                         reach_render_command_buffer *commands,
                                                         size_t index, int32_t selected)
{
    const reach_settings_model *model = input->model;
    const reach_theme *theme = input->theme;
    const reach_settings_screen_time_day *day = &model->screen_time_days[index];
    const int32_t weight = selected ? REACH_TEXT_WEIGHT_BOLD : REACH_TEXT_WEIGHT_NORMAL;
    reach_rect_f32 line = input->layout->screen_time_day_labels[index];
    uint16_t text[32] = {};

    reach_settings_format_duration(text, 32, day->milliseconds);
    reach_settings_push_screen_time_text(
        input, commands, line, day->milliseconds > 0 ? text : REACH_SETTINGS_SCREEN_TIME_UNUSED,
        weight, REACH_TEXT_ALIGNMENT_CENTER, theme->text.primary);
    line.y += line.height;
    if (day->milliseconds > 0 && model->screen_time_row_count > 1)
    {
        const uint32_t value = model->screen_time_rows[model->screen_time_chosen].days[index];
        reach_settings_format_duration(text, 32, value);
        reach_settings_push_screen_time_text(
            input, commands, line, value > 0 ? text : REACH_SETTINGS_SCREEN_TIME_UNUSED, weight,
            REACH_TEXT_ALIGNMENT_CENTER, theme->accent.text);
    }
    line.y += line.height;
    if (index == REACH_SETTINGS_SCREEN_TIME_TODAY)
    {
        (void)reach_copy_utf16(text, 32, (const uint16_t *)u"Today");
    }
    else
    {
        (void)reach_format_utf16(text, 32, "%s %d",
                                 REACH_SETTINGS_SCREEN_TIME_WEEKDAYS[day->weekday], day->day);
    }
    reach_settings_push_screen_time_text(input, commands, line, text, weight,
                                         REACH_TEXT_ALIGNMENT_CENTER,
                                         selected ? theme->text.primary : theme->text.secondary);
}

static void reach_settings_render_screen_time_days(const reach_settings_render_input *input,
                                                   reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_theme *theme = input->theme;
    const reach_rect_f32 plot = layout->screen_time_plot;
    const int32_t one_day = model->screen_time_view == REACH_SETTINGS_SCREEN_TIME_VIEW_DAY;
    if (one_day && model->screen_time_row_count > 0)
    {
        const reach_motion x = reach_motion_affine(&model->screen_time_day_selection,
                                                   layout->screen_time_columns[0].width, 0.0f);
        reach_settings_render_screen_time_highlight(
            input, commands, reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_DAY, 0),
            layout->screen_time_columns[0],
            REACH_RENDER_CORNER_TOP_LEFT | REACH_RENDER_CORNER_TOP_RIGHT, &x, nullptr);
    }
    if (model->screen_time_usual_day > 0)
    {
        const float share =
            (float)model->screen_time_usual_day / (float)model->screen_time_longest_day;
        (void)reach_ui_separator_render(
            commands,
            reach_ui_horizontal_separator_bounds(plot.x, plot.y + plot.height * (1.0f - share),
                                                 plot.width),
            theme->text.secondary);
    }
    const reach_color bar_color =
        reach_theme_color_mix(theme->surface.card, theme->accent.text, theme->accent.text_muted.a);
    for (size_t index = 0; index < REACH_SETTINGS_SCREEN_TIME_DAY_COUNT; ++index)
    {
        const reach_rect_f32 bar = layout->screen_time_bars[index];
        if (bar.height > 0.0f)
        {
            reach_settings_push_masked_rect(
                commands, bar, fminf(reach_settings_scale(input, 7.0f), bar.height * 0.5f),
                REACH_RENDER_CORNER_TOP_LEFT | REACH_RENDER_CORNER_TOP_RIGHT, bar_color);
        }
        reach_settings_render_screen_time_day_labels(
            input, commands, index, one_day && index == model->screen_time_selected_day);
    }
    for (size_t index = 0; index < REACH_SETTINGS_SCREEN_TIME_DAY_COUNT; ++index)
    {
        const reach_settings_screen_time_day *day = &model->screen_time_days[index];
        reach_settings_render_screen_time_share(
            input, commands,
            reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_DAY, index + 1),
            layout->screen_time_app_bars[index], REACH_RENDER_CLIP_TOP, day->app_share_from,
            day->app_share);
    }
}

static reach_rect_f32
reach_settings_screen_time_row_content(const reach_settings_render_input *input, reach_rect_f32 row)
{
    const float left = reach_settings_scale(input, 42.0f);
    return {row.x + left, row.y, row.width - left - reach_settings_scale(input, 5.0f), row.height};
}

static void reach_settings_render_screen_time_row(const reach_settings_render_input *input,
                                                  reach_render_command_buffer *commands,
                                                  size_t index)
{
    const reach_theme *theme = input->theme;
    const reach_settings_model *model = input->model;
    const reach_settings_screen_time_row *entry = &model->screen_time_rows[index];
    const reach_rect_f32 row = input->layout->screen_time_rows[index];
    const uint32_t value = reach_settings_screen_time_row_value(model, entry);
    const float size = reach_settings_scale(input, 26.0f);
    const reach_rect_f32 icon = {row.x + reach_settings_scale(input, 7.0f),
                                 row.y + (row.height - size) * 0.5f, size, size};
    if (entry->icon != 0)
    {
        reach_settings_push_app_icon(commands, icon, entry->icon, 1.0f);
    }
    else
    {
        reach_settings_push_rect(commands, icon, reach_settings_scale(input, REACH_RADIUS_MIN),
                                 theme->fill.secondary);
        reach_settings_push_icon(commands, icon, theme->text.secondary,
                                 REACH_VECTOR_ICON_EXECUTABLE, 0.24f);
    }

    const reach_rect_f32 content = reach_settings_screen_time_row_content(input, row);
    const float time_width = reach_settings_scale(input, 60.0f);
    const float text_height = reach_settings_scale(input, 14.0f);
    const float text_y = row.y + row.height * 0.5f - reach_settings_scale(input, 11.0f);
    const int32_t weight =
        index == model->screen_time_chosen ? REACH_TEXT_WEIGHT_BOLD : REACH_TEXT_WEIGHT_NORMAL;
    const reach_color color = value > 0 ? theme->text.primary : theme->text.secondary;
    uint16_t time[32] = {};
    reach_settings_format_duration(time, 32, value);
    reach_settings_push_screen_time_text(
        input, commands, {content.x, text_y, fmaxf(content.width - time_width, 0.0f), text_height},
        entry->name, weight, input->text_alignment_leading, color);
    reach_settings_push_screen_time_text(
        input, commands, {content.x + content.width - time_width, text_y, time_width, text_height},
        value > 0 ? time : REACH_SETTINGS_SCREEN_TIME_UNUSED, weight, REACH_TEXT_ALIGNMENT_TRAILING,
        color);
}

static void reach_settings_render_screen_time_more(const reach_settings_render_input *input,
                                                   reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_theme *theme = input->theme;
    const reach_rect_f32 button = input->layout->screen_time_more;
    const reach_ui_button_style style = reach_settings_button_style(input, theme->surface.card);
    reach_ui_button_render(
        commands, button, (const uint16_t *)u"", &style, 1,
        reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_MORE, 0),
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_SCREEN_TIME_MORE));

    uint32_t rest = 0;
    for (size_t index = model->screen_time_shown_count; index < model->screen_time_row_count;
         ++index)
    {
        rest += reach_settings_screen_time_row_value(model, &model->screen_time_rows[index]);
    }
    uint16_t label[32] = {};
    uint16_t detail[32] = {};
    if (model->screen_time_expanded)
    {
        (void)reach_copy_utf16(label, 32, (const uint16_t *)u"Show fewer");
    }
    else
    {
        (void)reach_format_utf16(
            label, 32, "Show %u more",
            (uint32_t)(model->screen_time_row_count - model->screen_time_shown_count));
        if (rest > 0)
        {
            reach_settings_format_duration(detail, 32, rest);
        }
        else
        {
            (void)reach_copy_utf16(detail, 32, (const uint16_t *)u"used on other days");
        }
    }
    reach_rect_f32 content = reach_settings_screen_time_row_content(input, button);
    reach_settings_push_screen_time_text(input, commands, content, label,
                                         REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                         theme->text.primary);
    const float label_width = reach_settings_scale(input, 82.0f);
    content.x += label_width;
    content.width = fmaxf(content.width - label_width, 0.0f);
    reach_settings_push_screen_time_text(input, commands, content, detail, REACH_TEXT_WEIGHT_NORMAL,
                                         input->text_alignment_leading, theme->text.secondary);
}

static void reach_settings_render_screen_time_message(const reach_settings_render_input *input,
                                                      reach_render_command_buffer *commands)
{
    const reach_theme *theme = input->theme;
    const int32_t tracking = input->model->screen_time;
    reach_rect_f32 line = input->layout->screen_time_message;
    line.height *= 0.5f;
    reach_settings_push_text(
        commands, line,
        tracking ? (const uint16_t *)u"Nothing here yet" : (const uint16_t *)u"No saved days",
        reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_SEMIBOLD,
        input->text_alignment_leading, theme->text.primary, 1);
    line.y += line.height;
    reach_settings_push_screen_time_text(
        input, commands, line,
        tracking ? (const uint16_t *)u"Apps show up as you use them."
                 : (const uint16_t *)u"Turn on tracking above to see time per app.",
        REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, theme->text.secondary);
}

static void reach_settings_render_screen_time_list(const reach_settings_render_input *input,
                                                   reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const reach_motion y = reach_motion_affine(&model->screen_time_app_selection,
                                               layout->screen_time_rows[0].height, 0.0f);
    reach_settings_render_screen_time_highlight(
        input, commands, reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_APP, 0),
        layout->screen_time_rows[0], REACH_RENDER_CORNER_ALL, nullptr, &y);
    for (size_t index = 0; index < layout->screen_time_row_count; ++index)
    {
        const reach_rect_f32 row = layout->screen_time_rows[index];
        if (row.y + row.height <= viewport.y || row.y >= viewport.y + viewport.height)
        {
            continue;
        }
        reach_settings_render_screen_time_row(input, commands, index);
        const float bar_height = reach_settings_scale(input, 4.0f);
        const reach_rect_f32 content = reach_settings_screen_time_row_content(input, row);
        reach_settings_render_screen_time_share(
            input, commands,
            reach_settings_control_group_id(REACH_SETTINGS_HIT_SCREEN_TIME_APP, index + 1),
            {content.x, row.y + row.height * 0.5f + reach_settings_scale(input, 7.0f),
             content.width, bar_height},
            REACH_RENDER_CLIP_RIGHT, model->screen_time_rows[index].share_from,
            model->screen_time_rows[index].share);
    }
    if (model->screen_time_foldable)
    {
        reach_settings_render_screen_time_more(input, commands);
    }
}

void reach_settings_render_screen_time_page(const reach_settings_render_input *input,
                                            reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_render_command_buffer_set_scissor(commands, layout->screen_time_viewport);
    reach_settings_render_screen_time_track(input, commands);
    if (model->screen_time_days[0].month > 0)
    {
        reach_settings_push_rect(commands, layout->screen_time_card,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);
        reach_settings_render_screen_time_summary(input, commands);
        reach_settings_render_screen_time_days(input, commands);
        if (model->screen_time_row_count > 0)
        {
            reach_settings_render_screen_time_list(input, commands);
        }
        else
        {
            reach_settings_render_screen_time_message(input, commands);
        }
    }
    reach_render_command_buffer_clear_scissor(commands);
    if (layout->screen_time_scrollbar_thumb.height > 0.0f)
    {
        (void)reach_scroll_view_push_scrollbar(
            &model->screen_time_scroll, {0.0f, 0.0f, 0.0f, 0.0f},
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}
