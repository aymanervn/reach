#include "reach/core/render_commands.h"

#include <math.h>
#include "reach/apps/settings/settings.h"
#include "reach/features/common/ui_controls.h"
#include "reach/protocol/version.h"

#include <string.h>

#include <algorithm>

#include "settings_pages_internal.h"
#include "reach/core/motion_presets.h"

static int32_t reach_settings_nav_index_for_page(reach_settings_page page, float *out_index)
{
    size_t nav_count = 0;
    const reach_settings_nav_item *items = reach_settings_nav_items(&nav_count);
    for (size_t index = 0; index < nav_count; ++index)
    {
        if (items[index].page == page)
        {
            if (out_index != nullptr)
            {
                *out_index = (float)index;
            }
            return 1;
        }
    }
    return 0;
}

void reach_settings_model_init(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return;
    }
    memset(model, 0, sizeof(*model));
    model->selected_page = REACH_SETTINGS_PAGE_WIFI;
    reach_motion_set(&model->nav_selection, 0.0f);
    model->update_page_state = REACH_SETTINGS_UPDATE_NOT_SCANNED;
    model->reach_update_state = REACH_SETTINGS_REACH_UPDATE_IDLE;
    {
        const char *version_text = REACH_VERSION_STRING;
        uint16_t version_wide[REACH_APP_UPDATE_VERSION_CAPACITY] = {};
        for (size_t index = 0;
             version_text[index] != 0 && index + 1 < REACH_APP_UPDATE_VERSION_CAPACITY; ++index)
            version_wide[index] = (uint16_t)version_text[index];
        reach_settings_model_set_current_version(model, version_wide);
    }
    reach_settings_scroll_init(&model->update_scroll);
    reach_settings_scroll_init(&model->startup_scroll);
    reach_settings_scroll_init(&model->installed_apps_scroll);
    reach_loader_model_init(&model->installed_apps_loader, 0.7f);
    reach_settings_scroll_init(&model->theme_scroll);
    reach_settings_scroll_init(&model->desktop_scroll);
    reach_settings_scroll_init(&model->top_bar_now_playing_picker_scroll);
    reach_settings_scroll_init(&model->wifi_scroll);
    reach_settings_scroll_init(&model->bluetooth_scroll);
    reach_settings_scroll_init(&model->wallpaper_scroll);
    reach_loader_model_init(&model->update_loader, 0.7f);
    reach_loader_model_init(&model->wifi_loader, 0.7f);
    reach_loader_model_init(&model->bluetooth_loader, 0.7f);
    for (reach_motion &motion : model->wifi_row_motions)
        reach_motion_set(&motion, 0.0f);
    for (reach_motion &motion : model->bluetooth_row_motions)
        reach_motion_set(&motion, 0.0f);
    reach_wifi_session_init(&model->wifi);
    reach_bluetooth_session_init(&model->bluetooth);
    model->wifi_focused_field = REACH_SETTINGS_WIFI_FIELD_NONE;
    model->wifi_add_security = REACH_WIFI_SECURITY_WPA2_PERSONAL;
    reach_text_edit_init(&model->wifi_add_key_edit, REACH_WIFI_KEY_MAXIMUM_LENGTH);
    reach_text_edit_init(&model->wifi_add_name_edit, REACH_WIFI_SSID_CAPACITY - 1);
    for (auto &selection : model->power_selection)
        reach_motion_set(&selection, 0);
    model->power_focused_timer = -1;
    model->account_focused_field = -1;
    model->hovered_button = REACH_SETTINGS_HIT_NONE;
    reach_motion_set(&model->theme_reach_selection, 0);
    reach_settings_model_set_accent_preset(model, REACH_ACCENT_PRESET_DEFAULT);
    const reach_config_glass_settings glass = {1, REACH_GLASS_INTENSITY_DEFAULT};
    reach_settings_model_set_glass(model, &glass);
    const reach_config_night_light_schedule schedule = {0, REACH_CONFIG_NIGHT_LIGHT_FROM_DEFAULT,
                                                        REACH_CONFIG_NIGHT_LIGHT_TO_DEFAULT};
    reach_settings_model_set_night_light_schedule(model, &schedule, 0);
    reach_settings_model_set_top_bar_style(model, REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT);
    reach_settings_model_set_top_bar_transparent_text(model,
                                                      REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO);
    reach_settings_model_set_top_bar_mode(model, REACH_CONFIG_TOP_BAR_MODE_STATIC);
    reach_settings_model_set_top_bar_overlay(model, 0);
    reach_text_edit_init(&model->top_bar_now_playing_target_edit, 259);
    reach_settings_model_set_top_bar_now_playing_target(
        model, reinterpret_cast<const uint16_t *>(u"last"));
    model->top_bar_now_playing_target_focused = 0;
    model->top_bar_now_playing_picker_open = 0;
    reach_text_edit_init(&model->top_bar_now_playing_picker_search_edit, 127);
    model->top_bar_now_playing_picker_search_focused = 0;
    model->dock_size = REACH_CONFIG_DOCK_SIZE_DEFAULT;
    reach_settings_model_set_dock_auto_hide(model, 1);
    model->wallpaper_same = 1;
    reach_motion_set(&model->wallpaper_same_toggle, 1.0f);
    model->wallpaper_look = {REACH_WALLPAPER_FIT_FILL, REACH_WALLPAPER_COLOR_DEFAULT};
    for (reach_wallpaper_look &look : model->monitor_wallpaper_looks)
    {
        look = {REACH_WALLPAPER_FIT_FILL, REACH_WALLPAPER_COLOR_DEFAULT};
    }
    reach_settings_model_set_dock_recycle_bin(model, 1);
    reach_settings_model_set_notification_sound(model, REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS,
                                                nullptr);
    reach_settings_model_set_desktop_widgets(model, REACH_DESKTOP_WIDGET_DEFAULT_MASK, 0);
    reach_settings_model_set_glass_widgets(model, REACH_DESKTOP_WIDGET_MASK, 0);
    reach_settings_model_set_desktop_icons(model, 1);
    reach_settings_model_set_desktop_icons_side(model, REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT);
    reach_settings_model_set_dock_position(model, REACH_CONFIG_DOCK_POSITION_BOTTOM);
    reach_motion_set(&model->button_press_feedback, 0.0f);
    reach_pressable_init(&model->button_pressable);
    for (size_t field = 0; field < REACH_SETTINGS_ACCOUNT_FIELD_COUNT; ++field)
    {
        reach_text_edit_init(&model->account_password_edits[field],
                             REACH_SETTINGS_ACCOUNT_PASSWORD_CAPACITY);
    }
    for (size_t timer = 0; timer < REACH_SETTINGS_POWER_TIMER_COUNT; ++timer)
    {
        for (size_t field = 0; field < REACH_SETTINGS_POWER_FIELD_COUNT; ++field)
        {
            reach_text_edit_init(&model->power_custom_edits[timer][field],
                                 REACH_SETTINGS_POWER_CUSTOM_DIGITS);
        }
    }
    reach_settings_model_set_power_minutes(model, REACH_SETTINGS_POWER_TIMER_SCREEN_OFF, 10);
    reach_settings_model_set_power_minutes(model, REACH_SETTINGS_POWER_TIMER_SLEEP, 30);
    reach_settings_model_set_power_minutes(model, REACH_SETTINGS_POWER_TIMER_LOCK, 15);
    reach_settings_model_set_power_minutes(model, REACH_SETTINGS_POWER_TIMER_SHUTDOWN, 0);
    reach_settings_model_set_power_minutes(model, REACH_SETTINGS_POWER_TIMER_RESTART, 0);
    reach_settings_model_set_power_wait_apps(model, REACH_SETTINGS_POWER_TIMER_SLEEP, 1);
    reach_settings_model_set_power_wait_apps(model, REACH_SETTINGS_POWER_TIMER_RESTART, 1);
    reach_settings_model_power_mark_applied(model);
}

static void reach_settings_set_widget_mask(uint32_t *current,
                                           reach_motion (&toggles)[REACH_MAX_DESKTOP_WIDGETS],
                                           uint32_t mask, int32_t animate,
                                           reach_motion_preset preset)
{
    mask &= REACH_DESKTOP_WIDGET_MASK;
    const uint32_t changed = *current ^ mask;
    *current = mask;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const uint32_t bit = 1u << index;
        const float target = (mask & bit) != 0 ? 1.0f : 0.0f;
        if (!animate)
        {
            reach_motion_set(&toggles[index], target);
        }
        else if (changed & bit)
        {
            reach_settings_animate(&toggles[index], target, preset);
        }
    }
}

void reach_settings_model_set_desktop_widgets(reach_settings_model *model, uint32_t mask,
                                              int32_t animate)
{
    if (model != nullptr)
    {
        reach_settings_set_widget_mask(&model->desktop_widgets, model->widget_checks, mask, animate,
                                       REACH_MOTION_PRESET_FADE_IN);
    }
}

void reach_settings_model_set_glass_widgets(reach_settings_model *model, uint32_t mask,
                                            int32_t animate)
{
    if (model != nullptr)
    {
        reach_settings_set_widget_mask(&model->glass_widgets, model->widget_glass_toggles, mask,
                                       animate, REACH_MOTION_PRESET_BOUNCY);
    }
}

void reach_settings_model_set_widgets_free_size(reach_settings_model *model, int32_t free_size,
                                                int32_t animate)
{
    if (model == nullptr)
    {
        return;
    }
    const int32_t next = free_size != 0;
    const float target = next ? 1.0f : 0.0f;
    if (!animate)
    {
        reach_motion_set(&model->widgets_free_size_toggle, target);
    }
    else if (model->widgets_free_size != next)
    {
        reach_settings_animate(&model->widgets_free_size_toggle, target,
                               REACH_MOTION_PRESET_BOUNCY);
    }
    model->widgets_free_size = next;
}

template <typename Model>
static auto reach_settings_active_caret(Model *model) -> decltype(&model->power_caret)
{
    if (model == nullptr)
        return nullptr;
    if (model->selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP &&
        model->power_focused_timer >= 0 &&
        model->power_focused_timer < REACH_SETTINGS_POWER_TIMER_COUNT)
        return &model->power_caret;
    if (model->selected_page == REACH_SETTINGS_PAGE_ACCOUNT && model->account_focused_field >= 0 &&
        model->account_focused_field < REACH_SETTINGS_ACCOUNT_FIELD_COUNT)
        return &model->account_caret;
    if (model->selected_page == REACH_SETTINGS_PAGE_WIFI &&
        model->wifi_focused_field != REACH_SETTINGS_WIFI_FIELD_NONE)
        return &model->wifi_caret;
    if (model->selected_page == REACH_SETTINGS_PAGE_DESKTOP)
    {
        if (model->top_bar_now_playing_picker_open)
        {
            if (model->top_bar_now_playing_picker_search_focused)
                return &model->top_bar_now_playing_picker_search_caret;
            return nullptr;
        }
        if (model->top_bar_now_playing_target_focused)
            return &model->top_bar_now_playing_target_caret;
    }
    return nullptr;
}

double reach_settings_model_caret_deadline(const reach_settings_model *model)
{
    const reach_blink *caret = reach_settings_active_caret(model);
    return caret != nullptr ? caret->deadline_seconds : 0.0;
}

int32_t reach_settings_model_update_caret(reach_settings_model *model, double now_seconds)
{
    if (model == nullptr)
        return 0;
    reach_blink *caret = reach_settings_active_caret(model);
    reach_blink *clocks[] = {&model->power_caret, &model->account_caret, &model->wifi_caret,
                             &model->top_bar_now_playing_target_caret,
                             &model->top_bar_now_playing_picker_search_caret};
    for (reach_blink *clock : clocks)
        if (clock != caret)
            reach_blink_stop(clock);
    if (caret == nullptr)
        return 0;
    if (caret->deadline_seconds <= 0.0)
    {
        reach_blink_reset_at(caret, caret->visible_seconds, caret->hidden_seconds, now_seconds);
        return caret->visible;
    }
    return reach_blink_update_at(caret, now_seconds);
}

void reach_settings_model_select_page(reach_settings_model *model, reach_settings_page page)
{
    if (model == nullptr)
    {
        return;
    }
    float target_index = 0.0f;
    if (!reach_settings_nav_index_for_page(page, &target_index) || model->selected_page == page)
    {
        return;
    }
    reach_blink_stop(&model->power_caret);
    reach_blink_stop(&model->account_caret);
    reach_blink_stop(&model->wifi_caret);
    reach_settings_model_top_bar_now_playing_picker_close(model);
    reach_settings_model_reset_night_light_times(model);
    model->selected_page = page;
    reach_settings_model_update_caret(model, reach_motion_now_seconds());
    float nav_distance = fabsf(target_index - model->nav_selection.to);
    reach_settings_animate(&model->nav_selection, target_index,
                           nav_distance <= 1.5f ? REACH_MOTION_PRESET_BOUNCY
                                                : REACH_MOTION_PRESET_SMOOTH);
}

const reach_motion *reach_settings_model_button_press_motion(const reach_settings_model *model,
                                                             int32_t hit_type)
{
    return model != nullptr &&
                   reach_pressable_feedback_index(&model->button_pressable) == (size_t)hit_type
               ? &model->button_press_feedback
               : nullptr;
}

const reach_motion *reach_settings_model_item_button_press_motion(const reach_settings_model *model,
                                                                  int32_t hit_type,
                                                                  size_t item_index)
{
    uint64_t target = (static_cast<uint64_t>(static_cast<uint32_t>(hit_type)) << 32) |
                      static_cast<uint32_t>(item_index);
    return model != nullptr && reach_pressable_feedback_index(&model->button_pressable) ==
                                   static_cast<size_t>(target)
               ? &model->button_press_feedback
               : nullptr;
}

int32_t reach_settings_model_set_hovered_button(reach_settings_model *model, int32_t hit_type)
{
    if (model == nullptr || model->hovered_button == hit_type)
    {
        return 0;
    }
    model->hovered_button = hit_type;
    return 1;
}

