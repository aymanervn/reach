#include "settings_pages_internal.h"

#define REACH_SETTINGS_BLUETOOTH_ROW_HEIGHT 58.0f
#define REACH_SETTINGS_BLUETOOTH_ROW_GAP 7.0f
#define REACH_SETTINGS_BLUETOOTH_ACTION_STRIP 46.0f
#define REACH_SETTINGS_BLUETOOTH_PIN_STRIP 72.0f

static reach_rect_f32 reach_settings_bluetooth_rect(float x, float y, float width, float height)
{
    reach_rect_f32 rect = {};
    rect.x = x;
    rect.y = y;
    rect.width = width > 0.0f ? width : 0.0f;
    rect.height = height > 0.0f ? height : 0.0f;
    return rect;
}

static void reach_settings_bluetooth_layout_row_actions(reach_settings_layout *layout,
                                                        const reach_settings_model *model,
                                                        reach_rect_f32 row, size_t index,
                                                        float scale)
{
    float inset = 14.0f * scale;
    float button_height = 28.0f * scale;
    float gap = 8.0f * scale;
    float right = row.x + row.width - inset;

    if (reach_settings_bluetooth_row_is_pairing(model, index))
    {
        float button_width = 76.0f * scale;
        float strip_y = row.y + row.height - button_height - 12.0f * scale;
        layout->bluetooth_pin_reject_button = reach_settings_bluetooth_rect(
            right - button_width, strip_y, button_width, button_height);
        layout->bluetooth_pin_accept_button = reach_settings_bluetooth_rect(
            right - button_width * 2.0f - gap, strip_y, button_width, button_height);
        return;
    }

    const reach_bluetooth_device *device = &model->bluetooth.devices.devices[index];
    if (!device->paired && !device->can_pair)
    {
        return;
    }
    float action_width = 104.0f * scale;
    float strip_y = row.y + row.height - REACH_SETTINGS_BLUETOOTH_ACTION_STRIP * scale +
                    (REACH_SETTINGS_BLUETOOTH_ACTION_STRIP * scale - button_height) * 0.5f;
    layout->bluetooth_action_button =
        reach_settings_bluetooth_rect(right - action_width, strip_y, action_width, button_height);
}

