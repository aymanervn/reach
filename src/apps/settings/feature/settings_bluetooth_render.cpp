#include "reach/core/render_commands.h"
#include "reach/core/typography.h"
#include "reach/features/common/loader_render.h"
#include "reach/features/common/ui_controls.h"

#include "settings_pages_internal.h"
#include "settings_render_internal.h"
#include "reach/core/metrics.h"

static const uint64_t REACH_SETTINGS_BT_VIEWPORT_GROUP_ID = UINT64_C(0x2B00000000000001);
static const uint64_t REACH_SETTINGS_BT_SECTION_GROUP_BASE = UINT64_C(0x2B00000000000010);
static const uint64_t REACH_SETTINGS_BT_ROW_GROUP_BASE = UINT64_C(0x2B00000000000100);

static void reach_settings_bluetooth_render_row_header(const reach_settings_render_input *input,
                                                       reach_render_command_buffer *commands,
                                                       size_t row_index)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    size_t index = layout->bluetooth_row_indices[row_index];
    if (index >= model->bluetooth.devices.count)
    {
        return;
    }
    const reach_bluetooth_device *device = &model->bluetooth.devices.devices[index];
    const reach_rect_f32 row = layout->bluetooth_rows[row_index];

    float header_height = reach_settings_scale(input, 58.0f);
    float icon_box_size = reach_settings_scale(input, 34.0f);
    reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 14.0f),
                               row.y + (header_height - icon_box_size) * 0.5f, icon_box_size,
                               icon_box_size};
    reach_settings_push_rect(commands, icon_box, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    if (model->bluetooth_icons[index] != 0)
    {
        float inset = reach_settings_scale(input, 6.0f);
        reach_rect_f32 image = {icon_box.x + inset, icon_box.y + inset,
                                icon_box.width - inset * 2.0f, icon_box.height - inset * 2.0f};
        reach_settings_push_app_icon(commands, image, model->bluetooth_icons[index], 1.0f);
    }
    else
    {
        reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                                 reach_bluetooth_session_device_icon(device->kind), 0.26f);
    }

    float text_x = icon_box.x + icon_box_size + reach_settings_scale(input, 14.0f);
    float text_right = row.x + row.width - reach_settings_scale(input, 16.0f);
    reach_settings_push_text(commands,
                             {text_x, row.y + reach_settings_scale(input, 12.0f),
                              text_right - text_x, reach_settings_scale(input, 18.0f)},
                             device->name, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    const uint16_t *detail = reach_bluetooth_session_device_detail(device);
    reach_color detail_color = input->theme->text.secondary;
    if (model->bluetooth.selected >= 0 && (size_t)model->bluetooth.selected == index &&
        model->bluetooth.status != REACH_BLUETOOTH_SESSION_STATUS_IDLE &&
        model->bluetooth.status != REACH_BLUETOOTH_SESSION_STATUS_SCANNING)
    {
        detail = reach_bluetooth_session_status_message(model->bluetooth.status);
        detail_color = model->bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_PAIRED
                           ? input->theme->status.success
                       : model->bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_FAILED ||
                               model->bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_REJECTED
                           ? input->theme->status.error
                           : input->theme->text.secondary;
    }
    reach_settings_push_text(commands,
                             {text_x, row.y + reach_settings_scale(input, 33.0f),
                              text_right - text_x, reach_settings_scale(input, 15.0f)},
                             detail, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, detail_color,
                             1);
}

static void reach_settings_bluetooth_render_row(const reach_settings_render_input *input,
                                                reach_render_command_buffer *commands,
                                                size_t row_index)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    size_t index = layout->bluetooth_row_indices[row_index];
    if (index >= model->bluetooth.devices.count)
    {
        return;
    }
    const reach_bluetooth_device *device = &model->bluetooth.devices.devices[index];
    const reach_rect_f32 row = layout->bluetooth_rows[row_index];

    reach_color background =
        device->connected ? input->theme->accent.tint : input->theme->surface.card;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             background);
    reach_settings_bluetooth_render_row_header(input, commands, row_index);

    if (layout->bluetooth_pin_accept_button.width > 0.0f)
    {
        reach_settings_push_text(
            commands,
            {row.x + reach_settings_scale(input, 14.0f),
             layout->bluetooth_pin_accept_button.y - reach_settings_scale(input, 24.0f),
             row.width - reach_settings_scale(input, 28.0f), reach_settings_scale(input, 18.0f)},
            model->bluetooth.pairing.pin, reach_settings_scale(input, REACH_TEXT_SIZE_LARGE),
            REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, input->theme->text.primary,
            1);

        reach_ui_button_style accept_style = reach_settings_accent_button_style(input);
        reach_ui_button_render(commands, layout->bluetooth_pin_accept_button,
                               (const uint16_t *)u"Yes", &accept_style, 1, 2,
                               reach_settings_model_button_press_motion(
                                   model, REACH_SETTINGS_HIT_BLUETOOTH_PIN_ACCEPT));
        reach_ui_button_style reject_style =
            reach_settings_button_style(input, input->theme->surface.card);
        reach_ui_button_render(commands, layout->bluetooth_pin_reject_button,
                               (const uint16_t *)u"No", &reject_style, 1, 2,
                               reach_settings_model_button_press_motion(
                                   model, REACH_SETTINGS_HIT_BLUETOOTH_PIN_REJECT));
        return;
    }

    if (layout->bluetooth_action_button.width > 0.0f)
    {
        reach_ui_button_style action_style = device->paired
                                                 ? reach_settings_danger_button_style(input)
                                                 : reach_settings_accent_button_style(input);
        reach_ui_button_render(
            commands, layout->bluetooth_action_button,
            device->paired ? (const uint16_t *)u"Remove" : (const uint16_t *)u"Pair", &action_style,
            model->bluetooth.status != REACH_BLUETOOTH_SESSION_STATUS_PAIRING, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_BLUETOOTH_ACTION));
    }
}

