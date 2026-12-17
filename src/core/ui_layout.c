#include "reach/core/ui_layout.h"
#include "reach/core/typography.h"

#include <math.h>

static float reach_scale(float value, float dpi_scale)
{
    return value * (dpi_scale > 0.0f ? dpi_scale : 1.0f);
}

static size_t reach_visible_launcher_result_count(const reach_launcher_model *launcher)
{
    if (launcher == 0)
    {
        return 0;
    }
    size_t capacity = launcher->visible_result_capacity > 0 ? launcher->visible_result_capacity
                                                            : REACH_SEARCH_VISIBLE_RESULTS;
    return launcher->result_count < capacity ? launcher->result_count : capacity;
}

static int32_t reach_launcher_message_row_visible(const reach_launcher_model *launcher)
{
    return launcher != 0 && (launcher->search_error || launcher->category_empty) &&
           launcher->result_count == 0 && launcher->query_length > 0;
}

reach_result reach_dock_layout_compute(const reach_dock_model *dock,
                                       const reach_ui_layout_input *input,
                                       reach_dock_layout *out_layout)
{
    if (dock == 0 || input == 0 || out_layout == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float dock_height = reach_scale(dock->height, scale);
    float dock_x = input->work_area.x + input->work_area.width * 0.5f;
    float dock_y = input->work_area.y + input->work_area.height - dock_height -
                   reach_scale(REACH_DOCK_BOTTOM_MARGIN_DP, scale);
    float available_width =
        input->work_area.width - reach_scale(REACH_DOCK_SIDE_MARGIN_DP * 2.0f, scale);
    if (available_width < 1.0f)
    {
        available_width = input->work_area.width > 0.0f ? 1.0f : 0.0f;
    }

    out_layout->bounds.x = dock_x;
    out_layout->bounds.y = dock_y;
    out_layout->bounds.width = 0.0f;
    out_layout->bounds.height = dock_height;
    out_layout->app_slot_count = 0;
    out_layout->available_width = available_width;
    out_layout->native_height = dock_height;
    out_layout->content_scale = 1.0f;

    return REACH_OK;
}

reach_result reach_launcher_layout_compute(const reach_launcher_model *launcher,
                                           const reach_ui_layout_input *input,
                                           reach_launcher_layout *out_layout)
{
    if (launcher == 0 || input == 0 || out_layout == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float border_thickness = input->border_thickness > 0.0f ? input->border_thickness : 0.0f;
    float screen_margin = reach_scale(REACH_LAUNCHER_SCREEN_MARGIN_DP, scale);
    float available_width = input->monitor_bounds.width - screen_margin * 2.0f;
    if (available_width <= 0.0f)
    {
        screen_margin = 0.0f;
        available_width = input->monitor_bounds.width;
    }
    float search_content_width = reach_scale(REACH_LAUNCHER_WIDTH_DP, scale);
    float search_content_height = reach_scale(REACH_LAUNCHER_SEARCH_HEIGHT_DP, scale);

    out_layout->search_box.width = search_content_width + border_thickness * 2.0f;
    if (out_layout->search_box.width > available_width)
    {
        out_layout->search_box.width = available_width;
        search_content_width = out_layout->search_box.width - border_thickness * 2.0f;
        if (search_content_width < 0.0f)
        {
            search_content_width = 0.0f;
        }
    }
    out_layout->search_box.height = search_content_height + border_thickness * 2.0f;
    out_layout->search_box.x = input->monitor_bounds.x +
                               (input->monitor_bounds.width - out_layout->search_box.width) * 0.5f;
    out_layout->search_box.y = input->monitor_bounds.y + input->monitor_bounds.height * 0.25f -
                               out_layout->search_box.height * 0.5f;
    size_t visible_capacity = launcher->visible_result_capacity > 0
                                  ? launcher->visible_result_capacity
                                  : REACH_SEARCH_VISIBLE_RESULTS;
    float max_visible_results_dp = REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP * 3.0f +
                                   REACH_LAUNCHER_ROW_HEIGHT_DP * (float)visible_capacity;
    float category_area_dp = REACH_LAUNCHER_CATEGORY_HEIGHT_DP + REACH_LAUNCHER_RESULTS_PADDING_DP;
    float envelope_height =
        out_layout->search_box.height +
        reach_scale(REACH_LAUNCHER_RESULTS_PADDING_DP * 2.0f + category_area_dp +
                        max_visible_results_dp + REACH_LAUNCHER_FOOTER_HEIGHT_DP,
                    scale);
    float maximum_y =
        input->monitor_bounds.y + input->monitor_bounds.height - screen_margin - envelope_height;
    if (out_layout->search_box.y > maximum_y)
    {
        out_layout->search_box.y = maximum_y;
    }
    if (out_layout->search_box.y < input->monitor_bounds.y + screen_margin)
    {
        out_layout->search_box.y = input->monitor_bounds.y + screen_margin;
    }
    out_layout->envelope_bounds = out_layout->search_box;
    out_layout->envelope_bounds.height =
        envelope_height + reach_scale(REACH_LAUNCHER_BOUNCE_HEADROOM_DP, scale);

    float search_right_padding_x = reach_scale(22.0f, scale);
    float search_text_padding_y = reach_scale(8.0f, scale);
    float search_icon_size = reach_scale(22.0f, scale);
    float search_icon_pad = (search_content_height - search_icon_size) * 0.5f;
    if (search_icon_pad < 0.0f)
    {
        search_icon_pad = 0.0f;
    }
    out_layout->search_icon.width = search_icon_size;
    out_layout->search_icon.height = search_icon_size;
    out_layout->search_icon.x = out_layout->search_box.x + border_thickness + search_icon_pad;
    out_layout->search_icon.y = out_layout->search_box.y + border_thickness + search_icon_pad;
    float textbox_inset = reach_scale(REACH_TEXT_SIZE_XLARGE * REACH_TEXTBOX_INSET_RATIO, scale);
    out_layout->search_text_input.x =
        out_layout->search_icon.x + search_icon_size + reach_scale(14.0f, scale) - textbox_inset;
    out_layout->search_text_input.y =
        out_layout->search_box.y + border_thickness + search_text_padding_y;
    float suggestion_icon_size = reach_scale(19.0f, scale);
    out_layout->search_suggestion_icon.width = suggestion_icon_size;
    out_layout->search_suggestion_icon.height = suggestion_icon_size;
    out_layout->search_suggestion_icon.x = out_layout->search_box.x + border_thickness +
                                           search_content_width - search_right_padding_x -
                                           suggestion_icon_size;
    out_layout->search_suggestion_icon.y = out_layout->search_box.y + border_thickness +
                                           (search_content_height - suggestion_icon_size) * 0.5f;
    out_layout->search_text_input.width = out_layout->search_suggestion_icon.x -
                                          reach_scale(8.0f, scale) -
                                          out_layout->search_text_input.x;
    if (out_layout->search_text_input.width < 0.0f)
    {
        out_layout->search_text_input.width = 0.0f;
    }
    out_layout->search_text_input.height = search_content_height - search_text_padding_y * 2.0f;

    float search_results_top_padding = reach_scale(REACH_LAUNCHER_RESULTS_PADDING_DP, scale);
    float search_results_bottom_padding =
        reach_scale(REACH_LAUNCHER_RESULTS_PADDING_DP, scale) + border_thickness;
    out_layout->search_results.x = out_layout->search_box.x;
    out_layout->search_results.y =
        out_layout->search_box.y + out_layout->search_box.height - border_thickness;
    out_layout->search_results.width = out_layout->search_box.width;
    size_t visible_result_count = reach_visible_launcher_result_count(launcher);
    size_t visible_row_count = visible_result_count > 0
                                   ? visible_result_count
                                   : (reach_launcher_message_row_visible(launcher) ? 1 : 0);
    float category_area = launcher->categories_visible && visible_row_count > 0
                              ? reach_scale(category_area_dp, scale)
                              : 0.0f;
    float content_height_dp =
        launcher->content_height_dp > 0.0f
            ? launcher->content_height_dp
            : (visible_row_count > 0 ? REACH_LAUNCHER_ROW_HEIGHT_DP * (float)visible_row_count
                                     : 0.0f);
    float visible_items_dp =
        content_height_dp > max_visible_results_dp ? max_visible_results_dp : content_height_dp;
    float search_results_items_height =
        visible_row_count > 0 ? reach_scale(visible_items_dp, scale) : 0.0f;
    out_layout->search_results.height =
        visible_row_count > 0 ? search_results_top_padding + category_area +
                                    search_results_items_height + search_results_bottom_padding
                              : 0.0f;
    out_layout->category_bar = (reach_rect_f32){0};
    for (size_t index = 0; index < REACH_SEARCH_CATEGORY_COUNT; ++index)
    {
        out_layout->category_pills[index] = (reach_rect_f32){0};
    }
    if (category_area > 0.0f)
    {
        float inset = border_thickness + reach_scale(REACH_LAUNCHER_CATEGORY_INSET_DP, scale);
        out_layout->category_bar.x = out_layout->search_results.x + inset;
        out_layout->category_bar.y = out_layout->search_results.y + search_results_top_padding;
        out_layout->category_bar.width =
            fmaxf(0.0f, out_layout->search_results.width - inset * 2.0f);
        out_layout->category_bar.height = reach_scale(REACH_LAUNCHER_CATEGORY_HEIGHT_DP, scale);
    }
    out_layout->search_result_items = out_layout->search_results;
    out_layout->search_result_items.x += border_thickness;
    out_layout->search_result_items.width -= border_thickness * 2.0f;
    if (out_layout->search_result_items.width < 0.0f)
    {
        out_layout->search_result_items.width = 0.0f;
    }
    out_layout->search_result_items.y += search_results_top_padding + category_area;
    out_layout->search_result_items.height = search_results_items_height;
    out_layout->search_result_scrollbar_track = (reach_rect_f32){0};

    int32_t needs_scrollbar =
        launcher->content_height_dp > 0.0f
            ? (launcher->content_height_dp > max_visible_results_dp && visible_result_count > 0)
            : (launcher->result_count > visible_capacity && visible_result_count > 0);
    if (needs_scrollbar)
    {
        float gutter_width = reach_scale(18.0f, scale);
        float track_width = reach_scale(6.0f, scale);
        float track_padding_y = reach_scale(8.0f, scale);
        out_layout->search_result_items.width -= gutter_width;
        if (out_layout->search_result_items.width < 0.0f)
        {
            out_layout->search_result_items.width = 0.0f;
        }
        out_layout->search_result_scrollbar_track.x =
            out_layout->search_results.x + out_layout->search_results.width - border_thickness -
            gutter_width * 0.5f - track_width * 0.5f;
        out_layout->search_result_scrollbar_track.y =
            out_layout->search_result_items.y + track_padding_y;
        out_layout->search_result_scrollbar_track.width = track_width;
        out_layout->search_result_scrollbar_track.height =
            out_layout->search_result_items.height - track_padding_y * 2.0f;
    }
    out_layout->footer = (reach_rect_f32){0};
    out_layout->bounds = out_layout->search_box;

    if (launcher->result_count > 0)
    {
        float footer_height = reach_scale(REACH_LAUNCHER_FOOTER_HEIGHT_DP, scale);
        out_layout->search_results.height -= border_thickness;
        out_layout->footer.x = out_layout->search_box.x;
        out_layout->footer.y = out_layout->search_results.y + out_layout->search_results.height;
        out_layout->footer.width = out_layout->search_box.width;
        out_layout->footer.height = footer_height + border_thickness;
        out_layout->bounds.x = out_layout->search_box.x;
        out_layout->bounds.width = out_layout->search_box.width;
        out_layout->bounds.y = out_layout->search_box.y;
        out_layout->bounds.height =
            out_layout->footer.y + out_layout->footer.height - out_layout->bounds.y;
    }
    else if (reach_launcher_message_row_visible(launcher))
    {
        out_layout->bounds.x = out_layout->search_box.x;
        out_layout->bounds.width = out_layout->search_box.width;
        out_layout->bounds.y = out_layout->search_box.y;
        out_layout->bounds.height =
            out_layout->search_results.y + out_layout->search_results.height - out_layout->bounds.y;
    }

    return REACH_OK;
}

void reach_launcher_layout_place_categories(reach_launcher_layout *layout,
                                            const float label_widths[REACH_SEARCH_CATEGORY_COUNT],
                                            float dpi_scale)
{
    if (layout == 0 || label_widths == 0)
    {
        return;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    reach_rect_f32 bar = layout->category_bar;
    float gap = reach_scale(REACH_LAUNCHER_CATEGORY_GAP_DP, scale);
    float padding = reach_scale(REACH_LAUNCHER_CATEGORY_PADDING_DP, scale);
    float fixed = gap * (float)(REACH_SEARCH_CATEGORY_COUNT - 1);
    for (size_t index = 0; index < REACH_SEARCH_CATEGORY_COUNT; ++index)
    {
        fixed += label_widths[index];
    }
    if (fixed + padding * 2.0f * (float)REACH_SEARCH_CATEGORY_COUNT > bar.width)
    {
        padding = fmaxf(0.0f, (bar.width - fixed) / (2.0f * (float)REACH_SEARCH_CATEGORY_COUNT));
    }
    float x = bar.x;
    float right = bar.x + bar.width;
    for (size_t index = 0; index < REACH_SEARCH_CATEGORY_COUNT; ++index)
    {
        float width = ceilf(label_widths[index] + padding * 2.0f);
        if (bar.width <= 0.0f || x + width > right)
        {
            width = fmaxf(0.0f, right - x);
        }
        layout->category_pills[index] = (reach_rect_f32){roundf(x), bar.y, width, bar.height};
        x += width + gap;
    }
}