void reach_settings_layout_bluetooth(reach_settings_layout *layout, reach_settings_model *model,
                                     float scale)
{
    if (layout == nullptr || model == nullptr)
    {
        return;
    }

    float scrollbar_width = 5.0f * scale;
    float area_x = layout->content_title.x;
    float area_y = layout->content_title.y + layout->content_title.height + 12.0f * scale;
    float area_width = layout->content.width - 64.0f * scale - scrollbar_width;
    float area_bottom = layout->content.y + layout->content.height - 22.0f * scale;

    float card_height = 72.0f * scale;
    float icon_box = 34.0f * scale;
    float toggle_width = 40.0f * scale;
    float toggle_height = 22.0f * scale;
    layout->bluetooth_radio_card =
        reach_settings_bluetooth_rect(area_x, area_y, area_width, card_height);
    layout->bluetooth_radio_icon = reach_settings_bluetooth_rect(
        area_x + 16.0f * scale, area_y + (card_height - icon_box) * 0.5f, icon_box, icon_box);
    layout->bluetooth_radio_toggle = reach_settings_bluetooth_rect(
        area_x + area_width - 18.0f * scale - toggle_width,
        area_y + (card_height - toggle_height) * 0.5f, toggle_width, toggle_height);
    float text_x = layout->bluetooth_radio_icon.x + icon_box + 14.0f * scale;
    float text_width = layout->bluetooth_radio_toggle.x - 14.0f * scale - text_x;
    layout->bluetooth_radio_title =
        reach_settings_bluetooth_rect(text_x, area_y + 15.0f * scale, text_width, 20.0f * scale);
    layout->bluetooth_radio_subtitle =
        reach_settings_bluetooth_rect(text_x, area_y + 37.0f * scale, text_width, 16.0f * scale);

    float button_y = area_y + card_height + 12.0f * scale;
    float button_height = 32.0f * scale;
    float scan_width = 118.0f * scale;
    layout->bluetooth_scan_button =
        reach_settings_bluetooth_rect(area_x, button_y, scan_width, button_height);

    float viewport_y = button_y + button_height + 12.0f * scale;
    if (model->bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_SCANNING)
    {
        layout->bluetooth_loader_bar =
            reach_settings_bluetooth_rect(area_x, viewport_y, area_width, 3.0f * scale);
        viewport_y += 3.0f * scale + 10.0f * scale;
    }

    layout->bluetooth_viewport =
        reach_settings_bluetooth_rect(area_x, viewport_y, area_width, area_bottom - viewport_y);
    layout->bluetooth_scrollbar_track = reach_settings_bluetooth_rect(
        layout->bluetooth_viewport.x + layout->bluetooth_viewport.width + 11.0f * scale,
        layout->bluetooth_viewport.y, scrollbar_width, layout->bluetooth_viewport.height);

    float row_gap = REACH_SETTINGS_BLUETOOTH_ROW_GAP * scale;
    float section_title_height = 22.0f * scale;
    float section_gap = 14.0f * scale;
    float content_y = 0.0f;
    reach_motion gpu_p = {};
    int32_t gpu_eligible = reach_settings_row_motions_gpu_progress(
                               model->bluetooth_row_motions, REACH_BLUETOOTH_MAX_DEVICES,
                               layout->scroll_time, &gpu_p, nullptr) > 0 &&
                           !reach_scroll_view_active(&model->bluetooth_scroll);

    if (gpu_eligible)
    {
        float scroll_pos =
            reach_scroll_view_value_at(&model->bluetooth_scroll, layout->scroll_time);
        float start_y = 0.0f;
        float end_y = 0.0f;
        float sec_start_y[2] = {};
        float sec_end_y[2] = {};
        size_t sec_ids[2] = {};
        size_t sec_count = 0;
        float row_start_y[REACH_BLUETOOTH_MAX_DEVICES] = {};
        float row_end_y[REACH_BLUETOOTH_MAX_DEVICES] = {};
        float row_start_h[REACH_BLUETOOTH_MAX_DEVICES] = {};
        float row_end_h[REACH_BLUETOOTH_MAX_DEVICES] = {};
        size_t row_indices[REACH_BLUETOOTH_MAX_DEVICES] = {};
        size_t row_count = 0;

        for (size_t section = 0; section < 2; ++section)
        {
            const int32_t want_paired = section == 0 ? 1 : 0;
            size_t section_count = 0;
            for (size_t index = 0; index < model->bluetooth.devices.count; ++index)
            {
                if (model->bluetooth.devices.devices[index].paired == want_paired)
                {
                    ++section_count;
                }
            }
            if (section_count == 0)
            {
                continue;
            }
            if (start_y > 0.0f)
            {
                start_y += section_gap;
                end_y += section_gap;
            }
            sec_ids[sec_count] = section;
            sec_start_y[sec_count] = layout->bluetooth_viewport.y + start_y - scroll_pos;
            sec_end_y[sec_count] = layout->bluetooth_viewport.y + end_y - scroll_pos;
            ++sec_count;
            start_y += section_title_height + 5.0f * scale;
            end_y += section_title_height + 5.0f * scale;

            for (size_t index = 0;
                 index < model->bluetooth.devices.count && row_count < REACH_BLUETOOTH_MAX_DEVICES;
                 ++index)
            {
                if (model->bluetooth.devices.devices[index].paired != want_paired)
                {
                    continue;
                }
                const reach_motion &m = model->bluetooth_row_motions[index];
                int32_t active = reach_motion_active_at(&m, layout->scroll_time);
                float p0 = active ? fmaxf(0.0f, fminf(1.0f, m.from))
                                  : reach_motion_value_at(&m, layout->scroll_time);
                float p1 = active ? fmaxf(0.0f, fminf(1.0f, m.to))
                                  : reach_motion_value_at(&m, layout->scroll_time);
                float extra = reach_settings_bluetooth_row_is_pairing(model, index)
                                  ? REACH_SETTINGS_BLUETOOTH_PIN_STRIP * scale
                                  : REACH_SETTINGS_BLUETOOTH_ACTION_STRIP * scale;
                float h0 = REACH_SETTINGS_BLUETOOTH_ROW_HEIGHT * scale + extra * p0;
                float h1 = REACH_SETTINGS_BLUETOOTH_ROW_HEIGHT * scale + extra * p1;
                row_indices[row_count] = index;
                row_start_y[row_count] = layout->bluetooth_viewport.y + start_y - scroll_pos;
                row_end_y[row_count] = layout->bluetooth_viewport.y + end_y - scroll_pos;
                row_start_h[row_count] = h0;
                row_end_h[row_count] = h1;
                ++row_count;
                start_y += h0 + row_gap;
                end_y += h1 + row_gap;
            }
        }
        float start_base = start_y > 0.0f ? start_y - row_gap : 0.0f;
        float end_base = end_y > 0.0f ? end_y - row_gap : 0.0f;
        float start_content = start_base > layout->bluetooth_viewport.height
                                  ? start_base + 20.0f * scale
                                  : start_base;
        float end_content =
            end_base > layout->bluetooth_viewport.height ? end_base + 20.0f * scale : end_base;
        float start_max_scroll = fmaxf(0.0f, start_content - layout->bluetooth_viewport.height);
        float end_max_scroll = fmaxf(0.0f, end_content - layout->bluetooth_viewport.height);
        if (scroll_pos <= start_max_scroll + 0.5f && scroll_pos <= end_max_scroll + 0.5f)
        {
            layout->bluetooth_gpu = {};
            layout->bluetooth_gpu.active = 1;
            layout->bluetooth_section_count = sec_count;
            for (size_t s = 0; s < sec_count; ++s)
            {
                layout->bluetooth_section_ids[s] = sec_ids[s];
                layout->bluetooth_section_titles[s] = reach_settings_bluetooth_rect(
                    layout->bluetooth_viewport.x, sec_end_y[s], layout->bluetooth_viewport.width,
                    section_title_height);
                float dy0 = sec_start_y[s] - sec_end_y[s];
                layout->bluetooth_gpu.section_dy[s] = reach_motion_affine(&gpu_p, -dy0, dy0);
            }
            layout->bluetooth_row_count = row_count;
            for (size_t r = 0; r < row_count; ++r)
            {
                layout->bluetooth_row_indices[r] = row_indices[r];
                layout->bluetooth_rows[r] =
                    reach_settings_bluetooth_rect(layout->bluetooth_viewport.x, row_end_y[r],
                                                  layout->bluetooth_viewport.width, row_end_h[r]);
                float dy0 = row_start_y[r] - row_end_y[r];
                layout->bluetooth_gpu.row_y[r] =
                    reach_motion_affine(&gpu_p, row_end_y[r] - row_start_y[r], row_start_y[r]);
                layout->bluetooth_gpu.row_dy[r] = reach_motion_affine(&gpu_p, -dy0, dy0);
                layout->bluetooth_gpu.row_height[r] =
                    reach_motion_affine(&gpu_p, row_end_h[r] - row_start_h[r], row_start_h[r]);
                layout->bluetooth_gpu.row_max_height[r] = fmaxf(row_start_h[r], row_end_h[r]);
                layout->bluetooth_gpu.row_resizing[r] =
                    fabsf(row_end_h[r] - row_start_h[r]) > 0.01f ? 1 : 0;
            }
            layout->bluetooth_content_height = end_content;
            reach_settings_layout_scroll(&model->bluetooth_scroll, layout->bluetooth_viewport,
                                         layout->bluetooth_scrollbar_track,
                                         layout->bluetooth_content_height, 34.0f * scale,
                                         layout->scroll_time, &layout->bluetooth_scrollbar_thumb);
            return;
        }
    }

    for (size_t section = 0; section < 2; ++section)
    {
        const int32_t want_paired = section == 0 ? 1 : 0;
        size_t section_count = 0;
        for (size_t index = 0; index < model->bluetooth.devices.count; ++index)
        {
            if (model->bluetooth.devices.devices[index].paired == want_paired)
            {
                ++section_count;
            }
        }
        if (section_count == 0)
        {
            continue;
        }

        if (content_y > 0.0f)
        {
            content_y += section_gap;
        }
        size_t section_index = layout->bluetooth_section_count++;
        layout->bluetooth_section_ids[section_index] = section;
        layout->bluetooth_section_titles[section_index] = reach_settings_bluetooth_rect(
            layout->bluetooth_viewport.x,
            layout->bluetooth_viewport.y + content_y -
                reach_scroll_view_value_at(&model->bluetooth_scroll, layout->scroll_time),
            layout->bluetooth_viewport.width, section_title_height);
        content_y += section_title_height + 5.0f * scale;

        for (size_t index = 0; index < model->bluetooth.devices.count &&
                               layout->bluetooth_row_count < REACH_BLUETOOTH_MAX_DEVICES;
             ++index)
        {
            if (model->bluetooth.devices.devices[index].paired != want_paired)
            {
                continue;
            }

            float progress =
                reach_motion_value_at(&model->bluetooth_row_motions[index], layout->scroll_time);
            float extra = reach_settings_bluetooth_row_is_pairing(model, index)
                              ? REACH_SETTINGS_BLUETOOTH_PIN_STRIP * scale
                              : REACH_SETTINGS_BLUETOOTH_ACTION_STRIP * scale;
            float height = REACH_SETTINGS_BLUETOOTH_ROW_HEIGHT * scale + extra * progress;

            size_t row_index = layout->bluetooth_row_count++;
            layout->bluetooth_row_indices[row_index] = index;
            layout->bluetooth_rows[row_index] = reach_settings_bluetooth_rect(
                layout->bluetooth_viewport.x,
                layout->bluetooth_viewport.y + content_y -
                    reach_scroll_view_value_at(&model->bluetooth_scroll, layout->scroll_time),
                layout->bluetooth_viewport.width, height);

            if (model->bluetooth.selected >= 0 && (size_t)model->bluetooth.selected == index &&
                progress > 0.99f)
            {
                reach_settings_bluetooth_layout_row_actions(
                    layout, model, layout->bluetooth_rows[row_index], index, scale);
            }
            content_y += height + row_gap;
        }
    }

    float base_content_height = content_y > 0.0f ? content_y - row_gap : 0.0f;
    layout->bluetooth_content_height = base_content_height > layout->bluetooth_viewport.height
                                           ? base_content_height + 20.0f * scale
                                           : base_content_height;
    reach_settings_layout_scroll(&model->bluetooth_scroll, layout->bluetooth_viewport,
                                 layout->bluetooth_scrollbar_track,
                                 layout->bluetooth_content_height, 34.0f * scale,
                                 layout->scroll_time, &layout->bluetooth_scrollbar_thumb);
}
