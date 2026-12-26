#include "reach/core/render_commands.h"
#include "reach/core/typography.h"
#include "reach/features/common/level_presentation.h"
#include "reach/features/common/loader_render.h"
#include "reach/features/common/section_reveal.h"
#include "reach/features/common/ui_controls.h"

#include "settings_pages_internal.h"
#include "settings_render_internal.h"
#include "reach/core/metrics.h"

static void reach_settings_wifi_render_key_field(const reach_settings_render_input *input,
                                                 reach_render_command_buffer *commands,
                                                 reach_rect_f32 field, const reach_text_edit *edit,
                                                 int32_t focused, const uint16_t *placeholder)
{
    const reach_settings_model *model = input->model;
    reach_ui_selection_item_style style = reach_settings_pill_style(input);
    style.background = input->theme->fill.secondary;
    style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    reach_ui_selection_item_backdrop_render(commands, field, &style, focused ? 1.0f : 0.0f);

    uint16_t masked[REACH_TEXT_EDIT_CAPACITY] = {};
    const uint16_t *text = reach_wifi_session_key_display(&model->wifi, edit, masked);

    reach_ui_textbox_state state = {};
    state.text = text;
    state.placeholder = placeholder;
    state.text_alignment = input->text_alignment_leading;
    state.caret_index = edit->caret;
    state.caret_visible = focused && model->wifi_caret.visible;
    state.caret = focused && input->retained_supported ? &model->wifi_caret : nullptr;
    state.caret_id = UINT64_C(0x2900000000020000) + (edit == &model->wifi_add_key_edit ? 2 : 0);
    state.caret_viewport = input->layout->wifi_viewport;
    reach_text_edit_selection_range(edit, &state.selection_start, &state.selection_end);
    if (!focused)
    {
        state.selection_start = 0;
        state.selection_end = 0;
    }
    state.text_color = input->theme->text.primary;
    state.placeholder_color = input->theme->text.tertiary;
    state.selection_color = input->theme->accent.selection;
    float inset = reach_settings_scale(input, 13.0f);
    reach_rect_f32 text_rect = {field.x + inset, field.y, field.width - inset * 2.0f, field.height};
    reach_ui_textbox_render(commands, text_rect, &style, focused ? 1.0f : 0.0f, &state);
}

static const uint64_t REACH_SETTINGS_WIFI_VIEWPORT_GROUP_ID = UINT64_C(0x2A00000000000001);
static const uint64_t REACH_SETTINGS_WIFI_ADD_CLIP_GROUP_ID = UINT64_C(0x2A00000000000002);
static const uint64_t REACH_SETTINGS_WIFI_ADD_CONTENT_GROUP_ID = UINT64_C(0x2A00000000000003);
static const uint64_t REACH_SETTINGS_WIFI_ROW_GROUP_BASE = UINT64_C(0x2A00000000000100);