const reach_settings_nav_item *reach_settings_nav_items(size_t *out_count)
{
    static const reach_settings_nav_item items[REACH_SETTINGS_NAV_ITEM_COUNT] = {
        {REACH_SETTINGS_PAGE_WIFI, REACH_VECTOR_ICON_WIFI_HIGH, (const uint16_t *)L"Wi-Fi"},
        {REACH_SETTINGS_PAGE_BLUETOOTH, REACH_VECTOR_ICON_BLUETOOTH_ON,
         (const uint16_t *)L"Bluetooth"},
        {REACH_SETTINGS_PAGE_ACCOUNT, REACH_VECTOR_ICON_LOCK, (const uint16_t *)L"Account"},
        {REACH_SETTINGS_PAGE_STARTUP_APPS, REACH_VECTOR_ICON_QUICK_SETTINGS,
         (const uint16_t *)L"Startup Apps"},
        {REACH_SETTINGS_PAGE_APPLICATIONS, REACH_VECTOR_ICON_EXECUTABLE,
         (const uint16_t *)L"Applications"},
        {REACH_SETTINGS_PAGE_POWER_SLEEP, REACH_VECTOR_ICON_SLEEP, (const uint16_t *)L"Energy"},
        {REACH_SETTINGS_PAGE_THEME, REACH_VECTOR_ICON_BRIGHTNESS, (const uint16_t *)L"Theme"},
        {REACH_SETTINGS_PAGE_DISPLAY, REACH_VECTOR_ICON_RESIZE, (const uint16_t *)L"Display"},
        {REACH_SETTINGS_PAGE_DESKTOP, REACH_VECTOR_ICON_DESKTOP, (const uint16_t *)u"Desktop"},
        {REACH_SETTINGS_PAGE_WALLPAPER, REACH_VECTOR_ICON_PICTURE, (const uint16_t *)u"Wallpaper"},
        {REACH_SETTINGS_PAGE_WIDGETS, REACH_VECTOR_ICON_WIDGETS, (const uint16_t *)u"Widgets"},
        {REACH_SETTINGS_PAGE_UPDATE, REACH_VECTOR_ICON_RESTART, (const uint16_t *)L"Updates"},
    };

    if (out_count != nullptr)
    {
        *out_count = REACH_SETTINGS_NAV_ITEM_COUNT;
    }
    return items;
}

const uint16_t *reach_settings_page_title(reach_settings_page page)
{
    switch (page)
    {
    case REACH_SETTINGS_PAGE_WIFI:
        return reach_settings_wifi_page_title();
    case REACH_SETTINGS_PAGE_BLUETOOTH:
        return reach_settings_bluetooth_page_title();
    case REACH_SETTINGS_PAGE_ACCOUNT:
        return reach_settings_account_page_title();
    case REACH_SETTINGS_PAGE_STARTUP_APPS:
        return reach_settings_startup_apps_page_title();
    case REACH_SETTINGS_PAGE_APPLICATIONS:
        return reach_settings_installed_apps_page_title();
    case REACH_SETTINGS_PAGE_POWER_SLEEP:
        return reach_settings_power_sleep_page_title();
    case REACH_SETTINGS_PAGE_THEME:
        return reach_settings_theme_page_title();
    case REACH_SETTINGS_PAGE_WIDGETS:
        return (const uint16_t *)u"Widgets";
    case REACH_SETTINGS_PAGE_DISPLAY:
        return reach_settings_display_page_title();
    case REACH_SETTINGS_PAGE_DESKTOP:
        return (const uint16_t *)u"Desktop";
    case REACH_SETTINGS_PAGE_WALLPAPER:
        return reach_settings_wallpaper_page_title();
    case REACH_SETTINGS_PAGE_UPDATE:
        return reach_settings_update_page_title();
    default:
        return (const uint16_t *)L"Settings";
    }
}

const uint16_t *reach_settings_page_placeholder(reach_settings_page page)
{
    switch (page)
    {
    case REACH_SETTINGS_PAGE_WIFI:
        return reach_settings_wifi_page_placeholder();
    case REACH_SETTINGS_PAGE_BLUETOOTH:
        return reach_settings_bluetooth_page_placeholder();
    case REACH_SETTINGS_PAGE_ACCOUNT:
        return reach_settings_account_page_placeholder();
    case REACH_SETTINGS_PAGE_STARTUP_APPS:
        return reach_settings_startup_apps_page_placeholder();
    case REACH_SETTINGS_PAGE_APPLICATIONS:
        return reach_settings_installed_apps_page_placeholder();
    case REACH_SETTINGS_PAGE_POWER_SLEEP:
        return reach_settings_power_sleep_page_placeholder();
    case REACH_SETTINGS_PAGE_THEME:
    case REACH_SETTINGS_PAGE_DESKTOP:
    case REACH_SETTINGS_PAGE_DISPLAY:
    case REACH_SETTINGS_PAGE_WALLPAPER:
        return (const uint16_t *)L"";
    case REACH_SETTINGS_PAGE_UPDATE:
        return (const uint16_t *)L"";
    default:
        return (const uint16_t *)L"Settings page";
    }
}

static reach_rect_f32 reach_settings_rect(float x, float y, float width, float height)
{
    reach_rect_f32 rect = {};
    rect.x = x;
    rect.y = y;
    rect.width = width > 0.0f ? width : 0.0f;
    rect.height = height > 0.0f ? height : 0.0f;
    return rect;
}

typedef struct reach_settings_toggle_card_rects
{
    reach_rect_f32 *card;
    reach_rect_f32 *icon;
    reach_rect_f32 *title;
    reach_rect_f32 *subtitle;
    reach_rect_f32 *toggle;
} reach_settings_toggle_card_rects;

static void reach_settings_layout_toggle_card(const reach_settings_toggle_card_rects *rects,
                                              float x, float y, float width, float height,
                                              float scale)
{
    float icon_box = 34.0f * scale;
    float toggle_width = 40.0f * scale;
    float toggle_height = 22.0f * scale;
    float toggle_x = x + width - 18.0f * scale - toggle_width;
    float text_x = x + 16.0f * scale;
    if (rects->icon != nullptr)
    {
        *rects->icon =
            reach_settings_rect(text_x, y + (height - icon_box) * 0.5f, icon_box, icon_box);
        text_x += icon_box + 14.0f * scale;
    }
    float text_width = toggle_x - 14.0f * scale - text_x;

    *rects->card = reach_settings_rect(x, y, width, height);
    *rects->toggle = reach_settings_rect(toggle_x, y + (height - toggle_height) * 0.5f,
                                         toggle_width, toggle_height);
    *rects->title = reach_settings_rect(text_x, y + 15.0f * scale, text_width, 20.0f * scale);
    *rects->subtitle = reach_settings_rect(text_x, y + 37.0f * scale, text_width, 16.0f * scale);
}

#define REACH_SETTINGS_SELECTOR_WIDTH 318.0f
#define REACH_SETTINGS_SELECTOR_WIDE_WIDTH 520.0f

static void reach_settings_layout_selector_card(reach_rect_f32 *card, reach_rect_f32 *title,
                                                reach_rect_f32 *subtitle, reach_rect_f32 *selector,
                                                reach_rect_f32 *icon, float x, float y, float width,
                                                float height, float selector_width_dp, float scale);

static void reach_settings_layout_slider_card(reach_settings_slider_card_layout *out, float x,
                                              float y, float width, float height, float scale)
{
    float value_width_dp = 40.0f;
    float value_gap_dp = 12.0f;
    float slider_width_dp = (REACH_SETTINGS_SELECTOR_WIDTH - value_width_dp - value_gap_dp) * 0.5f;
    reach_rect_f32 control = {};
    reach_settings_layout_selector_card(&out->card, &out->title, &out->subtitle, &control, nullptr,
                                        x, y, width, height,
                                        slider_width_dp + value_gap_dp + value_width_dp, scale);
    float value_width = value_width_dp * scale;
    float thumb_radius = REACH_SETTINGS_SLIDER_THUMB_SIZE * 0.5f * scale;
    out->value = reach_settings_rect(control.x + control.width - value_width, control.y,
                                     value_width, control.height);
    out->slider = reach_settings_rect(
        control.x, control.y, control.width - value_width - value_gap_dp * scale, control.height);
    out->track = reach_settings_rect(out->slider.x + thumb_radius, out->slider.y,
                                     out->slider.width - 2.0f * thumb_radius, out->slider.height);
}

static void reach_settings_layout_selector_card(reach_rect_f32 *card, reach_rect_f32 *title,
                                                reach_rect_f32 *subtitle, reach_rect_f32 *selector,
                                                reach_rect_f32 *icon, float x, float y, float width,
                                                float height, float selector_width_dp, float scale)
{
    *card = reach_settings_rect(x, y, width, height);
    float selector_height = 32.0f * scale;
    float icon_box = 34.0f * scale;
    if (width >= REACH_SETTINGS_SELECTOR_WIDE_WIDTH * scale)
    {
        float selector_width = selector_width_dp * scale;
        float selector_x = x + width - 16.0f * scale - selector_width;
        float text_x = x + 18.0f * scale;
        if (icon != nullptr)
        {
            *icon = reach_settings_rect(text_x, y + (height - icon_box) * 0.5f, icon_box, icon_box);
            text_x += icon_box + 14.0f * scale;
        }
        *title = reach_settings_rect(text_x, y + 15.0f * scale, selector_x - text_x - 16.0f * scale,
                                     20.0f * scale);
        *subtitle = reach_settings_rect(text_x, y + 37.0f * scale,
                                        selector_x - text_x - 16.0f * scale, 16.0f * scale);
        *selector = reach_settings_rect(selector_x, y + (height - selector_height) * 0.5f,
                                        selector_width, selector_height);
        return;
    }

    float text_x = x + 16.0f * scale;
    if (icon != nullptr)
    {
        *icon = reach_settings_rect(text_x, y + 11.0f * scale, icon_box, icon_box);
        text_x += icon_box + 14.0f * scale;
    }
    float text_width = x + width - 16.0f * scale - text_x;
    *title = reach_settings_rect(text_x, y + 11.0f * scale, text_width, 20.0f * scale);
    *subtitle = reach_settings_rect(text_x, y + 31.0f * scale, text_width, 16.0f * scale);
    *selector = reach_settings_rect(x + 16.0f * scale, y + height - selector_height - 10.0f * scale,
                                    width - 32.0f * scale, selector_height);
}

static void reach_settings_layout_notification_sound_card(reach_settings_layout *layout,
                                                          reach_config_notification_sound sound,
                                                          float x, float y, float width,
                                                          float scale)
{
    const int32_t wide = width >= REACH_SETTINGS_SELECTOR_WIDE_WIDTH * scale;
    const float inset = 16.0f * scale;
    const float control_height = 32.0f * scale;
    const float selector_width =
        wide ? REACH_SETTINGS_SELECTOR_WIDTH * scale : width - 2.0f * inset;
    const float selector_y = y + (wide ? 14.0f : 38.0f) * scale;
    const float row_y = selector_y + control_height + 12.0f * scale;
    const float right = x + width - inset;

    layout->notification_sound_card =
        reach_settings_rect(x, y, width, row_y + control_height + 12.0f * scale - y);
    layout->notification_sound_selector =
        reach_settings_rect(right - selector_width, selector_y, selector_width, control_height);
    layout->notification_sound_title = reach_settings_rect(
        x + inset, y + (wide ? 20.0f : 11.0f) * scale,
        wide ? layout->notification_sound_selector.x - x - 2.0f * inset : selector_width,
        20.0f * scale);

    float text_right = right;
    if (sound == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM)
    {
        const float browse_width = 88.0f * scale;
        text_right -= browse_width;
        layout->notification_sound_browse_button =
            reach_settings_rect(text_right, row_y, browse_width, control_height);
        text_right -= 8.0f * scale;
    }
    if (sound != REACH_CONFIG_NOTIFICATION_SOUND_NONE)
    {
        const float play_width = 72.0f * scale;
        text_right -= play_width;
        layout->notification_sound_play_button =
            reach_settings_rect(text_right, row_y, play_width, control_height);
        text_right -= inset;
    }
    layout->notification_sound_subtitle =
        reach_settings_rect(x + inset, row_y + 8.0f * scale, text_right - x - inset, 16.0f * scale);
}

static int32_t reach_settings_update_in_select_section(reach_windows_update_state state)
{
    return state == REACH_WINDOWS_UPDATE_DISCOVERED || state == REACH_WINDOWS_UPDATE_SELECTED ||
           state == REACH_WINDOWS_UPDATE_DOWNLOADING || state == REACH_WINDOWS_UPDATE_DOWNLOADED ||
           state == REACH_WINDOWS_UPDATE_INSTALLING ||
           state == REACH_WINDOWS_UPDATE_INSTALLED_NO_REBOOT_REQUIRED ||
           state == REACH_WINDOWS_UPDATE_REBOOT_OBSERVED ||
           state == REACH_WINDOWS_UPDATE_VERIFIED_INSTALLED;
}

static int32_t reach_settings_update_in_restart_section(reach_windows_update_state state)
{
    return state == REACH_WINDOWS_UPDATE_INSTALLED_REBOOT_REQUIRED;
}

static int32_t reach_settings_update_in_failed_section(reach_windows_update_state state)
{
    return state == REACH_WINDOWS_UPDATE_FAILED;
}

static void reach_settings_layout_time_field(reach_settings_time_field_layout *out, float x,
                                             float y, float label_width, float scale)
{
    const float height = 32.0f * scale;
    const float hour_width = 26.0f * scale;
    const float colon_width = 6.0f * scale;
    const float period_width = 30.0f * scale;
    const float step_width = 30.0f * scale;
    const float part_height = 22.0f * scale;
    const float part_y = y + (height - part_height) * 0.5f;
    out->label = reach_settings_rect(x, y, label_width, height);
    const float field_x = x + label_width;
    float part_x = field_x + 8.0f * scale;
    out->parts[REACH_SETTINGS_TIME_HOUR] =
        reach_settings_rect(part_x, part_y, hour_width, part_height);
    part_x += hour_width;
    out->colon = reach_settings_rect(part_x, part_y, colon_width, part_height);
    part_x += colon_width;
    out->parts[REACH_SETTINGS_TIME_MINUTE] =
        reach_settings_rect(part_x, part_y, hour_width, part_height);
    part_x += hour_width + 2.0f * scale;
    out->parts[REACH_SETTINGS_TIME_PERIOD] =
        reach_settings_rect(part_x, part_y, period_width, part_height);
    part_x += period_width;
    out->up = reach_settings_rect(part_x, y, step_width, height * 0.5f);
    out->down = reach_settings_rect(part_x, y + height * 0.5f, step_width, height * 0.5f);
    out->field = reach_settings_rect(field_x, y, part_x + step_width - field_x, height);
}

static void reach_settings_layout_night_light(reach_settings_layout *layout,
                                              const reach_settings_model *model, float scale)
{
    const float x = layout->content_title.x;
    const float y = layout->content_title.y + layout->content_title.height + 14.0f * scale;
    const float width = layout->content.x + layout->content.width - 33.0f * scale - x;
    const float row_height = 72.0f * scale;
    const reach_settings_toggle_card_rects toggle = {
        &layout->night_light_toggle_row, nullptr, &layout->night_light_title,
        &layout->night_light_subtitle, &layout->night_light_toggle};
    reach_settings_layout_toggle_card(&toggle, x, y, width, row_height, scale);
    layout->night_light_card = layout->night_light_toggle_row;
    if (!model->night_light_schedule.enabled)
    {
        return;
    }

    const float padding = 16.0f * scale;
    const float label_width = 42.0f * scale;
    reach_settings_time_field_layout *from =
        &layout->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_FROM];
    reach_settings_time_field_layout *to =
        &layout->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_TO];
    const float times_y = y + row_height + padding;
    reach_settings_layout_time_field(from, x + padding, times_y, label_width, scale);
    const float to_x = from->field.x + from->field.width + 28.0f * scale;
    reach_settings_layout_time_field(to, to_x, times_y, 26.0f * scale, scale);
    if (to->field.x + to->field.width > x + width - padding)
    {
        reach_settings_layout_time_field(
            to, x + padding, times_y + from->field.height + 10.0f * scale, label_width, scale);
    }
    layout->night_light_card.height = to->field.y + to->field.height + padding - y;
}

