#include "reach/core/render_commands.h"
#include "reach/core/search.h"
#include "reach/core/typography.h"
#include "reach/apps/settings/settings.h"
#include "reach/features/common/loader_render.h"
#include "reach/features/common/ui_controls.h"

#include "settings_pages_internal.h"
#include "settings_render_internal.h"
#include "reach/core/metrics.h"

static void append_text(uint16_t *destination, size_t capacity, const uint16_t *source)
{
    size_t length = 0;
    while (length < capacity && destination[length] != 0)
        ++length;
    size_t index = 0;
    while (source != nullptr && source[index] != 0 && length + 1 < capacity)
        destination[length++] = source[index++];
    if (length < capacity)
        destination[length] = 0;
}

static void append_number(uint16_t *destination, size_t capacity, size_t value)
{
    uint16_t digits[24] = {};
    int32_t count = 0;
    do
    {
        digits[count++] = (uint16_t)(u'0' + (value % 10));
        value /= 10;
    } while (value != 0 && count < 23);
    for (int32_t index = count - 1; index >= 0; --index)
    {
        uint16_t single[2] = {digits[index], 0};
        append_text(destination, capacity, single);
    }
}

static void render_nav_selection_indicator(const reach_settings_render_input *input,
                                           reach_render_command_buffer *commands,
                                           const reach_settings_nav_item *items, size_t nav_count)
{
    if (input->layout->nav_item_count == 0 || nav_count == 0)
    {
        return;
    }

    size_t available_count =
        input->layout->nav_item_count < nav_count ? input->layout->nav_item_count : nav_count;
    reach_rect_f32 indicator = input->layout->nav_items[0].bounds;
    float pitch = available_count > 1 ? input->layout->nav_items[1].bounds.y - indicator.y : 0.0f;
    reach_render_group group = {};
    group.id = 1;
    group.bounds = indicator;
    group.y = reach_motion_affine(&input->model->nav_selection, pitch, 0.0f);

    reach_color color = input->theme->accent.tint;
    if (reach_render_command_buffer_begin_group(commands, &group) != REACH_OK)
    {
        return;
    }
    reach_settings_push_rect(commands, indicator, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             color);
    reach_render_command_buffer_end_group(commands);
}

static void build_metadata_text(const reach_windows_update_item *update, uint16_t *text,
                                size_t capacity)
{
    text[0] = 0;
    append_text(text, capacity, (const uint16_t *)u"KB: ");
    append_text(text, capacity,
                update->identity.kb_article_ids[0] != 0 ? update->identity.kb_article_ids
                                                        : (const uint16_t *)u"N/A");
}

static void build_status_text(const reach_windows_update_item *update, uint16_t *text,
                              size_t capacity)
{
    text[0] = 0;
    append_text(text, capacity, (const uint16_t *)u"Status: ");
    append_text(text, capacity, reach_windows_update_state_label(update->state));
    append_text(text, capacity, (const uint16_t *)u"   Downloaded: ");
    append_text(text, capacity,
                update->downloaded ? (const uint16_t *)u"Yes" : (const uint16_t *)u"No");
    append_text(text, capacity, (const uint16_t *)u"   Restart: ");
    append_text(text, capacity,
                !update->reboot_required_known ? (const uint16_t *)u"Unknown"
                : update->reboot_required      ? (const uint16_t *)u"Required"
                                               : (const uint16_t *)u"No");
}

static void push_avatar_image(reach_render_command_buffer *commands, reach_rect_f32 rect,
                              uint64_t icon_id)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_ICON;
    command.rect = rect;
    command.radius = rect.width * 0.5f;
    command.icon_id = icon_id;
    command.icon_crop_to_fill = 1;
    command.color = {1.0f, 1.0f, 1.0f, 1.0f};
    (void)reach_render_command_buffer_push(commands, &command);
}

