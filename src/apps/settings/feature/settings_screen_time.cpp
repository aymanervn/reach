#include "settings_pages_internal.h"

#include <algorithm>
#include <string.h>

static constexpr size_t REACH_SETTINGS_SCREEN_TIME_TODAY = REACH_SETTINGS_SCREEN_TIME_DAY_COUNT - 1;
static constexpr size_t REACH_SETTINGS_SCREEN_TIME_FOLDED_ROWS = 8;
static constexpr uint32_t REACH_SETTINGS_SCREEN_TIME_SHORTEST_SCALE = 3600000;
static constexpr uint32_t REACH_SETTINGS_SCREEN_TIME_USUAL_DAYS = 2;

const uint16_t *reach_settings_screen_time_page_title(void)
{
    return (const uint16_t *)u"Screen Time";
}

void reach_settings_model_set_screen_time(reach_settings_model *model, int32_t enabled,
                                          int32_t animate)
{
    const float target = enabled ? 1.0f : 0.0f;
    if (!animate)
    {
        reach_motion_set(&model->screen_time_toggle, target);
    }
    else if (model->screen_time != enabled)
    {
        reach_settings_animate(&model->screen_time_toggle, target, REACH_MOTION_PRESET_BOUNCY);
    }
    model->screen_time = enabled;
}

static int32_t reach_settings_screen_time_month_days(int32_t year, int32_t month)
{
    static constexpr int32_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int32_t leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return days[month - 1] + (month == 2 && leap ? 1 : 0);
}

static void reach_settings_screen_time_previous_day(reach_clock_sample *date)
{
    date->weekday = (date->weekday + 6) % 7;
    if (--date->day > 0)
    {
        return;
    }
    if (--date->month == 0)
    {
        date->month = 12;
        --date->year;
    }
    date->day = reach_settings_screen_time_month_days(date->year, date->month);
}

uint32_t reach_settings_screen_time_row_value(const reach_settings_model *model,
                                              const reach_settings_screen_time_row *row)
{
    return model->screen_time_view == REACH_SETTINGS_SCREEN_TIME_VIEW_WEEK
               ? row->week
               : row->days[model->screen_time_selected_day];
}

static void reach_settings_screen_time_move(reach_motion *motion, float target, int32_t animate)
{
    if (animate)
    {
        reach_settings_animate(motion, target, REACH_MOTION_PRESET_BOUNCY);
    }
    else
    {
        reach_motion_set(motion, target);
    }
}

static void reach_settings_screen_time_order_rows(reach_settings_model *model)
{
    reach_settings_screen_time_row *rows = model->screen_time_rows;
    const size_t count = model->screen_time_row_count;
    std::sort(
        rows, rows + count,
        [model](const reach_settings_screen_time_row &a, const reach_settings_screen_time_row &b)
        {
            const uint32_t first = reach_settings_screen_time_row_value(model, &a);
            const uint32_t second = reach_settings_screen_time_row_value(model, &b);
            if (first != second)
            {
                return first > second;
            }
            return a.week != b.week ? a.week > b.week : reach_utf16_compare(a.name, b.name) < 0;
        });

    size_t shown = 0;
    while (shown < count && shown < REACH_SETTINGS_SCREEN_TIME_FOLDED_ROWS &&
           reach_settings_screen_time_row_value(model, &rows[shown]) > 0)
    {
        ++shown;
    }
    size_t chosen = 0;
    for (size_t index = 0; index < count; ++index)
    {
        if (reach_screen_time_same_app(rows[index].key, model->screen_time_picked_key))
        {
            chosen = index;
            break;
        }
    }
    model->screen_time_foldable = count - shown > 1;
    if (!model->screen_time_foldable || model->screen_time_expanded)
    {
        shown = count;
    }
    else if (chosen >= shown)
    {
        std::rotate(rows + shown, rows + chosen, rows + chosen + 1);
        chosen = shown;
        ++shown;
    }
    model->screen_time_chosen = chosen;
    model->screen_time_shown_count = shown;
}

