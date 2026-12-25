#ifndef REACH_FEATURES_SETTINGS_PAGES_INTERNAL_H
#define REACH_FEATURES_SETTINGS_PAGES_INTERNAL_H

#include "reach/apps/settings/settings.h"

#include "reach/core/theme.h"
#include "reach/support/motion.h"
#include "reach/core/motion_presets.h"

#include <math.h>

struct reach_settings_widget_section
{
    const char16_t *title;
    size_t widgets[REACH_MAX_DESKTOP_WIDGETS];
    size_t count;
};

static constexpr reach_settings_widget_section
    reach_settings_widget_sections[REACH_SETTINGS_WIDGET_SECTION_COUNT] = {
        {u"Time", {REACH_WIDGET_CLOCK, REACH_WIDGET_ANALOG_TIME, REACH_WIDGET_SQUARE_TIME}, 3},
        {u"Activity", {REACH_WIDGET_SYSTEM, REACH_WIDGET_NOW_PLAYING}, 2},
        {u"Planning", {REACH_WIDGET_CALENDAR, REACH_WIDGET_STOPWATCH, REACH_WIDGET_POMODORO}, 3},
};

static constexpr const char16_t *reach_settings_widget_descriptions[REACH_MAX_DESKTOP_WIDGETS] = {
    u"Digital time and date",    u"CPU, memory and network",        u"Media controls and artwork",
    u"Month at a glance",        u"Start, pause and lap",           u"Focus and break timer",
    u"Round dial with numerals", u"Square dial with four numerals",
};

static constexpr bool reach_settings_widget_sections_complete()
{
    size_t seen[REACH_MAX_DESKTOP_WIDGETS] = {};
    for (const auto &section : reach_settings_widget_sections)
        for (size_t entry = 0; entry < section.count; ++entry)
            ++seen[section.widgets[entry]];
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
        if (seen[index] != 1 || reach_settings_widget_descriptions[index] == nullptr)
            return false;
    return true;
}

static_assert(reach_settings_widget_sections_complete(),
              "every desktop widget belongs to exactly one settings section and has a description");

static inline void reach_settings_scroll_init(reach_scroll_view *view)
{
    reach_scroll_view_config config = {};
    config.unit = 1.0f;
    reach_scroll_view_init(view, &config);
}

static inline void reach_settings_scroll_to_top(reach_scroll_view *view)
{
    (void)reach_scroll_view_set_position(view, 0.0f);
    (void)reach_scroll_view_sync(view, REACH_SCROLL_VIEW_SET, reach_motion_now_seconds());
}

static inline void reach_settings_layout_scroll(reach_scroll_view *view, reach_rect_f32 viewport,
                                                reach_rect_f32 track, float content_height,
                                                float minimum_thumb, double now_seconds,
                                                reach_rect_f32 *out_thumb)
{
    reach_scroll_view_config config = view->config;
    config.minimum_thumb = minimum_thumb;
    reach_scroll_view_configure(view, &config);
    reach_scroll_view_set_extents(view, content_height, viewport.height);
    reach_scroll_view_set_frame(view, viewport, track);
    (void)reach_scroll_view_sync(view, REACH_SCROLL_VIEW_WHEEL, now_seconds);
    *out_thumb = reach_scroll_view_thumb_at(view, now_seconds);
}

static inline reach_motion_spec reach_settings_motion_preset(reach_motion_preset preset)
{
    return reach_motion_preset_spec(preset);
}

static inline void reach_settings_animate_at(reach_motion *motion, float target,
                                             reach_motion_preset preset, double now_seconds)
{
    reach_motion_animate_spec_to_at(motion, target, reach_settings_motion_preset(preset),
                                    now_seconds);
}

static inline void reach_settings_animate(reach_motion *motion, float target,
                                          reach_motion_preset preset)
{
    reach_settings_animate_at(motion, target, preset, reach_motion_now_seconds());
}