static void render_account_page(const reach_settings_render_input *input,
                                reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_color accent = input->theme->accent.text;

    reach_settings_push_rect(commands, layout->account_card,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    const reach_rect_f32 avatar = layout->account_avatar;
    reach_rect_f32 ring = {avatar.x - reach_settings_scale(input, 3.0f),
                           avatar.y - reach_settings_scale(input, 3.0f),
                           avatar.width + reach_settings_scale(input, 6.0f),
                           avatar.height + reach_settings_scale(input, 6.0f)};
    reach_settings_push_bordered_background(
        commands, ring, ring.width * 0.5f, reach_settings_scale(input, 1.5f),
        input->theme->surface.card, input->theme->settings_avatar_border);
    if (model->account_picture != 0)
    {
        push_avatar_image(commands, avatar, model->account_picture);
    }
    else
    {
        reach_settings_push_rect(commands, avatar, avatar.width * 0.5f,
                                 input->theme->accent.text_tint);
        uint16_t initial[2] = {reach_settings_account_initial(model), 0};
        reach_settings_push_text(
            commands, avatar, initial, reach_settings_scale(input, REACH_TEXT_SIZE_XLARGE),
            REACH_TEXT_WEIGHT_DEMIBOLD, REACH_TEXT_ALIGNMENT_CENTER, accent, 0);
    }

    const uint16_t *display_name = model->account_display_name[0] != 0
                                       ? model->account_display_name
                                       : (const uint16_t *)L"Windows user";
    reach_settings_push_text(commands, layout->account_name, display_name,
                             reach_settings_scale(input, REACH_TEXT_SIZE_HEADING),
                             REACH_TEXT_WEIGHT_DEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);
    if (model->account_user_name[0] != 0)
    {
        reach_settings_push_text(commands, layout->account_user, model->account_user_name,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }
    reach_ui_selection_item_style badge_style = reach_settings_pill_style(input);
    reach_ui_selection_item_render(commands, layout->account_type_badge,
                                   reach_settings_account_type_label(model->account_is_admin),
                                   &badge_style, 1.0f);

    reach_settings_push_rect(commands, layout->account_password_card,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);
    reach_settings_push_rect(commands, layout->account_password_icon,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    reach_settings_push_icon(commands, layout->account_password_icon, input->theme->text.secondary,
                             REACH_VECTOR_ICON_LOCK, 0.22f);
    reach_settings_push_text(
        commands, layout->account_password_title, (const uint16_t *)L"Password",
        reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_SEMIBOLD,
        input->text_alignment_leading, input->theme->text.primary, 1);
    reach_settings_push_text(commands, layout->account_password_subtitle,
                             (const uint16_t *)L"Change the password you use to sign in to Windows",
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    if (model->account_status != REACH_SETTINGS_ACCOUNT_STATUS_NONE)
    {
        reach_color status_color = model->account_status == REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS
                                       ? input->theme->status.success
                                       : input->theme->status.error;
        reach_settings_push_text(commands, layout->account_password_status,
                                 reach_settings_account_status_message(model->account_status),
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_TRAILING,
                                 status_color, 1);
    }

    static const uint16_t *placeholders[REACH_SETTINGS_ACCOUNT_FIELD_COUNT] = {
        (const uint16_t *)L"Current password", (const uint16_t *)L"New password",
        (const uint16_t *)L"Confirm password"};
    reach_ui_selection_item_style field_style = reach_settings_pill_style(input);
    field_style.background = input->theme->fill.secondary;
    field_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    for (size_t field = 0; field < REACH_SETTINGS_ACCOUNT_FIELD_COUNT; ++field)
    {
        const reach_text_edit *edit = &model->account_password_edits[field];
        int32_t focused = model->account_focused_field == (int32_t)field;

        const reach_rect_f32 field_rect = layout->account_password_fields[field];
        reach_ui_selection_item_backdrop_render(commands, field_rect, &field_style,
                                                focused ? 1.0f : 0.0f);

        uint16_t masked[REACH_SETTINGS_ACCOUNT_PASSWORD_CAPACITY + 1] = {};
        for (size_t index = 0; index < edit->length; ++index)
        {
            masked[index] = 0x2022;
        }

        reach_ui_textbox_state state = {};
        state.text = masked;
        state.placeholder = placeholders[field];
        state.text_alignment = input->text_alignment_leading;
        state.caret_index = edit->caret;
        state.caret_visible = focused && model->account_caret.visible;
        state.caret = focused && input->retained_supported ? &model->account_caret : nullptr;
        state.caret_id = UINT64_C(0x2900000000000000) + field;
        state.caret_viewport = layout->bounds;
        reach_text_edit_selection_range(edit, &state.selection_start, &state.selection_end);
        if (!focused)
        {
            state.selection_start = 0;
            state.selection_end = 0;
        }
        state.text_color = input->theme->text.primary;
        state.placeholder_color = input->theme->text.tertiary;
        state.selection_color = input->theme->accent.selection;
        float text_inset = reach_settings_scale(input, 13.0f);
        reach_rect_f32 text_rect = {field_rect.x + text_inset, field_rect.y,
                                    field_rect.width - text_inset * 2.0f, field_rect.height};
        reach_ui_textbox_render(commands, text_rect, &field_style, focused ? 1.0f : 0.0f, &state);
    }

    reach_ui_button_style change_style = reach_settings_accent_button_style(input);
    reach_ui_button_render(
        commands, layout->account_password_button, (const uint16_t *)L"Change", &change_style, 1, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_ACCOUNT_PASSWORD));
}

static void render_power_page(const reach_settings_render_input *input,
                              reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const reach_settings_power_row_style *styles = reach_settings_power_row_styles();

    for (size_t timer = 0; timer < REACH_SETTINGS_POWER_TIMER_COUNT; ++timer)
    {
        const reach_settings_power_row_style *style = &styles[timer];
        const reach_color accent = input->theme->accent.text;
        reach_settings_push_rect(commands, layout->power_cards[timer],
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);
        reach_settings_push_rect(commands, layout->power_icon_boxes[timer],
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.well);
        reach_settings_push_icon(commands, layout->power_icon_boxes[timer],
                                 input->theme->text.secondary, (reach_vector_icon_id)style->icon_id,
                                 0.22f);
        reach_settings_push_text(commands, layout->power_titles[timer], style->title,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);
        if (layout->power_subtitles[timer].height > 0.0f)
        {
            reach_settings_push_text(commands, layout->power_subtitles[timer], style->subtitle,
                                     reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                     REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                     input->theme->text.secondary, 1);
        }
        if (layout->power_wait_toggles[timer].width > 0.0f)
        {
            uint64_t id =
                reach_settings_control_group_id(REACH_SETTINGS_HIT_POWER_WAIT_TOGGLE, timer);
            const reach_motion *motion = &model->power_wait_toggles[timer];
            int32_t retained = reach_ui_color_feedback_begin(
                commands, id + 3, layout->power_wait_labels[timer], input->theme->text.secondary,
                input->theme->text.primary, motion);
            reach_settings_push_text(commands, layout->power_wait_labels[timer],
                                     (const uint16_t *)L"Wait for apps keeping the PC awake",
                                     reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                     REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_TRAILING,
                                     retained ? reach_color{1, 1, 1, 1}
                                              : reach_theme_color_mix(input->theme->text.secondary,
                                                                      input->theme->text.primary,
                                                                      reach_motion_value(motion)),
                                     1);
            if (retained)
                reach_render_command_buffer_end_group(commands);
            reach_ui_toggle_style toggle_style = {};
            toggle_style.track_off = input->theme->text.tertiary;
            toggle_style.track_on = input->theme->accent.fill;
            toggle_style.knob = input->theme->on_color;
            reach_ui_toggle_motion_render(commands, layout->power_wait_toggles[timer],
                                          &toggle_style, id, motion);
        }

        size_t selected = model->power_selected[timer];
        size_t previous = model->power_previous[timer];
        reach_ui_selection_item_style pill_style = reach_settings_pill_style(input);
        for (size_t option = 0; option < REACH_SETTINGS_POWER_OPTION_COUNT; ++option)
        {
            reach_motion selection = {};
            reach_motion_set(&selection, 0);
            if (option == selected)
            {
                selection = model->power_selection[timer];
            }
            else if (option == previous)
            {
                selection = reach_motion_affine(&model->power_selection[timer], -1, 1);
            }
            uint64_t id =
                reach_settings_control_group_id(REACH_SETTINGS_HIT_POWER_OPTION,
                                                timer * REACH_SETTINGS_POWER_OPTION_COUNT + option);
            if (option == REACH_SETTINGS_POWER_CUSTOM_OPTION)
            {
                const reach_rect_f32 slot = layout->power_options[timer][option];
                reach_ui_selection_item_style custom_style = pill_style;
                (void)reach_ui_selection_item_motion_backdrop_render(
                    commands, slot, &custom_style, &input->theme->fill.secondary, id, &selection);
                const reach_rect_f32 hours =
                    layout->power_custom_fields[timer][REACH_SETTINGS_POWER_FIELD_HOURS];
                const reach_rect_f32 minutes =
                    layout->power_custom_fields[timer][REACH_SETTINGS_POWER_FIELD_MINUTES];
                float divider_x = (hours.x + hours.width + minutes.x) * 0.5f;
                reach_settings_push_rect(commands,
                                         {divider_x, slot.y + slot.height * 0.25f,
                                          reach_line_thickness(reach_settings_scale(input, 1.0f)),
                                          slot.height * 0.5f},
                                         0.0f, input->theme->divider);

                static const uint16_t *suffixes[REACH_SETTINGS_POWER_FIELD_COUNT] = {
                    (const uint16_t *)L"hr", (const uint16_t *)L"min"};
                for (size_t field = 0; field < REACH_SETTINGS_POWER_FIELD_COUNT; ++field)
                {
                    const reach_text_edit *edit = &model->power_custom_edits[timer][field];
                    int32_t focused = model->power_focused_timer == (int32_t)timer &&
                                      model->power_focused_field == (int32_t)field;
                    reach_ui_textbox_state state = {};
                    state.text = edit->text;
                    state.placeholder = (const uint16_t *)L"0";
                    state.suffix = suffixes[field];
                    state.suffix_width = reach_settings_scale(
                        input, field == REACH_SETTINGS_POWER_FIELD_HOURS ? 16.0f : 24.0f);
                    state.text_alignment = REACH_TEXT_ALIGNMENT_TRAILING;
                    state.caret_index = edit->caret;
                    state.caret_visible = focused && model->power_caret.visible;
                    state.caret =
                        focused && input->retained_supported ? &model->power_caret : nullptr;
                    state.caret_id = UINT64_C(0x2900000000010000) +
                                     timer * REACH_SETTINGS_POWER_FIELD_COUNT + field;
                    state.caret_viewport = layout->bounds;
                    reach_text_edit_selection_range(edit, &state.selection_start,
                                                    &state.selection_end);
                    if (!focused)
                    {
                        state.selection_start = 0;
                        state.selection_end = 0;
                    }
                    state.text_color = input->theme->text.secondary;
                    state.text_color_motion = &selection;
                    state.text_color_to = accent;
                    state.text_color_id = id + 2 + field;
                    state.placeholder_color = input->theme->text.tertiary;
                    state.selection_color = input->theme->accent.selection;
                    state.suffix_color = input->theme->text.secondary;
                    reach_ui_textbox_render(commands, layout->power_custom_fields[timer][field],
                                            &custom_style, 0, &state);
                }
            }
            else
            {
                (void)reach_ui_selection_item_motion_render(
                    commands, layout->power_options[timer][option],
                    reach_settings_power_option_label(timer, option), &pill_style, id, &selection);
            }
        }
    }

    reach_ui_button_style apply_style = reach_settings_accent_button_style(input);
    reach_ui_button_render(
        commands, layout->power_apply_button, (const uint16_t *)L"Apply", &apply_style,
        reach_settings_model_power_dirty(model), 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_POWER_APPLY));
}

typedef struct theme_toggle_card
{
    reach_rect_f32 card;
    reach_rect_f32 icon;
    reach_rect_f32 title;
    reach_rect_f32 subtitle;
    reach_rect_f32 toggle;
    reach_vector_icon_id icon_id;
    const wchar_t *icon_text;
    const wchar_t *title_text;
    const wchar_t *subtitle_text;
    const reach_motion *position;
    int32_t hit;
    int32_t error;
} theme_toggle_card;

static void render_theme_toggle_card(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands,
                                     const reach_ui_toggle_style *toggle_style,
                                     const theme_toggle_card *card)
{
    float radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
    reach_settings_push_rect(commands, card->card, radius, input->theme->surface.card);
    if (card->icon.width > 0.0f && card->icon.height > 0.0f)
    {
        reach_settings_push_rect(commands, card->icon, radius, input->theme->surface.well);
        if (card->icon_text != nullptr)
        {
            reach_settings_push_text(commands, card->icon, (const uint16_t *)card->icon_text,
                                     reach_settings_scale(input, REACH_TEXT_SIZE_HEADING),
                                     REACH_TEXT_WEIGHT_EXTRABOLD, REACH_TEXT_ALIGNMENT_CENTER,
                                     input->theme->text.secondary, 0);
        }
        else
        {
            reach_settings_push_icon(commands, card->icon, input->theme->text.secondary,
                                     card->icon_id, 0.22f);
        }
    }
    reach_settings_push_text(commands, card->title, (const uint16_t *)card->title_text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);
    reach_settings_push_text(
        commands, card->subtitle, (const uint16_t *)card->subtitle_text,
        reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL), REACH_TEXT_WEIGHT_NORMAL,
        input->text_alignment_leading,
        card->error ? input->theme->status.error : input->theme->text.secondary, 1);
    reach_ui_toggle_motion_render(commands, card->toggle, toggle_style,
                                  reach_settings_control_group_id(card->hit, 0), card->position);
}

static void render_card_header(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands, reach_rect_f32 card,
                               reach_rect_f32 icon, reach_vector_icon_id icon_id,
                               reach_rect_f32 title, reach_rect_f32 subtitle,
                               const uint16_t *title_text, const uint16_t *subtitle_text,
                               int32_t error = 0)
{
    float radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
    reach_settings_push_rect(commands, card, radius, input->theme->surface.card);
    if (icon.width > 0.0f && icon.height > 0.0f)
    {
        reach_settings_push_rect(commands, icon, radius, input->theme->surface.well);
        reach_settings_push_icon(commands, icon, input->theme->text.secondary, icon_id, 0.22f);
    }
    reach_settings_push_text(
        commands, title, title_text, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, input->theme->text.primary, 1);
    reach_settings_push_text(commands, subtitle, subtitle_text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             error ? input->theme->status.error : input->theme->text.secondary, 1);
}

static void render_segmented_selector(const reach_settings_render_input *input,
                                      reach_render_command_buffer *commands,
                                      reach_rect_f32 selector, const uint16_t *const *labels,
                                      size_t label_count, const reach_motion *selection,
                                      int32_t hit)
{
    reach_ui_segmented_control_style style = {};
    style.track = input->theme->fill.secondary;
    style.selection = input->theme->accent.fill;
    style.text = input->theme->text.secondary;
    style.selected_text = input->theme->text.primary;
    style.selection_inset = reach_settings_scale(input, 3.0f);
    style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    style.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    reach_ui_segmented_control_motion_render(commands, selector, labels, label_count, &style,
                                             reach_settings_control_group_id(hit, 0), selection);
}

static void render_theme_selector_card(const reach_settings_render_input *input,
                                       reach_render_command_buffer *commands, reach_rect_f32 card,
                                       reach_rect_f32 icon, reach_vector_icon_id icon_id,
                                       reach_rect_f32 title, reach_rect_f32 subtitle,
                                       reach_rect_f32 selector, const uint16_t *title_text,
                                       const uint16_t *subtitle_text, const uint16_t *const *labels,
                                       size_t label_count, const reach_motion *selection,
                                       int32_t hit)
{
    render_card_header(input, commands, card, icon, icon_id, title, subtitle, title_text,
                       subtitle_text);
    render_segmented_selector(input, commands, selector, labels, label_count, selection, hit);
}

static void render_pill_button(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands, reach_rect_f32 bounds,
                               const uint16_t *label, reach_settings_hit_type hit)
{
    reach_ui_button_style style = reach_settings_muted_button_style(input);
    style.radius = bounds.height * 0.5f;
    reach_ui_button_render(commands, bounds, label, &style, 1, 2,
                           reach_settings_model_button_press_motion(input->model, hit));
}

static const uint16_t *notification_sound_subtitle(const reach_settings_model *model)
{
    switch (reach_settings_model_notification_sound(model))
    {
    case REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM:
        return reach_search_file_name(reach_settings_model_notification_sound_path(model));
    case REACH_CONFIG_NOTIFICATION_SOUND_NONE:
        return (const uint16_t *)u"Popup cards show without a sound";
    default:
        return (const uint16_t *)u"Same sound Windows uses";
    }
}

static void render_notification_sound_card(const reach_settings_render_input *input,
                                           reach_render_command_buffer *commands)
{
    const reach_settings_layout *layout = input->layout;
    const uint16_t *labels[REACH_SETTINGS_SELECTOR_ITEM_COUNT] = {
        (const uint16_t *)u"Windows", (const uint16_t *)u"Custom", (const uint16_t *)u"None"};
    render_theme_selector_card(
        input, commands, layout->notification_sound_card, {}, REACH_VECTOR_ICON_NONE,
        layout->notification_sound_title, layout->notification_sound_subtitle,
        layout->notification_sound_selector, (const uint16_t *)u"Notification sound",
        notification_sound_subtitle(input->model), labels, REACH_SETTINGS_SELECTOR_ITEM_COUNT,
        &input->model->notification_sound_selection, REACH_SETTINGS_HIT_NOTIFICATION_SOUND);
    const struct
    {
        reach_rect_f32 bounds;
        const uint16_t *label;
        reach_settings_hit_type hit;
    } buttons[] = {{layout->notification_sound_play_button, (const uint16_t *)u"Play",
                    REACH_SETTINGS_HIT_NOTIFICATION_SOUND_PLAY},
                   {layout->notification_sound_browse_button, (const uint16_t *)u"Browse",
                    REACH_SETTINGS_HIT_NOTIFICATION_SOUND_BROWSE}};
    for (const auto &button : buttons)
    {
        if (button.bounds.width > 0.0f)
        {
            render_pill_button(input, commands, button.bounds, button.label, button.hit);
        }
    }
}

static void render_accent_swatch(reach_render_command_buffer *commands, uint64_t id,
                                 reach_rect_f32 swatch, reach_accent_pair pair)
{
    reach_render_group group = {};
    group.id = id;
    group.bounds = swatch;
    group.has_clip = 1;
    group.clip = swatch;
    group.clip_radius = swatch.width * 0.5f;
    group.clip_uniform_radius = 1;
    if (reach_render_command_buffer_begin_group(commands, &group) != REACH_OK)
    {
        return;
    }
    reach_settings_push_rect(commands, swatch, swatch.width * 0.5f, pair.bright);
    float side = swatch.width;
    reach_render_command half = {};
    half.type = REACH_RENDER_COMMAND_TRIANGLE;
    half.rect = {swatch.x - 3.0f * side, swatch.y - side, 5.0f * side, 2.5f * side};
    half.color = pair.deep;
    (void)reach_render_command_buffer_push(commands, &half);
    reach_render_command_buffer_end_group(commands);
}

static void render_swatch_ring(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands,
                               const reach_rect_f32 *swatches, const reach_motion *selection,
                               int32_t hit)
{
    const reach_rect_f32 first = swatches[0];
    if (first.width <= 0.0f)
    {
        return;
    }
    float pitch = swatches[1].x - first.x;
    float ring_inset = reach_settings_scale(input, REACH_SETTINGS_ACCENT_RING_INSET);
    float ring_width = reach_settings_scale(input, REACH_SETTINGS_ACCENT_RING_WIDTH);
    reach_rect_f32 ring = {first.x - ring_inset, first.y - ring_inset,
                           first.width + ring_inset * 2.0f, first.height + ring_inset * 2.0f};
    reach_render_group group = {};
    group.id = reach_settings_control_group_id(hit, 0);
    group.bounds = ring;
    group.x = reach_motion_affine(selection, pitch, 0.0f);
    if (reach_render_command_buffer_begin_group(commands, &group) == REACH_OK)
    {
        reach_settings_push_bordered_background(commands, ring, ring.width * 0.5f, ring_width,
                                                input->theme->surface.card,
                                                input->theme->accent.text);
        reach_render_command_buffer_end_group(commands);
    }
}

static void render_accent_card(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands)
{
    const reach_settings_layout *layout = input->layout;
    render_card_header(input, commands, layout->theme_accent_card, layout->theme_accent_icon,
                       REACH_VECTOR_ICON_ACCENT, layout->theme_accent_title,
                       layout->theme_accent_subtitle, (const uint16_t *)u"Accent color",
                       (const uint16_t *)u"Highlights selections, buttons, and toggles");

    render_swatch_ring(input, commands, layout->theme_accent_swatches,
                       &input->model->theme_accent_selection, REACH_SETTINGS_HIT_THEME_ACCENT);
    if (layout->theme_accent_swatches[0].width <= 0.0f)
    {
        return;
    }

    for (size_t index = 0; index < REACH_ACCENT_PRESET_COUNT; ++index)
    {
        render_accent_swatch(
            commands, reach_settings_control_group_id(REACH_SETTINGS_HIT_THEME_ACCENT, index + 1),
            layout->theme_accent_swatches[index],
            reach_accent_preset_pair((reach_accent_preset)index));
    }
}

static void render_slider_card(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands,
                               const reach_settings_slider_card_layout *slider,
                               const uint16_t *title, const uint16_t *subtitle, float ratio,
                               int32_t percent)
{
    const reach_theme *theme = input->theme;
    float radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
    reach_settings_push_rect(commands, slider->card, radius, theme->surface.card);
    reach_settings_push_text(
        commands, slider->title, title, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, theme->text.primary, 1);
    reach_settings_push_text(
        commands, slider->subtitle, subtitle, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
        REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, theme->text.secondary, 1);

    reach_color level = input->theme->accent.fill;
    reach_rect_f32 area = slider->track;
    float track_height = reach_settings_scale(input, 4.0f);
    float thumb_size = reach_settings_scale(input, REACH_SETTINGS_SLIDER_THUMB_SIZE);
    reach_rect_f32 track = {area.x, area.y + (area.height - track_height) * 0.5f, area.width,
                            track_height};
    reach_settings_push_rect(commands, track, track_height * 0.5f, theme->fill.secondary);
    reach_rect_f32 fill = track;
    fill.width = track.width * ratio;
    if (fill.width > 0.0f)
    {
        reach_settings_push_rect(commands, fill, track_height * 0.5f, level);
    }
    reach_rect_f32 thumb = {track.x + track.width * ratio - thumb_size * 0.5f,
                            area.y + (area.height - thumb_size) * 0.5f, thumb_size, thumb_size};
    reach_settings_push_rect(commands, thumb, thumb_size * 0.5f, level);

    uint16_t value[8] = {};
    append_number(value, 8, (size_t)percent);
    append_text(value, 8, (const uint16_t *)u"%");
    reach_settings_push_text(
        commands, slider->value, value, reach_settings_scale(input, REACH_TEXT_SIZE_SMALL),
        REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_TRAILING, theme->text.primary, 1);
}

static int32_t equals_utf16_ci(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }
    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        uint16_t ca =
            a[index] >= u'A' && a[index] <= u'Z' ? (uint16_t)(a[index] - u'A' + u'a') : a[index];
        uint16_t cb =
            b[index] >= u'A' && b[index] <= u'Z' ? (uint16_t)(b[index] - u'A' + u'a') : b[index];
        if (ca != cb)
        {
            return 0;
        }
        ++index;
    }
    return a[index] == 0 && b[index] == 0;
}