static reach_rect_f32 reach_settings_layout_wallpaper_monitors(reach_settings_layout *layout,
                                                               const reach_settings_model *model,
                                                               float x, float y, float width,
                                                               float scale)
{
    const size_t count = model->wallpaper_monitor_count;
    if (count == 0)
    {
        return reach_settings_rect(x, y, 0.0f, 0.0f);
    }
    reach_rect_i32 desk = model->wallpaper_monitors[0].bounds;
    for (size_t index = 1; index < count; ++index)
    {
        const reach_rect_i32 bounds = model->wallpaper_monitors[index].bounds;
        desk.left = std::min(desk.left, bounds.left);
        desk.top = std::min(desk.top, bounds.top);
        desk.right = std::max(desk.right, bounds.right);
        desk.bottom = std::max(desk.bottom, bounds.bottom);
    }
    const float desk_width = fmaxf((float)(desk.right - desk.left), 1.0f);
    const float desk_height = fmaxf((float)(desk.bottom - desk.top), 1.0f);
    const float ratio =
        fminf(fminf(width, REACH_SETTINGS_WALLPAPER_PREVIEW_WIDTH * scale) / desk_width,
              REACH_SETTINGS_WALLPAPER_PREVIEW_HEIGHT * scale / desk_height);
    const float inset = count > 1 ? REACH_SETTINGS_ACCENT_RING_INSET * scale : 0.0f;
    layout->wallpaper_monitor_count = count;
    for (size_t index = 0; index < count; ++index)
    {
        const reach_rect_i32 bounds = model->wallpaper_monitors[index].bounds;
        const float full_width = fmaxf((float)(bounds.right - bounds.left) * ratio, 1.0f);
        const float full_height = fmaxf((float)(bounds.bottom - bounds.top) * ratio, 1.0f);
        const float shrink_x = fmaxf((full_width - inset * 2.0f) / full_width, 0.1f);
        const float shrink_y = fmaxf((full_height - inset * 2.0f) / full_height, 0.1f);
        const float shrink = fminf(shrink_x, shrink_y);
        const float monitor_width = full_width * shrink;
        const float monitor_height = full_height * shrink;
        const float origin_x = x + (float)(bounds.left - desk.left) * ratio;
        const float origin_y = y + (float)(bounds.top - desk.top) * ratio;
        layout->wallpaper_monitors[index] = reach_settings_rect(
            origin_x + (full_width - monitor_width) * 0.5f,
            origin_y + (full_height - monitor_height) * 0.5f, monitor_width, monitor_height);
    }
    return reach_settings_rect(x, y, desk_width * ratio, desk_height * ratio);
}

static float reach_settings_layout_wallpaper_look(reach_settings_layout *layout,
                                                  const reach_settings_model *model, float x,
                                                  float y, float width, float scale)
{
    if (reach_settings_model_wallpaper(model)[0] == 0)
    {
        return y;
    }
    const float label_height = 16.0f * scale;
    y += 14.0f * scale;
    layout->wallpaper_fit_label = reach_settings_rect(x, y, width, label_height);
    y += label_height + 6.0f * scale;
    layout->wallpaper_fit_selector =
        reach_settings_rect(x, y, fminf(width, 240.0f * scale), 32.0f * scale);
    y += layout->wallpaper_fit_selector.height;
    if (reach_settings_model_wallpaper_look(model).fit == REACH_WALLPAPER_FIT_FILL)
    {
        return y;
    }
    y += 12.0f * scale;
    layout->wallpaper_color_label = reach_settings_rect(x, y, width, label_height);
    y += label_height + 8.0f * scale;
    const float size = REACH_SETTINGS_ACCENT_SWATCH_SIZE * scale;
    const float ring = REACH_SETTINGS_ACCENT_RING_INSET * scale;
    for (size_t index = 0; index < REACH_WALLPAPER_COLOR_COUNT; ++index)
    {
        layout->wallpaper_color_swatches[index] = reach_settings_rect(
            x + ring + REACH_SETTINGS_ACCENT_SWATCH_PITCH * scale * (float)index, y, size, size);
    }
    return y + size + ring;
}

static float reach_settings_layout_wallpaper_shown(reach_settings_layout *layout,
                                                   const reach_settings_model *model, float x,
                                                   float y, float width, float scale)
{
    const float inset = 16.0f * scale;
    const float inner_width = width - inset * 2.0f;
    const reach_rect_f32 monitors = reach_settings_layout_wallpaper_monitors(
        layout, model, x + inset, y + inset, inner_width, scale);

    const float side_width = inner_width - monitors.width - inset;
    const bool beside = side_width >= REACH_SETTINGS_ACCENT_SWATCH_PITCH * scale *
                                          (float)REACH_WALLPAPER_COLOR_COUNT;
    const float text_x = beside ? monitors.x + monitors.width + inset : x + inset;
    const float text_y = beside ? y + inset : monitors.y + monitors.height + 12.0f * scale;
    const float text_width = beside ? side_width : inner_width;
    layout->wallpaper_shown_name = reach_settings_rect(text_x, text_y, text_width, 20.0f * scale);
    layout->wallpaper_shown_size =
        reach_settings_rect(text_x, text_y + 22.0f * scale, text_width, 16.0f * scale);
    const float text_bottom = reach_settings_layout_wallpaper_look(
        layout, model, text_x, text_y + 38.0f * scale, text_width, scale);
    const float bottom = fmaxf(text_bottom, monitors.y + monitors.height) + inset;
    layout->wallpaper_shown_card = reach_settings_rect(x, y, width, bottom - y);
    return bottom;
}

static float reach_settings_layout_wallpaper_pictures(reach_settings_layout *layout,
                                                      const reach_settings_model *model, float x,
                                                      float y, float width, float header_height,
                                                      float scale)
{
    const float inset = 16.0f * scale;
    const float gap = 12.0f * scale;
    reach_settings_layout_selector_card(
        &layout->wallpaper_pictures_card, &layout->wallpaper_pictures_title,
        &layout->wallpaper_pictures_subtitle, &layout->wallpaper_add_button, nullptr, x, y, width,
        header_height, 132.0f, scale);
    layout->wallpaper_pictures_title.x = x + inset;
    layout->wallpaper_pictures_subtitle.x = x + inset;

    const float inner_width = width - inset * 2.0f;
    const size_t columns =
        (size_t)fmaxf(2.0f, floorf((inner_width + gap) / (110.0f * scale + gap)));
    const float picture_width = (inner_width - gap * (float)(columns - 1)) / (float)columns;
    const float picture_height = picture_width * 2.0f / 3.0f;
    const float remove_size = 18.0f * scale;
    const float remove_inset = 6.0f * scale;
    const float top = y + header_height;
    layout->wallpaper_picture_count = model->wallpaper_picture_count;
    for (size_t index = 0; index < model->wallpaper_picture_count; ++index)
    {
        const reach_rect_f32 picture = reach_settings_rect(
            x + inset + (float)(index % columns) * (picture_width + gap),
            top + (float)(index / columns) * (picture_height + gap), picture_width, picture_height);
        layout->wallpaper_pictures[index] = picture;
        if (!model->wallpaper_pictures[index].unkept &&
            !reach_settings_model_uses_wallpaper(model, model->wallpaper_pictures[index].path))
        {
            layout->wallpaper_remove_buttons[index] =
                reach_settings_rect(picture.x + picture.width - remove_inset - remove_size,
                                    picture.y + remove_inset, remove_size, remove_size);
        }
    }
    const size_t rows = (model->wallpaper_picture_count + columns - 1) / columns;
    const float bottom = rows > 0 ? top + (float)rows * (picture_height + gap) - gap + inset : top;
    layout->wallpaper_pictures_card.height = bottom - y;
    return bottom;
}

static float reach_settings_layout_wallpaper_body(reach_settings_layout *layout,
                                                  reach_settings_model *model, float x, float y,
                                                  float width, float header_height, float gap,
                                                  float inset, float scale)
{
    layout->wallpaper_problem_card = {};
    layout->wallpaper_problem_title = {};
    layout->wallpaper_problem_reason = {};
    layout->wallpaper_dismiss_button = {};
    layout->wallpaper_same_card = {};
    layout->wallpaper_same_title = {};
    layout->wallpaper_same_subtitle = {};
    layout->wallpaper_same_toggle = {};
    layout->wallpaper_fit_label = {};
    layout->wallpaper_fit_selector = {};
    layout->wallpaper_color_label = {};
    for (auto &swatch : layout->wallpaper_color_swatches)
    {
        swatch = {};
    }
    for (auto &button : layout->wallpaper_remove_buttons)
    {
        button = {};
    }
    if (model->wallpaper_problem != REACH_WALLPAPER_KEEP_OK)
    {
        reach_settings_layout_selector_card(
            &layout->wallpaper_problem_card, &layout->wallpaper_problem_title,
            &layout->wallpaper_problem_reason, &layout->wallpaper_dismiss_button, nullptr, x, y,
            width, header_height, 92.0f, scale);
        layout->wallpaper_problem_title.x = x + inset;
        layout->wallpaper_problem_reason.x = x + inset;
        y += header_height + gap;
    }
    y = reach_settings_layout_wallpaper_shown(layout, model, x, y, width, scale) + gap;
    if (model->wallpaper_monitor_count > 1)
    {
        const reach_settings_toggle_card_rects same = {
            &layout->wallpaper_same_card, nullptr, &layout->wallpaper_same_title,
            &layout->wallpaper_same_subtitle, &layout->wallpaper_same_toggle};
        const float same_height = 72.0f * scale;
        reach_settings_layout_toggle_card(&same, x, y, width, same_height, scale);
        y += same_height + gap;
    }
    return reach_settings_layout_wallpaper_pictures(layout, model, x, y, width, header_height,
                                                    scale);
}

static void reach_settings_layout_wallpaper(reach_settings_layout *layout,
                                            reach_settings_model *model, float scale)
{
    const float scrollbar_width = 5.0f * scale;
    const float gap = 12.0f * scale;
    const float inset = 16.0f * scale;
    const float x = layout->content_title.x;
    const float top = layout->content_title.y + layout->content_title.height + 14.0f * scale;
    const float bottom = layout->content.y + layout->content.height - 24.0f * scale;
    const float width =
        layout->content.x + layout->content.width - 28.0f * scale - x - scrollbar_width;
    layout->wallpaper_viewport = reach_settings_rect(x, top, width, bottom - top);
    layout->wallpaper_scrollbar_track = reach_settings_rect(
        x + width + 8.0f * scale, top, scrollbar_width, layout->wallpaper_viewport.height);

    const float header_height =
        (width >= REACH_SETTINGS_SELECTOR_WIDE_WIDTH * scale ? 66.0f : 104.0f) * scale;
    const float initial_offset =
        reach_scroll_view_value_at(&model->wallpaper_scroll, layout->scroll_time);
    const float start = top - initial_offset;
    const float end = reach_settings_layout_wallpaper_body(layout, model, x, start, width,
                                                           header_height, gap, inset, scale);
    reach_settings_layout_scroll(&model->wallpaper_scroll, layout->wallpaper_viewport,
                                 layout->wallpaper_scrollbar_track, end - start, 34.0f * scale,
                                 layout->scroll_time, &layout->wallpaper_scrollbar_thumb);
    const float clamped_offset =
        reach_scroll_view_value_at(&model->wallpaper_scroll, layout->scroll_time);
    if (fabsf(clamped_offset - initial_offset) > 0.5f)
    {
        (void)reach_settings_layout_wallpaper_body(layout, model, x, top - clamped_offset, width,
                                                   header_height, gap, inset, scale);
    }
}

