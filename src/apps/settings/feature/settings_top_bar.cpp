#include "settings_pages_internal.h"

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

void reach_settings_model_set_top_bar_icon_only(reach_settings_model *model, int32_t icon_only)
{
    if (model == nullptr)
    {
        return;
    }
    model->top_bar_icon_only = icon_only ? 1 : 0;
    reach_motion_set(&model->top_bar_icon_only_toggle, model->top_bar_icon_only ? 1.0f : 0.0f);
}

int32_t reach_settings_model_top_bar_icon_only(const reach_settings_model *model)
{
    return model != nullptr && model->top_bar_icon_only;
}

int32_t reach_settings_model_toggle_top_bar_icon_only(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->top_bar_icon_only = model->top_bar_icon_only ? 0 : 1;
    reach_settings_animate(&model->top_bar_icon_only_toggle, model->top_bar_icon_only ? 1.0f : 0.0f,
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

void reach_settings_model_top_bar_now_playing_blur(reach_settings_model *model)
{
    if (model == nullptr || !model->top_bar_now_playing_target_focused)
    {
        return;
    }
    model->top_bar_now_playing_target_focused = 0;
    reach_blink_stop(&model->top_bar_now_playing_target_caret);
    if (model->top_bar_now_playing_target_edit.length == 0)
    {
        reach_text_edit_set_text(&model->top_bar_now_playing_target_edit,
                                 reinterpret_cast<const uint16_t *>(u"last"));
    }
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
