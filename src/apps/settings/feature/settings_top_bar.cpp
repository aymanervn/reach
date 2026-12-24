#include "settings_pages_internal.h"
#include "reach/core/motion_presets.h"

void reach_settings_model_set_top_bar_style(reach_settings_model *model,
                                            reach_config_top_bar_style style)
{
    if (model == nullptr || style < REACH_CONFIG_TOP_BAR_STYLE_SPLIT ||
        style > REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT)
    {
        return;
    }
    model->top_bar_style = style;
    reach_motion_set(&model->top_bar_style_selection, (float)style);
}

reach_config_top_bar_style reach_settings_model_top_bar_style(const reach_settings_model *model)
{
    return model != nullptr ? model->top_bar_style : REACH_CONFIG_TOP_BAR_STYLE_SPLIT;
}

int32_t reach_settings_model_select_top_bar_style(reach_settings_model *model,
                                                  reach_config_top_bar_style style)
{
    if (model == nullptr || style < REACH_CONFIG_TOP_BAR_STYLE_SPLIT ||
        style > REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT || model->top_bar_style == style)
    {
        return 0;
    }
    model->top_bar_style = style;
    reach_settings_animate(&model->top_bar_style_selection, (float)style,
                           REACH_MOTION_PRESET_FADE_IN);
    return 1;
}

void reach_settings_model_set_top_bar_transparent_text(
    reach_settings_model *model, reach_config_top_bar_transparent_text preference)
{
    if (model == nullptr || preference < REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO ||
        preference > REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK)
    {
        return;
    }
    model->top_bar_transparent_text = preference;
    reach_motion_set(&model->top_bar_transparent_text_selection, (float)preference);
}

reach_config_top_bar_transparent_text
reach_settings_model_top_bar_transparent_text(const reach_settings_model *model)
{
    return model != nullptr ? model->top_bar_transparent_text
                            : REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO;
}

int32_t reach_settings_model_select_top_bar_transparent_text(
    reach_settings_model *model, reach_config_top_bar_transparent_text preference)
{
    if (model == nullptr || preference < REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO ||
        preference > REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK ||
        model->top_bar_transparent_text == preference)
    {
        return 0;
    }
    model->top_bar_transparent_text = preference;
    reach_settings_animate(&model->top_bar_transparent_text_selection, (float)preference,
                           REACH_MOTION_PRESET_FADE_IN);
    return 1;
}

void reach_settings_model_set_top_bar_mode(reach_settings_model *model,
                                           reach_config_top_bar_mode mode)
{
    if (model == nullptr || mode < REACH_CONFIG_TOP_BAR_MODE_DYNAMIC ||
        mode > REACH_CONFIG_TOP_BAR_MODE_STATIC)
    {
        return;
    }
    model->top_bar_mode = mode;
    reach_motion_set(&model->top_bar_mode_toggle,
                     mode == REACH_CONFIG_TOP_BAR_MODE_DYNAMIC ? 1.0f : 0.0f);
}

reach_config_top_bar_mode reach_settings_model_top_bar_mode(const reach_settings_model *model)
{
    return model != nullptr ? model->top_bar_mode : REACH_CONFIG_TOP_BAR_MODE_DYNAMIC;
}