reach_settings_layout reach_settings_layout_for_bounds(reach_rect_f32 bounds,
                                                       const reach_theme *theme, float dpi_scale,
                                                       reach_settings_model *model)
{
    (void)theme;
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    reach_settings_layout layout = {};
    layout.bounds = bounds;
    layout.scroll_time = reach_motion_now_seconds();

    float nav_width = bounds.width * 0.25f;
    if (nav_width < 176.0f * scale)
    {
        nav_width = 176.0f * scale;
    }
    if (nav_width > 240.0f * scale)
    {
        nav_width = 240.0f * scale;
    }
    layout.nav = reach_settings_rect(0.0f, 0.0f, nav_width, bounds.height);
    layout.content = reach_settings_rect(nav_width, 0.0f, bounds.width - nav_width, bounds.height);

    float control_size = 24.0f * scale;
    float control_gap = 10.0f * scale;
    float control_y = layout.content.y + 18.0f * scale;
    layout.close_button =
        reach_settings_rect(layout.content.x + layout.content.width - 20.0f * scale - control_size,
                            control_y, control_size, control_size);
    layout.minimize_button = reach_settings_rect(layout.close_button.x - control_gap - control_size,
                                                 control_y, control_size, control_size);

    float nav_padding_x = 16.0f * scale;
    const float nav_row_space =
        fminf(50.0f * scale, (bounds.height - 58.0f * scale) / REACH_SETTINGS_NAV_ITEM_COUNT);
    const float item_gap = nav_row_space * 0.16f;
    const float item_height = nav_row_space - item_gap;
    float item_y = layout.nav.y + 20.0f * scale;
    float icon_bg = fminf(28.0f * scale, item_height);
    float icon_size = fminf(16.0f * scale, icon_bg);

    layout.nav_item_count = REACH_SETTINGS_NAV_ITEM_COUNT;
    for (size_t index = 0; index < layout.nav_item_count; ++index)
    {
        reach_settings_nav_item_layout *item = &layout.nav_items[index];
        item->bounds = reach_settings_rect(nav_padding_x, item_y,
                                           layout.nav.width - nav_padding_x * 2.0f, item_height);
        item->icon_background =
            reach_settings_rect(item->bounds.x + 8.0f * scale,
                                item->bounds.y + (item_height - icon_bg) * 0.5f, icon_bg, icon_bg);
        item->icon = reach_settings_rect(item->icon_background.x + (icon_bg - icon_size) * 0.5f,
                                         item->icon_background.y + (icon_bg - icon_size) * 0.5f,
                                         icon_size, icon_size);
        item->label =
            reach_settings_rect(item->icon_background.x + icon_bg + 10.0f * scale, item->bounds.y,
                                item->bounds.width - icon_bg - 26.0f * scale, item_height);
        item_y += item_height + item_gap;
    }

    layout.nav_footer =
        reach_settings_rect(nav_padding_x, layout.nav.y + layout.nav.height - 32.0f * scale,
                            layout.nav.width - nav_padding_x * 2.0f, 20.0f * scale);

    layout.content_title =
        reach_settings_rect(layout.content.x + 28.0f * scale, layout.content.y + 22.0f * scale,
                            layout.content.width - 124.0f * scale, 42.0f * scale);
    layout.content_placeholder =
        reach_settings_rect(layout.content_title.x, layout.content_title.y + 56.0f * scale,
                            layout.content_title.width, 34.0f * scale);

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_WIDGETS)
    {
        const float x = layout.content_title.x;
        const float top = layout.content_title.y + layout.content_title.height + 12.0f * scale;
        const float width = layout.content.width - 56.0f * scale;
        const float reset_height = 34.0f * scale;
        const float caption_height = 18.0f * scale;
        const float caption_gap = 8.0f * scale;
        const float section_gap = 16.0f * scale;
        const float rows_top = top + reset_height + 18.0f * scale;
        const float fixed_height =
            REACH_SETTINGS_WIDGET_SECTION_COUNT * (caption_height + caption_gap) +
            (REACH_SETTINGS_WIDGET_SECTION_COUNT - 1) * section_gap;
        const float row_height =
            fminf(56.0f * scale, (bounds.height - rows_top - 16.0f * scale - fixed_height) /
                                     REACH_MAX_DESKTOP_WIDGETS);
        const bool describe = row_height >= 48.0f * scale;
        layout.widget_reset = reach_settings_rect(x, top, 144.0f * scale, reset_height);
        const float free_size_x = x + width - 56.0f * scale;
        const float free_size_label_x = free_size_x - 128.0f * scale;
        layout.widget_free_size_toggle = reach_settings_rect(
            free_size_x, top + (reset_height - 22.0f * scale) * 0.5f, 40.0f * scale, 22.0f * scale);
        layout.widget_free_size_label =
            reach_settings_rect(free_size_label_x, top, 120.0f * scale, reset_height);
        layout.widget_free_size_control = reach_settings_rect(
            free_size_label_x, top, x + width - free_size_label_x, reset_height);
        float y = rows_top;
        for (size_t section = 0; section < REACH_SETTINGS_WIDGET_SECTION_COUNT; ++section)
        {
            const auto &entries = reach_settings_widget_sections[section];
            layout.widget_section_titles[section] =
                reach_settings_rect(x, y, width, caption_height);
            y += caption_height + caption_gap;
            layout.widget_section_cards[section] =
                reach_settings_rect(x, y, width, entries.count * row_height);
            for (size_t entry = 0; entry < entries.count; ++entry)
            {
                const size_t index = entries.widgets[entry];
                layout.widget_rows[index] = reach_settings_rect(x, y, width, row_height);
                const float checkbox_size = 18.0f * scale;
                layout.widget_checkboxes[index] =
                    reach_settings_rect(x + 16.0f * scale, y + (row_height - checkbox_size) * 0.5f,
                                        checkbox_size, checkbox_size);
                const float glass_x = x + width - 56.0f * scale;
                const float label_x = glass_x - 44.0f * scale;
                layout.widget_glass_toggles[index] = reach_settings_rect(
                    glass_x, y + (row_height - 22.0f * scale) * 0.5f, 40.0f * scale, 22.0f * scale);
                layout.widget_glass_labels[index] =
                    reach_settings_rect(label_x, y, 36.0f * scale, row_height);
                layout.widget_glass_controls[index] =
                    reach_settings_rect(label_x, y, x + width - label_x, row_height);
                const float text_x = x + 16.0f * scale + checkbox_size + 12.0f * scale;
                const float text_width = label_x - 8.0f * scale - text_x;
                if (describe)
                {
                    const float middle = y + row_height * 0.5f;
                    layout.widget_labels[index] = reach_settings_rect(
                        text_x, middle - 19.0f * scale, text_width, 18.0f * scale);
                    layout.widget_descriptions[index] = reach_settings_rect(
                        text_x, middle + 1.0f * scale, text_width, 16.0f * scale);
                }
                else
                {
                    layout.widget_labels[index] =
                        reach_settings_rect(text_x, y, text_width, row_height);
                }
                y += row_height;
            }
            y += section_gap;
        }
        return layout;
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP)
    {
        float area_x = layout.content_title.x;
        float area_y = layout.content_title.y + layout.content_title.height + 14.0f * scale;
        float area_width = layout.content.x + layout.content.width - 28.0f * scale - area_x;
        float area_bottom = layout.content.y + layout.content.height - 22.0f * scale;
        float apply_height = 34.0f * scale;
        float apply_gap = 12.0f * scale;
        float apply_width = 104.0f * scale;
        layout.power_apply_button =
            reach_settings_rect(area_x + area_width - apply_width, area_bottom - apply_height,
                                apply_width, apply_height);
        area_bottom -= apply_height + apply_gap;
        float card_gap = 10.0f * scale;
        float card_height = 104.0f * scale;
        float needed = card_height * (float)REACH_SETTINGS_POWER_TIMER_COUNT +
                       card_gap * (float)(REACH_SETTINGS_POWER_TIMER_COUNT - 1);
        if (needed > area_bottom - area_y)
        {
            card_height =
                (area_bottom - area_y - card_gap * (float)(REACH_SETTINGS_POWER_TIMER_COUNT - 1)) /
                (float)REACH_SETTINGS_POWER_TIMER_COUNT;
            if (card_height < 74.0f * scale)
            {
                card_height = 74.0f * scale;
            }
        }
        int32_t show_subtitle = card_height >= 76.0f * scale;
        float icon_box = (show_subtitle ? 30.0f : 22.0f) * scale;
        float pill_height = 26.0f * scale;
        float pill_gap = 8.0f * scale;
        float card_y = area_y;
        for (size_t timer = 0; timer < REACH_SETTINGS_POWER_TIMER_COUNT; ++timer)
        {
            layout.power_cards[timer] =
                reach_settings_rect(area_x, card_y, area_width, card_height);
            layout.power_icon_boxes[timer] = reach_settings_rect(
                area_x + 16.0f * scale, card_y + (show_subtitle ? 12.0f : 7.0f) * scale, icon_box,
                icon_box);
            float text_x = area_x + 16.0f * scale + icon_box + 12.0f * scale;
            float text_width = area_x + area_width - text_x - 16.0f * scale;
            if (reach_settings_power_timer_supports_wait(timer))
            {
                float toggle_width = 34.0f * scale;
                float toggle_height = 18.0f * scale;
                float toggle_x = area_x + area_width - 16.0f * scale - toggle_width;
                float toggle_y = card_y + (show_subtitle ? 12.0f : 7.0f) * scale;
                layout.power_wait_toggles[timer] =
                    reach_settings_rect(toggle_x, toggle_y, toggle_width, toggle_height);
                float label_width = 216.0f * scale;
                layout.power_wait_labels[timer] = reach_settings_rect(
                    toggle_x - 8.0f * scale - label_width, toggle_y, label_width, toggle_height);
                float title_max = layout.power_wait_labels[timer].x - text_x - 12.0f * scale;
                if (text_width > title_max)
                {
                    text_width = title_max;
                }
            }
            layout.power_titles[timer] = reach_settings_rect(
                text_x, card_y + (show_subtitle ? 10.0f : 7.0f) * scale, text_width, 18.0f * scale);
            if (show_subtitle)
            {
                layout.power_subtitles[timer] =
                    reach_settings_rect(text_x, card_y + 29.0f * scale, text_width, 14.0f * scale);
            }
            float pills_x = area_x + 16.0f * scale;
            float pills_width = area_width - 32.0f * scale;
            float pill_width =
                (pills_width - pill_gap * (float)(REACH_SETTINGS_POWER_OPTION_COUNT - 1)) /
                (float)(REACH_SETTINGS_POWER_OPTION_COUNT + 1);
            float pill_y =
                card_y + card_height - pill_height - (show_subtitle ? 10.0f : 7.0f) * scale;
            for (size_t option = 0; option < REACH_SETTINGS_POWER_OPTION_COUNT; ++option)
            {
                layout.power_options[timer][option] = reach_settings_rect(
                    pills_x + (float)option * (pill_width + pill_gap), pill_y,
                    option == REACH_SETTINGS_POWER_CUSTOM_OPTION ? pill_width * 2.0f : pill_width,
                    pill_height);
            }
            reach_rect_f32 custom = layout.power_options[timer][REACH_SETTINGS_POWER_CUSTOM_OPTION];
            float field_pad = 8.0f * scale;
            float field_gap = 10.0f * scale;
            float field_width = (custom.width - field_pad * 2.0f - field_gap) * 0.5f;
            layout.power_custom_fields[timer][REACH_SETTINGS_POWER_FIELD_HOURS] =
                reach_settings_rect(custom.x + field_pad, custom.y, field_width, custom.height);
            layout.power_custom_fields[timer][REACH_SETTINGS_POWER_FIELD_MINUTES] =
                reach_settings_rect(custom.x + field_pad + field_width + field_gap, custom.y,
                                    field_width, custom.height);
            card_y += card_height + card_gap;
        }
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_ACCOUNT)
    {
        float area_x = layout.content_title.x;
        float area_y = layout.content_title.y + layout.content_title.height + 14.0f * scale;
        float area_width = layout.content.x + layout.content.width - 28.0f * scale - area_x;

        float card_height = 128.0f * scale;
        layout.account_card = reach_settings_rect(area_x, area_y, area_width, card_height);

        float avatar = 84.0f * scale;
        layout.account_avatar = reach_settings_rect(
            area_x + 22.0f * scale, area_y + (card_height - avatar) * 0.5f, avatar, avatar);

        float text_x = layout.account_avatar.x + avatar + 20.0f * scale;
        float text_width = area_x + area_width - text_x - 22.0f * scale;
        layout.account_name =
            reach_settings_rect(text_x, area_y + 26.0f * scale, text_width, 26.0f * scale);
        layout.account_user =
            reach_settings_rect(text_x, area_y + 54.0f * scale, text_width, 16.0f * scale);
        layout.account_type_badge =
            reach_settings_rect(text_x, area_y + 78.0f * scale, 118.0f * scale, 24.0f * scale);

        float password_y = area_y + card_height + 12.0f * scale;
        float password_height = 156.0f * scale;
        layout.account_password_card =
            reach_settings_rect(area_x, password_y, area_width, password_height);
        float icon_box = 30.0f * scale;
        layout.account_password_icon = reach_settings_rect(
            area_x + 18.0f * scale, password_y + 16.0f * scale, icon_box, icon_box);
        float password_text_x = layout.account_password_icon.x + icon_box + 14.0f * scale;
        float password_right = area_x + area_width - 18.0f * scale;
        layout.account_password_title =
            reach_settings_rect(password_text_x, password_y + 14.0f * scale,
                                password_right - password_text_x, 18.0f * scale);
        layout.account_password_subtitle =
            reach_settings_rect(password_text_x, password_y + 34.0f * scale,
                                password_right - password_text_x, 14.0f * scale);
        layout.account_password_status = layout.account_password_subtitle;

        float row_y = password_y + 66.0f * scale;
        float row_height = 32.0f * scale;
        float field_gap = 10.0f * scale;
        float fields_x = area_x + 18.0f * scale;
        float fields_width = password_right - fields_x;
        float field_width =
            (fields_width - field_gap * (float)(REACH_SETTINGS_ACCOUNT_FIELD_COUNT - 1)) /
            (float)REACH_SETTINGS_ACCOUNT_FIELD_COUNT;
        for (size_t field = 0; field < REACH_SETTINGS_ACCOUNT_FIELD_COUNT; ++field)
        {
            layout.account_password_fields[field] =
                reach_settings_rect(fields_x + (float)field * (field_width + field_gap), row_y,
                                    field_width, row_height);
        }
        float button_width = 96.0f * scale;
        layout.account_password_button =
            reach_settings_rect(password_right - button_width, row_y + row_height + 12.0f * scale,
                                button_width, row_height);
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_STARTUP_APPS)
    {
        float scrollbar_width = 5.0f * scale;
        float area_x = layout.content_title.x;
        float area_y = layout.content_title.y + layout.content_title.height + 12.0f * scale;
        float area_width = layout.content.width - 64.0f * scale - scrollbar_width;

        layout.startup_summary = reach_settings_rect(area_x, area_y, area_width, 16.0f * scale);

        float viewport_y = area_y + 16.0f * scale + 12.0f * scale;
        float viewport_bottom = layout.content.y + layout.content.height - 22.0f * scale;
        layout.startup_viewport =
            reach_settings_rect(area_x, viewport_y, area_width, viewport_bottom - viewport_y);
        layout.startup_scrollbar_track = reach_settings_rect(
            layout.startup_viewport.x + layout.startup_viewport.width + 11.0f * scale,
            layout.startup_viewport.y, scrollbar_width, layout.startup_viewport.height);

        float row_height = 62.0f * scale;
        float row_gap = 8.0f * scale;
        float toggle_width = 40.0f * scale;
        float toggle_height = 22.0f * scale;
        float content_y = 0.0f;
        layout.startup_row_count = model->startup_apps.count < REACH_STARTUP_APP_MAX_ENTRIES
                                       ? model->startup_apps.count
                                       : REACH_STARTUP_APP_MAX_ENTRIES;
        for (size_t index = 0; index < layout.startup_row_count; ++index)
        {
            layout.startup_rows[index] = reach_settings_rect(
                layout.startup_viewport.x,
                layout.startup_viewport.y + content_y -
                    reach_scroll_view_value_at(&model->startup_scroll, layout.scroll_time),
                layout.startup_viewport.width, row_height);
            layout.startup_toggles[index] = reach_settings_rect(
                layout.startup_rows[index].x + layout.startup_rows[index].width - 18.0f * scale -
                    toggle_width,
                layout.startup_rows[index].y + (row_height - toggle_height) * 0.5f, toggle_width,
                toggle_height);
            content_y += row_height + row_gap;
        }

        float base_content_height = content_y > 0.0f ? content_y - row_gap : 0.0f;
        layout.startup_content_height = base_content_height > layout.startup_viewport.height
                                            ? base_content_height + 20.0f * scale
                                            : base_content_height;
        reach_settings_layout_scroll(&model->startup_scroll, layout.startup_viewport,
                                     layout.startup_scrollbar_track, layout.startup_content_height,
                                     34.0f * scale, layout.scroll_time,
                                     &layout.startup_scrollbar_thumb);
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_APPLICATIONS)
    {
        float scrollbar_width = 6.0f * scale;
        float area_x = layout.content_title.x;
        float area_y = layout.content_title.y + layout.content_title.height + 12.0f * scale;
        float area_width = layout.content.width - 64.0f * scale - scrollbar_width;
        layout.installed_apps_summary =
            reach_settings_rect(area_x, area_y, area_width, 16.0f * scale);
        float viewport_y = area_y + 28.0f * scale;
        if (model->installed_apps_busy)
        {
            layout.installed_apps_loader_bar =
                reach_settings_rect(area_x, viewport_y, area_width, 3.0f * scale);
            viewport_y += 3.0f * scale + 10.0f * scale;
        }
        float viewport_bottom = layout.content.y + layout.content.height - 22.0f * scale;
        layout.installed_apps_viewport =
            reach_settings_rect(area_x, viewport_y, area_width, viewport_bottom - viewport_y);
        layout.installed_apps_scrollbar_track = reach_settings_rect(
            layout.installed_apps_viewport.x + layout.installed_apps_viewport.width + 11.0f * scale,
            layout.installed_apps_viewport.y, scrollbar_width,
            layout.installed_apps_viewport.height);

        float row_height = 64.0f * scale;
        float row_gap = 8.0f * scale;
        float uninstall_height = 32.0f * scale;
        float uninstall_width = 88.0f * scale;
        float content_y = 0.0f;
        layout.installed_app_row_count =
            model->installed_apps.count < REACH_INSTALLED_APP_MAX_ENTRIES
                ? model->installed_apps.count
                : REACH_INSTALLED_APP_MAX_ENTRIES;
        for (size_t index = 0; index < layout.installed_app_row_count; ++index)
        {
            layout.installed_app_rows[index] = reach_settings_rect(
                layout.installed_apps_viewport.x,
                layout.installed_apps_viewport.y + content_y -
                    reach_scroll_view_value_at(&model->installed_apps_scroll, layout.scroll_time),
                layout.installed_apps_viewport.width, row_height);
            float right = layout.installed_app_rows[index].x +
                          layout.installed_app_rows[index].width - 14.0f * scale;
            layout.installed_app_uninstall_buttons[index] = reach_settings_rect(
                right - uninstall_width,
                layout.installed_app_rows[index].y + (row_height - uninstall_height) * 0.5f,
                uninstall_width, uninstall_height);
            content_y += row_height + row_gap;
        }
        float base_height = content_y > 0.0f ? content_y - row_gap : 0.0f;
        layout.installed_apps_content_height = base_height;
        reach_settings_layout_scroll(&model->installed_apps_scroll, layout.installed_apps_viewport,
                                     layout.installed_apps_scrollbar_track,
                                     layout.installed_apps_content_height, 34.0f * scale,
                                     layout.scroll_time, &layout.installed_apps_scrollbar_thumb);
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
        model->top_bar_now_playing_picker_open)
    {
        float scrollbar_width = 6.0f * scale;
        float area_x = layout.content_title.x;
        float area_y = layout.content_title.y + layout.content_title.height + 12.0f * scale;
        float area_width = layout.content.width - 64.0f * scale - scrollbar_width;
        float header_height = 32.0f * scale;
        float back_width = 86.0f * scale;
        float header_gap = 10.0f * scale;
        layout.top_bar_now_playing_picker_back =
            reach_settings_rect(area_x, area_y, back_width, header_height);
        float search_x = area_x + back_width + header_gap;
        float search_width = area_width - back_width - header_gap;
        layout.top_bar_now_playing_picker_search_field = reach_settings_rect(
            search_x, area_y, search_width > 0.0f ? search_width : 0.0f, header_height);

        float summary_y = area_y + header_height + 12.0f * scale;
        layout.top_bar_now_playing_picker_summary =
            reach_settings_rect(area_x, summary_y, area_width, 16.0f * scale);
        float viewport_y = summary_y + 26.0f * scale;
        if (model->installed_apps_busy)
        {
            layout.top_bar_now_playing_picker_loader_bar =
                reach_settings_rect(area_x, viewport_y, area_width, 3.0f * scale);
            viewport_y += 3.0f * scale + 10.0f * scale;
        }
        float viewport_bottom = layout.content.y + layout.content.height - 22.0f * scale;
        layout.top_bar_now_playing_picker_viewport =
            reach_settings_rect(area_x, viewport_y, area_width,
                                viewport_bottom > viewport_y ? viewport_bottom - viewport_y : 0.0f);
        layout.top_bar_now_playing_picker_scrollbar_track = reach_settings_rect(
            layout.top_bar_now_playing_picker_viewport.x +
                layout.top_bar_now_playing_picker_viewport.width + 11.0f * scale,
            layout.top_bar_now_playing_picker_viewport.y, scrollbar_width,
            layout.top_bar_now_playing_picker_viewport.height);

        auto contains_ci = [](const uint16_t *haystack, const uint16_t *needle) -> int32_t
        {
            if (needle == nullptr || needle[0] == 0)
            {
                return 1;
            }
            if (haystack == nullptr || haystack[0] == 0)
            {
                return 0;
            }
            auto lower = [](uint16_t ch) -> uint16_t
            { return ch >= u'A' && ch <= u'Z' ? (uint16_t)(ch - u'A' + u'a') : ch; };
            for (size_t i = 0; haystack[i] != 0; ++i)
            {
                size_t j = 0;
                while (needle[j] != 0 && haystack[i + j] != 0 &&
                       lower(haystack[i + j]) == lower(needle[j]))
                {
                    ++j;
                }
                if (needle[j] == 0)
                {
                    return 1;
                }
            }
            return 0;
        };

        const uint16_t *query = model->top_bar_now_playing_picker_search_edit.text;
        float row_height = 64.0f * scale;
        float row_gap = 8.0f * scale;
        float select_height = 32.0f * scale;
        float select_width = 88.0f * scale;
        float content_y = 0.0f;
        float scroll_offset = reach_scroll_view_value_at(&model->top_bar_now_playing_picker_scroll,
                                                         layout.scroll_time);
        size_t total = model->installed_apps.count < REACH_INSTALLED_APP_MAX_ENTRIES
                           ? model->installed_apps.count
                           : REACH_INSTALLED_APP_MAX_ENTRIES;
        layout.top_bar_now_playing_picker_row_count = 0;
        for (size_t index = 0; index < total; ++index)
        {
            const reach_installed_app *entry = &model->installed_apps.entries[index];
            if (entry->app_user_model_id[0] == 0)
            {
                continue;
            }
            if (!contains_ci(entry->display_name, query) && !contains_ci(entry->publisher, query) &&
                !contains_ci(entry->app_user_model_id, query))
            {
                continue;
            }
            size_t row_index = layout.top_bar_now_playing_picker_row_count++;
            layout.top_bar_now_playing_picker_indices[row_index] = index;
            layout.top_bar_now_playing_picker_rows[row_index] = reach_settings_rect(
                layout.top_bar_now_playing_picker_viewport.x,
                layout.top_bar_now_playing_picker_viewport.y + content_y - scroll_offset,
                layout.top_bar_now_playing_picker_viewport.width, row_height);
            float right = layout.top_bar_now_playing_picker_rows[row_index].x +
                          layout.top_bar_now_playing_picker_rows[row_index].width - 14.0f * scale;
            layout.top_bar_now_playing_picker_buttons[row_index] =
                reach_settings_rect(right - select_width,
                                    layout.top_bar_now_playing_picker_rows[row_index].y +
                                        (row_height - select_height) * 0.5f,
                                    select_width, select_height);
            content_y += row_height + row_gap;
        }
        float base_height = content_y > 0.0f ? content_y - row_gap : 0.0f;
        layout.top_bar_now_playing_picker_content_height = base_height;
        reach_settings_layout_scroll(
            &model->top_bar_now_playing_picker_scroll, layout.top_bar_now_playing_picker_viewport,
            layout.top_bar_now_playing_picker_scrollbar_track,
            layout.top_bar_now_playing_picker_content_height, 34.0f * scale, layout.scroll_time,
            &layout.top_bar_now_playing_picker_scrollbar_thumb);
        return layout;
    }

    if (model != nullptr && (model->selected_page == REACH_SETTINGS_PAGE_THEME ||
                             model->selected_page == REACH_SETTINGS_PAGE_DESKTOP))
    {
        const bool desktop = model->selected_page == REACH_SETTINGS_PAGE_DESKTOP;
        reach_scroll_view *scroll = desktop ? &model->desktop_scroll : &model->theme_scroll;
        float area_x = layout.content_title.x;
        float viewport_y = layout.content_title.y + layout.content_title.height + 14.0f * scale;
        float viewport_bottom = layout.content.y + layout.content.height - 24.0f * scale;
        float scrollbar_width = 5.0f * scale;
        float area_width =
            layout.content.x + layout.content.width - 28.0f * scale - area_x - scrollbar_width;
        layout.page_viewport =
            reach_settings_rect(area_x, viewport_y, area_width,
                                viewport_bottom > viewport_y ? viewport_bottom - viewport_y : 0.0f);
        layout.page_scrollbar_track =
            reach_settings_rect(layout.page_viewport.x + layout.page_viewport.width + 8.0f * scale,
                                viewport_y, scrollbar_width, layout.page_viewport.height);
        float area_y = viewport_y - reach_scroll_view_value_at(scroll, layout.scroll_time);

        float card_height = 72.0f * scale;
        float card_spacing = 12.0f * scale;
        const float appearance_card_height =
            area_width >= REACH_SETTINGS_SELECTOR_WIDE_WIDTH * scale ? 76.0f * scale
                                                                     : 104.0f * scale;
        const auto section = [&](reach_rect_f32 &title, float y)
        {
            title = reach_settings_rect(area_x, y, area_width, 18.0f * scale);
            return y + 26.0f * scale;
        };
        reach_rect_f32 last_card = {};
        if (!desktop)
        {
            const float theme_card_y = area_y;
            const float theme_card_height = area_width >= REACH_SETTINGS_SELECTOR_WIDE_WIDTH * scale
                                                ? card_height
                                                : 104.0f * scale;
            reach_settings_layout_selector_card(
                &layout.theme_reach_card, &layout.theme_reach_title, &layout.theme_reach_subtitle,
                &layout.theme_reach_selector, &layout.theme_reach_icon, area_x, theme_card_y,
                area_width, theme_card_height, 176.0f, scale);

            float accent_card_y = theme_card_y + theme_card_height + card_spacing;
            float accent_selector_width =
                REACH_SETTINGS_ACCENT_SWATCH_PITCH * (REACH_ACCENT_PRESET_COUNT - 1) +
                REACH_SETTINGS_ACCENT_SWATCH_SIZE + REACH_SETTINGS_ACCENT_RING_INSET * 2.0f;
            reach_settings_layout_selector_card(
                &layout.theme_accent_card, &layout.theme_accent_title,
                &layout.theme_accent_subtitle, &layout.theme_accent_selector,
                &layout.theme_accent_icon, area_x, accent_card_y, area_width, theme_card_height,
                accent_selector_width, scale);
            float swatch_size = REACH_SETTINGS_ACCENT_SWATCH_SIZE * scale;
            for (size_t index = 0; index < REACH_ACCENT_PRESET_COUNT; ++index)
            {
                layout.theme_accent_swatches[index] = reach_settings_rect(
                    layout.theme_accent_selector.x + REACH_SETTINGS_ACCENT_RING_INSET * scale +
                        REACH_SETTINGS_ACCENT_SWATCH_PITCH * scale * (float)index,
                    layout.theme_accent_selector.y +
                        (layout.theme_accent_selector.height - swatch_size) * 0.5f,
                    swatch_size, swatch_size);
            }

            reach_settings_toggle_card_rects glass = {
                &layout.theme_glass_card, nullptr, &layout.theme_glass_title,
                &layout.theme_glass_subtitle, &layout.theme_glass_toggle};
            float glass_y = accent_card_y + theme_card_height + card_spacing;
            reach_settings_layout_toggle_card(&glass, area_x, glass_y, area_width, card_height,
                                              scale);

            reach_settings_toggle_card_rects font = {
                &layout.theme_font_card, &layout.theme_font_icon, &layout.theme_font_title,
                &layout.theme_font_subtitle, &layout.theme_font_toggle};
            const float font_y = glass_y + card_height + card_spacing;
            reach_settings_layout_toggle_card(&font, area_x, font_y, area_width, card_height,
                                              scale);
            const float appearance_y =
                section(layout.theme_windows_section_title, font_y + card_height + 18.0f * scale);
            reach_settings_layout_selector_card(
                &layout.theme_windows_system_card, &layout.theme_windows_system_title,
                &layout.theme_windows_system_subtitle, &layout.theme_windows_system_selector,
                nullptr, area_x, appearance_y, area_width, appearance_card_height,
                REACH_SETTINGS_SELECTOR_WIDTH, scale);
            reach_settings_layout_selector_card(
                &layout.theme_windows_app_card, &layout.theme_windows_app_title,
                &layout.theme_windows_app_subtitle, &layout.theme_windows_app_selector, nullptr,
                area_x, appearance_y + appearance_card_height + card_spacing, area_width,
                appearance_card_height, REACH_SETTINGS_SELECTOR_WIDTH, scale);

            last_card = layout.theme_windows_app_card;
        }
        else
        {
            const float desktop_y = section(layout.desktop_top_bar_section_title, area_y);
            reach_settings_layout_selector_card(
                &layout.top_bar_style_card, &layout.top_bar_style_title,
                &layout.top_bar_style_subtitle, &layout.top_bar_style_selector, nullptr, area_x,
                desktop_y, area_width, appearance_card_height, REACH_SETTINGS_SELECTOR_WIDTH,
                scale);
            reach_settings_layout_selector_card(
                &layout.top_bar_transparent_text_card, &layout.top_bar_transparent_text_title,
                &layout.top_bar_transparent_text_subtitle,
                &layout.top_bar_transparent_text_selector, nullptr, area_x,
                desktop_y + appearance_card_height + card_spacing, area_width,
                appearance_card_height, REACH_SETTINGS_SELECTOR_WIDTH, scale);
            reach_settings_toggle_card_rects auto_hide = {
                &layout.top_bar_auto_hide_card, nullptr, &layout.top_bar_auto_hide_title,
                &layout.top_bar_auto_hide_subtitle, &layout.top_bar_auto_hide_toggle};
            reach_settings_layout_toggle_card(&auto_hide, area_x,
                                              layout.top_bar_transparent_text_card.y +
                                                  layout.top_bar_transparent_text_card.height +
                                                  card_spacing,
                                              area_width, card_height, scale);
            reach_settings_toggle_card_rects push = {
                &layout.top_bar_push_card, nullptr, &layout.top_bar_push_title,
                &layout.top_bar_push_subtitle, &layout.top_bar_push_toggle};
            reach_settings_layout_toggle_card(&push, area_x,
                                              layout.top_bar_auto_hide_card.y +
                                                  layout.top_bar_auto_hide_card.height +
                                                  card_spacing,
                                              area_width, card_height, scale);
            const float np_y =
                layout.top_bar_push_card.y + layout.top_bar_push_card.height + card_spacing;
            const float np_card_height = 112.0f * scale;
            layout.top_bar_now_playing_target_card =
                reach_settings_rect(area_x, np_y, area_width, np_card_height);
            const float np_inset = 16.0f * scale;
            const float np_inner_width = area_width - np_inset * 2.0f;
            layout.top_bar_now_playing_target_title =
                reach_settings_rect(area_x + np_inset, np_y + 13.0f * scale,
                                    np_inner_width > 0.0f ? np_inner_width : 0.0f, 18.0f * scale);
            layout.top_bar_now_playing_target_subtitle =
                reach_settings_rect(area_x + np_inset, np_y + 33.0f * scale,
                                    np_inner_width > 0.0f ? np_inner_width : 0.0f, 28.0f * scale);
            const float np_control_y = np_y + 68.0f * scale;
            const float np_control_height = 32.0f * scale;
            const float np_picker_width = 132.0f * scale;
            const float np_control_gap = 8.0f * scale;
            layout.top_bar_now_playing_picker_button =
                reach_settings_rect(area_x + area_width - np_inset - np_picker_width, np_control_y,
                                    np_picker_width, np_control_height);
            const float np_field_width =
                layout.top_bar_now_playing_picker_button.x - np_control_gap - (area_x + np_inset);
            layout.top_bar_now_playing_target_field = reach_settings_rect(
                area_x + np_inset, np_control_y, np_field_width > 0.0f ? np_field_width : 0.0f,
                np_control_height);
            const float dock_y =
                section(layout.desktop_dock_section_title, np_y + np_card_height + 18.0f * scale);
            reach_settings_layout_selector_card(
                &layout.dock_position_card, &layout.dock_position_title,
                &layout.dock_position_subtitle, &layout.dock_position_selector, nullptr, area_x,
                dock_y, area_width, appearance_card_height, REACH_SETTINGS_SELECTOR_WIDTH, scale);
            reach_settings_layout_slider_card(&layout.dock_size, area_x,
                                              dock_y + appearance_card_height + card_spacing,
                                              area_width, appearance_card_height, scale);
            reach_settings_toggle_card_rects dock_auto_hide = {
                &layout.dock_auto_hide_card, nullptr, &layout.dock_auto_hide_title,
                &layout.dock_auto_hide_subtitle, &layout.dock_auto_hide_toggle};
            reach_settings_layout_toggle_card(&dock_auto_hide, area_x,
                                              layout.dock_size.card.y +
                                                  layout.dock_size.card.height + card_spacing,
                                              area_width, card_height, scale);
            reach_settings_toggle_card_rects dock_recycle_bin = {
                &layout.dock_recycle_bin_card, nullptr, &layout.dock_recycle_bin_title,
                &layout.dock_recycle_bin_subtitle, &layout.dock_recycle_bin_toggle};
            reach_settings_layout_toggle_card(&dock_recycle_bin, area_x,
                                              layout.dock_auto_hide_card.y +
                                                  layout.dock_auto_hide_card.height + card_spacing,
                                              area_width, card_height, scale);
            const float icons_y = section(layout.desktop_icons_section_title,
                                          layout.dock_recycle_bin_card.y +
                                              layout.dock_recycle_bin_card.height + 18.0f * scale);
            reach_settings_toggle_card_rects icons = {
                &layout.desktop_icons_card, nullptr, &layout.desktop_icons_title,
                &layout.desktop_icons_subtitle, &layout.desktop_icons_toggle};
            reach_settings_layout_toggle_card(&icons, area_x, icons_y, area_width, card_height,
                                              scale);
            reach_settings_layout_selector_card(
                &layout.desktop_icons_side_card, &layout.desktop_icons_side_title,
                &layout.desktop_icons_side_subtitle, &layout.desktop_icons_side_selector, nullptr,
                area_x, icons_y + card_height + card_spacing, area_width, appearance_card_height,
                176.0f, scale);
            const float notifications_y =
                section(layout.desktop_notifications_section_title,
                        layout.desktop_icons_side_card.y + appearance_card_height + 18.0f * scale);
            reach_settings_layout_notification_sound_card(
                &layout, reach_settings_model_notification_sound(model), area_x, notifications_y,
                area_width, scale);
            const float motion_y =
                section(layout.desktop_motion_section_title,
                        notifications_y + layout.notification_sound_card.height + 18.0f * scale);
            reach_settings_toggle_card_rects animations = {
                &layout.adaptive_animations_card, &layout.adaptive_animations_icon,
                &layout.adaptive_animations_title, &layout.adaptive_animations_subtitle,
                &layout.adaptive_animations_toggle};
            reach_settings_layout_toggle_card(&animations, area_x, motion_y, area_width,
                                              card_height + 16.0f * scale, scale);
            layout.adaptive_animations_subtitle.height = 32.0f * scale;
            last_card = layout.adaptive_animations_card;
        }
        layout.page_content_height = last_card.y + last_card.height +
                                     reach_scroll_view_value_at(scroll, layout.scroll_time) -
                                     viewport_y;
        reach_settings_layout_scroll(scroll, layout.page_viewport, layout.page_scrollbar_track,
                                     layout.page_content_height, 34.0f * scale, layout.scroll_time,
                                     &layout.page_scrollbar_thumb);
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_DISPLAY)
    {
        reach_settings_layout_night_light(&layout, model, scale);
        return layout;
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_WALLPAPER)
    {
        reach_settings_layout_wallpaper(&layout, model, scale);
        return layout;
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_WIFI)
    {
        reach_settings_layout_wifi(&layout, model, scale);
        return layout;
    }

    if (model != nullptr && model->selected_page == REACH_SETTINGS_PAGE_BLUETOOTH)
    {
        reach_settings_layout_bluetooth(&layout, model, scale);
        return layout;
    }

    if (model != nullptr && model->selected_page != REACH_SETTINGS_PAGE_UPDATE)
    {
        return layout;
    }

    float button_height = 34.0f * scale;
    float button_gap = 10.0f * scale;
    float refresh_width = 92.0f * scale;
    float install_width = 154.0f * scale;
    float restart_width = 122.0f * scale;

    float scrollbar_width = 5.0f * scale;
    float section_header_height = 18.0f * scale;
    float content_width = layout.content.width - 64.0f * scale - scrollbar_width;

    float reach_title_y = layout.content_title.y + layout.content_title.height + 14.0f * scale;
    layout.reach_section_title = reach_settings_rect(layout.content_title.x, reach_title_y,
                                                     content_width, section_header_height);
    float reach_row_y = reach_title_y + section_header_height + 6.0f * scale;
    float reach_row_height = 64.0f * scale;
    if (model != nullptr && model->reach_update_state == REACH_SETTINGS_REACH_UPDATE_AVAILABLE &&
        model->reach_update_info.release_notes[0] != 0)
    {
        reach_row_height += 20.0f * scale;
    }
    layout.reach_update_row =
        reach_settings_rect(layout.content_title.x, reach_row_y, content_width, reach_row_height);
    float reach_button_width = 128.0f * scale;
    float reach_button_height = 32.0f * scale;
    layout.reach_update_button =
        reach_settings_rect(layout.reach_update_row.x + layout.reach_update_row.width -
                                14.0f * scale - reach_button_width,
                            reach_row_y + (reach_row_height - reach_button_height) * 0.5f,
                            reach_button_width, reach_button_height);

    float section_bottom = reach_row_y + reach_row_height;
    const int32_t install_available =
        model != nullptr &&
        (model->install_uninstall_available != 0 || model->install_rollback_available != 0);
    if (install_available)
    {
        float install_card_height = 56.0f * scale;
        layout.install_card =
            reach_settings_rect(layout.content_title.x, section_bottom + 8.0f * scale,
                                content_width, install_card_height);
        float install_button_width = 128.0f * scale;
        float rollback_button_width = 112.0f * scale;
        float install_button_height = 32.0f * scale;
        float install_button_y =
            layout.install_card.y + (install_card_height - install_button_height) * 0.5f;
        float right_edge = layout.install_card.x + layout.install_card.width - 14.0f * scale;
        if (model->install_uninstall_available != 0)
        {
            float uninstall_x = right_edge - install_button_width;
            layout.install_uninstall_button = reach_settings_rect(
                uninstall_x, install_button_y, install_button_width, install_button_height);
            right_edge = uninstall_x - 8.0f * scale;
        }
        if (model->install_rollback_available != 0)
        {
            layout.install_rollback_button =
                reach_settings_rect(right_edge - rollback_button_width, install_button_y,
                                    rollback_button_width, install_button_height);
        }
        if (model->install_manage_status[0] != 0)
        {
            float status_x = layout.install_card.x + 58.0f * scale;
            float status_right = layout.install_card.x + layout.install_card.width - 14.0f * scale;
            if (layout.install_rollback_button.width > 0.0f)
                status_right = fminf(status_right, layout.install_rollback_button.x);
            if (layout.install_uninstall_button.width > 0.0f)
                status_right = fminf(status_right, layout.install_uninstall_button.x);
            float status_width = status_right - status_x - 12.0f * scale;
            if (status_width < 0.0f)
                status_width = 0.0f;
            layout.install_status = reach_settings_rect(
                status_x, layout.install_card.y + 30.0f * scale, status_width, 14.0f * scale);
        }
        section_bottom += 8.0f * scale + install_card_height;
    }

    float diagnostics_row_y = section_bottom + 8.0f * scale;
    float diagnostics_row_height = 56.0f * scale;
    layout.diagnostics_row = reach_settings_rect(layout.content_title.x, diagnostics_row_y,
                                                 content_width, diagnostics_row_height);
    layout.diagnostics_button = reach_settings_rect(
        layout.diagnostics_row.x + layout.diagnostics_row.width - 14.0f * scale -
            reach_button_width,
        diagnostics_row_y + (diagnostics_row_height - reach_button_height) * 0.5f,
        reach_button_width, reach_button_height);
    float clear_button_width = 76.0f * scale;
    layout.diagnostics_clear_button = reach_settings_rect(
        layout.diagnostics_button.x - 8.0f * scale - clear_button_width,
        diagnostics_row_y + (diagnostics_row_height - reach_button_height) * 0.5f,
        clear_button_width, reach_button_height);

    float diagnostics_bottom = diagnostics_row_y + diagnostics_row_height;
    if (model != nullptr && model->diagnostics_notice[0] != 0)
    {
        float notice_height = 14.0f * scale;
        layout.diagnostics_notice =
            reach_settings_rect(layout.content_title.x + 4.0f * scale,
                                diagnostics_row_y + diagnostics_row_height + 6.0f * scale,
                                content_width - 4.0f * scale, notice_height);
        diagnostics_bottom += notice_height + 6.0f * scale;
    }

    float retriever_y = diagnostics_bottom + 8.0f * scale;
    float retriever_row_height = 64.0f * scale;
    layout.retriever_card = reach_settings_rect(layout.content_title.x, retriever_y, content_width,
                                                retriever_row_height);
    float rescan_button_width = 92.0f * scale;
    float toggle_button_width = 40.0f * scale;
    float toggle_button_height = 22.0f * scale;
    layout.retriever_toggle = reach_settings_rect(
        layout.retriever_card.x + layout.retriever_card.width - 14.0f * scale - toggle_button_width,
        retriever_y + (retriever_row_height - toggle_button_height) * 0.5f, toggle_button_width,
        toggle_button_height);
    if (model != nullptr && model->retriever_installed && model->retriever_running)
    {
        layout.retriever_rescan_button =
            reach_settings_rect(layout.retriever_toggle.x - 8.0f * scale - rescan_button_width,
                                retriever_y + (retriever_row_height - 32.0f * scale) * 0.5f,
                                rescan_button_width, 32.0f * scale);
    }

    float windows_title_y = retriever_y + retriever_row_height + 16.0f * scale;
    layout.windows_section_title = reach_settings_rect(layout.content_title.x, windows_title_y,
                                                       content_width, section_header_height);

    float button_y = windows_title_y + section_header_height + 8.0f * scale;
    layout.update_refresh_button =
        reach_settings_rect(layout.content_title.x, button_y, refresh_width, button_height);
    layout.update_restart_button =
        reach_settings_rect(layout.content_title.x + content_width - restart_width, button_y,
                            restart_width, button_height);
    layout.update_install_button =
        reach_settings_rect(layout.update_restart_button.x - button_gap - install_width, button_y,
                            install_width, button_height);

    float viewport_y = button_y + button_height + 10.0f * scale;
    float viewport_bottom = layout.content.y + layout.content.height - 22.0f * scale;
    layout.update_viewport = reach_settings_rect(layout.content_title.x, viewport_y, content_width,
                                                 viewport_bottom - viewport_y);
    layout.update_scrollbar_track = reach_settings_rect(
        layout.update_viewport.x + layout.update_viewport.width + 11.0f * scale,
        layout.update_viewport.y, scrollbar_width, layout.update_viewport.height);

    float row_height = 68.0f * scale;
    float row_gap = 7.0f * scale;
    float section_title_height = 22.0f * scale;
    float section_gap = 14.0f * scale;
    float content_y = 0.0f;
    typedef int32_t (*section_matcher)(reach_windows_update_state);
    const section_matcher matchers[3] = {reach_settings_update_in_select_section,
                                         reach_settings_update_in_restart_section,
                                         reach_settings_update_in_failed_section};
    for (size_t section = 0; section < 3; ++section)
    {
        size_t section_count = 0;
        if (model != nullptr)
            for (size_t index = 0; index < model->update_list.count; ++index)
                if (matchers[section](model->update_list.updates[index].state))
                    ++section_count;
        if (section_count == 0)
            continue;

        if (content_y > 0.0f)
            content_y += section_gap;
        if (section != 0)
        {
            size_t section_index = layout.update_section_count++;
            layout.update_section_ids[section_index] = section;
            layout.update_section_titles[section_index] = reach_settings_rect(
                layout.update_viewport.x,
                layout.update_viewport.y + content_y -
                    (model != nullptr
                         ? reach_scroll_view_value_at(&model->update_scroll, layout.scroll_time)
                         : 0.0f),
                layout.update_viewport.width, section_title_height);
            content_y += section_title_height + 5.0f * scale;
        }

        for (size_t update_index = 0; model != nullptr && update_index < model->update_list.count;
             ++update_index)
        {
            if (!matchers[section](model->update_list.updates[update_index].state))
                continue;
            size_t row_index = layout.update_row_count++;
            layout.update_indices[row_index] = update_index;
            layout.update_rows[row_index] = reach_settings_rect(
                layout.update_viewport.x,
                layout.update_viewport.y + content_y -
                    reach_scroll_view_value_at(&model->update_scroll, layout.scroll_time),
                layout.update_viewport.width, row_height);
            float checkbox_size = 18.0f * scale;
            layout.update_checkboxes[row_index] = reach_settings_rect(
                layout.update_rows[row_index].x + 12.0f * scale,
                layout.update_rows[row_index].y + (row_height - checkbox_size) * 0.5f,
                checkbox_size, checkbox_size);
            content_y += row_height + row_gap;
        }
    }
    float base_content_height = content_y > 0.0f ? content_y - row_gap : 0.0f;
    float bottom_pad = 20.0f * scale;
    layout.update_content_height = base_content_height > layout.update_viewport.height
                                       ? base_content_height + bottom_pad
                                       : base_content_height;
    if (model != nullptr)
        reach_settings_layout_scroll(&model->update_scroll, layout.update_viewport,
                                     layout.update_scrollbar_track, layout.update_content_height,
                                     34.0f * scale, layout.scroll_time,
                                     &layout.update_scrollbar_thumb);
    return layout;
}