void reach_settings_render_bluetooth_page(const reach_settings_render_input *input,
                                          reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_color accent = input->theme->accent.text;
    int32_t enabled = model->bluetooth.radio.available && model->bluetooth.radio.enabled;

    reach_settings_push_rect(commands, layout->bluetooth_radio_card,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);
    reach_settings_push_rect(commands, layout->bluetooth_radio_icon,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    reach_settings_push_icon(
        commands, layout->bluetooth_radio_icon, input->theme->text.secondary,
        enabled ? REACH_VECTOR_ICON_BLUETOOTH_ON : REACH_VECTOR_ICON_BLUETOOTH_OFF, 0.24f);
    reach_settings_push_text(
        commands, layout->bluetooth_radio_title, (const uint16_t *)u"Bluetooth",
        reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_SEMIBOLD,
        input->text_alignment_leading, input->theme->text.primary, 1);

    const size_t connected = reach_bluetooth_connected_count(model->bluetooth.devices.devices,
                                                             model->bluetooth.devices.count);
    uint16_t connected_text[REACH_BLUETOOTH_NAME_CAPACITY + 32] = {};
    const uint16_t *subtitle = (const uint16_t *)u"Bluetooth is off";
    if (!model->bluetooth.radio.available)
    {
        subtitle = (const uint16_t *)u"No Bluetooth radio found";
    }
    else if (enabled && connected > 0)
    {
        reach_copy_utf16(connected_text, REACH_BLUETOOTH_NAME_CAPACITY + 32,
                         (const uint16_t *)u"Connected to ");
        (void)reach_append_utf16(connected_text, REACH_BLUETOOTH_NAME_CAPACITY + 32,
                                 model->bluetooth.devices.devices[0].name);
        if (connected > 1)
        {
            uint16_t suffix[16] = {};
            (void)reach_format_utf16(suffix, 16, " +%u", (unsigned)(connected - 1));
            (void)reach_append_utf16(connected_text, REACH_BLUETOOTH_NAME_CAPACITY + 32, suffix);
        }
        subtitle = connected_text;
    }
    else if (enabled)
    {
        subtitle = reach_bluetooth_paired_count(&model->bluetooth.devices) > 0
                       ? (const uint16_t *)u"Paired devices are ready to use"
                       : (const uint16_t *)u"Scan to find nearby devices";
    }
    reach_settings_push_text(commands, layout->bluetooth_radio_subtitle, subtitle,
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    reach_ui_toggle_style toggle_style = {};
    toggle_style.track_off = input->theme->text.tertiary;
    toggle_style.track_on = input->theme->accent.fill;
    toggle_style.knob = input->theme->on_color;
    reach_ui_toggle_motion_render(
        commands, layout->bluetooth_radio_toggle, &toggle_style,
        reach_settings_control_group_id(REACH_SETTINGS_HIT_BLUETOOTH_RADIO_TOGGLE, 0),
        &model->bluetooth_radio_toggle);

    reach_ui_button_style scan_style = reach_settings_accent_button_style(input);
    reach_ui_button_render(
        commands, layout->bluetooth_scan_button,
        model->bluetooth.scanning ? (const uint16_t *)u"Stop scanning" : (const uint16_t *)u"Scan",
        &scan_style, enabled, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_BLUETOOTH_SCAN));

    if (layout->bluetooth_loader_bar.width > 0.0f)
    {
        (void)reach_loader_build_render_commands(
            &model->bluetooth_loader, layout->bluetooth_loader_bar, {}, accent,
            input->retained_supported, UINT64_C(0x2800000000000200), commands);
    }

    if (!enabled)
    {
        reach_settings_push_text(commands, layout->bluetooth_viewport,
                                 model->bluetooth.radio.available
                                     ? (const uint16_t *)u"Turn Bluetooth on to see devices"
                                     : (const uint16_t *)u"This device has no Bluetooth radio",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_CENTER,
                                 input->theme->text.secondary, 1);
        return;
    }

    if (layout->bluetooth_row_count == 0)
    {
        reach_settings_push_text(commands, layout->bluetooth_viewport,
                                 model->bluetooth.loaded ? (const uint16_t *)u"No devices found"
                                                         : (const uint16_t *)u"Reading devices...",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_CENTER,
                                 input->theme->text.secondary, 1);
        return;
    }

    static const uint16_t *section_titles[] = {(const uint16_t *)u"Paired devices",
                                               (const uint16_t *)u"Nearby devices"};
    if (layout->bluetooth_gpu.active && layout->bluetooth_viewport.width > 0.0f &&
        layout->bluetooth_viewport.height > 0.0f)
    {
        const reach_settings_bluetooth_gpu_motion *gpu = &layout->bluetooth_gpu;
        reach_render_group viewport = {};
        viewport.id = REACH_SETTINGS_BT_VIEWPORT_GROUP_ID;
        viewport.bounds = layout->bluetooth_viewport;
        viewport.has_clip = 1;
        viewport.clip = layout->bluetooth_viewport;
        (void)reach_render_command_buffer_begin_group(commands, &viewport);
        reach_render_command_buffer_end_group(commands);

        for (size_t index = 0; index < layout->bluetooth_section_count; ++index)
        {
            reach_render_group sec = {};
            sec.id = REACH_SETTINGS_BT_SECTION_GROUP_BASE + index;
            sec.parent_id = viewport.id;
            sec.bounds = layout->bluetooth_section_titles[index];
            sec.y = gpu->section_dy[index];
            (void)reach_render_command_buffer_begin_group(commands, &sec);
            reach_settings_push_text(commands, layout->bluetooth_section_titles[index],
                                     section_titles[layout->bluetooth_section_ids[index]],
                                     reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                     REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                     input->theme->text.secondary, 1);
            reach_render_command_buffer_end_group(commands);
        }

        const float radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
        const float header_height = reach_settings_scale(input, 58.0f);
        for (size_t row_index = 0; row_index < layout->bluetooth_row_count; ++row_index)
        {
            size_t index = layout->bluetooth_row_indices[row_index];
            if (index >= model->bluetooth.devices.count)
            {
                continue;
            }
            const reach_bluetooth_device *device = &model->bluetooth.devices.devices[index];
            const reach_rect_f32 row = layout->bluetooth_rows[row_index];
            const reach_color background =
                device->connected ? input->theme->accent.tint : input->theme->surface.card;
            if (gpu->row_resizing[row_index])
            {
                reach_render_group source = {};
                source.id = REACH_SETTINGS_BT_ROW_GROUP_BASE + row_index * 4;
                source.parent_id = viewport.id;
                source.bounds = {0.0f, 0.0f, ceilf(fmaxf(1.0f, row.width)),
                                 ceilf(fmaxf(1.0f, gpu->row_max_height[row_index]))};
                reach_rect_motion rect_motion = {};
                reach_motion_set(&rect_motion.x, row.x);
                rect_motion.y = gpu->row_y[row_index];
                reach_motion_set(&rect_motion.width, row.width);
                rect_motion.height = gpu->row_height[row_index];
                (void)reach_render_push_rect_motion(commands, &source, &rect_motion, radius,
                                                    background);

                reach_render_group header = {};
                header.id = REACH_SETTINGS_BT_ROW_GROUP_BASE + row_index * 4 + 2;
                header.parent_id = viewport.id;
                header.bounds = {row.x, row.y, row.width, header_height};
                header.y = gpu->row_dy[row_index];
                (void)reach_render_command_buffer_begin_group(commands, &header);
                reach_settings_bluetooth_render_row_header(input, commands, row_index);
                reach_render_command_buffer_end_group(commands);
            }
            else
            {
                reach_render_group group = {};
                group.id = REACH_SETTINGS_BT_ROW_GROUP_BASE + row_index * 4 + 2;
                group.parent_id = viewport.id;
                group.bounds = row;
                group.y = gpu->row_dy[row_index];
                (void)reach_render_command_buffer_begin_group(commands, &group);
                reach_settings_push_rect(commands, row, radius, background);
                reach_settings_bluetooth_render_row_header(input, commands, row_index);
                reach_render_command_buffer_end_group(commands);
            }
        }
    }
    else
    {
        reach_render_command_buffer_set_scissor(commands, layout->bluetooth_viewport);
        for (size_t index = 0; index < layout->bluetooth_section_count; ++index)
        {
            reach_settings_push_text(commands, layout->bluetooth_section_titles[index],
                                     section_titles[layout->bluetooth_section_ids[index]],
                                     reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                     REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                     input->theme->text.secondary, 1);
        }
        for (size_t row_index = 0; row_index < layout->bluetooth_row_count; ++row_index)
        {
            reach_settings_bluetooth_render_row(input, commands, row_index);
        }
        reach_render_command_buffer_clear_scissor(commands);
    }

    if (layout->bluetooth_scrollbar_thumb.height > 0.0f)
    {
        reach_rect_f32 origin = {0.0f, 0.0f, 0.0f, 0.0f};
        (void)reach_scroll_view_push_scrollbar(
            &input->model->bluetooth_scroll, origin,
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}