static void reach_settings_wifi_render_add_row(const reach_settings_render_input *input,
                                               reach_render_command_buffer *commands,
                                               int32_t allow_press_feedback)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_rect_f32 row = layout->wifi_add_row;
    if (row.width <= 0.0f)
    {
        return;
    }

    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    float text_x = row.x + reach_settings_scale(input, 16.0f);
    reach_settings_push_text(commands,
                             {text_x, row.y + reach_settings_scale(input, 14.0f),
                              row.width - (text_x - row.x) - reach_settings_scale(input, 16.0f),
                              reach_settings_scale(input, 18.0f)},
                             (const uint16_t *)u"Add a hidden network",
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    if (layout->wifi_add_name_field.width <= 0.0f)
    {
        return;
    }

    reach_ui_selection_item_style name_style = reach_settings_pill_style(input);
    name_style.background = input->theme->fill.secondary;
    name_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    int32_t name_focused = model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_ADD_NAME;
    reach_ui_selection_item_backdrop_render(commands, layout->wifi_add_name_field, &name_style,
                                            name_focused ? 1.0f : 0.0f);
    reach_ui_textbox_state name_state = {};
    name_state.text = model->wifi_add_name_edit.text;
    name_state.placeholder = (const uint16_t *)u"Network name";
    name_state.text_alignment = input->text_alignment_leading;
    name_state.caret_index = model->wifi_add_name_edit.caret;
    name_state.caret_visible = name_focused && model->wifi_caret.visible;
    name_state.caret = name_focused && input->retained_supported ? &model->wifi_caret : nullptr;
    name_state.caret_id = UINT64_C(0x2900000000020001);
    name_state.caret_viewport = layout->wifi_viewport;
    reach_text_edit_selection_range(&model->wifi_add_name_edit, &name_state.selection_start,
                                    &name_state.selection_end);
    if (!name_focused)
    {
        name_state.selection_start = 0;
        name_state.selection_end = 0;
    }
    name_state.text_color = input->theme->text.primary;
    name_state.placeholder_color = input->theme->text.tertiary;
    name_state.selection_color = input->theme->accent.selection;
    float name_inset = reach_settings_scale(input, 13.0f);
    reach_rect_f32 name_rect = {
        layout->wifi_add_name_field.x + name_inset, layout->wifi_add_name_field.y,
        layout->wifi_add_name_field.width - name_inset * 2.0f, layout->wifi_add_name_field.height};
    reach_ui_textbox_render(commands, name_rect, &name_style, name_focused ? 1.0f : 0.0f,
                            &name_state);

    reach_ui_selection_item_style option_style = reach_settings_pill_style(input);
    for (size_t option = 0; option < REACH_SETTINGS_WIFI_SECURITY_OPTION_COUNT; ++option)
    {
        float selected =
            model->wifi_add_security == reach_settings_wifi_security_option(option) ? 1.0f : 0.0f;
        reach_ui_selection_item_render(commands, layout->wifi_add_security_options[option],
                                       reach_settings_wifi_security_option_label(option),
                                       &option_style, selected);
    }

    if (layout->wifi_add_key_field.width > 0.0f)
    {
        reach_settings_wifi_render_key_field(
            input, commands, layout->wifi_add_key_field, &model->wifi_add_key_edit,
            model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_ADD_KEY,
            (const uint16_t *)u"Password");
        reach_ui_button_style show_style =
            reach_settings_hover_button_style(input, REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY);
        show_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_SMALL);
        reach_ui_button_render(
            commands, layout->wifi_add_show_button,
            model->wifi.show_key ? (const uint16_t *)u"Hide" : (const uint16_t *)u"Show",
            &show_style, 1, 2,
            allow_press_feedback ? reach_settings_model_button_press_motion(
                                       model, REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY)
                                 : nullptr);
    }

    reach_ui_toggle_style toggle_style = {};
    toggle_style.track_off = input->theme->text.tertiary;
    toggle_style.track_on = input->theme->accent.fill;
    toggle_style.knob = input->theme->on_color;
    reach_ui_toggle_render(commands, layout->wifi_add_auto_toggle, &toggle_style,
                           model->wifi.connect_automatically ? 1.0f : 0.0f);
    reach_settings_push_text(commands,
                             {layout->wifi_add_auto_toggle.x + layout->wifi_add_auto_toggle.width +
                                  reach_settings_scale(input, 10.0f),
                              layout->wifi_add_auto_toggle.y, reach_settings_scale(input, 190.0f),
                              layout->wifi_add_auto_toggle.height},
                             (const uint16_t *)u"Connect automatically",
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    reach_ui_button_style submit_style = reach_settings_filled_hover_style(
        input, REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT, reach_settings_accent_button_style(input));
    reach_ui_button_render(commands, layout->wifi_add_submit_button, (const uint16_t *)u"Add",
                           &submit_style, reach_settings_model_wifi_add_ready(model), 2,
                           allow_press_feedback ? reach_settings_model_button_press_motion(
                                                      model, REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT)
                                                : nullptr);
}