static int32_t reach_settings_rect_contains(reach_rect_f32 rect, float x, float y)
{
    return x >= rect.x && x <= rect.x + rect.width && y >= rect.y && y <= rect.y + rect.height;
}

static int32_t reach_settings_hit_test_wallpaper(const reach_settings_layout *layout, float x,
                                                 float y, reach_settings_hit_result *result)
{
    if (layout->wallpaper_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->wallpaper_scrollbar_track, x, y))
    {
        result->type = reach_settings_rect_contains(layout->wallpaper_scrollbar_thumb, x, y)
                           ? REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_THUMB
                           : REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_TRACK;
        return 1;
    }
    if (layout->wallpaper_viewport.width <= 0.0f ||
        !reach_settings_rect_contains(layout->wallpaper_viewport, x, y))
    {
        return 0;
    }
    if (reach_settings_rect_contains(layout->wallpaper_dismiss_button, x, y))
    {
        result->type = REACH_SETTINGS_HIT_WALLPAPER_DISMISS;
        return 1;
    }
    if (reach_settings_rect_contains(layout->wallpaper_add_button, x, y))
    {
        result->type = REACH_SETTINGS_HIT_WALLPAPER_BROWSE;
        return 1;
    }
    if (layout->wallpaper_same_card.width > 0.0f &&
        reach_settings_rect_contains(layout->wallpaper_same_card, x, y))
    {
        result->type = REACH_SETTINGS_HIT_WALLPAPER_SAME_TOGGLE;
        return 1;
    }
    const int32_t fit =
        layout->wallpaper_fit_selector.width > 0.0f
            ? reach_ui_segmented_control_index_at(layout->wallpaper_fit_selector,
                                                  REACH_SETTINGS_WALLPAPER_FIT_COUNT, x, y)
            : -1;
    if (fit >= 0)
    {
        result->type = REACH_SETTINGS_HIT_WALLPAPER_FIT;
        result->wallpaper_index = (size_t)fit;
        return 1;
    }
    for (size_t index = 0; index < REACH_WALLPAPER_COLOR_COUNT; ++index)
    {
        const reach_rect_f32 swatch = layout->wallpaper_color_swatches[index];
        if (swatch.width > 0.0f && reach_settings_rect_contains(swatch, x, y))
        {
            result->type = REACH_SETTINGS_HIT_WALLPAPER_COLOR;
            result->wallpaper_index = index;
            return 1;
        }
    }
    for (size_t index = 0; index < layout->wallpaper_monitor_count; ++index)
    {
        if (reach_settings_rect_contains(layout->wallpaper_monitors[index], x, y))
        {
            result->type = REACH_SETTINGS_HIT_WALLPAPER_MONITOR;
            result->wallpaper_index = index;
            return 1;
        }
    }
    for (size_t index = 0; index < layout->wallpaper_picture_count; ++index)
    {
        if (reach_settings_rect_contains(layout->wallpaper_pictures[index], x, y))
        {
            result->type =
                reach_settings_rect_contains(layout->wallpaper_remove_buttons[index], x, y)
                    ? REACH_SETTINGS_HIT_WALLPAPER_REMOVE
                    : REACH_SETTINGS_HIT_WALLPAPER_PICTURE;
            result->wallpaper_index = index;
            return 1;
        }
    }
    return 0;
}