static inline int32_t reach_settings_same_row_epoch(const reach_motion &a, const reach_motion &b)
{
    const float span_a = a.to - a.from;
    const float span_b = b.to - b.from;
    if (fabsf(span_a) <= 0.0001f || fabsf(span_b) <= 0.0001f || a.repeating || b.repeating ||
        a.has_mapping || b.has_mapping || a.has_limits || b.has_limits)
    {
        return 0;
    }
    if (a.started_seconds != b.started_seconds || a.duration_seconds != b.duration_seconds ||
        a.easing != b.easing || a.spring_response != b.spring_response ||
        a.spring_damping != b.spring_damping || a.spring_brake_seconds != b.spring_brake_seconds)
    {
        return 0;
    }
    const float vel_a = a.spring_velocity / span_a;
    const float vel_b = b.spring_velocity / span_b;
    return fabsf(vel_a - vel_b) <= 0.0001f;
}

static inline int32_t reach_settings_row_motions_gpu_progress(const reach_motion *motions,
                                                              size_t count, double now_seconds,
                                                              reach_motion *out_progress,
                                                              double *out_deadline)
{
    size_t canonical = count;
    for (size_t index = 0; index < count; ++index)
    {
        if (!reach_motion_active_at(&motions[index], now_seconds))
        {
            continue;
        }
        if (canonical == count)
        {
            canonical = index;
        }
        if (!reach_settings_same_row_epoch(motions[canonical], motions[index]))
        {
            return -1;
        }
    }
    if (canonical == count)
    {
        return 0;
    }
    const reach_motion &base = motions[canonical];
    const float span = base.to - base.from;
    reach_motion p = reach_motion_affine(&base, 1.0f / span, -base.from / span);
    float p_min = 0.0f, p_max = 0.0f;
    if (reach_motion_range(&p, &p_min, &p_max) != REACH_OK || p_min < -0.0001f || p_max > 1.0001f)
    {
        return -1;
    }
    if (out_progress != nullptr)
    {
        *out_progress = p;
    }
    if (out_deadline != nullptr)
    {
        *out_deadline = reach_motion_deadline(&base);
    }
    return 1;
}

static inline int32_t reach_settings_settle_expired_motions(reach_motion *motions, size_t count,
                                                            double now_seconds)
{
    int32_t settled = 0;
    for (size_t index = 0; index < count; ++index)
    {
        if (reach_motion_pending(&motions[index]) &&
            !reach_motion_active_at(&motions[index], now_seconds))
        {
            reach_motion_set(&motions[index], motions[index].to);
            settled = 1;
        }
    }
    return settled;
}

static inline int32_t reach_settings_advance_motions(reach_motion *motions, size_t count,
                                                     double now_seconds)
{
    int32_t pending = 0;
    for (size_t index = 0; index < count; ++index)
        pending |= reach_motion_advance_at(&motions[index], now_seconds);
    return pending;
}

static inline int32_t reach_settings_motions_pending(const reach_motion *motions, size_t count)
{
    for (size_t index = 0; index < count; ++index)
        if (reach_motion_pending(&motions[index]))
            return 1;
    return 0;
}

const uint16_t *reach_settings_wifi_page_title(void);
const uint16_t *reach_settings_bluetooth_page_title(void);
const uint16_t *reach_settings_account_page_title(void);
const uint16_t *reach_settings_startup_apps_page_title(void);
const uint16_t *reach_settings_power_sleep_page_title(void);
const uint16_t *reach_settings_display_page_title(void);
const uint16_t *reach_settings_update_page_title(void);

const uint16_t *reach_settings_wifi_page_placeholder(void);
const uint16_t *reach_settings_bluetooth_page_placeholder(void);
const uint16_t *reach_settings_account_page_placeholder(void);
const uint16_t *reach_settings_startup_apps_page_placeholder(void);
const uint16_t *reach_settings_installed_apps_page_title(void);
const uint16_t *reach_settings_installed_apps_page_placeholder(void);
const uint16_t *reach_settings_power_sleep_page_placeholder(void);
const uint16_t *reach_settings_theme_page_title(void);

typedef struct reach_settings_power_row_style
{
    uint32_t icon_id;
    const uint16_t *title;
    const uint16_t *subtitle;
} reach_settings_power_row_style;

const reach_settings_power_row_style *reach_settings_power_row_styles(void);

int32_t reach_settings_wifi_row_needs_key_form(const reach_settings_model *model, size_t index);
int32_t reach_settings_bluetooth_row_is_pairing(const reach_settings_model *model, size_t index);
#endif