static void reach_settings_screen_time_arrange(reach_settings_model *model, int32_t animate)
{
    const float progress = reach_motion_value(&model->screen_time_shares);
    for (size_t index = 0; index < model->screen_time_row_count; ++index)
    {
        reach_settings_screen_time_row *row = &model->screen_time_rows[index];
        row->share_from += (row->share - row->share_from) * progress;
    }
    for (reach_settings_screen_time_day &day : model->screen_time_days)
    {
        day.app_share_from += (day.app_share - day.app_share_from) * progress;
    }

    reach_settings_screen_time_order_rows(model);

    const reach_settings_screen_time_row *rows = model->screen_time_rows;
    uint32_t longest = 1;
    for (size_t index = 0; index < model->screen_time_row_count; ++index)
    {
        const uint32_t value = reach_settings_screen_time_row_value(model, &rows[index]);
        longest = value > longest ? value : longest;
    }
    for (size_t index = 0; index < model->screen_time_row_count; ++index)
    {
        reach_settings_screen_time_row *row = &model->screen_time_rows[index];
        row->share = (float)reach_settings_screen_time_row_value(model, row) / (float)longest;
    }
    for (size_t index = 0; index < REACH_SETTINGS_SCREEN_TIME_DAY_COUNT; ++index)
    {
        model->screen_time_days[index].app_share =
            model->screen_time_row_count > 1 ? (float)rows[model->screen_time_chosen].days[index] /
                                                   (float)model->screen_time_longest_day
                                             : 0.0f;
    }

    reach_motion_set(&model->screen_time_shares, animate ? 0.0f : 1.0f);
    if (animate)
    {
        reach_settings_animate(&model->screen_time_shares, 1.0f, REACH_MOTION_PRESET_SMOOTH);
    }
    reach_settings_screen_time_move(&model->screen_time_view_selection,
                                    (float)model->screen_time_view, animate);
    reach_settings_screen_time_move(&model->screen_time_day_selection,
                                    (float)model->screen_time_selected_day, animate);
    reach_settings_screen_time_move(&model->screen_time_app_selection,
                                    (float)model->screen_time_chosen, animate);
}

void reach_settings_model_open_screen_time(reach_settings_model *model)
{
    model->screen_time_view = REACH_SETTINGS_SCREEN_TIME_VIEW_DAY;
    model->screen_time_selected_day = REACH_SETTINGS_SCREEN_TIME_TODAY;
    model->screen_time_longest_day = REACH_SETTINGS_SCREEN_TIME_SHORTEST_SCALE;
    model->screen_time_expanded = 0;
    model->screen_time_picked_key[0] = 0;
    reach_settings_scroll_to_top(&model->screen_time_scroll);
    reach_settings_screen_time_arrange(model, 0);
}

void reach_settings_model_select_screen_time_view(reach_settings_model *model,
                                                  reach_settings_screen_time_view view)
{
    model->screen_time_view = view;
    reach_settings_screen_time_arrange(model, 1);
}

void reach_settings_model_select_screen_time_day(reach_settings_model *model, size_t day)
{
    model->screen_time_view = REACH_SETTINGS_SCREEN_TIME_VIEW_DAY;
    model->screen_time_selected_day = day;
    reach_settings_screen_time_arrange(model, 1);
}

void reach_settings_model_select_screen_time_app(reach_settings_model *model, size_t row)
{
    if (row >= model->screen_time_shown_count)
    {
        return;
    }
    (void)reach_copy_utf16(model->screen_time_picked_key, 260, model->screen_time_rows[row].key);
    reach_settings_screen_time_arrange(model, 1);
}

void reach_settings_model_toggle_screen_time_list(reach_settings_model *model)
{
    model->screen_time_expanded = !model->screen_time_expanded;
    reach_settings_screen_time_arrange(model, 1);
}

static reach_settings_screen_time_row *
reach_settings_screen_time_row_for(reach_settings_model *model, const reach_screen_time_app *app)
{
    for (size_t index = 0; index < model->screen_time_row_count; ++index)
    {
        if (reach_screen_time_same_app(model->screen_time_rows[index].key, app->key))
        {
            return &model->screen_time_rows[index];
        }
    }
    if (model->screen_time_row_count == REACH_SCREEN_TIME_APP_CAPACITY)
    {
        return nullptr;
    }
    reach_settings_screen_time_row *row = &model->screen_time_rows[model->screen_time_row_count++];
    *row = {};
    memcpy(row->key, app->key, sizeof(row->key));
    memcpy(row->name, app->name, sizeof(row->name));
    memcpy(row->icon_ref, app->icon_ref, sizeof(row->icon_ref));
    return row;
}