static void reach_settings_wifi_render_row_header(const reach_settings_render_input *input,
                                                  reach_render_command_buffer *commands,
                                                  size_t row_index, reach_color accent)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    size_t index = layout->wifi_row_indices[row_index];
    if (index >= model->wifi.networks.count)
    {
        return;
    }
    const reach_wifi_network *network = &model->wifi.networks.networks[index];
    const reach_rect_f32 row = layout->wifi_rows[row_index];

    float icon_size = reach_settings_scale(input, 22.0f);
    float header_height = reach_settings_scale(input, 58.0f);
    reach_rect_f32 icon = {row.x + reach_settings_scale(input, 15.0f),
                           row.y + (header_height - icon_size) * 0.5f, icon_size, icon_size};
    reach_color icon_color =
        network->in_range ? input->theme->text.secondary : input->theme->text.tertiary;
    reach_settings_push_icon(commands, icon, icon_color, REACH_VECTOR_ICON_WIFI_HIGH, 0.0f);
    reach_settings_push_icon(commands, icon, accent,
                             reach_wifi_signal_icon(network->signal_strength), 0.0f);

    float text_x = icon.x + icon_size + reach_settings_scale(input, 14.0f);
    float text_right = row.x + row.width - reach_settings_scale(input, 16.0f);
    float lock_size = reach_settings_scale(input, 12.0f);
    if (network->security != REACH_WIFI_SECURITY_OPEN)
    {
        reach_rect_f32 lock = {text_right - lock_size, row.y + reach_settings_scale(input, 21.0f),
                               lock_size, lock_size};
        reach_settings_push_icon(commands, lock, input->theme->text.secondary,
                                 REACH_VECTOR_ICON_LOCK, 0.0f);
        text_right -= lock_size + reach_settings_scale(input, 10.0f);
    }

    reach_settings_push_text(commands,
                             {text_x, row.y + reach_settings_scale(input, 12.0f),
                              text_right - text_x, reach_settings_scale(input, 18.0f)},
                             network->ssid, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    const uint16_t *detail = reach_wifi_session_network_detail(
        network, model->wifi_view == REACH_SETTINGS_WIFI_VIEW_KNOWN);
    reach_color detail_color = input->theme->text.secondary;
    if (model->wifi.selected >= 0 && (size_t)model->wifi.selected == index &&
        model->wifi.status != REACH_WIFI_SESSION_STATUS_IDLE &&
        model->wifi.status != REACH_WIFI_SESSION_STATUS_SCANNING)
    {
        detail = reach_wifi_session_status_message(model->wifi.status);
        detail_color = model->wifi.status == REACH_WIFI_SESSION_STATUS_CONNECTED
                           ? input->theme->status.success
                       : model->wifi.status == REACH_WIFI_SESSION_STATUS_CONNECTING
                           ? input->theme->text.secondary
                           : input->theme->status.error;
    }
    reach_settings_push_text(commands,
                             {text_x, row.y + reach_settings_scale(input, 33.0f),
                              text_right - text_x, reach_settings_scale(input, 15.0f)},
                             detail, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, detail_color,
                             1);
}