reach_settings_hit_result reach_settings_hit_test(const reach_settings_layout *layout, float x,
                                                  float y)
{
    reach_settings_hit_result result = {};
    result.type = REACH_SETTINGS_HIT_NONE;
    result.page = REACH_SETTINGS_PAGE_WIFI;
    if (layout == nullptr)
    {
        return result;
    }

    if (layout->night_light_card.width > 0.0f)
    {
        if (reach_settings_rect_contains(layout->night_light_toggle_row, x, y))
        {
            result.type = REACH_SETTINGS_HIT_NIGHT_LIGHT_SCHEDULE_TOGGLE;
            return result;
        }
        for (int32_t time = 0; time < REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT; ++time)
        {
            const reach_settings_time_field_layout *field = &layout->night_light_times[time];
            const int32_t up = reach_settings_rect_contains(field->up, x, y);
            if (up || reach_settings_rect_contains(field->down, x, y))
            {
                result.type = REACH_SETTINGS_HIT_NIGHT_LIGHT_STEP;
                result.night_light_part = time * REACH_SETTINGS_TIME_PART_COUNT;
                result.night_light_step = up ? 1 : -1;
                return result;
            }
            if (reach_settings_rect_contains(field->field, x, y))
            {
                const int32_t part =
                    x < field->colon.x + field->colon.width * 0.5f   ? REACH_SETTINGS_TIME_HOUR
                    : x < field->parts[REACH_SETTINGS_TIME_PERIOD].x ? REACH_SETTINGS_TIME_MINUTE
                                                                     : REACH_SETTINGS_TIME_PERIOD;
                result.type = REACH_SETTINGS_HIT_NIGHT_LIGHT_PART;
                result.night_light_part = time * REACH_SETTINGS_TIME_PART_COUNT + part;
                return result;
            }
        }
    }

    if (reach_settings_hit_test_wallpaper(layout, x, y, &result))
    {
        return result;
    }

    if (layout->widget_reset.width > 0.0f)
    {
        if (reach_settings_rect_contains(layout->widget_reset, x, y))
        {
            result.type = REACH_SETTINGS_HIT_WIDGET_RESET;
            return result;
        }
        if (reach_settings_rect_contains(layout->widget_free_size_control, x, y))
        {
            result.type = REACH_SETTINGS_HIT_WIDGET_FREE_SIZE_TOGGLE;
            return result;
        }
        for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
        {
            if (reach_settings_rect_contains(layout->widget_glass_controls[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_WIDGET_GLASS_TOGGLE;
                result.widget_index = index;
                return result;
            }
            if (reach_settings_rect_contains(layout->widget_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_WIDGET_CHECKBOX;
                result.widget_index = index;
                return result;
            }
        }
    }
    if (reach_settings_rect_contains(layout->close_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_CLOSE;
        return result;
    }
    if (reach_settings_rect_contains(layout->minimize_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_MINIMIZE;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_refresh_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_UPDATE_REFRESH;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_install_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_UPDATE_INSTALL;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_restart_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_UPDATE_RESTART;
        return result;
    }
    if (layout->reach_update_button.width > 0.0f &&
        reach_settings_rect_contains(layout->reach_update_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_REACH_UPDATE;
        return result;
    }
    if (layout->retriever_toggle.width > 0.0f &&
        reach_settings_rect_contains(layout->retriever_toggle, x, y))
    {
        result.type = REACH_SETTINGS_HIT_RETRIEVER_TOGGLE;
        return result;
    }
    if (layout->retriever_rescan_button.width > 0.0f &&
        reach_settings_rect_contains(layout->retriever_rescan_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_RETRIEVER_RESCAN;
        return result;
    }
    if (layout->install_uninstall_button.width > 0.0f &&
        reach_settings_rect_contains(layout->install_uninstall_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_INSTALL_UNINSTALL;
        return result;
    }
    if (layout->install_rollback_button.width > 0.0f &&
        reach_settings_rect_contains(layout->install_rollback_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_INSTALL_ROLLBACK;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_THUMB;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_TRACK;
        return result;
    }
    if (reach_settings_rect_contains(layout->update_viewport, x, y))
    {
        for (size_t index = 0; index < layout->update_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->update_checkboxes[index], x, y) ||
                reach_settings_rect_contains(layout->update_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_UPDATE_CHECKBOX;
                result.update_index = layout->update_indices[index];
                return result;
            }
        }
    }
    if (layout->diagnostics_clear_button.width > 0.0f &&
        reach_settings_rect_contains(layout->diagnostics_clear_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_DIAGNOSTICS_CLEAR;
        return result;
    }
    if (layout->diagnostics_button.width > 0.0f &&
        reach_settings_rect_contains(layout->diagnostics_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN;
        return result;
    }
    if (layout->power_apply_button.width > 0.0f &&
        reach_settings_rect_contains(layout->power_apply_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_POWER_APPLY;
        return result;
    }
    for (size_t timer = 0; timer < REACH_SETTINGS_POWER_TIMER_COUNT; ++timer)
    {
        const reach_rect_f32 toggle = layout->power_wait_toggles[timer];
        const reach_rect_f32 toggle_label = layout->power_wait_labels[timer];
        if (toggle.width > 0.0f && (reach_settings_rect_contains(toggle, x, y) ||
                                    reach_settings_rect_contains(toggle_label, x, y)))
        {
            result.type = REACH_SETTINGS_HIT_POWER_WAIT_TOGGLE;
            result.power_timer = timer;
            return result;
        }
    }
    for (size_t timer = 0; timer < REACH_SETTINGS_POWER_TIMER_COUNT; ++timer)
    {
        for (size_t option = 0; option < REACH_SETTINGS_POWER_OPTION_COUNT; ++option)
        {
            const reach_rect_f32 pill = layout->power_options[timer][option];
            if (pill.width > 0.0f && reach_settings_rect_contains(pill, x, y))
            {
                result.type = REACH_SETTINGS_HIT_POWER_OPTION;
                result.power_timer = timer;
                result.power_option = option;
                if (option == REACH_SETTINGS_POWER_CUSTOM_OPTION)
                {
                    result.power_custom_field =
                        x >= layout->power_custom_fields[timer][REACH_SETTINGS_POWER_FIELD_MINUTES]
                                    .x
                            ? REACH_SETTINGS_POWER_FIELD_MINUTES
                            : REACH_SETTINGS_POWER_FIELD_HOURS;
                }
                return result;
            }
        }
    }
    if (layout->page_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->page_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_PAGE_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->page_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->page_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_PAGE_SCROLLBAR_TRACK;
        return result;
    }
    int32_t page_pointer = layout->page_viewport.width > 0.0f &&
                           reach_settings_rect_contains(layout->page_viewport, x, y);
    if (page_pointer)
    {
        if (layout->desktop_icons_card.width > 0.0f &&
            reach_settings_rect_contains(layout->desktop_icons_card, x, y))
        {
            result.type = REACH_SETTINGS_HIT_DESKTOP_ICONS_TOGGLE;
            return result;
        }
        const int32_t side_option =
            reach_ui_segmented_control_index_at(layout->desktop_icons_side_selector, 2, x, y);
        if (side_option >= 0)
        {
            result.type = REACH_SETTINGS_HIT_DESKTOP_ICONS_SIDE;
            result.desktop_icons_side = (reach_config_desktop_icons_side)side_option;
            return result;
        }
        const int32_t dock_position_option =
            reach_ui_segmented_control_index_at(layout->dock_position_selector, 3, x, y);
        if (dock_position_option >= 0)
        {
            result.type = REACH_SETTINGS_HIT_DOCK_POSITION;
            result.dock_position = (reach_config_dock_position)dock_position_option;
            return result;
        }
    }
    const struct
    {
        reach_rect_f32 card;
        reach_rect_f32 toggle;
        reach_settings_hit_type type;
    } theme_cards[] = {
        {layout->adaptive_animations_card, layout->adaptive_animations_toggle,
         REACH_SETTINGS_HIT_ADAPTIVE_ANIMATIONS_TOGGLE},
        {layout->theme_font_card, layout->theme_font_toggle, REACH_SETTINGS_HIT_THEME_FONT_TOGGLE},
        {layout->theme_glass_card, layout->theme_glass_toggle,
         REACH_SETTINGS_HIT_THEME_GLASS_TOGGLE},
    };
    for (size_t index = 0; index < sizeof(theme_cards) / sizeof(theme_cards[0]); ++index)
    {
        if (page_pointer && theme_cards[index].toggle.width > 0.0f &&
            (reach_settings_rect_contains(theme_cards[index].toggle, x, y) ||
             reach_settings_rect_contains(theme_cards[index].card, x, y)))
        {
            result.type = theme_cards[index].type;
            return result;
        }
    }
    int32_t option =
        page_pointer ? reach_ui_segmented_control_index_at(layout->theme_reach_selector, 2, x, y)
                     : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_THEME_REACH;
        result.theme_light = option == 1;
        return result;
    }
    for (size_t index = 0; page_pointer && index < REACH_ACCENT_PRESET_COUNT; ++index)
    {
        reach_rect_f32 swatch = layout->theme_accent_swatches[index];
        float margin = (REACH_SETTINGS_ACCENT_SWATCH_PITCH - REACH_SETTINGS_ACCENT_SWATCH_SIZE) *
                       0.5f * swatch.width / REACH_SETTINGS_ACCENT_SWATCH_SIZE;
        reach_rect_f32 target = {swatch.x - margin, layout->theme_accent_selector.y,
                                 swatch.width + margin * 2.0f,
                                 layout->theme_accent_selector.height};
        if (swatch.width > 0.0f && reach_settings_rect_contains(target, x, y))
        {
            result.type = REACH_SETTINGS_HIT_THEME_ACCENT;
            result.accent_preset = (int32_t)index;
            return result;
        }
    }
    if (page_pointer && layout->top_bar_auto_hide_toggle.width > 0.0f &&
        (reach_settings_rect_contains(layout->top_bar_auto_hide_toggle, x, y) ||
         reach_settings_rect_contains(layout->top_bar_auto_hide_card, x, y)))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_AUTO_HIDE_TOGGLE;
        return result;
    }
    if (page_pointer && layout->top_bar_push_toggle.width > 0.0f &&
        (reach_settings_rect_contains(layout->top_bar_push_toggle, x, y) ||
         reach_settings_rect_contains(layout->top_bar_push_card, x, y)))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_PUSH_TOGGLE;
        return result;
    }
    if (page_pointer && layout->notification_sound_play_button.width > 0.0f &&
        reach_settings_rect_contains(layout->notification_sound_play_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_NOTIFICATION_SOUND_PLAY;
        return result;
    }
    if (page_pointer && layout->notification_sound_browse_button.width > 0.0f &&
        reach_settings_rect_contains(layout->notification_sound_browse_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_NOTIFICATION_SOUND_BROWSE;
        return result;
    }

    if (page_pointer && reach_settings_rect_contains(layout->dock_size.slider, x, y))
    {
        result.type = REACH_SETTINGS_HIT_DOCK_SIZE;
        return result;
    }
    if (page_pointer && layout->dock_auto_hide_toggle.width > 0.0f &&
        (reach_settings_rect_contains(layout->dock_auto_hide_toggle, x, y) ||
         reach_settings_rect_contains(layout->dock_auto_hide_card, x, y)))
    {
        result.type = REACH_SETTINGS_HIT_DOCK_AUTO_HIDE_TOGGLE;
        return result;
    }
    if (page_pointer && layout->dock_recycle_bin_toggle.width > 0.0f &&
        (reach_settings_rect_contains(layout->dock_recycle_bin_toggle, x, y) ||
         reach_settings_rect_contains(layout->dock_recycle_bin_card, x, y)))
    {
        result.type = REACH_SETTINGS_HIT_DOCK_RECYCLE_BIN_TOGGLE;
        return result;
    }

    option = page_pointer
                 ? reach_ui_segmented_control_index_at(layout->top_bar_style_selector,
                                                       REACH_SETTINGS_SELECTOR_ITEM_COUNT, x, y)
                 : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_STYLE;
        result.top_bar_style = (reach_config_top_bar_style)option;
        return result;
    }
    option = page_pointer
                 ? reach_ui_segmented_control_index_at(layout->top_bar_transparent_text_selector,
                                                       REACH_SETTINGS_SELECTOR_ITEM_COUNT, x, y)
                 : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_TRANSPARENT_TEXT;
        result.top_bar_transparent_text = (reach_config_top_bar_transparent_text)option;
        return result;
    }
    option = page_pointer
                 ? reach_ui_segmented_control_index_at(layout->notification_sound_selector,
                                                       REACH_SETTINGS_SELECTOR_ITEM_COUNT, x, y)
                 : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_NOTIFICATION_SOUND;
        result.notification_sound = (reach_config_notification_sound)option;
        return result;
    }
    option = page_pointer
                 ? reach_ui_segmented_control_index_at(layout->theme_windows_system_selector,
                                                       REACH_SETTINGS_SELECTOR_ITEM_COUNT, x, y)
                 : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_THEME_WINDOWS_SYSTEM_THEME;
        result.theme_preference = (reach_config_theme_preference)option;
        return result;
    }
    option = page_pointer
                 ? reach_ui_segmented_control_index_at(layout->theme_windows_app_selector,
                                                       REACH_SETTINGS_SELECTOR_ITEM_COUNT, x, y)
                 : -1;
    if (option >= 0)
    {
        result.type = REACH_SETTINGS_HIT_THEME_WINDOWS_APP_THEME;
        result.theme_preference = (reach_config_theme_preference)option;
        return result;
    }
    if (layout->top_bar_now_playing_picker_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->top_bar_now_playing_picker_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_TRACK;
        return result;
    }
    if (layout->top_bar_now_playing_picker_back.width > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_back, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_BACK;
        return result;
    }
    if (layout->top_bar_now_playing_picker_search_field.width > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_search_field, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SEARCH;
        return result;
    }
    if (layout->top_bar_now_playing_picker_viewport.width > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_viewport, x, y))
    {
        for (size_t index = 0; index < layout->top_bar_now_playing_picker_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->top_bar_now_playing_picker_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT;
                result.installed_app_index = layout->top_bar_now_playing_picker_indices[index];
                return result;
            }
        }
    }
    if (page_pointer && layout->top_bar_now_playing_picker_button.width > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_picker_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_OPEN;
        return result;
    }
    if (page_pointer && layout->top_bar_now_playing_target_field.width > 0.0f &&
        reach_settings_rect_contains(layout->top_bar_now_playing_target_field, x, y))
    {
        result.type = REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_TARGET;
        return result;
    }
    if (layout->account_password_button.width > 0.0f &&
        reach_settings_rect_contains(layout->account_password_button, x, y))
    {
        result.type = REACH_SETTINGS_HIT_ACCOUNT_PASSWORD;
        return result;
    }
    for (size_t field = 0; field < REACH_SETTINGS_ACCOUNT_FIELD_COUNT; ++field)
    {
        const reach_rect_f32 field_rect = layout->account_password_fields[field];
        if (field_rect.width > 0.0f && reach_settings_rect_contains(field_rect, x, y))
        {
            result.type = REACH_SETTINGS_HIT_ACCOUNT_PASSWORD_FIELD;
            result.account_field = field;
            return result;
        }
    }
    if (layout->startup_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->startup_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->startup_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->startup_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_TRACK;
        return result;
    }
    if (reach_settings_rect_contains(layout->startup_viewport, x, y))
    {
        for (size_t index = 0; index < layout->startup_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->startup_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_STARTUP_TOGGLE;
                result.startup_index = index;
                return result;
            }
        }
    }

    if (layout->installed_apps_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->installed_apps_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->installed_apps_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->installed_apps_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_TRACK;
        return result;
    }
    if (reach_settings_rect_contains(layout->installed_apps_viewport, x, y))
    {
        for (size_t index = 0; index < layout->installed_app_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->installed_app_uninstall_buttons[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_APPLICATION_UNINSTALL;
                result.installed_app_index = index;
                return result;
            }
        }
    }

    const struct
    {
        reach_rect_f32 rect;
        reach_settings_hit_type type;
    } wifi_controls[] = {
        {layout->wifi_radio_toggle, REACH_SETTINGS_HIT_WIFI_RADIO_TOGGLE},
        {layout->wifi_scan_button, REACH_SETTINGS_HIT_WIFI_SCAN},
        {layout->wifi_add_button, REACH_SETTINGS_HIT_WIFI_ADD},
        {layout->wifi_known_button, REACH_SETTINGS_HIT_WIFI_KNOWN},
        {layout->wifi_back_button, REACH_SETTINGS_HIT_WIFI_BACK},
        {layout->wifi_key_field, REACH_SETTINGS_HIT_WIFI_KEY_FIELD},
        {layout->wifi_show_button, REACH_SETTINGS_HIT_WIFI_SHOW_KEY},
        {layout->wifi_auto_toggle, REACH_SETTINGS_HIT_WIFI_AUTO_TOGGLE},
        {layout->wifi_connect_button, REACH_SETTINGS_HIT_WIFI_CONNECT},
        {layout->wifi_disconnect_button, REACH_SETTINGS_HIT_WIFI_DISCONNECT},
        {layout->wifi_forget_button, REACH_SETTINGS_HIT_WIFI_FORGET},
    };
    for (size_t index = 0; index < sizeof(wifi_controls) / sizeof(wifi_controls[0]); ++index)
    {
        if (wifi_controls[index].rect.width > 0.0f &&
            reach_settings_rect_contains(wifi_controls[index].rect, x, y))
        {
            result.type = wifi_controls[index].type;
            return result;
        }
    }
    int32_t wifi_add_form_visible =
        layout->wifi_add_row.height > 0.0f &&
        layout->wifi_add_clip.height >= layout->wifi_add_row.height * 0.99f;
    if (wifi_add_form_visible)
    {
        const struct
        {
            reach_rect_f32 rect;
            reach_settings_hit_type type;
        } wifi_add_controls[] = {
            {layout->wifi_add_name_field, REACH_SETTINGS_HIT_WIFI_ADD_NAME_FIELD},
            {layout->wifi_add_key_field, REACH_SETTINGS_HIT_WIFI_ADD_KEY_FIELD},
            {layout->wifi_add_show_button, REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY},
            {layout->wifi_add_auto_toggle, REACH_SETTINGS_HIT_WIFI_ADD_AUTO_TOGGLE},
            {layout->wifi_add_submit_button, REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT},
        };
        for (size_t index = 0; index < sizeof(wifi_add_controls) / sizeof(wifi_add_controls[0]);
             ++index)
        {
            if (wifi_add_controls[index].rect.width > 0.0f &&
                reach_settings_rect_contains(wifi_add_controls[index].rect, x, y))
            {
                result.type = wifi_add_controls[index].type;
                return result;
            }
        }
        for (size_t option = 0; option < REACH_SETTINGS_WIFI_SECURITY_OPTION_COUNT; ++option)
        {
            if (layout->wifi_add_security_options[option].width > 0.0f &&
                reach_settings_rect_contains(layout->wifi_add_security_options[option], x, y))
            {
                result.type = REACH_SETTINGS_HIT_WIFI_ADD_SECURITY;
                result.wifi_security_option = option;
                return result;
            }
        }
    }
    if (layout->wifi_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->wifi_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_WIFI_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->wifi_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->wifi_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_WIFI_SCROLLBAR_TRACK;
        return result;
    }
    if (layout->wifi_viewport.width > 0.0f &&
        reach_settings_rect_contains(layout->wifi_viewport, x, y))
    {
        if (layout->wifi_add_clip.width > 0.0f &&
            reach_settings_rect_contains(layout->wifi_add_clip, x, y))
        {
            result.type = REACH_SETTINGS_HIT_WIFI_ADD;
            return result;
        }
        for (size_t index = 0; index < layout->wifi_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->wifi_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_WIFI_ROW;
                result.wifi_index = layout->wifi_row_indices[index];
                return result;
            }
        }
    }

    const struct
    {
        reach_rect_f32 rect;
        reach_settings_hit_type type;
    } bluetooth_controls[] = {
        {layout->bluetooth_radio_toggle, REACH_SETTINGS_HIT_BLUETOOTH_RADIO_TOGGLE},
        {layout->bluetooth_scan_button, REACH_SETTINGS_HIT_BLUETOOTH_SCAN},
        {layout->bluetooth_action_button, REACH_SETTINGS_HIT_BLUETOOTH_ACTION},
        {layout->bluetooth_pin_accept_button, REACH_SETTINGS_HIT_BLUETOOTH_PIN_ACCEPT},
        {layout->bluetooth_pin_reject_button, REACH_SETTINGS_HIT_BLUETOOTH_PIN_REJECT},
    };
    for (size_t index = 0; index < sizeof(bluetooth_controls) / sizeof(bluetooth_controls[0]);
         ++index)
    {
        if (bluetooth_controls[index].rect.width > 0.0f &&
            reach_settings_rect_contains(bluetooth_controls[index].rect, x, y))
        {
            result.type = bluetooth_controls[index].type;
            return result;
        }
    }
    if (layout->bluetooth_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->bluetooth_scrollbar_thumb, x, y))
    {
        result.type = REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_THUMB;
        return result;
    }
    if (layout->bluetooth_scrollbar_thumb.height > 0.0f &&
        reach_settings_rect_contains(layout->bluetooth_scrollbar_track, x, y))
    {
        result.type = REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_TRACK;
        return result;
    }
    if (layout->bluetooth_viewport.width > 0.0f &&
        reach_settings_rect_contains(layout->bluetooth_viewport, x, y))
    {
        for (size_t index = 0; index < layout->bluetooth_row_count; ++index)
        {
            if (reach_settings_rect_contains(layout->bluetooth_rows[index], x, y))
            {
                result.type = REACH_SETTINGS_HIT_BLUETOOTH_ROW;
                result.bluetooth_index = layout->bluetooth_row_indices[index];
                return result;
            }
        }
    }

    size_t nav_count = 0;
    const reach_settings_nav_item *items = reach_settings_nav_items(&nav_count);

    for (size_t index = 0; index < layout->nav_item_count &&
                           index < REACH_SETTINGS_NAV_ITEM_COUNT && index < nav_count;
         ++index)
    {
        if (reach_settings_rect_contains(layout->nav_items[index].bounds, x, y))
        {
            result.type = REACH_SETTINGS_HIT_NAV_ITEM;
            result.page = items[index].page;
            return result;
        }
    }
    return result;
}

static reach_scroll_view *reach_settings_model_scrolls(reach_settings_model *model, size_t index)
{
    reach_scroll_view *scrolls[] = {
        &model->update_scroll, &model->startup_scroll,   &model->installed_apps_scroll,
        &model->theme_scroll,  &model->desktop_scroll,   &model->top_bar_now_playing_picker_scroll,
        &model->wifi_scroll,   &model->bluetooth_scroll, &model->wallpaper_scroll};
    return index < sizeof(scrolls) / sizeof(scrolls[0]) ? scrolls[index] : nullptr;
}

int32_t reach_settings_model_advance_scroll(reach_settings_model *model, double now_seconds)
{
    int32_t changed = 0;
    for (size_t index = 0; model != nullptr && reach_settings_model_scrolls(model, index); ++index)
        changed |=
            reach_scroll_view_advance(reach_settings_model_scrolls(model, index), now_seconds);
    return changed;
}

int32_t reach_settings_model_scroll_pending(const reach_settings_model *model)
{
    reach_settings_model *scrolls = const_cast<reach_settings_model *>(model);
    for (size_t index = 0; model != nullptr && reach_settings_model_scrolls(scrolls, index);
         ++index)
        if (reach_scroll_view_pending(reach_settings_model_scrolls(scrolls, index)))
            return 1;
    return 0;
}

reach_scroll_view *reach_settings_model_scroll_for_hit(reach_settings_model *model,
                                                       int32_t hit_type)
{
    if (model == nullptr)
        return nullptr;
    switch (hit_type)
    {
    case REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_THUMB:
        return &model->update_scroll;
    case REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_THUMB:
        return &model->startup_scroll;
    case REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_THUMB:
        return &model->installed_apps_scroll;
    case REACH_SETTINGS_HIT_PAGE_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_PAGE_SCROLLBAR_THUMB:
        return model->selected_page == REACH_SETTINGS_PAGE_DESKTOP ? &model->desktop_scroll
                                                                   : &model->theme_scroll;
    case REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_THUMB:
        return &model->top_bar_now_playing_picker_scroll;
    case REACH_SETTINGS_HIT_WIFI_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_WIFI_SCROLLBAR_THUMB:
        return &model->wifi_scroll;
    case REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_THUMB:
        return &model->bluetooth_scroll;
    case REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_THUMB:
        return &model->wallpaper_scroll;
    default:
        return nullptr;
    }
}

reach_scroll_view *reach_settings_model_dragging_scroll(reach_settings_model *model)
{
    for (size_t index = 0; model != nullptr && reach_settings_model_scrolls(model, index); ++index)
        if (reach_scroll_view_dragging(reach_settings_model_scrolls(model, index)))
            return reach_settings_model_scrolls(model, index);
    return nullptr;
}