void reach_settings_model_apply_screen_time(reach_settings_model *model,
                                            const reach_screen_time_history *history,
                                            const reach_clock_sample *today, int32_t today_number)
{
    reach_screen_time_usage usage[REACH_SCREEN_TIME_APP_CAPACITY];
    reach_clock_sample date = *today;
    uint64_t earlier_total = 0;
    uint32_t earlier_days = 0;
    model->screen_time_row_count = 0;
    model->screen_time_longest_day = REACH_SETTINGS_SCREEN_TIME_SHORTEST_SCALE;
    for (size_t back = 0; back < REACH_SETTINGS_SCREEN_TIME_DAY_COUNT; ++back)
    {
        const size_t index = REACH_SETTINGS_SCREEN_TIME_TODAY - back;
        reach_settings_screen_time_day *day = &model->screen_time_days[index];
        day->weekday = date.weekday;
        day->month = date.month;
        day->day = date.day;
        const size_t count =
            reach_screen_time_day_usage(history, today_number - (int32_t)back, usage,
                                        REACH_SCREEN_TIME_APP_CAPACITY, &day->milliseconds);
        for (size_t entry = 0; entry < count; ++entry)
        {
            reach_settings_screen_time_row *row =
                reach_settings_screen_time_row_for(model, &history->apps[usage[entry].app]);
            if (row != nullptr)
            {
                row->days[index] = usage[entry].milliseconds;
                row->week += usage[entry].milliseconds;
            }
        }
        if (day->milliseconds > model->screen_time_longest_day)
        {
            model->screen_time_longest_day = day->milliseconds;
        }
        if (index != REACH_SETTINGS_SCREEN_TIME_TODAY && day->milliseconds > 0)
        {
            earlier_total += day->milliseconds;
            ++earlier_days;
        }
        reach_settings_screen_time_previous_day(&date);
    }
    model->screen_time_usual_day = earlier_days >= REACH_SETTINGS_SCREEN_TIME_USUAL_DAYS
                                       ? (uint32_t)(earlier_total / earlier_days)
                                       : 0;
    reach_settings_screen_time_arrange(model, 0);
}

void reach_settings_model_scroll_screen_time(reach_settings_model *model, float delta)
{
    (void)reach_scroll_view_scroll_by(&model->screen_time_scroll, delta,
                                      reach_motion_now_seconds());
}

static float reach_settings_layout_screen_time_track(reach_settings_layout *layout,
                                                     const reach_settings_model *model, float y,
                                                     int32_t compact, float scale)
{
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const float padding = 14.0f * scale;
    const float toggle_width = 40.0f * scale;
    const float toggle_height = 22.0f * scale;
    const float x = viewport.x + padding;
    const float toggle_x = viewport.x + viewport.width - padding - toggle_width;
    const float text_width = toggle_x - padding - x;
    const float line = 14.0f * scale;
    float height = 34.0f * scale;
    if (!model->screen_time)
    {
        height = 78.0f * scale;
        layout->screen_time_title = {x, y + 13.0f * scale, text_width, 18.0f * scale};
        layout->screen_time_subtitle = {x, y + 35.0f * scale, text_width, line};
    }
    else if (compact)
    {
        height = 40.0f * scale;
        layout->screen_time_title = {x, y + 6.0f * scale, text_width, line};
        layout->screen_time_subtitle = {x, y + 21.0f * scale, text_width, line};
    }
    else
    {
        const float title_width = 124.0f * scale;
        layout->screen_time_title = {x, y, title_width, height};
        layout->screen_time_subtitle = {x + title_width, y, text_width - title_width, height};
    }
    layout->screen_time_toggle_card = {viewport.x, y, viewport.width, height};
    layout->screen_time_toggle = {toggle_x, y + (height - toggle_height) * 0.5f, toggle_width,
                                  toggle_height};
    return y + height;
}

static float reach_settings_layout_screen_time_summary(reach_settings_layout *layout, float y,
                                                       int32_t compact, float scale)
{
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const float right = viewport.x + viewport.width;
    const float selector_height = 30.0f * scale;
    y += (compact ? 5.0f : 9.0f) * scale;
    layout->screen_time_view_selector = {viewport.x + 12.0f * scale, y, 122.0f * scale,
                                         selector_height};
    const float range_x =
        layout->screen_time_view_selector.x + layout->screen_time_view_selector.width;
    layout->screen_time_range = {range_x, y, right - 15.0f * scale - range_x, selector_height};
    y += selector_height + (compact ? 3.0f : 10.0f) * scale;

    const float x = viewport.x + 14.0f * scale;
    const float inner = right - 10.0f * scale - x;
    const float gap = 9.0f * scale;
    const float card_width = (inner - gap) * 0.524f;
    const float label_width = inner - gap - card_width;
    layout->screen_time_day_label = {x, y, label_width, 14.0f * scale};
    layout->screen_time_total = {x, y + 14.0f * scale, label_width, 28.0f * scale};
    layout->screen_time_usual = {x, y + 42.0f * scale, label_width, 14.0f * scale};
    layout->screen_time_app_card = {x + inner - card_width, y + 1.0f * scale, card_width,
                                    54.0f * scale};
    return y + 56.0f * scale + (compact ? 5.0f : 9.0f) * scale;
}