static void render_now_playing_picker_view(const reach_settings_render_input *input,
                                           reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;

    reach_ui_button_style back_style = reach_settings_muted_button_style(input);
    back_style.radius = layout->top_bar_now_playing_picker_back.height * 0.5f;
    reach_ui_button_render(commands, layout->top_bar_now_playing_picker_back,
                           (const uint16_t *)u"Back", &back_style, 1, 2,
                           reach_settings_model_button_press_motion(
                               model, REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_BACK));

    {
        reach_ui_selection_item_style search_style = reach_settings_pill_style(input);
        search_style.background = input->theme->fill.secondary;
        search_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
        const int32_t focused = model->top_bar_now_playing_picker_search_focused;
        const reach_rect_f32 field_rect = layout->top_bar_now_playing_picker_search_field;
        reach_ui_selection_item_backdrop_render(commands, field_rect, &search_style,
                                                focused ? 1.0f : 0.0f);
        reach_ui_textbox_state state = {};
        state.text = model->top_bar_now_playing_picker_search_edit.text;
        state.placeholder = (const uint16_t *)u"Filter packaged apps...";
        state.text_alignment = input->text_alignment_leading;
        state.caret_index = model->top_bar_now_playing_picker_search_edit.caret;
        state.caret_visible = focused && model->top_bar_now_playing_picker_search_caret.visible;
        state.caret = focused && input->retained_supported
                          ? &model->top_bar_now_playing_picker_search_caret
                          : nullptr;
        state.caret_id = UINT64_C(0x2A00000000000001);
        state.caret_viewport = field_rect;
        reach_text_edit_selection_range(&model->top_bar_now_playing_picker_search_edit,
                                        &state.selection_start, &state.selection_end);
        if (!focused)
        {
            state.selection_start = 0;
            state.selection_end = 0;
        }
        state.text_color = input->theme->text.primary;
        state.placeholder_color = input->theme->text.tertiary;
        state.selection_color = input->theme->accent.selection;
        const float text_inset = reach_settings_scale(input, 10.0f);
        reach_rect_f32 text_rect = {field_rect.x + text_inset, field_rect.y,
                                    field_rect.width - text_inset * 2.0f, field_rect.height};
        reach_ui_textbox_render(commands, text_rect, &search_style, focused ? 1.0f : 0.0f, &state);
    }

    reach_settings_push_text(commands, layout->top_bar_now_playing_picker_summary,
                             (const uint16_t *)u"Choose a packaged app to open from Now Playing",
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    uint16_t count_text[64] = {};
    append_number(count_text, 64, layout->top_bar_now_playing_picker_row_count);
    append_text(count_text, 64,
                layout->top_bar_now_playing_picker_row_count == 1
                    ? (const uint16_t *)u" packaged app"
                    : (const uint16_t *)u" packaged apps");
    reach_settings_push_text(commands, layout->top_bar_now_playing_picker_summary, count_text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_TRAILING,
                             input->theme->text.secondary, 1);

    if (layout->top_bar_now_playing_picker_loader_bar.width > 0.0f)
    {
        (void)reach_loader_build_render_commands(
            &model->installed_apps_loader, layout->top_bar_now_playing_picker_loader_bar, {},
            input->theme->accent.text, input->retained_supported, UINT64_C(0x2800000000000301),
            commands);
    }

    if (layout->top_bar_now_playing_picker_row_count == 0)
    {
        const uint16_t *empty_label =
            !model->installed_apps_loaded
                ? (const uint16_t *)u"Reading packaged applications..."
                : (model->top_bar_now_playing_picker_search_edit.length > 0
                       ? (const uint16_t *)u"No matching packaged applications"
                       : (const uint16_t *)u"No packaged applications found");
        reach_settings_push_text(commands, layout->top_bar_now_playing_picker_viewport, empty_label,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_CENTER,
                                 input->theme->text.secondary, 1);
        return;
    }

    const uint16_t *current_target = reach_settings_model_top_bar_now_playing_target(model);
    reach_render_command_buffer_set_scissor(commands, layout->top_bar_now_playing_picker_viewport);
    for (size_t row_index = 0; row_index < layout->top_bar_now_playing_picker_row_count;
         ++row_index)
    {
        size_t app_index = layout->top_bar_now_playing_picker_indices[row_index];
        const reach_installed_app *entry = &model->installed_apps.entries[app_index];
        reach_rect_f32 row = layout->top_bar_now_playing_picker_rows[row_index];
        reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);

        float icon_size = reach_settings_scale(input, 36.0f);
        reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 14.0f),
                                   row.y + (row.height - icon_size) * 0.5f, icon_size, icon_size};
        reach_settings_push_rect(commands, icon_box,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.well);
        if (model->installed_app_icons[app_index] != 0)
        {
            float inset = reach_settings_scale(input, 6.0f);
            reach_settings_push_app_icon(commands,
                                         {icon_box.x + inset, icon_box.y + inset,
                                          icon_box.width - inset * 2.0f,
                                          icon_box.height - inset * 2.0f},
                                         model->installed_app_icons[app_index], 1.0f);
        }
        else
        {
            reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                                     REACH_VECTOR_ICON_EXECUTABLE, 0.26f);
        }

        float text_x = icon_box.x + icon_box.width + reach_settings_scale(input, 14.0f);
        float text_right = layout->top_bar_now_playing_picker_buttons[row_index].x -
                           reach_settings_scale(input, 14.0f);
        float text_width = text_right > text_x ? text_right - text_x : 0.0f;
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 13.0f), text_width,
                                  reach_settings_scale(input, 19.0f)},
                                 entry->display_name,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);
        const uint16_t *detail =
            entry->publisher[0] != 0 ? entry->publisher : entry->app_user_model_id;
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 38.0f), text_width,
                                  reach_settings_scale(input, 15.0f)},
                                 detail, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);

        int32_t selected = equals_utf16_ci(current_target, entry->app_user_model_id) ||
                           equals_utf16_ci(current_target, entry->launch_path);
        const reach_motion *press = reach_settings_model_item_button_press_motion(
            model, REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT, app_index);
        reach_ui_button_style button_style = selected ? reach_settings_accent_button_style(input)
                                                      : reach_settings_muted_button_style(input);
        button_style.radius = layout->top_bar_now_playing_picker_buttons[row_index].height * 0.5f;
        reach_ui_button_render(commands, layout->top_bar_now_playing_picker_buttons[row_index],
                               selected ? (const uint16_t *)u"Selected"
                                        : (const uint16_t *)u"Select",
                               &button_style, 1, 2, press);
    }
    reach_render_command_buffer_clear_scissor(commands);

    if (layout->top_bar_now_playing_picker_scrollbar_thumb.height > 0.0f)
    {
        (void)reach_scroll_view_push_scrollbar(
            &model->top_bar_now_playing_picker_scroll, {0.0f, 0.0f, 0.0f, 0.0f},
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

static void render_settings_section(const reach_settings_render_input *input,
                                    reach_render_command_buffer *commands, reach_rect_f32 bounds,
                                    const uint16_t *title)
{
    reach_settings_push_text(
        commands, bounds, title, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, input->theme->text.secondary, 1);
}

static void render_theme_or_desktop_page(const reach_settings_render_input *input,
                                         reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const bool desktop = model->selected_page == REACH_SETTINGS_PAGE_DESKTOP;
    if (desktop && model->top_bar_now_playing_picker_open)
    {
        render_now_playing_picker_view(input, commands);
        return;
    }
    reach_color accent = input->theme->accent.text;
    reach_render_command_buffer_set_scissor(commands, layout->page_viewport);

    reach_ui_toggle_style toggle_style = {};
    toggle_style.track_off = input->theme->text.tertiary;
    toggle_style.track_on = input->theme->accent.fill;
    toggle_style.knob = input->theme->on_color;

    if (!desktop)
    {
        const uint16_t *reach_theme_labels[2] = {(const uint16_t *)u"Dark",
                                                 (const uint16_t *)u"Light"};
        render_theme_selector_card(
            input, commands, layout->theme_reach_card, layout->theme_reach_icon,
            REACH_VECTOR_ICON_BRIGHTNESS, layout->theme_reach_title, layout->theme_reach_subtitle,
            layout->theme_reach_selector, (const uint16_t *)u"Reach theme",
            (const uint16_t *)u"Choose the Reach interface theme", reach_theme_labels, 2,
            &model->theme_reach_selection, REACH_SETTINGS_HIT_THEME_REACH);
        render_accent_card(input, commands);

        const theme_toggle_card glass = {layout->theme_glass_card,
                                         {},
                                         layout->theme_glass_title,
                                         layout->theme_glass_subtitle,
                                         layout->theme_glass_toggle,
                                         REACH_VECTOR_ICON_NONE,
                                         nullptr,
                                         L"Glass effect",
                                         L"Show a blurred backdrop behind bars and menus",
                                         &model->glass_toggle,
                                         REACH_SETTINGS_HIT_THEME_GLASS_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &glass);

        const theme_toggle_card font = {layout->theme_font_card,
                                        layout->theme_font_icon,
                                        layout->theme_font_title,
                                        layout->theme_font_subtitle,
                                        layout->theme_font_toggle,
                                        REACH_VECTOR_ICON_NONE,
                                        L"F",
                                        L"Use JetBrains Mono",
                                        L"Off uses the Windows system font",
                                        &model->theme_font_toggle,
                                        REACH_SETTINGS_HIT_THEME_FONT_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &font);
        render_settings_section(input, commands, layout->theme_windows_section_title,
                                (const uint16_t *)u"System appearance");
        const uint16_t *theme_labels[REACH_SETTINGS_SELECTOR_ITEM_COUNT] = {
            (const uint16_t *)u"Follow Reach", (const uint16_t *)u"Light",
            (const uint16_t *)u"Dark"};
        reach_motion system_theme = {}, app_theme = {};
        reach_motion_set(&system_theme, (float)reach_settings_model_windows_system_theme(model));
        reach_motion_set(&app_theme, (float)reach_settings_model_windows_app_theme(model));
        render_theme_selector_card(
            input, commands, layout->theme_windows_system_card, {}, REACH_VECTOR_ICON_NONE,
            layout->theme_windows_system_title, layout->theme_windows_system_subtitle,
            layout->theme_windows_system_selector, (const uint16_t *)u"System theme",
            (const uint16_t *)u"Taskbar, Start, and system surfaces", theme_labels,
            REACH_SETTINGS_SELECTOR_ITEM_COUNT, &system_theme,
            REACH_SETTINGS_HIT_THEME_WINDOWS_SYSTEM_THEME);
        render_theme_selector_card(
            input, commands, layout->theme_windows_app_card, {}, REACH_VECTOR_ICON_NONE,
            layout->theme_windows_app_title, layout->theme_windows_app_subtitle,
            layout->theme_windows_app_selector, (const uint16_t *)u"Application theme",
            (const uint16_t *)u"Supported apps and Windows dialogs", theme_labels,
            REACH_SETTINGS_SELECTOR_ITEM_COUNT, &app_theme,
            REACH_SETTINGS_HIT_THEME_WINDOWS_APP_THEME);
    }
    else
    {
        render_settings_section(input, commands, layout->desktop_top_bar_section_title,
                                (const uint16_t *)u"Top bar");
        const uint16_t *top_bar_style_labels[REACH_SETTINGS_SELECTOR_ITEM_COUNT] = {
            (const uint16_t *)u"Split", (const uint16_t *)u"Unified",
            (const uint16_t *)u"Transparent"};
        render_theme_selector_card(
            input, commands, layout->top_bar_style_card, {}, REACH_VECTOR_ICON_NONE,
            layout->top_bar_style_title, layout->top_bar_style_subtitle,
            layout->top_bar_style_selector, (const uint16_t *)u"Top bar style",
            (const uint16_t *)u"Choose how top bar items are grouped and framed",
            top_bar_style_labels, REACH_SETTINGS_SELECTOR_ITEM_COUNT,
            &model->top_bar_style_selection, REACH_SETTINGS_HIT_TOP_BAR_STYLE);
        const uint16_t *top_bar_transparent_text_labels[REACH_SETTINGS_SELECTOR_ITEM_COUNT] = {
            (const uint16_t *)u"Auto", (const uint16_t *)u"Light", (const uint16_t *)u"Dark"};
        render_theme_selector_card(
            input, commands, layout->top_bar_transparent_text_card, {}, REACH_VECTOR_ICON_NONE,
            layout->top_bar_transparent_text_title, layout->top_bar_transparent_text_subtitle,
            layout->top_bar_transparent_text_selector, (const uint16_t *)u"Transparent bar text",
            (const uint16_t *)u"Match bare top bar text to the wallpaper or pick a fixed tone",
            top_bar_transparent_text_labels, REACH_SETTINGS_SELECTOR_ITEM_COUNT,
            &model->top_bar_transparent_text_selection,
            REACH_SETTINGS_HIT_TOP_BAR_TRANSPARENT_TEXT);
        theme_toggle_card auto_hide = {layout->top_bar_auto_hide_card,
                                       {},
                                       layout->top_bar_auto_hide_title,
                                       layout->top_bar_auto_hide_subtitle,
                                       layout->top_bar_auto_hide_toggle,
                                       REACH_VECTOR_ICON_NONE,
                                       nullptr,
                                       L"Auto hide top bar",
                                       L"Hide it when a window enters its screen region",
                                       &model->top_bar_mode_toggle,
                                       REACH_SETTINGS_HIT_TOP_BAR_AUTO_HIDE_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &auto_hide);
        theme_toggle_card push = {layout->top_bar_push_card,
                                  {},
                                  layout->top_bar_push_title,
                                  layout->top_bar_push_subtitle,
                                  layout->top_bar_push_toggle,
                                  REACH_VECTOR_ICON_NONE,
                                  nullptr,
                                  L"Move windows when the bar appears",
                                  L"Turn off to show the bar over windows instead",
                                  &model->top_bar_push_toggle,
                                  REACH_SETTINGS_HIT_TOP_BAR_PUSH_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &push);
        {
            const float card_radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
            reach_settings_push_rect(commands, layout->top_bar_now_playing_target_card, card_radius,
                                     input->theme->surface.card);
            reach_settings_push_text(commands, layout->top_bar_now_playing_target_title,
                                     (const uint16_t *)u"Open music app",
                                     reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                     REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                     input->theme->text.primary, 1);
            reach_settings_push_text(
                commands, layout->top_bar_now_playing_target_subtitle,
                (const uint16_t *)u"Use \"last\", an executable path, or an https:// URL (opens in "
                                  u"browser)\nOr select a packaged app",
                reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL), REACH_TEXT_WEIGHT_NORMAL,
                input->text_alignment_leading, input->theme->text.secondary, 0);
            reach_ui_selection_item_style field_style = reach_settings_pill_style(input);
            field_style.background = input->theme->fill.secondary;
            field_style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
            const int32_t focused = model->top_bar_now_playing_target_focused;
            const reach_rect_f32 field_rect = layout->top_bar_now_playing_target_field;
            reach_ui_selection_item_backdrop_render(commands, field_rect, &field_style,
                                                    focused ? 1.0f : 0.0f);
            reach_ui_textbox_state state = {};
            state.text = model->top_bar_now_playing_target_edit.text;
            state.placeholder = (const uint16_t *)u"last, C:\\path\\app.exe, or https://...";
            state.text_alignment = input->text_alignment_leading;
            state.caret_index = model->top_bar_now_playing_target_edit.caret;
            state.caret_visible = focused && model->top_bar_now_playing_target_caret.visible;
            state.caret = focused && input->retained_supported
                              ? &model->top_bar_now_playing_target_caret
                              : nullptr;
            state.caret_id = UINT64_C(0x2A00000000000000);
            state.caret_viewport = layout->page_viewport;
            reach_text_edit_selection_range(&model->top_bar_now_playing_target_edit,
                                            &state.selection_start, &state.selection_end);
            if (!focused)
            {
                state.selection_start = 0;
                state.selection_end = 0;
            }
            state.text_color = input->theme->text.primary;
            state.placeholder_color = input->theme->text.tertiary;
            state.selection_color = input->theme->accent.selection;
            const float text_inset = reach_settings_scale(input, 10.0f);
            reach_rect_f32 text_rect = {field_rect.x + text_inset, field_rect.y,
                                        field_rect.width - text_inset * 2.0f, field_rect.height};
            reach_ui_textbox_render(commands, text_rect, &field_style, focused ? 1.0f : 0.0f,
                                    &state);
            reach_ui_button_style picker_style = reach_settings_muted_button_style(input);
            picker_style.radius = layout->top_bar_now_playing_picker_button.height * 0.5f;
            reach_ui_button_render(commands, layout->top_bar_now_playing_picker_button,
                                   (const uint16_t *)u"Packaged apps", &picker_style, 1, 2,
                                   reach_settings_model_button_press_motion(
                                       model, REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_OPEN));
        }
        render_settings_section(input, commands, layout->desktop_dock_section_title,
                                (const uint16_t *)u"Dock");
        const uint16_t *dock_position_labels[3] = {
            (const uint16_t *)u"Bottom", (const uint16_t *)u"Left", (const uint16_t *)u"Right"};
        render_theme_selector_card(
            input, commands, layout->dock_position_card, {}, REACH_VECTOR_ICON_NONE,
            layout->dock_position_title, layout->dock_position_subtitle,
            layout->dock_position_selector, (const uint16_t *)u"Dock position",
            (const uint16_t *)u"Choose which screen edge the dock sits on", dock_position_labels, 3,
            &model->dock_position_selection, REACH_SETTINGS_HIT_DOCK_POSITION);
        int32_t dock_size = reach_settings_model_dock_size(model);
        render_slider_card(input, commands, &layout->dock_size, (const uint16_t *)u"Dock size",
                           (const uint16_t *)u"Change the size of the dock",
                           (float)(dock_size - REACH_CONFIG_DOCK_SIZE_MIN) /
                               (float)(REACH_CONFIG_DOCK_SIZE_MAX - REACH_CONFIG_DOCK_SIZE_MIN),
                           dock_size);
        theme_toggle_card dock_auto_hide = {layout->dock_auto_hide_card,
                                            {},
                                            layout->dock_auto_hide_title,
                                            layout->dock_auto_hide_subtitle,
                                            layout->dock_auto_hide_toggle,
                                            REACH_VECTOR_ICON_NONE,
                                            nullptr,
                                            L"Auto hide dock",
                                            L"Hide it when a window enters its screen region",
                                            &model->dock_auto_hide_toggle,
                                            REACH_SETTINGS_HIT_DOCK_AUTO_HIDE_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &dock_auto_hide);
        theme_toggle_card dock_recycle_bin = {layout->dock_recycle_bin_card,
                                              {},
                                              layout->dock_recycle_bin_title,
                                              layout->dock_recycle_bin_subtitle,
                                              layout->dock_recycle_bin_toggle,
                                              REACH_VECTOR_ICON_NONE,
                                              nullptr,
                                              L"Show recycle bin",
                                              L"Keep the recycle bin at the end of the dock",
                                              &model->dock_recycle_bin_toggle,
                                              REACH_SETTINGS_HIT_DOCK_RECYCLE_BIN_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &dock_recycle_bin);
        render_settings_section(input, commands, layout->desktop_icons_section_title,
                                (const uint16_t *)u"Desktop icons");
        const theme_toggle_card desktop_icons = {
            layout->desktop_icons_card,
            {},
            layout->desktop_icons_title,
            layout->desktop_icons_subtitle,
            layout->desktop_icons_toggle,
            REACH_VECTOR_ICON_NONE,
            nullptr,
            L"Desktop icons",
            L"Show the files on your desktop and the recycle bin",
            &model->desktop_icons_toggle,
            REACH_SETTINGS_HIT_DESKTOP_ICONS_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &desktop_icons);
        const uint16_t *desktop_icons_side_labels[2] = {(const uint16_t *)u"Right",
                                                        (const uint16_t *)u"Left"};
        render_theme_selector_card(
            input, commands, layout->desktop_icons_side_card, {}, REACH_VECTOR_ICON_NONE,
            layout->desktop_icons_side_title, layout->desktop_icons_side_subtitle,
            layout->desktop_icons_side_selector, (const uint16_t *)u"Desktop icon alignment",
            (const uint16_t *)u"Choose which screen edge the icon grid hugs",
            desktop_icons_side_labels, 2, &model->desktop_icons_side_selection,
            REACH_SETTINGS_HIT_DESKTOP_ICONS_SIDE);
        render_settings_section(input, commands, layout->desktop_notifications_section_title,
                                (const uint16_t *)u"Notifications");
        render_notification_sound_card(input, commands);
        render_settings_section(input, commands, layout->desktop_motion_section_title,
                                (const uint16_t *)u"Motion");
        const theme_toggle_card animations = {
            layout->adaptive_animations_card,
            layout->adaptive_animations_icon,
            layout->adaptive_animations_title,
            layout->adaptive_animations_subtitle,
            layout->adaptive_animations_toggle,
            REACH_VECTOR_ICON_ARROW_UP,
            nullptr,
            L"Adaptive animations",
            L"Match your main display's refresh rate\nBattery saver sets animations to 60 Hz",
            &model->adaptive_animations_toggle,
            REACH_SETTINGS_HIT_ADAPTIVE_ANIMATIONS_TOGGLE};
        render_theme_toggle_card(input, commands, &toggle_style, &animations);
    }
    reach_render_command_buffer_clear_scissor(commands);
    if (layout->page_scrollbar_thumb.height > 0.0f)
    {
        (void)reach_scroll_view_push_scrollbar(
            &input->model->theme_scroll, {0.0f, 0.0f, 0.0f, 0.0f},
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

static void render_time_field(const reach_settings_render_input *input,
                              reach_render_command_buffer *commands, int32_t time, int32_t error)
{
    const reach_theme *theme = input->theme;
    const reach_settings_model *model = input->model;
    const reach_settings_time_field_layout *field = &input->layout->night_light_times[time];
    const int32_t minute = model->night_light_times[time];
    const float text_size = reach_settings_scale(input, REACH_TEXT_SIZE_SMALL);
    static const uint16_t *labels[REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT] = {
        (const uint16_t *)u"From", (const uint16_t *)u"To"};
    reach_settings_push_text(commands, field->label, labels[time], text_size,
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             theme->text.secondary, 0);
    reach_settings_push_bordered_background(commands, field->field, field->field.height * 0.5f,
                                            reach_line_thickness(reach_settings_scale(input, 1.0f)),
                                            theme->surface.item,
                                            error ? theme->status.error : theme->border);

    const int32_t normalized =
        ((minute % REACH_CONFIG_MINUTES_PER_DAY) + REACH_CONFIG_MINUTES_PER_DAY) %
        REACH_CONFIG_MINUTES_PER_DAY;
    const int32_t hour = normalized / 60;
    uint16_t parts[REACH_SETTINGS_TIME_PART_COUNT][16] = {};
    (void)reach_format_utf16(parts[REACH_SETTINGS_TIME_HOUR], 16, "%d",
                             hour % 12 == 0 ? 12 : hour % 12);
    (void)reach_format_utf16(parts[REACH_SETTINGS_TIME_MINUTE], 16, "%02d", normalized % 60);
    (void)reach_copy_ascii_to_utf16(parts[REACH_SETTINGS_TIME_PERIOD], 16,
                                    hour >= 12 ? "PM" : "AM");
    for (int32_t part = 0; part < REACH_SETTINGS_TIME_PART_COUNT; ++part)
    {
        const int32_t focused =
            model->night_light_focused_part == time * REACH_SETTINGS_TIME_PART_COUNT + part;
        if (focused)
        {
            reach_settings_push_rect(commands, field->parts[part],
                                     reach_settings_scale(input, REACH_RADIUS_MIN),
                                     theme->accent.fill);
        }
        reach_settings_push_text(commands, field->parts[part], parts[part], text_size,
                                 REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_CENTER,
                                 focused ? theme->on_color : theme->text.primary, 0);
    }
    reach_settings_push_text(commands, field->colon, (const uint16_t *)u":", text_size,
                             REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_CENTER,
                             theme->text.secondary, 0);

    const float icon_size = reach_settings_scale(input, 10.0f);
    const reach_rect_f32 steps[] = {field->up, field->down};
    const reach_vector_icon_id icons[] = {REACH_VECTOR_ICON_ARROW_UP, REACH_VECTOR_ICON_ARROW_DOWN};
    for (size_t step = 0; step < 2; ++step)
    {
        const reach_rect_f32 icon = {steps[step].x + (steps[step].width - icon_size) * 0.5f,
                                     steps[step].y + (steps[step].height - icon_size) * 0.5f,
                                     icon_size, icon_size};
        reach_settings_push_icon(commands, icon, theme->text.secondary, icons[step], 0.0f);
    }
}

static void render_display_page(const reach_settings_render_input *input,
                                reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const int32_t enabled = model->night_light_schedule.enabled;
    const int32_t from = model->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_FROM];
    const int32_t to = model->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_TO];
    const int32_t error = enabled && from == to;
    uint16_t range[96] = {};
    if (enabled && !error)
    {
        uint16_t time[16] = {};
        append_text(range, 96, (const uint16_t *)u"Every day, ");
        reach_format_time_utf16(time, 16, from);
        append_text(range, 96, time);
        append_text(range, 96, (const uint16_t *)u" to ");
        reach_format_time_utf16(time, 16, to);
        append_text(range, 96, time);
    }
    reach_ui_toggle_style toggle_style = {};
    toggle_style.track_off = input->theme->text.tertiary;
    toggle_style.track_on = input->theme->accent.fill;
    toggle_style.knob = input->theme->on_color;
    const theme_toggle_card schedule = {layout->night_light_card,
                                        {},
                                        layout->night_light_title,
                                        layout->night_light_subtitle,
                                        layout->night_light_toggle,
                                        REACH_VECTOR_ICON_NONE,
                                        nullptr,
                                        L"Night light schedule",
                                        error     ? L"From and To can't be the same time"
                                        : enabled ? (const wchar_t *)range
                                                  : L"Turn night light on and off at set times",
                                        &model->night_light_schedule_toggle,
                                        REACH_SETTINGS_HIT_NIGHT_LIGHT_SCHEDULE_TOGGLE,
                                        error};
    render_theme_toggle_card(input, commands, &toggle_style, &schedule);
    if (!enabled)
    {
        return;
    }
    const reach_rect_f32 row = layout->night_light_toggle_row;
    (void)reach_ui_separator_render(
        commands, reach_ui_horizontal_separator_bounds(row.x, row.y + row.height, row.width),
        reach_ui_separator_color(input->theme));
    for (int32_t time = 0; time < REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT; ++time)
    {
        render_time_field(input, commands, time, error);
    }
}

static void push_wallpaper_picture(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                   float radius, uint64_t image_id, int32_t crop_to_fill)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_ICON;
    command.rect = rect;
    command.radius = radius;
    command.icon_id = image_id;
    command.icon_crop_to_fill = crop_to_fill;
    command.color = {1.0f, 1.0f, 1.0f, 1.0f};
    (void)reach_render_command_buffer_push(commands, &command);
}

static void render_wallpaper_problem(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const uint16_t *outcome = (const uint16_t *)u" can't be shown";
    const uint16_t *reason = (const uint16_t *)u"Windows can't read this picture";
    if (model->wallpaper_problem == REACH_WALLPAPER_KEEP_NEEDS_CODEC)
    {
        reason = (const uint16_t *)u"Windows needs a codec from Microsoft Store to open it";
    }
    else if (model->wallpaper_problem == REACH_WALLPAPER_KEEP_COPY_FAILED)
    {
        outcome = (const uint16_t *)u" wasn't added";
        reason = (const uint16_t *)u"Reach could not save a copy of it";
    }
    uint16_t title[260] = {};
    append_text(title, 260, reach_search_file_name(model->wallpaper_problem_path));
    append_text(title, 260, outcome);
    render_card_header(input, commands, layout->wallpaper_problem_card, {}, REACH_VECTOR_ICON_NONE,
                       layout->wallpaper_problem_title, layout->wallpaper_problem_reason, title,
                       reason, 1);
    render_pill_button(input, commands, layout->wallpaper_dismiss_button,
                       (const uint16_t *)u"Dismiss", REACH_SETTINGS_HIT_WALLPAPER_DISMISS);
}

static void render_wallpaper_ring(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands, reach_rect_f32 bounds,
                                  float radius)
{
    const float gap = reach_settings_scale(input, REACH_SETTINGS_ACCENT_RING_INSET);
    reach_settings_push_bordered_background(
        commands,
        {bounds.x - gap, bounds.y - gap, bounds.width + gap * 2.0f, bounds.height + gap * 2.0f},
        radius + gap, reach_settings_scale(input, REACH_SETTINGS_ACCENT_RING_WIDTH),
        input->theme->surface.card, input->theme->accent.text);
}

static float reach_settings_wallpaper_nested_radius(const reach_settings_render_input *input,
                                                    float inset_dp)
{
    const float outer = reach_settings_scale(input, REACH_RADIUS_MEDIUM);
    const float gap = reach_settings_scale(input, inset_dp);
    return reach_nested_radius(outer, gap, reach_settings_scale(input, REACH_RADIUS_MIN));
}

static void render_wallpaper_monitor_number(const reach_settings_render_input *input,
                                            reach_render_command_buffer *commands,
                                            reach_rect_f32 monitor, float monitor_radius,
                                            size_t index)
{
    const float size = reach_settings_scale(input, 18.0f);
    const float inset = reach_settings_scale(input, 6.0f);
    if (monitor.width < size + inset * 2.0f || monitor.height < size + inset * 2.0f)
    {
        return;
    }
    const reach_rect_f32 badge = {monitor.x + inset, monitor.y + monitor.height - inset - size,
                                  size, size};
    uint16_t number[8] = {};
    append_number(number, 8, index + 1);
    const float badge_radius =
        reach_nested_radius(monitor_radius, inset, reach_settings_scale(input, REACH_RADIUS_MIN));
    reach_settings_push_rect(commands, badge, fminf(badge_radius, size * 0.5f),
                             input->theme->artwork_scrim);
    reach_settings_push_text(
        commands, badge, number, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
        REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_CENTER, input->theme->on_color, 0);
}

static void render_wallpaper_preview(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands, size_t monitor_index,
                                     const uint16_t *path, uint64_t image, float radius)
{
    const reach_rect_f32 monitor = input->layout->wallpaper_monitors[monitor_index];
    const reach_wallpaper_look look =
        reach_settings_model_monitor_wallpaper_look(input->model, monitor_index);
    const reach_wallpaper_measure *measure =
        reach_settings_model_wallpaper_measure(input->model, path);
    if (look.fit == REACH_WALLPAPER_FIT_FILL || measure == nullptr)
    {
        push_wallpaper_picture(commands, monitor, radius, image, 1);
        return;
    }

    const reach_rect_i32 bounds = input->model->wallpaper_monitors[monitor_index].bounds;
    const float monitor_width = (float)(bounds.right - bounds.left);
    const float monitor_height = (float)(bounds.bottom - bounds.top);
    const reach_rect_f32 placed = reach_wallpaper_place(
        look.fit, (float)measure->width, (float)measure->height, monitor_width, monitor_height);
    const float across = monitor.width / fmaxf(monitor_width, 1.0f);
    const float down = monitor.height / fmaxf(monitor_height, 1.0f);
    reach_render_group group = {};
    group.id = reach_settings_control_group_id(REACH_SETTINGS_HIT_WALLPAPER_MONITOR,
                                               (int32_t)monitor_index + 1);
    group.bounds = monitor;
    group.has_clip = 1;
    group.clip = monitor;
    group.clip_radius = radius;
    group.clip_uniform_radius = 1;
    if (reach_render_command_buffer_begin_group(commands, &group) != REACH_OK)
    {
        return;
    }
    reach_settings_push_rect(commands, monitor, 0.0f, reach_wallpaper_color(look.color));
    push_wallpaper_picture(commands,
                           {monitor.x + placed.x * across, monitor.y + placed.y * down,
                            placed.width * across, placed.height * down},
                           0.0f, image, 0);
    reach_render_command_buffer_end_group(commands);
}

static void render_wallpaper_monitor(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands, size_t monitor_index)
{
    const reach_settings_model *model = input->model;
    const reach_rect_f32 monitor = input->layout->wallpaper_monitors[monitor_index];
    const uint16_t *path = reach_settings_model_monitor_wallpaper(model, monitor_index);
    const float radius = reach_settings_wallpaper_nested_radius(input, 16.0f);
    if (reach_settings_model_wallpaper_per_monitor(model) &&
        monitor_index == model->wallpaper_monitor_index)
    {
        render_wallpaper_ring(input, commands, monitor, radius);
    }
    reach_settings_push_rect(commands, monitor, radius, input->theme->fill.secondary);
    uint64_t image = model->wallpaper_monitors[monitor_index].preview;
    for (size_t index = 0; image == 0 && index < model->wallpaper_picture_count; ++index)
    {
        if (reach_path_equals(model->wallpaper_pictures[index].path, path))
        {
            image = model->wallpaper_pictures[index].thumbnail;
        }
    }
    if (image != 0)
    {
        render_wallpaper_preview(input, commands, monitor_index, path, image, radius);
        const reach_color shell = input->theme->artwork_scrim;
        const float bar_height = monitor.height * 0.045f;
        const float dock_width = monitor.width * 0.32f;
        const float dock_height = monitor.height * 0.068f;
        reach_settings_push_masked_rect(
            commands, {monitor.x, monitor.y, monitor.width, bar_height},
            fminf(radius, bar_height * 0.5f),
            REACH_RENDER_CORNER_TOP_LEFT | REACH_RENDER_CORNER_TOP_RIGHT, shell);
        reach_settings_push_rect(commands,
                                 {monitor.x + (monitor.width - dock_width) * 0.5f,
                                  monitor.y + monitor.height - dock_height * 1.5f, dock_width,
                                  dock_height},
                                 fminf(radius, dock_height * 0.5f), shell);
    }
    if (model->wallpaper_monitor_count > 1)
    {
        render_wallpaper_monitor_number(input, commands, monitor, radius, monitor_index);
    }
}

static void render_wallpaper_look(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    if (layout->wallpaper_fit_selector.width <= 0.0f)
    {
        return;
    }
    const uint16_t *labels[REACH_SETTINGS_WALLPAPER_FIT_COUNT] = {
        (const uint16_t *)u"Fill", (const uint16_t *)u"Fit", (const uint16_t *)u"Center"};
    const float text_size = reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL);
    reach_settings_push_text(commands, layout->wallpaper_fit_label, (const uint16_t *)u"Size",
                             text_size, REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);
    render_segmented_selector(input, commands, layout->wallpaper_fit_selector, labels,
                              REACH_SETTINGS_WALLPAPER_FIT_COUNT, &model->wallpaper_fit_selection,
                              REACH_SETTINGS_HIT_WALLPAPER_FIT);
    if (layout->wallpaper_color_label.width <= 0.0f)
    {
        return;
    }
    reach_settings_push_text(commands, layout->wallpaper_color_label,
                             (const uint16_t *)u"Color behind the picture", text_size,
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);
    if (reach_settings_wallpaper_color_index(reach_settings_model_wallpaper_look(model).color) <
        REACH_WALLPAPER_COLOR_COUNT)
    {
        render_swatch_ring(input, commands, layout->wallpaper_color_swatches,
                           &model->wallpaper_color_selection, REACH_SETTINGS_HIT_WALLPAPER_COLOR);
    }
    for (size_t index = 0; index < REACH_WALLPAPER_COLOR_COUNT; ++index)
    {
        const reach_rect_f32 swatch = layout->wallpaper_color_swatches[index];
        reach_settings_push_bordered_background(
            commands, swatch, swatch.width * 0.5f, reach_border_thickness(input->dpi_scale),
            reach_wallpaper_color(reach_wallpaper_color_preset(index)), input->theme->border);
    }
}