int32_t reach_settings_model_toggle_top_bar_mode(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->top_bar_mode = model->top_bar_mode == REACH_CONFIG_TOP_BAR_MODE_STATIC
                              ? REACH_CONFIG_TOP_BAR_MODE_DYNAMIC
                              : REACH_CONFIG_TOP_BAR_MODE_STATIC;
    reach_settings_animate(&model->top_bar_mode_toggle,
                           model->top_bar_mode == REACH_CONFIG_TOP_BAR_MODE_DYNAMIC ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

float reach_settings_slider_ratio_at(const reach_settings_slider_card_layout *slider, float x)
{
    if (slider == nullptr || slider->track.width <= 0.0f)
    {
        return 1.0f;
    }
    float ratio = (x - slider->track.x) / slider->track.width;
    return ratio < 0.0f ? 0.0f : (ratio > 1.0f ? 1.0f : ratio);
}

void reach_settings_model_set_top_bar_overlay(reach_settings_model *model, int32_t overlay)
{
    if (model == nullptr || overlay < 0 || overlay > 1)
    {
        return;
    }
    model->top_bar_overlay = overlay;
    reach_motion_set(&model->top_bar_push_toggle, overlay == 0 ? 1.0f : 0.0f);
}

int32_t reach_settings_model_top_bar_overlay(const reach_settings_model *model)
{
    return model != nullptr ? model->top_bar_overlay : 0;
}

int32_t reach_settings_model_toggle_top_bar_overlay(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->top_bar_overlay = model->top_bar_overlay == 0 ? 1 : 0;
    reach_settings_animate(&model->top_bar_push_toggle, model->top_bar_overlay == 0 ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

void reach_settings_model_set_notifications_enabled(reach_settings_model *model, int32_t enabled)
{
    if (model == nullptr || enabled < 0 || enabled > 1)
    {
        return;
    }
    model->notifications_enabled = enabled;
    reach_motion_set(&model->notifications_toggle, enabled ? 1.0f : 0.0f);
}

int32_t reach_settings_model_notifications_enabled(const reach_settings_model *model)
{
    return model == nullptr || model->notifications_enabled;
}

int32_t reach_settings_model_toggle_notifications_enabled(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->notifications_enabled = model->notifications_enabled ? 0 : 1;
    reach_settings_animate(&model->notifications_toggle, model->notifications_enabled ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

void reach_settings_model_set_notification_sound(reach_settings_model *model,
                                                 reach_config_notification_sound sound,
                                                 const uint16_t *path)
{
    if (model == nullptr || sound < REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS ||
        sound > REACH_CONFIG_NOTIFICATION_SOUND_NONE)
    {
        return;
    }
    model->notification_sound = sound;
    reach_copy_utf16(model->notification_sound_path, 260, path);
    reach_motion_set(&model->notification_sound_selection, (float)sound);
}

reach_config_notification_sound
reach_settings_model_notification_sound(const reach_settings_model *model)
{
    return model != nullptr ? model->notification_sound : REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS;
}

const uint16_t *reach_settings_model_notification_sound_path(const reach_settings_model *model)
{
    return model != nullptr ? model->notification_sound_path : (const uint16_t *)u"";
}

int32_t reach_settings_model_select_notification_sound(reach_settings_model *model,
                                                       reach_config_notification_sound sound)
{
    if (model == nullptr || sound < REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS ||
        sound > REACH_CONFIG_NOTIFICATION_SOUND_NONE || model->notification_sound == sound ||
        (sound == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM && model->notification_sound_path[0] == 0))
    {
        return 0;
    }
    model->notification_sound = sound;
    reach_settings_animate(&model->notification_sound_selection, (float)sound,
                           REACH_MOTION_PRESET_FADE_IN);
    return 1;
}

void reach_settings_model_pick_notification_sound(reach_settings_model *model, const uint16_t *path)
{
    if (model == nullptr || path == nullptr || path[0] == 0)
    {
        return;
    }
    reach_copy_utf16(model->notification_sound_path, 260, path);
    (void)reach_settings_model_select_notification_sound(model,
                                                         REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM);
}

void reach_settings_model_set_top_bar_now_playing_target(reach_settings_model *model,
                                                         const uint16_t *target)
{
    if (model == nullptr)
    {
        return;
    }
    const uint16_t *value =
        target != nullptr && target[0] != 0 ? target : reinterpret_cast<const uint16_t *>(u"last");
    reach_text_edit_set_text(&model->top_bar_now_playing_target_edit, value);
}

const uint16_t *reach_settings_model_top_bar_now_playing_target(const reach_settings_model *model)
{
    if (model == nullptr || model->top_bar_now_playing_target_edit.text[0] == 0)
    {
        return reinterpret_cast<const uint16_t *>(u"last");
    }
    return model->top_bar_now_playing_target_edit.text;
}

void reach_settings_model_top_bar_now_playing_focus(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return;
    }
    model->top_bar_now_playing_target_focused = 1;
    reach_text_edit_select_all(&model->top_bar_now_playing_target_edit);
    reach_blink_reset_at(&model->top_bar_now_playing_target_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
}

static int32_t reach_settings_paste_into_edit(reach_text_edit *edit, const uint16_t *text)
{
    if (edit == nullptr || text == nullptr)
    {
        return 0;
    }
    int32_t changed = 0;
    for (size_t index = 0; text[index] != 0; ++index)
    {
        uint16_t ch = text[index];
        if (ch < 0x20 || ch == 0x7F)
        {
            continue;
        }
        if (reach_text_edit_insert_char(edit, ch) == REACH_TEXT_EDIT_EVENT_TEXT_CHANGED)
        {
            changed = 1;
        }
    }
    return changed;
}

static void reach_settings_normalize_now_playing_edit(reach_text_edit *edit)
{
    if (edit == nullptr)
    {
        return;
    }
    const uint16_t *src = edit->text;
    size_t start = 0;
    while (src[start] == u' ' || src[start] == u'\t' || src[start] == u'\r' || src[start] == u'\n')
    {
        ++start;
    }
    size_t end = edit->length;
    while (end > start && (src[end - 1] == u' ' || src[end - 1] == u'\t' || src[end - 1] == u'\r' ||
                           src[end - 1] == u'\n'))
    {
        --end;
    }
    if (end - start >= 2 && src[start] == u'"' && src[end - 1] == u'"')
    {
        ++start;
        --end;
    }
    if (end <= start)
    {
        reach_text_edit_set_text(edit, reinterpret_cast<const uint16_t *>(u"last"));
        return;
    }
    if (start > 0 || end < edit->length)
    {
        uint16_t normalized[260] = {};
        size_t len = end - start;
        if (len >= 260)
        {
            len = 259;
        }
        for (size_t index = 0; index < len; ++index)
        {
            normalized[index] = src[start + index];
        }
        normalized[len] = 0;
        reach_text_edit_set_text(edit, normalized);
    }
}

void reach_settings_model_top_bar_now_playing_blur(reach_settings_model *model)
{
    if (model == nullptr || !model->top_bar_now_playing_target_focused)
    {
        return;
    }
    model->top_bar_now_playing_target_focused = 0;
    reach_blink_stop(&model->top_bar_now_playing_target_caret);
    reach_settings_normalize_now_playing_edit(&model->top_bar_now_playing_target_edit);
}

int32_t reach_settings_model_top_bar_now_playing_insert_char(reach_settings_model *model,
                                                             uint16_t ch)
{
    if (model == nullptr || !model->top_bar_now_playing_target_focused)
    {
        return 0;
    }
    if (reach_text_edit_insert_char(&model->top_bar_now_playing_target_edit, ch) !=
        REACH_TEXT_EDIT_EVENT_TEXT_CHANGED)
    {
        return 0;
    }
    reach_blink_reset_at(&model->top_bar_now_playing_target_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

int32_t reach_settings_model_top_bar_now_playing_paste(reach_settings_model *model,
                                                       const uint16_t *text)
{
    if (model == nullptr || !model->top_bar_now_playing_target_focused)
    {
        return 0;
    }
    if (!reach_settings_paste_into_edit(&model->top_bar_now_playing_target_edit, text))
    {
        return 0;
    }
    reach_blink_reset_at(&model->top_bar_now_playing_target_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

int32_t reach_settings_model_top_bar_now_playing_handle_edit_key(
    reach_settings_model *model, reach_text_edit_key key, reach_text_edit_modifiers modifiers)
{
    if (model == nullptr || !model->top_bar_now_playing_target_focused)
    {
        return 0;
    }
    if (reach_text_edit_handle_key(&model->top_bar_now_playing_target_edit, key, modifiers) ==
        REACH_TEXT_EDIT_EVENT_NONE)
    {
        return 0;
    }
    reach_blink_reset_at(&model->top_bar_now_playing_target_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

void reach_settings_model_top_bar_now_playing_picker_open(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return;
    }
    reach_settings_model_top_bar_now_playing_blur(model);
    model->top_bar_now_playing_picker_open = 1;
    reach_text_edit_set_text(&model->top_bar_now_playing_picker_search_edit,
                             reinterpret_cast<const uint16_t *>(u""));
    (void)reach_scroll_view_set_position(&model->top_bar_now_playing_picker_scroll, 0.0f);
    (void)reach_scroll_view_sync(&model->top_bar_now_playing_picker_scroll, REACH_SCROLL_VIEW_SET,
                                 reach_motion_now_seconds());
    reach_settings_model_top_bar_now_playing_picker_focus_search(model);
}

void reach_settings_model_top_bar_now_playing_picker_close(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return;
    }
    model->top_bar_now_playing_picker_open = 0;
    reach_settings_model_top_bar_now_playing_picker_blur_search(model);
}

void reach_settings_model_top_bar_now_playing_picker_focus_search(reach_settings_model *model)
{
    if (model == nullptr || !model->top_bar_now_playing_picker_open)
    {
        return;
    }
    model->top_bar_now_playing_picker_search_focused = 1;
    reach_blink_reset_at(&model->top_bar_now_playing_picker_search_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
}

void reach_settings_model_top_bar_now_playing_picker_blur_search(reach_settings_model *model)
{
    if (model == nullptr || !model->top_bar_now_playing_picker_search_focused)
    {
        return;
    }
    model->top_bar_now_playing_picker_search_focused = 0;
    reach_blink_stop(&model->top_bar_now_playing_picker_search_caret);
}

int32_t reach_settings_model_top_bar_now_playing_picker_insert_char(reach_settings_model *model,
                                                                    uint16_t ch)
{
    if (model == nullptr || !model->top_bar_now_playing_picker_open ||
        !model->top_bar_now_playing_picker_search_focused)
    {
        return 0;
    }
    if (reach_text_edit_insert_char(&model->top_bar_now_playing_picker_search_edit, ch) !=
        REACH_TEXT_EDIT_EVENT_TEXT_CHANGED)
    {
        return 0;
    }
    (void)reach_scroll_view_set_position(&model->top_bar_now_playing_picker_scroll, 0.0f);
    (void)reach_scroll_view_sync(&model->top_bar_now_playing_picker_scroll, REACH_SCROLL_VIEW_SET,
                                 reach_motion_now_seconds());
    reach_blink_reset_at(&model->top_bar_now_playing_picker_search_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

int32_t reach_settings_model_top_bar_now_playing_picker_paste(reach_settings_model *model,
                                                              const uint16_t *text)
{
    if (model == nullptr || !model->top_bar_now_playing_picker_open ||
        !model->top_bar_now_playing_picker_search_focused)
    {
        return 0;
    }
    if (!reach_settings_paste_into_edit(&model->top_bar_now_playing_picker_search_edit, text))
    {
        return 0;
    }
    (void)reach_scroll_view_set_position(&model->top_bar_now_playing_picker_scroll, 0.0f);
    (void)reach_scroll_view_sync(&model->top_bar_now_playing_picker_scroll, REACH_SCROLL_VIEW_SET,
                                 reach_motion_now_seconds());
    reach_blink_reset_at(&model->top_bar_now_playing_picker_search_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

int32_t reach_settings_model_top_bar_now_playing_picker_handle_edit_key(
    reach_settings_model *model, reach_text_edit_key key, reach_text_edit_modifiers modifiers)
{
    if (model == nullptr || !model->top_bar_now_playing_picker_open ||
        !model->top_bar_now_playing_picker_search_focused)
    {
        return 0;
    }
    reach_text_edit_event event =
        reach_text_edit_handle_key(&model->top_bar_now_playing_picker_search_edit, key, modifiers);
    if (event == REACH_TEXT_EDIT_EVENT_NONE)
    {
        return 0;
    }
    if (event == REACH_TEXT_EDIT_EVENT_TEXT_CHANGED)
    {
        (void)reach_scroll_view_set_position(&model->top_bar_now_playing_picker_scroll, 0.0f);
        (void)reach_scroll_view_sync(&model->top_bar_now_playing_picker_scroll,
                                     REACH_SCROLL_VIEW_SET, reach_motion_now_seconds());
    }
    reach_blink_reset_at(&model->top_bar_now_playing_picker_search_caret, 0.5, 0.5,
                         reach_motion_now_seconds());
    return 1;
}

void reach_settings_model_scroll_now_playing_picker(reach_settings_model *model, float delta)
{
    if (model != nullptr)
    {
        (void)reach_scroll_view_scroll_by(&model->top_bar_now_playing_picker_scroll, delta,
                                          reach_motion_now_seconds());
    }
}