static float reach_settings_layout_screen_time_days(reach_settings_layout *layout,
                                                    const reach_settings_model *model, float y,
                                                    int32_t compact, float scale)
{
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const float margin = (compact ? 5.0f : 8.0f) * scale;
    const float plot_height = (compact ? 53.0f : 113.0f) * scale;
    const float bar_width = (compact ? 26.0f : 39.0f) * scale;
    const float app_width = bar_width * 0.42f;
    const float plot_y = y + 9.0f * scale;
    const float plot_bottom = plot_y + plot_height;
    const float bottom = plot_bottom + 47.0f * scale;
    layout->screen_time_plot = {viewport.x + margin, plot_y, viewport.width - margin * 2.0f,
                                plot_height};
    const float column = layout->screen_time_plot.width / REACH_SETTINGS_SCREEN_TIME_DAY_COUNT;
    for (size_t index = 0; index < REACH_SETTINGS_SCREEN_TIME_DAY_COUNT; ++index)
    {
        const float column_x = layout->screen_time_plot.x + column * (float)index;
        const uint32_t milliseconds = model->screen_time_days[index].milliseconds;
        const float share = (float)milliseconds / (float)model->screen_time_longest_day;
        const float bar_height = milliseconds > 0 ? fmaxf(share * plot_height, 3.0f * scale) : 0.0f;
        layout->screen_time_columns[index] = {column_x, y, column, bottom - y};
        layout->screen_time_bars[index] = {column_x + (column - bar_width) * 0.5f,
                                           plot_bottom - bar_height, bar_width, bar_height};
        layout->screen_time_app_bars[index] = {column_x + (column - app_width) * 0.5f, plot_y,
                                               app_width, plot_height};
        layout->screen_time_day_labels[index] = {column_x, plot_bottom + 4.0f * scale, column,
                                                 13.0f * scale};
    }
    return bottom;
}

static float reach_settings_layout_screen_time_list(reach_settings_layout *layout,
                                                    const reach_settings_model *model, float y,
                                                    int32_t compact, float scale)
{
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const float inset = 5.0f * scale;
    const float x = viewport.x + inset;
    const float width = viewport.width - inset * 2.0f;
    if (model->screen_time_row_count == 0)
    {
        layout->screen_time_message = {viewport.x + 14.0f * scale, y + 14.0f * scale,
                                       viewport.width - 28.0f * scale, 36.0f * scale};
        return y + 64.0f * scale;
    }
    const float row_height = (compact ? 36.0f : 39.0f) * scale;
    layout->screen_time_row_count = model->screen_time_shown_count;
    for (size_t index = 0; index < layout->screen_time_row_count; ++index)
    {
        layout->screen_time_rows[index] = {x, y, width, row_height};
        y += row_height;
    }
    if (model->screen_time_foldable)
    {
        layout->screen_time_more = {x, y, width, 33.0f * scale};
        y += 33.0f * scale;
    }
    return y + inset;
}

void reach_settings_layout_screen_time(reach_settings_layout *layout, reach_settings_model *model,
                                       float scale)
{
    const reach_rect_f32 viewport = layout->screen_time_viewport;
    const int32_t compact = viewport.width < 424.0f * scale;
    const float top =
        viewport.y - reach_scroll_view_value_at(&model->screen_time_scroll, layout->scroll_time);
    float y = reach_settings_layout_screen_time_track(layout, model, top, compact, scale) +
              (compact ? 6.0f : 9.0f) * scale;
    const float card_top = y;
    y = reach_settings_layout_screen_time_summary(layout, y, compact, scale);
    y = reach_settings_layout_screen_time_days(layout, model, y, compact, scale);
    y = reach_settings_layout_screen_time_list(layout, model, y, compact, scale);
    layout->screen_time_card = {viewport.x, card_top, viewport.width, y - card_top};
    reach_settings_layout_scroll(&model->screen_time_scroll, viewport,
                                 layout->screen_time_scrollbar_track, y - top, 34.0f * scale,
                                 layout->scroll_time, &layout->screen_time_scrollbar_thumb);
}