static void reach_settings_wifi_render_row(const reach_settings_render_input *input,
                                           reach_render_command_buffer *commands, size_t row_index,
                                           reach_color accent)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    size_t index = layout->wifi_row_indices[row_index];
    if (index >= model->wifi.networks.count)
    {
        return;
    }
    const reach_wifi_network *network = &model->wifi.networks.networks[index];
    const reach_rect_f32 row = layout->wifi_rows[row_index];

    reach_color background =
        network->connected ? input->theme->accent.tint : input->theme->surface.card;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             background);
    reach_settings_wifi_render_row_header(input, commands, row_index, accent);

    if (model->wifi.selected < 0 || (size_t)model->wifi.selected != index)
    {
        return;
    }

    if (layout->wifi_key_field.width > 0.0f && reach_settings_wifi_row_needs_key_form(model, index))
    {
        reach_settings_wifi_render_key_field(
            input, commands, layout->wifi_key_field, &model->wifi.key_edit,
            model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_KEY,
            (const uint16_t *)u"Password");
        reach_ui_button_style show_style =
            reach_settings_hover_button_style(input, REACH_SETTINGS_HIT_WIFI_SHOW_KEY);
        show_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_SMALL);
        reach_ui_button_render(
            commands, layout->wifi_show_button,
            model->wifi.show_key ? (const uint16_t *)u"Hide" : (const uint16_t *)u"Show",
            &show_style, 1, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_SHOW_KEY));

        reach_ui_toggle_style toggle_style = {};
        toggle_style.track_off = input->theme->text.tertiary;
        toggle_style.track_on = input->theme->accent.fill;
        toggle_style.knob = input->theme->on_color;
        reach_ui_toggle_render(commands, layout->wifi_auto_toggle, &toggle_style,
                               model->wifi.connect_automatically ? 1.0f : 0.0f);
        reach_settings_push_text(commands,
                                 {layout->wifi_auto_toggle.x + layout->wifi_auto_toggle.width +
                                      reach_settings_scale(input, 10.0f),
                                  layout->wifi_auto_toggle.y, reach_settings_scale(input, 190.0f),
                                  layout->wifi_auto_toggle.height},
                                 (const uint16_t *)u"Connect automatically",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }

    if (layout->wifi_connect_button.width > 0.0f)
    {
        reach_ui_button_style connect_style = reach_settings_filled_hover_style(
            input, REACH_SETTINGS_HIT_WIFI_CONNECT, reach_settings_accent_button_style(input));
        reach_ui_button_render(
            commands, layout->wifi_connect_button, (const uint16_t *)u"Connect", &connect_style,
            reach_wifi_session_connect_ready(&model->wifi) &&
                !reach_wifi_session_busy(&model->wifi),
            2, reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_CONNECT));
    }
    if (layout->wifi_disconnect_button.width > 0.0f)
    {
        reach_ui_button_style disconnect_style =
            reach_settings_hover_button_style(input, REACH_SETTINGS_HIT_WIFI_DISCONNECT);
        reach_ui_button_render(
            commands, layout->wifi_disconnect_button, (const uint16_t *)u"Disconnect",
            &disconnect_style, !reach_wifi_session_busy(&model->wifi), 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_DISCONNECT));
    }
    if (layout->wifi_forget_button.width > 0.0f)
    {
        reach_ui_button_style forget_style = reach_settings_filled_hover_style(
            input, REACH_SETTINGS_HIT_WIFI_FORGET, reach_settings_danger_button_style(input));
        reach_ui_button_render(
            commands, layout->wifi_forget_button, (const uint16_t *)u"Forget", &forget_style, 1, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_FORGET));
    }
}