static void render_wallpaper_shown(const reach_settings_render_input *input,
                                   reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const uint16_t *path = reach_settings_model_wallpaper(model);
    uint16_t name[260] = {};
    if (reach_settings_model_wallpaper_per_monitor(model))
    {
        append_text(name, 260, (const uint16_t *)u"Monitor ");
        append_number(name, 260, model->wallpaper_monitor_index + 1);
        append_text(name, 260, (const uint16_t *)u": ");
    }
    append_text(name, 260,
                path[0] != 0 ? reach_search_file_name(path)
                             : (const uint16_t *)u"No picture chosen");
    uint16_t size[32] = {};
    const reach_wallpaper_measure *measure = reach_settings_model_wallpaper_measure(model, path);
    if (measure != nullptr)
    {
        append_number(size, 32, measure->width);
        append_text(size, 32, (const uint16_t *)u" \u00D7 ");
        append_number(size, 32, measure->height);
    }
    render_card_header(input, commands, layout->wallpaper_shown_card, {}, REACH_VECTOR_ICON_NONE,
                       layout->wallpaper_shown_name, layout->wallpaper_shown_size, name, size);
    for (size_t index = 0; index < layout->wallpaper_monitor_count; ++index)
    {
        render_wallpaper_monitor(input, commands, index);
    }
    render_wallpaper_look(input, commands);
}

static void render_wallpaper_same(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_ui_toggle_style toggle_style = {};
    toggle_style.track_off = input->theme->text.tertiary;
    toggle_style.track_on = input->theme->accent.fill;
    toggle_style.knob = input->theme->on_color;
    const theme_toggle_card same = {layout->wallpaper_same_card,
                                    {},
                                    layout->wallpaper_same_title,
                                    layout->wallpaper_same_subtitle,
                                    layout->wallpaper_same_toggle,
                                    REACH_VECTOR_ICON_NONE,
                                    nullptr,
                                    L"Same picture on all monitors",
                                    model->wallpaper_same
                                        ? L"Turn off to choose one for each monitor"
                                        : L"Click a monitor above, then choose its picture",
                                    &model->wallpaper_same_toggle,
                                    REACH_SETTINGS_HIT_WALLPAPER_SAME_TOGGLE};
    render_theme_toggle_card(input, commands, &toggle_style, &same);
}

static void render_wallpaper_pictures(const reach_settings_render_input *input,
                                      reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    uint16_t newest[64] = {};
    append_text(newest, 64, (const uint16_t *)u"Showing the newest ");
    append_number(newest, 64, REACH_WALLPAPER_LIBRARY_CAPACITY);
    append_text(newest, 64, (const uint16_t *)u" pictures");
    render_card_header(input, commands, layout->wallpaper_pictures_card, {}, REACH_VECTOR_ICON_NONE,
                       layout->wallpaper_pictures_title, layout->wallpaper_pictures_subtitle,
                       (const uint16_t *)u"Your pictures",
                       model->wallpaper_has_more
                           ? newest
                           : (const uint16_t *)u"Reach keeps a copy, so moving the file is safe");
    render_pill_button(input, commands, layout->wallpaper_add_button,
                       (const uint16_t *)u"Add pictures", REACH_SETTINGS_HIT_WALLPAPER_BROWSE);

    const float radius = reach_settings_wallpaper_nested_radius(input, 16.0f);
    const uint16_t *shown = reach_settings_model_wallpaper(model);
    for (size_t index = 0; index < layout->wallpaper_picture_count; ++index)
    {
        const reach_settings_wallpaper_picture *picture = &model->wallpaper_pictures[index];
        const reach_rect_f32 bounds = layout->wallpaper_pictures[index];
        if (reach_path_equals(picture->path, shown))
        {
            render_wallpaper_ring(input, commands, bounds, radius);
        }
        reach_settings_push_rect(commands, bounds, radius, input->theme->fill.secondary);
        if (picture->thumbnail != 0)
        {
            push_wallpaper_picture(commands, bounds, radius, picture->thumbnail, 1);
        }
        const reach_rect_f32 remove = layout->wallpaper_remove_buttons[index];
        if (remove.width > 0.0f)
        {
            reach_ui_button_style style =
                reach_settings_button_style(input, input->theme->surface.well);
            style.radius = remove.width * 0.5f;
            style.has_pressed_colors = 1;
            style.pressed_background = input->theme->surface.raised;
            style.text = input->theme->text.primary;
            style.pressed_text = input->theme->text.primary;
            reach_ui_button_render(commands, remove, (const uint16_t *)u"", &style, 1, 2,
                                   reach_settings_model_item_button_press_motion(
                                       model, REACH_SETTINGS_HIT_WALLPAPER_REMOVE, index));
            reach_settings_push_icon(commands, remove, input->theme->text.primary,
                                     REACH_VECTOR_ICON_CLOSE, 0.28f);
        }
    }
}