void reach_settings_render_wifi_page(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_color accent = input->theme->accent.text;

    if (layout->wifi_back_button.width > 0.0f)
    {
        reach_ui_button_style back_style = reach_settings_filled_hover_style(
            input, REACH_SETTINGS_HIT_WIFI_BACK, reach_settings_accent_button_style(input));
        reach_ui_button_render(
            commands, layout->wifi_back_button, (const uint16_t *)u"Return", &back_style, 1, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_BACK));
    }

    if (layout->wifi_radio_card.width > 0.0f)
    {
        reach_settings_push_rect(commands, layout->wifi_radio_card,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);
        reach_settings_push_rect(commands, layout->wifi_radio_icon,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.well);
        reach_settings_push_icon(commands, layout->wifi_radio_icon, input->theme->text.secondary,
                                 model->wifi.radio == REACH_WIFI_RADIO_ON
                                     ? REACH_VECTOR_ICON_WIFI_HIGH
                                     : REACH_VECTOR_ICON_NO_INTERNET,
                                 0.24f);
        reach_settings_push_text(commands, layout->wifi_radio_title, (const uint16_t *)u"Wi-Fi",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);

        const uint16_t *subtitle = (const uint16_t *)u"Wi-Fi is off";
        if (model->wifi.radio == REACH_WIFI_RADIO_UNAVAILABLE)
        {
            subtitle = (const uint16_t *)u"No Wi-Fi adapter found";
        }
        else if (model->wifi.radio == REACH_WIFI_RADIO_ON)
        {
            subtitle = (const uint16_t *)u"Choose a network to connect to";
            for (size_t index = 0; index < model->wifi.networks.count; ++index)
            {
                if (model->wifi.networks.networks[index].connected)
                {
                    subtitle = model->wifi.networks.networks[index].ssid;
                    break;
                }
            }
        }
        reach_settings_push_text(commands, layout->wifi_radio_subtitle, subtitle,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);

        reach_ui_toggle_style toggle_style = {};
        toggle_style.track_off = input->theme->text.tertiary;
        toggle_style.track_on = input->theme->accent.fill;
        toggle_style.knob = input->theme->on_color;
        reach_ui_toggle_motion_render(
            commands, layout->wifi_radio_toggle, &toggle_style,
            reach_settings_control_group_id(REACH_SETTINGS_HIT_WIFI_RADIO_TOGGLE, 0),
            &model->wifi_radio_toggle);

        int32_t enabled = model->wifi.radio == REACH_WIFI_RADIO_ON;
        reach_ui_button_style scan_style = reach_settings_filled_hover_style(
            input, REACH_SETTINGS_HIT_WIFI_SCAN, reach_settings_accent_button_style(input));
        reach_ui_button_render(
            commands, layout->wifi_scan_button,
            model->wifi.status == REACH_WIFI_SESSION_STATUS_SCANNING
                ? (const uint16_t *)u"Scanning..."
                : (const uint16_t *)u"Scan",
            &scan_style, enabled && !reach_wifi_session_busy(&model->wifi), 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_SCAN));
        reach_ui_button_style add_style =
            reach_settings_hover_button_style(input, REACH_SETTINGS_HIT_WIFI_ADD);
        reach_ui_button_render(
            commands, layout->wifi_add_button, (const uint16_t *)u"Add network", &add_style,
            enabled, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_ADD));
        reach_ui_button_style known_style =
            reach_settings_hover_button_style(input, REACH_SETTINGS_HIT_WIFI_KNOWN);
        reach_ui_button_render(
            commands, layout->wifi_known_button, (const uint16_t *)u"Known networks", &known_style,
            1, 2, reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_WIFI_KNOWN));
    }

    if (layout->wifi_loader_bar.width > 0.0f)
    {
        (void)reach_loader_build_render_commands(&model->wifi_loader, layout->wifi_loader_bar, {},
                                                 accent, input->retained_supported,
                                                 UINT64_C(0x2800000000000100), commands);
    }

    if (model->wifi.radio != REACH_WIFI_RADIO_ON)
    {
        reach_settings_push_text(commands, layout->wifi_viewport,
                                 model->wifi.radio == REACH_WIFI_RADIO_UNAVAILABLE
                                     ? (const uint16_t *)u"This device has no Wi-Fi adapter"
                                     : (const uint16_t *)u"Turn Wi-Fi on to see networks",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_CENTER,
                                 input->theme->text.secondary, 1);
        return;
    }

    if (layout->wifi_row_count == 0 && layout->wifi_add_row.width <= 0.0f)
    {
        reach_settings_push_text(
            commands, layout->wifi_viewport,
            model->wifi_view == REACH_SETTINGS_WIFI_VIEW_KNOWN
                ? (const uint16_t *)u"No saved networks"
                : (model->wifi.loaded ? (const uint16_t *)u"No networks found"
                                      : (const uint16_t *)u"Reading networks..."),
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);
        return;
    }

    if (layout->wifi_gpu.active && layout->wifi_viewport.width > 0.0f &&
        layout->wifi_viewport.height > 0.0f)
    {
        const reach_settings_wifi_gpu_motion *gpu = &layout->wifi_gpu;
        reach_render_group viewport = {};
        viewport.id = REACH_SETTINGS_WIFI_VIEWPORT_GROUP_ID;
        viewport.bounds = layout->wifi_viewport;
        viewport.has_clip = 1;
        viewport.clip = layout->wifi_viewport;
        (void)reach_render_command_buffer_begin_group(commands, &viewport);
        reach_render_command_buffer_end_group(commands);

        if (gpu->has_add && layout->wifi_add_row.width > 0.0f && layout->wifi_add_row.height > 0.0f)
        {
            reach_render_group add_clip = {};
            add_clip.id = REACH_SETTINGS_WIFI_ADD_CLIP_GROUP_ID;
            add_clip.parent_id = viewport.id;
            add_clip.bounds = layout->wifi_add_row;
            add_clip.has_clip = 1;
            add_clip.clip = layout->wifi_add_row;
            add_clip.clip_insets[REACH_RENDER_CLIP_BOTTOM] = reach_motion_affine(
                &gpu->add_progress, -gpu->add_full_height, gpu->add_full_height);
            (void)reach_render_command_buffer_begin_group(commands, &add_clip);
            reach_render_command_buffer_end_group(commands);

            float slide = reach_settings_scale(input, 4.0f);
            reach_render_group add_content = {};
            add_content.id = REACH_SETTINGS_WIFI_ADD_CONTENT_GROUP_ID;
            add_content.parent_id = add_clip.id;
            add_content.bounds = layout->wifi_add_row;
            add_content.opacity = gpu->add_progress;
            add_content.y = reach_motion_affine(&gpu->add_progress, -slide, slide);
            (void)reach_render_command_buffer_begin_group(commands, &add_content);
            reach_settings_wifi_render_add_row(input, commands, 0);
            reach_render_command_buffer_end_group(commands);
        }

        const float radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
        const float header_height = reach_settings_scale(input, 58.0f);
        for (size_t row_index = 0; row_index < layout->wifi_row_count; ++row_index)
        {
            size_t index = layout->wifi_row_indices[row_index];
            if (index >= model->wifi.networks.count)
            {
                continue;
            }
            const reach_wifi_network *network = &model->wifi.networks.networks[index];
            const reach_rect_f32 row = layout->wifi_rows[row_index];
            const reach_color background =
                network->connected ? input->theme->accent.tint : input->theme->surface.card;
            if (gpu->row_resizing[row_index])
            {
                reach_render_group source = {};
                source.id = REACH_SETTINGS_WIFI_ROW_GROUP_BASE + row_index * 4;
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
                header.id = REACH_SETTINGS_WIFI_ROW_GROUP_BASE + row_index * 4 + 2;
                header.parent_id = viewport.id;
                header.bounds = {row.x, row.y, row.width, header_height};
                header.y = gpu->row_dy[row_index];
                (void)reach_render_command_buffer_begin_group(commands, &header);
                reach_settings_wifi_render_row_header(input, commands, row_index, accent);
                reach_render_command_buffer_end_group(commands);
            }
            else
            {
                reach_render_group group = {};
                group.id = REACH_SETTINGS_WIFI_ROW_GROUP_BASE + row_index * 4 + 2;
                group.parent_id = viewport.id;
                group.bounds = row;
                group.y = gpu->row_dy[row_index];
                (void)reach_render_command_buffer_begin_group(commands, &group);
                reach_settings_push_rect(commands, row, radius, background);
                reach_settings_wifi_render_row_header(input, commands, row_index, accent);
                reach_render_command_buffer_end_group(commands);
            }
        }
    }
    else
    {
        reach_render_command_buffer_set_scissor(commands, layout->wifi_viewport);
        if (layout->wifi_add_clip.height > 0.0f)
        {
            reach_render_command_buffer_set_scissor(commands, layout->wifi_add_clip);
            size_t first_command = commands->count;
            reach_settings_wifi_render_add_row(input, commands, 1);
            float progress = reach_motion_value_at(
                &model->wifi_row_motions[REACH_WIFI_MAX_NETWORKS], layout->scroll_time);
            reach_section_reveal_apply(commands, first_command, progress,
                                       reach_settings_scale(input, 4.0f));
            reach_render_command_buffer_set_scissor(commands, layout->wifi_viewport);
        }
        for (size_t row_index = 0; row_index < layout->wifi_row_count; ++row_index)
        {
            reach_settings_wifi_render_row(input, commands, row_index, accent);
        }
        reach_render_command_buffer_clear_scissor(commands);
    }

    if (layout->wifi_scrollbar_thumb.height > 0.0f)
    {
        reach_rect_f32 origin = {0.0f, 0.0f, 0.0f, 0.0f};
        (void)reach_scroll_view_push_scrollbar(
            &input->model->wifi_scroll, origin,
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}