static void render_wallpaper_page(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands)
{
    const reach_settings_layout *layout = input->layout;
    reach_render_command_buffer_set_scissor(commands, layout->wallpaper_viewport);
    if (layout->wallpaper_problem_card.width > 0.0f)
    {
        render_wallpaper_problem(input, commands);
    }
    render_wallpaper_shown(input, commands);
    if (layout->wallpaper_same_card.width > 0.0f)
    {
        render_wallpaper_same(input, commands);
    }
    render_wallpaper_pictures(input, commands);
    reach_render_command_buffer_clear_scissor(commands);
    if (layout->wallpaper_scrollbar_thumb.height > 0.0f)
    {
        (void)reach_scroll_view_push_scrollbar(
            &input->model->wallpaper_scroll, {0.0f, 0.0f, 0.0f, 0.0f},
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

static void build_startup_summary(const reach_settings_model *model, uint16_t *text,
                                  size_t capacity)
{
    size_t count = model->startup_apps.count;
    size_t enabled = reach_startup_app_enabled_count(&model->startup_apps);
    text[0] = 0;
    append_number(text, capacity, count);
    append_text(text, capacity,
                count == 1 ? (const uint16_t *)u" app is set to run at sign-in"
                           : (const uint16_t *)u" apps are set to run at sign-in");
    append_text(text, capacity, (const uint16_t *)u"  \u00B7  ");
    append_number(text, capacity, enabled);
    append_text(text, capacity, (const uint16_t *)u" enabled");
}

static const uint16_t *reach_startup_app_source_label(reach_startup_app_source source)
{
    switch (source)
    {
    case REACH_STARTUP_APP_SOURCE_USER_RUN:
    case REACH_STARTUP_APP_SOURCE_USER_FOLDER:
        return (const uint16_t *)u"This user";
    case REACH_STARTUP_APP_SOURCE_MACHINE_RUN:
    case REACH_STARTUP_APP_SOURCE_MACHINE_FOLDER:
        return (const uint16_t *)u"All users";
    default:
        return (const uint16_t *)u"";
    }
}

static void render_startup_apps_page(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_color accent = input->theme->accent.text;

    uint16_t summary[160] = {};
    build_startup_summary(model, summary, 160);
    reach_settings_push_text(commands, layout->startup_summary, summary,
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    if (model->startup_status != REACH_SETTINGS_STARTUP_STATUS_NONE)
    {
        reach_color status_color = model->startup_status == REACH_SETTINGS_STARTUP_STATUS_FAILED
                                       ? input->theme->status.error
                                       : input->theme->text.secondary;
        reach_settings_push_text(commands, layout->startup_summary,
                                 reach_settings_startup_status_message(model->startup_status),
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_TRAILING,
                                 status_color, 1);
    }

    if (layout->startup_row_count == 0)
    {
        reach_settings_push_text(
            commands, layout->startup_viewport,
            model->startup_loaded ? (const uint16_t *)u"Nothing runs at sign-in"
                                  : (const uint16_t *)u"Reading startup apps...",
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);
        return;
    }

    reach_ui_selection_item_style badge_style = reach_settings_pill_style(input);
    badge_style.accent = input->theme->text.secondary;
    reach_render_command_buffer_set_scissor(commands, layout->startup_viewport);
    for (size_t index = 0; index < layout->startup_row_count; ++index)
    {
        if (index >= model->startup_apps.count)
        {
            break;
        }
        const reach_startup_app_entry *entry = &model->startup_apps.entries[index];
        const reach_rect_f32 row = layout->startup_rows[index];

        reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);

        float icon_box_size = reach_settings_scale(input, 36.0f);
        reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 14.0f),
                                   row.y + (row.height - icon_box_size) * 0.5f, icon_box_size,
                                   icon_box_size};
        reach_settings_push_rect(commands, icon_box,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.well);
        if (model->startup_icons[index] != 0)
        {
            float inset = reach_settings_scale(input, 6.0f);
            reach_rect_f32 image = {icon_box.x + inset, icon_box.y + inset,
                                    icon_box.width - inset * 2.0f, icon_box.height - inset * 2.0f};
            reach_settings_push_app_icon(commands, image, model->startup_icons[index], 1.0f);
        }
        else
        {
            reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                                     REACH_VECTOR_ICON_EXECUTABLE, 0.26f);
        }

        const reach_rect_f32 toggle = layout->startup_toggles[index];
        float badge_width = reach_settings_scale(input, 86.0f);
        float badge_height = reach_settings_scale(input, 22.0f);
        reach_rect_f32 badge = {toggle.x - reach_settings_scale(input, 16.0f) - badge_width,
                                row.y + (row.height - badge_height) * 0.5f, badge_width,
                                badge_height};
        float badge_accent = reach_startup_app_source_is_machine(entry->source) ? 0.0f : 1.0f;
        reach_ui_selection_item_render(commands, badge,
                                       reach_startup_app_source_label(entry->source), &badge_style,
                                       badge_accent);

        float text_x = icon_box.x + icon_box.width + reach_settings_scale(input, 14.0f);
        float text_width = badge.x - reach_settings_scale(input, 14.0f) - text_x;
        if (text_width < 0.0f)
        {
            text_width = 0.0f;
        }
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 12.0f), text_width,
                                  reach_settings_scale(input, 18.0f)},
                                 entry->display_name,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);

        const uint16_t *detail = entry->executable[0] != 0 ? entry->executable : entry->command;
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 33.0f), text_width,
                                  reach_settings_scale(input, 15.0f)},
                                 detail, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);

        reach_ui_toggle_style toggle_style = {};
        toggle_style.track_off = input->theme->text.tertiary;
        toggle_style.track_on = input->theme->accent.fill;
        toggle_style.knob = input->theme->on_color;
        reach_ui_toggle_motion_render(
            commands, toggle, &toggle_style,
            reach_settings_control_group_id(REACH_SETTINGS_HIT_STARTUP_TOGGLE, index),
            &model->startup_toggles[index]);
    }
    reach_render_command_buffer_clear_scissor(commands);

    if (layout->startup_scrollbar_thumb.height > 0.0f)
    {
        reach_rect_f32 origin = {0.0f, 0.0f, 0.0f, 0.0f};
        (void)reach_scroll_view_push_scrollbar(
            &input->model->startup_scroll, origin,
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

static void render_installed_apps_page(const reach_settings_render_input *input,
                                       reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    uint16_t summary[160] = {};
    append_number(summary, 160, model->installed_apps.count);
    append_text(summary, 160,
                model->installed_apps.count == 1 ? (const uint16_t *)u" packaged application"
                                                 : (const uint16_t *)u" packaged applications");
    reach_settings_push_text(commands, layout->installed_apps_summary, summary,
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    if (model->installed_apps_status != REACH_SETTINGS_APPLICATIONS_STATUS_NONE)
    {
        reach_color color =
            model->installed_apps_status >= REACH_SETTINGS_APPLICATIONS_STATUS_FAILED
                ? input->theme->status.error
                : input->theme->text.secondary;
        reach_settings_push_text(
            commands, layout->installed_apps_summary,
            reach_settings_installed_apps_status_message(model->installed_apps_status),
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_SEMIBOLD,
            REACH_TEXT_ALIGNMENT_TRAILING, color, 1);
    }

    if (layout->installed_apps_loader_bar.width > 0.0f)
    {
        (void)reach_loader_build_render_commands(
            &model->installed_apps_loader, layout->installed_apps_loader_bar, {},
            input->theme->accent.text, input->retained_supported, UINT64_C(0x2800000000000300),
            commands);
    }

    if (layout->installed_app_row_count == 0)
    {
        reach_settings_push_text(
            commands, layout->installed_apps_viewport,
            model->installed_apps_loaded
                ? (const uint16_t *)u"No manageable packaged applications found"
                : (const uint16_t *)u"Reading applications...",
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);
        return;
    }

    reach_render_command_buffer_set_scissor(commands, layout->installed_apps_viewport);
    for (size_t index = 0; index < layout->installed_app_row_count; ++index)
    {
        const reach_installed_app *entry = &model->installed_apps.entries[index];
        reach_rect_f32 row = layout->installed_app_rows[index];
        reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.card);

        float icon_size = reach_settings_scale(input, 36.0f);
        reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 14.0f),
                                   row.y + (row.height - icon_size) * 0.5f, icon_size, icon_size};
        reach_settings_push_rect(commands, icon_box,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 input->theme->surface.well);
        if (model->installed_app_icons[index] != 0)
        {
            float inset = reach_settings_scale(input, 6.0f);
            reach_settings_push_app_icon(commands,
                                         {icon_box.x + inset, icon_box.y + inset,
                                          icon_box.width - inset * 2.0f,
                                          icon_box.height - inset * 2.0f},
                                         model->installed_app_icons[index], 1.0f);
        }
        else
        {
            reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                                     REACH_VECTOR_ICON_EXECUTABLE, 0.26f);
        }

        float text_x = icon_box.x + icon_box.width + reach_settings_scale(input, 14.0f);
        float text_right =
            layout->installed_app_uninstall_buttons[index].x - reach_settings_scale(input, 14.0f);
        float text_width = text_right > text_x ? text_right - text_x : 0.0f;
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 13.0f), text_width,
                                  reach_settings_scale(input, 19.0f)},
                                 entry->display_name,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);
        uint16_t detail[260] = {};
        append_text(detail, 260, entry->publisher);
        if (entry->publisher[0] != 0 && entry->version[0] != 0)
        {
            append_text(detail, 260, (const uint16_t *)u"  ·  ");
        }
        append_text(detail, 260, entry->version);
        if (detail[0] == 0)
        {
            append_text(detail, 260,
                        entry->kind == REACH_INSTALLED_APP_PACKAGED
                            ? (const uint16_t *)u"Windows application"
                            : (const uint16_t *)u"Desktop application");
        }
        reach_settings_push_text(commands,
                                 {text_x, row.y + reach_settings_scale(input, 38.0f), text_width,
                                  reach_settings_scale(input, 15.0f)},
                                 detail, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);

        const reach_motion *press = reach_settings_model_item_button_press_motion(
            model, REACH_SETTINGS_HIT_APPLICATION_UNINSTALL, index);
        reach_ui_button_style uninstall_style = reach_settings_muted_button_style(input);
        uninstall_style.has_pressed_colors = 1;
        uninstall_style.pressed_background = input->theme->danger;
        uninstall_style.pressed_text = input->theme->on_color;
        uninstall_style.radius = layout->installed_app_uninstall_buttons[index].height * 0.5f;
        reach_ui_button_render(commands, layout->installed_app_uninstall_buttons[index],
                               (const uint16_t *)u"Uninstall", &uninstall_style,
                               !model->installed_apps_busy && entry->can_uninstall, 2, press);
    }
    reach_render_command_buffer_clear_scissor(commands);

    if (layout->installed_apps_scrollbar_thumb.height > 0.0f)
    {
        (void)reach_scroll_view_push_scrollbar(
            &input->model->installed_apps_scroll, {0.0f, 0.0f, 0.0f, 0.0f},
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

void reach_settings_render_info_card(const reach_settings_render_input *input,
                                     reach_render_command_buffer *commands, reach_rect_f32 card,
                                     reach_rect_f32 icon, reach_rect_f32 title, reach_rect_f32 body,
                                     uint32_t icon_id, const uint16_t *title_text,
                                     const uint16_t *body_text)
{
    if (card.width <= 0.0f || card.height <= 0.0f)
    {
        return;
    }
    const reach_theme *theme = input->theme;
    reach_settings_push_bordered_background(
        commands, card, reach_settings_scale(input, REACH_RADIUS_SMALL),
        reach_settings_scale(input, 1.0f), theme->surface.card, theme->border);
    reach_settings_push_rect(commands, icon, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             theme->surface.well);
    reach_settings_push_icon(commands, icon, theme->text.secondary, (reach_vector_icon_id)icon_id,
                             0.22f);
    reach_settings_push_text(
        commands, title, title_text, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, theme->text.primary, 1);

    float body_size = reach_settings_scale(input, REACH_TEXT_SIZE_SMALL);
    size_t limit = (size_t)(body.width / (body_size * 0.55f));
    if (limit < 24)
    {
        limit = 24;
    }
    if (body_text == nullptr)
    {
        body_text = (const uint16_t *)u"";
    }
    uint16_t line_one[192] = {};
    uint16_t line_two[192] = {};
    size_t length = 0;
    while (body_text[length] != 0 && length < 383)
    {
        ++length;
    }
    size_t split = length > limit ? limit : 0;
    if (split > 0)
    {
        while (split > 0 && body_text[split] != u' ')
        {
            --split;
        }
        if (split == 0)
        {
            split = limit;
        }
    }
    size_t one = 0;
    size_t two = 0;
    if (split == 0)
    {
        for (size_t index = 0;
             body_text[index] != 0 && one + 1 < sizeof(line_one) / sizeof(line_one[0]); ++index)
        {
            line_one[one++] = body_text[index];
        }
        line_one[one] = 0;
    }
    else
    {
        for (size_t index = 0; index < split && one + 1 < sizeof(line_one) / sizeof(line_one[0]);
             ++index)
        {
            line_one[one++] = body_text[index];
        }
        while (one > 0 && (line_one[one - 1] == u' ' || line_one[one - 1] == u'\t'))
        {
            --one;
        }
        line_one[one] = 0;
        for (size_t index = split + 1;
             body_text[index] != 0 && two + 1 < sizeof(line_two) / sizeof(line_two[0]); ++index)
        {
            line_two[two++] = body_text[index];
        }
        line_two[two] = 0;
    }
    float line_height = body_size + reach_settings_scale(input, 3.0f);
    reach_settings_push_text(commands, {body.x, body.y, body.width, line_height}, line_one,
                             body_size, REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             theme->text.secondary, 1);
    if (line_two[0] != 0)
    {
        reach_settings_push_text(commands, {body.x, body.y + line_height, body.width, line_height},
                                 line_two, body_size, REACH_TEXT_WEIGHT_NORMAL,
                                 input->text_alignment_leading, theme->text.secondary, 1);
    }
}

static void build_reach_notes_summary(const reach_app_update_info *info, uint16_t *text,
                                      size_t capacity)
{
    text[0] = 0;
    const uint16_t *notes = info->release_notes;
    size_t index = 0;
    while (notes[index] != 0)
    {
        while (notes[index] == u' ' || notes[index] == u'\t' || notes[index] == u'\r')
        {
            ++index;
        }
        size_t start = index;
        size_t end = start;
        while (notes[end] != 0 && notes[end] != u'\n' && notes[end] != u'\r')
        {
            ++end;
        }
        size_t trimmed = end;
        while (trimmed > start && (notes[trimmed - 1] == u' ' || notes[trimmed - 1] == u'\t'))
        {
            --trimmed;
        }
        size_t content = start;
        while (content < trimmed &&
               (notes[content] == u'#' || notes[content] == u'-' || notes[content] == u'*' ||
                notes[content] == u' ' || notes[content] == u'\t'))
        {
            ++content;
        }
        if (content < trimmed)
        {
            size_t out = 0;
            for (size_t position = content; position < trimmed && out + 1 < capacity; ++position)
            {
                text[out++] = notes[position];
            }
            text[out] = 0;
            return;
        }
        if (notes[end] == 0)
        {
            break;
        }
        index = end + 1;
    }
}

static void build_reach_version_line(const reach_settings_model *model, uint16_t *text,
                                     size_t capacity)
{
    text[0] = 0;
    append_text(text, capacity, (const uint16_t *)u"Reach ");
    append_text(text, capacity,
                model->reach_current_version[0] != 0 ? model->reach_current_version
                                                     : (const uint16_t *)u"?");
    if (model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_AVAILABLE &&
        model->reach_update_info.version[0] != 0)
    {
        append_text(text, capacity, (const uint16_t *)u"  \u2192  ");
        append_text(text, capacity, model->reach_update_info.version);
    }
}

static void render_reach_section(const reach_settings_render_input *input,
                                 reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    reach_color accent = input->theme->accent.text;

    reach_settings_push_text(commands, layout->reach_section_title, (const uint16_t *)u"Reach",
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    const reach_rect_f32 row = layout->reach_update_row;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 12.0f),
                               row.y + (row.height - reach_settings_scale(input, 34.0f)) * 0.5f,
                               reach_settings_scale(input, 34.0f),
                               reach_settings_scale(input, 34.0f)};
    reach_settings_push_rect(commands, icon_box, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                             REACH_VECTOR_ICON_RESTART, 0.22f);

    float left = icon_box.x + icon_box.width + reach_settings_scale(input, 12.0f);
    float width = layout->reach_update_button.x - left - reach_settings_scale(input, 12.0f);
    uint16_t version_line[128] = {};
    build_reach_version_line(model, version_line, 128);
    reach_settings_push_text(commands,
                             {left, row.y + reach_settings_scale(input, 12.0f), width,
                              reach_settings_scale(input, 18.0f)},
                             version_line, reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    const uint16_t *status = reach_settings_model_reach_update_status(model);
    uint16_t status_line[128] = {};
    if (model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_DOWNLOADING &&
        model->reach_download_total > 0)
    {
        int32_t percent =
            (int32_t)((model->reach_download_received * 100) / model->reach_download_total);
        uint16_t number[8] = {};
        int32_t digits = 0;
        int32_t value = percent < 0 ? 0 : percent > 100 ? 100 : percent;
        do
        {
            number[digits++] = (uint16_t)(u'0' + value % 10);
            value /= 10;
        } while (value != 0 && digits < 7);
        append_text(status_line, 128, (const uint16_t *)u"Downloading update... ");
        for (int32_t index = digits - 1; index >= 0; --index)
        {
            uint16_t single[2] = {number[index], 0};
            append_text(status_line, 128, single);
        }
        append_text(status_line, 128, (const uint16_t *)u"%");
        status = status_line;
    }
    reach_settings_push_text(commands,
                             {left, row.y + reach_settings_scale(input, 34.0f), width,
                              reach_settings_scale(input, 14.0f)},
                             status, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    if (model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_AVAILABLE &&
        model->reach_update_info.release_notes[0] != 0)
    {
        uint16_t summary[128] = {};
        build_reach_notes_summary(&model->reach_update_info, summary, 128);
        if (summary[0] != 0)
        {
            reach_settings_push_text(commands,
                                     {left, row.y + reach_settings_scale(input, 54.0f), width,
                                      reach_settings_scale(input, 14.0f)},
                                     summary, reach_settings_scale(input, REACH_TEXT_SIZE_SMALL),
                                     REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                     input->theme->text.secondary, 1);
        }
    }

    int32_t busy = model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_CHECKING ||
                   model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_STAGING;
    int32_t enabled = !busy && model->reach_update_state != REACH_SETTINGS_REACH_UPDATE_UP_TO_DATE;
    reach_ui_button_style reach_style =
        model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_AVAILABLE
            ? reach_settings_accent_button_style(input)
            : reach_settings_button_style(input, input->theme->surface.card);
    reach_style.disabled_background = input->theme->surface.card;
    reach_ui_button_render(
        commands, layout->reach_update_button,
        reach_settings_model_reach_update_button_label(model), &reach_style, enabled, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_REACH_UPDATE));
}

static void render_diagnostics_row(const reach_settings_render_input *input,
                                   reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;

    const reach_rect_f32 row = layout->diagnostics_row;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 12.0f),
                               row.y + (row.height - reach_settings_scale(input, 34.0f)) * 0.5f,
                               reach_settings_scale(input, 34.0f),
                               reach_settings_scale(input, 34.0f)};
    reach_settings_push_rect(commands, icon_box, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                             REACH_VECTOR_ICON_QUESTION, 0.22f);

    float left = icon_box.x + icon_box.width + reach_settings_scale(input, 12.0f);
    float right_button_x = layout->diagnostics_clear_button.width > 0.0f
                               ? layout->diagnostics_clear_button.x
                               : layout->diagnostics_button.x;
    float width = right_button_x - left - reach_settings_scale(input, 12.0f);
    reach_settings_push_text(
        commands,
        {left, row.y + reach_settings_scale(input, 8.0f), width,
         reach_settings_scale(input, 18.0f)},
        (const uint16_t *)u"Diagnostics", reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
        REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading, input->theme->text.primary, 1);
    reach_settings_push_text(
        commands,
        {left, row.y + reach_settings_scale(input, 30.0f), width,
         reach_settings_scale(input, 14.0f)},
        model->diagnostics_summary, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
        REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading, input->theme->text.secondary, 1);

    reach_ui_button_style style = reach_settings_button_style(input, input->theme->surface.card);
    if (layout->diagnostics_clear_button.width > 0.0f)
    {
        reach_ui_button_render(
            commands, layout->diagnostics_clear_button, (const uint16_t *)u"Clear", &style, 1, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_DIAGNOSTICS_CLEAR));
    }
    reach_ui_button_render(
        commands, layout->diagnostics_button, (const uint16_t *)u"Open folder", &style, 1, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN));

    if (model->diagnostics_notice[0] != 0)
    {
        reach_settings_push_text(commands, layout->diagnostics_notice, model->diagnostics_notice,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }
}

static void render_retriever_card(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    if (layout->retriever_card.width <= 0.0f)
    {
        return;
    }
    const reach_rect_f32 row = layout->retriever_card;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 12.0f),
                               row.y + (row.height - reach_settings_scale(input, 34.0f)) * 0.5f,
                               reach_settings_scale(input, 34.0f),
                               reach_settings_scale(input, 34.0f)};
    reach_settings_push_rect(commands, icon_box, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    if (model->retriever_icon_id != 0)
    {
        float pad = reach_settings_scale(input, 5.0f);
        reach_render_command icon_cmd = {};
        icon_cmd.type = REACH_RENDER_COMMAND_ICON;
        icon_cmd.rect = {icon_box.x + pad, icon_box.y + pad, icon_box.width - pad * 2.0f,
                         icon_box.height - pad * 2.0f};
        icon_cmd.icon_id = model->retriever_icon_id;
        icon_cmd.color = {1.0f, 1.0f, 1.0f, 1.0f};
        (void)reach_render_command_buffer_push(commands, &icon_cmd);
    }
    else
    {
        reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                                 REACH_VECTOR_ICON_SEARCH, 0.22f);
    }

    float left = icon_box.x + icon_box.width + reach_settings_scale(input, 12.0f);
    float rescan_width = layout->retriever_rescan_button.width;
    float width =
        (rescan_width > 0.0f ? layout->retriever_rescan_button.x : layout->retriever_toggle.x) -
        left - reach_settings_scale(input, 12.0f);
    reach_settings_push_text(commands,
                             {left, row.y + reach_settings_scale(input, 12.0f), width,
                              reach_settings_scale(input, 18.0f)},
                             (const uint16_t *)u"File Search (Retriever)",
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    uint16_t status_line[128] = {};
    if (model->retriever_rescanning)
    {
        append_text(status_line, 128, (const uint16_t *)u"Rebuilding index...");
    }
    else if (model->retriever_notice[0] != 0)
    {
        append_text(status_line, 128, model->retriever_notice);
    }
    else if (model->retriever_installed && model->retriever_running)
    {
        append_text(status_line, 128, (const uint16_t *)u"Running");
        if (model->retriever_version[0] != 0)
        {
            append_text(status_line, 128, (const uint16_t *)u" (v");
            append_text(status_line, 128, model->retriever_version);
            append_text(status_line, 128, (const uint16_t *)u")");
        }
    }
    else if (!model->retriever_installed)
    {
        append_text(status_line, 128, (const uint16_t *)u"Not installed");
    }
    else
    {
        append_text(status_line, 128, (const uint16_t *)u"Stopped");
    }
    reach_settings_push_text(commands,
                             {left, row.y + reach_settings_scale(input, 34.0f), width,
                              reach_settings_scale(input, 14.0f)},
                             status_line, reach_settings_scale(input, REACH_TEXT_SIZE_SMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    if (rescan_width > 0.0f)
    {
        reach_ui_button_style style =
            reach_settings_button_style(input, input->theme->surface.card);
        reach_ui_button_render(
            commands, layout->retriever_rescan_button, (const uint16_t *)u"Rescan", &style, 1, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_RETRIEVER_RESCAN));
    }

    const reach_ui_toggle_style toggle_style = {input->theme->text.tertiary,
                                                input->theme->accent.fill, input->theme->on_color};
    reach_ui_toggle_render(commands, layout->retriever_toggle, &toggle_style,
                           model->retriever_running ? 1.0f : 0.0f);
}

static void render_install_card(const reach_settings_render_input *input,
                                reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    if (layout->install_card.width <= 0.0f)
    {
        return;
    }
    const reach_rect_f32 row = layout->install_card;
    reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.card);

    reach_rect_f32 icon_box = {row.x + reach_settings_scale(input, 12.0f),
                               row.y + (row.height - reach_settings_scale(input, 34.0f)) * 0.5f,
                               reach_settings_scale(input, 34.0f),
                               reach_settings_scale(input, 34.0f)};
    reach_settings_push_rect(commands, icon_box, reach_settings_scale(input, REACH_RADIUS_SMALL),
                             input->theme->surface.well);
    reach_settings_push_icon(commands, icon_box, input->theme->text.secondary,
                             REACH_VECTOR_ICON_SETTINGS, 0.22f);

    float left = icon_box.x + icon_box.width + reach_settings_scale(input, 12.0f);
    float right_button_x = layout->install_rollback_button.width > 0.0f
                               ? layout->install_rollback_button.x
                               : layout->install_uninstall_button.x;
    float width = right_button_x - left - reach_settings_scale(input, 12.0f);
    const int32_t has_status = model->install_manage_status[0] != 0;
    float title_y = has_status ? row.y + reach_settings_scale(input, 10.0f)
                               : row.y + (row.height - reach_settings_scale(input, 18.0f)) * 0.5f;
    reach_settings_push_text(commands, {left, title_y, width, reach_settings_scale(input, 18.0f)},
                             (const uint16_t *)u"Manage installation",
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);

    if (layout->install_rollback_button.width > 0.0f)
    {
        reach_ui_button_style rollback_style =
            reach_settings_button_style(input, input->theme->surface.card);
        reach_ui_button_render(
            commands, layout->install_rollback_button,
            model->install_rollback_busy ? (const uint16_t *)u"Rolling back\u2026"
                                         : (const uint16_t *)u"Roll back",
            &rollback_style, !model->install_rollback_busy, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_INSTALL_ROLLBACK));
    }
    if (layout->install_uninstall_button.width > 0.0f)
    {
        reach_ui_button_style uninstall_style = reach_settings_danger_button_style(input);
        reach_ui_button_render(
            commands, layout->install_uninstall_button, (const uint16_t *)u"Uninstall Reach",
            &uninstall_style, !model->install_rollback_busy, 2,
            reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_INSTALL_UNINSTALL));
    }

    if (model->install_manage_status[0] != 0)
    {
        reach_settings_push_text(commands, layout->install_status, model->install_manage_status,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }
}

static void render_update_page(const reach_settings_render_input *input,
                               reach_render_command_buffer *commands)
{
    const reach_settings_model *model = input->model;
    const reach_settings_layout *layout = input->layout;
    const int32_t busy = reach_settings_model_update_busy(model);
    const int32_t install_enabled = !busy && reach_settings_model_selected_update_count(model) > 0;
    const int32_t restart_enabled = !busy && reach_settings_model_restart_required_count(model) > 0;
    reach_color accent = input->theme->accent.text;

    const uint16_t *scan_button_text =
        model->update_scan_completed ? (const uint16_t *)u"Refresh" : (const uint16_t *)u"Search";
    if (model->update_page_state == REACH_SETTINGS_UPDATE_SCANNING)
        scan_button_text = model->update_scan_completed ? (const uint16_t *)u"Refreshing\u2026"
                                                        : (const uint16_t *)u"Searching\u2026";
    reach_ui_button_style refresh_style = reach_settings_accent_button_style(input);
    reach_ui_button_render(
        commands, layout->update_refresh_button, scan_button_text, &refresh_style, !busy, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_UPDATE_REFRESH));
    reach_ui_button_style install_style = reach_settings_accent_button_style(input);
    reach_ui_button_render(
        commands, layout->update_install_button, (const uint16_t *)u"Install selected",
        &install_style, install_enabled, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_UPDATE_INSTALL));
    reach_ui_button_style restart_style = reach_settings_danger_button_style(input);
    reach_ui_button_render(
        commands, layout->update_restart_button, (const uint16_t *)u"Restart now", &restart_style,
        restart_enabled, 2,
        reach_settings_model_button_press_motion(model, REACH_SETTINGS_HIT_UPDATE_RESTART));

    render_reach_section(input, commands);
    render_install_card(input, commands);
    render_diagnostics_row(input, commands);
    render_retriever_card(input, commands);

    reach_settings_push_text(
        commands, layout->windows_section_title, (const uint16_t *)u"Windows updates",
        reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL), REACH_TEXT_WEIGHT_SEMIBOLD,
        input->text_alignment_leading, input->theme->text.secondary, 1);

    reach_rect_f32 update_status_message = layout->update_viewport;

    if (model->update_page_state == REACH_SETTINGS_UPDATE_SCANNING)
    {
        reach_settings_push_text(
            commands, update_status_message, (const uint16_t *)u"Searching for updates\u2026",
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);

        float loader_width = reach_settings_scale(input, 220.0f);
        float loader_height = reach_settings_scale(input, 4.0f);
        if (loader_width > update_status_message.width)
            loader_width = update_status_message.width;

        reach_rect_f32 loader_container = {
            update_status_message.x + (update_status_message.width - loader_width) * 0.5f,
            update_status_message.y + update_status_message.height * 0.5f +
                reach_settings_scale(input, 18.0f),
            loader_width, loader_height};

        (void)reach_loader_build_render_commands(&model->update_loader, loader_container, {},
                                                 accent, input->retained_supported,
                                                 UINT64_C(0x2800000000000400), commands);
        return;
    }
    else if (model->update_page_state == REACH_SETTINGS_UPDATE_ERROR &&
             layout->update_row_count == 0)
        reach_settings_push_text(commands, layout->update_viewport,
                                 (const uint16_t *)u"Unable to refresh Windows updates",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->status.error, 1);
    else if (model->update_scan_completed && layout->update_row_count == 0)
        reach_settings_push_text(
            commands, update_status_message, (const uint16_t *)u"Windows is up to date",
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);
    else if (!model->update_scan_completed && layout->update_row_count == 0)
        reach_settings_push_text(
            commands, update_status_message, (const uint16_t *)u"Search for updates",
            reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.secondary, 1);

    static const uint16_t *section_titles[] = {(const uint16_t *)u"Select updates",
                                               (const uint16_t *)u"Restart required",
                                               (const uint16_t *)u"Failed"};
    reach_render_command_buffer_set_scissor(commands, layout->update_viewport);
    for (size_t index = 0; index < layout->update_section_count; ++index)
    {
        const reach_rect_f32 title = layout->update_section_titles[index];
        reach_settings_push_text(commands, title, section_titles[layout->update_section_ids[index]],
                                 reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }

    for (size_t index = 0; index < layout->update_row_count; ++index)
    {
        size_t update_index = layout->update_indices[index];
        if (update_index >= model->update_list.count)
            break;
        const reach_windows_update_item *update = &model->update_list.updates[update_index];
        const reach_rect_f32 row = layout->update_rows[index];
        const reach_rect_f32 checkbox = layout->update_checkboxes[index];
        reach_color row_color = input->theme->surface.card;
        reach_settings_push_rect(commands, row, reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 row_color);
        if (update->state == REACH_WINDOWS_UPDATE_INSTALLED_REBOOT_REQUIRED)
            reach_settings_push_icon(commands, checkbox, input->theme->status.success,
                                     REACH_VECTOR_ICON_CHECK, 0.06f);
        else if (update->state == REACH_WINDOWS_UPDATE_FAILED)
            reach_settings_push_icon(commands, checkbox, input->theme->status.error,
                                     REACH_VECTOR_ICON_CLOSE, 0.06f);
        else
            reach_settings_push_checkbox(input, commands, checkbox, row_color, update->selected);

        float left = checkbox.x + checkbox.width + reach_settings_scale(input, 10.0f);
        float width = row.x + row.width - left - reach_settings_scale(input, 10.0f);
        reach_settings_push_text(commands,
                                 {left, row.y + reach_settings_scale(input, 6.0f), width,
                                  reach_settings_scale(input, 18.0f)},
                                 update->identity.title,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);
        uint16_t metadata[260] = {};
        build_metadata_text(update, metadata, 260);
        reach_settings_push_text(commands,
                                 {left, row.y + reach_settings_scale(input, 30.0f), width,
                                  reach_settings_scale(input, 14.0f)},
                                 metadata, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
        uint16_t status[260] = {};
        build_status_text(update, status, 260);
        reach_settings_push_text(commands,
                                 {left, row.y + reach_settings_scale(input, 47.0f), width,
                                  reach_settings_scale(input, 14.0f)},
                                 status, reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    }
    reach_render_command_buffer_clear_scissor(commands);

    if (layout->update_scrollbar_thumb.height > 0.0f)
    {
        reach_rect_f32 origin = {0.0f, 0.0f, 0.0f, 0.0f};
        (void)reach_scroll_view_push_scrollbar(
            &input->model->update_scroll, origin,
            {input->theme->fill.primary, input->theme->text.secondary}, nullptr,
            layout->scroll_time, commands);
    }
}

static void render_widgets_page(const reach_settings_render_input *input,
                                reach_render_command_buffer *commands)
{
    const auto *theme = input->theme;
    const auto *layout = input->layout;
    const reach_ui_toggle_style style = {theme->text.tertiary, theme->accent.fill, theme->on_color};
    const bool reset_hover = input->model->hovered_button == REACH_SETTINGS_HIT_WIDGET_RESET;
    reach_settings_push_rect(commands, layout->widget_reset,
                             reach_settings_scale(input, REACH_RADIUS_SMALL),
                             reset_hover ? theme->accent.tint : theme->surface.well);
    reach_settings_push_text(commands, layout->widget_reset, (const uint16_t *)u"Reset positions",
                             reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                             REACH_TEXT_WEIGHT_SEMIBOLD, REACH_TEXT_ALIGNMENT_CENTER,
                             theme->text.primary, 1);
    reach_settings_push_text(
        commands, layout->widget_free_size_label, (const uint16_t *)u"Resize freely",
        reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM), REACH_TEXT_WEIGHT_SEMIBOLD,
        REACH_TEXT_ALIGNMENT_TRAILING, theme->text.primary, 1);
    reach_ui_toggle_motion_render(
        commands, layout->widget_free_size_toggle, &style,
        reach_settings_control_group_id(REACH_SETTINGS_HIT_WIDGET_FREE_SIZE_TOGGLE, 0),
        &input->model->widgets_free_size_toggle);
    for (size_t section = 0; section < REACH_SETTINGS_WIDGET_SECTION_COUNT; ++section)
    {
        reach_settings_push_text(
            commands, layout->widget_section_titles[section],
            reinterpret_cast<const uint16_t *>(reach_settings_widget_sections[section].title),
            reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL), REACH_TEXT_WEIGHT_SEMIBOLD,
            input->text_alignment_leading, theme->text.secondary, 1);
        reach_settings_push_rect(commands, layout->widget_section_cards[section],
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 theme->surface.card);
    }
    const float divider = reach_line_thickness(reach_settings_scale(input, 1.0f));
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const auto row = layout->widget_rows[index];
        const auto label = layout->widget_labels[index];
        bool first = false;
        for (const auto &card : layout->widget_section_cards)
            first = first || card.y == row.y;
        if (!first)
            reach_settings_push_rect(
                commands,
                {label.x, row.y, row.x + row.width - label.x - reach_settings_scale(input, 16.0f),
                 divider},
                0.0f, theme->divider);
        const auto glass_label = layout->widget_glass_labels[index];
        const auto checkbox = layout->widget_checkboxes[index];
        reach_settings_push_text(commands, label, reach_widget_definition_at(index)->label,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 theme->text.primary, 1);
        if (layout->widget_descriptions[index].height > 0.0f)
            reach_settings_push_text(
                commands, layout->widget_descriptions[index],
                reinterpret_cast<const uint16_t *>(reach_settings_widget_descriptions[index]),
                reach_settings_scale(input, REACH_TEXT_SIZE_SMALL), REACH_TEXT_WEIGHT_NORMAL,
                input->text_alignment_leading, theme->text.secondary, 1);
        reach_settings_push_checkbox(input, commands, checkbox, theme->surface.card, 0);
        if (reach_ui_feedback_begin(
                commands,
                reach_settings_control_group_id(REACH_SETTINGS_HIT_WIDGET_CHECKBOX, index),
                checkbox, &input->model->widget_checks[index], nullptr) == REACH_OK)
        {
            reach_settings_push_checkbox(input, commands, checkbox, theme->surface.card, 1);
            reach_render_command_buffer_end_group(commands);
        }
        reach_settings_push_text(commands, glass_label, (const uint16_t *)u"Glass",
                                 reach_settings_scale(input, REACH_TEXT_SIZE_SMALL),
                                 REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_TRAILING,
                                 theme->text.secondary, 1);
        reach_ui_toggle_motion_render(
            commands, layout->widget_glass_toggles[index], &style,
            reach_settings_control_group_id(REACH_SETTINGS_HIT_WIDGET_GLASS_TOGGLE, index),
            &input->model->widget_glass_toggles[index]);
    }
}

reach_result reach_settings_build_render_commands(const reach_settings_render_input *input,
                                                  reach_render_command_buffer *commands)
{
    if (input == nullptr || input->theme == nullptr || input->model == nullptr ||
        input->layout == nullptr || commands == nullptr)
        return REACH_INVALID_ARGUMENT;
    reach_render_command_buffer_clear(commands);
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float border_thickness = reach_border_thickness(scale);
    reach_render_command background = {};
    background.type = REACH_RENDER_COMMAND_RECT;
    background.rect = input->layout->bounds;
    background.radius = reach_settings_scale(input, REACH_RADIUS_LARGE);
    (void)reach_render_push_bordered_background(
        commands, &background, input->theme->settings_background, input->theme->border,
        border_thickness, nullptr, scale);

    reach_rect_f32 content_bounds = reach_border_content_rect(scale, input->layout->bounds);
    reach_rect_f32 nav = input->layout->nav;
    nav.x = content_bounds.x;
    nav.y = content_bounds.y;
    nav.width -= nav.x - input->layout->nav.x;
    nav.height = content_bounds.height;
    if (nav.width < 0.0f)
    {
        nav.width = 0.0f;
    }
    float nav_radius = reach_settings_scale(input, REACH_RADIUS_LARGE) - border_thickness;
    if (nav_radius < 0.0f)
    {
        nav_radius = 0.0f;
    }
    reach_settings_push_masked_rect(commands, nav, nav_radius,
                                    REACH_RENDER_CORNER_TOP_LEFT | REACH_RENDER_CORNER_BOTTOM_LEFT,
                                    input->theme->surface.raised);
    reach_settings_push_rect(
        commands, input->layout->close_button, input->layout->close_button.width * 0.5f,
        input->model->hovered_button == REACH_SETTINGS_HIT_CLOSE ? input->theme->danger
                                                                 : input->theme->text.secondary);
    reach_settings_push_rect(commands, input->layout->minimize_button,
                             input->layout->minimize_button.width * 0.5f,
                             input->model->hovered_button == REACH_SETTINGS_HIT_MINIMIZE
                                 ? input->theme->settings_window_minimize_hover_background
                                 : input->theme->text.secondary);
    reach_settings_push_icon(commands, input->layout->close_button, input->theme->text.inverse,
                             REACH_VECTOR_ICON_CLOSE, 0.24f);
    reach_settings_push_icon(commands, input->layout->minimize_button, input->theme->text.inverse,
                             REACH_VECTOR_ICON_MINIMIZE, 0.24f);

    size_t nav_count = 0;
    const reach_settings_nav_item *items = reach_settings_nav_items(&nav_count);
    render_nav_selection_indicator(input, commands, items, nav_count);
    for (size_t index = 0; index < input->layout->nav_item_count && index < nav_count; ++index)
    {
        const reach_settings_nav_item_layout *item_layout = &input->layout->nav_items[index];
        const reach_settings_nav_item *item = &items[index];
        const int32_t selected = item->page == input->model->selected_page;
        reach_settings_push_rect(commands, item_layout->icon_background,
                                 reach_settings_scale(input, REACH_RADIUS_SMALL),
                                 selected ? input->theme->accent.tint : input->theme->surface.well);
        reach_settings_push_icon(commands, item_layout->icon,
                                 selected ? input->theme->accent.text
                                          : input->theme->text.secondary,
                                 (reach_vector_icon_id)item->icon_id, 0.0f);
        reach_settings_push_text(commands, item_layout->label, item->label,
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_SEMIBOLD, input->text_alignment_leading,
                                 input->theme->text.primary, 1);
    }

    uint16_t footer_text[64] = {};
    append_text(footer_text, 64, (const uint16_t *)u"Reach v");
    append_text(footer_text, 64,
                input->model->reach_current_version[0] != 0 ? input->model->reach_current_version
                                                            : (const uint16_t *)u"?");
    reach_settings_push_text(commands, input->layout->nav_footer, footer_text,
                             reach_settings_scale(input, REACH_TEXT_SIZE_XSMALL),
                             REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                             input->theme->text.secondary, 1);

    reach_settings_push_text(commands, input->layout->content_title,
                             reach_settings_page_title(input->model->selected_page),
                             reach_settings_scale(input, REACH_TEXT_SIZE_XLARGE),
                             REACH_TEXT_WEIGHT_DEMIBOLD, input->text_alignment_leading,
                             input->theme->text.primary, 1);
    if (input->model->selected_page == REACH_SETTINGS_PAGE_UPDATE)
        render_update_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP)
        render_power_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_ACCOUNT)
        render_account_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_WIDGETS)
        render_widgets_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_THEME ||
             input->model->selected_page == REACH_SETTINGS_PAGE_DESKTOP)
        render_theme_or_desktop_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_DISPLAY)
        render_display_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_WALLPAPER)
        render_wallpaper_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_STARTUP_APPS)
        render_startup_apps_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_APPLICATIONS)
        render_installed_apps_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_WIFI)
        reach_settings_render_wifi_page(input, commands);
    else if (input->model->selected_page == REACH_SETTINGS_PAGE_BLUETOOTH)
        reach_settings_render_bluetooth_page(input, commands);
    else
        reach_settings_push_text(commands, input->layout->content_placeholder,
                                 reach_settings_page_placeholder(input->model->selected_page),
                                 reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM),
                                 REACH_TEXT_WEIGHT_NORMAL, input->text_alignment_leading,
                                 input->theme->text.secondary, 1);
    return REACH_OK;
}
