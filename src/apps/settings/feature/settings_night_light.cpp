#include "settings_pages_internal.h"

static constexpr int32_t REACH_SETTINGS_MINUTES_PER_HOUR = 60;
static constexpr int32_t REACH_SETTINGS_NOON = REACH_CONFIG_MINUTES_PER_DAY / 2;
static constexpr int32_t REACH_SETTINGS_WHEEL_NOTCH = 120;

static void reach_settings_night_light_clear_input(reach_settings_model *model)
{
    model->night_light_typed_digit = -1;
    model->night_light_wheel = 0;
}

void reach_settings_model_reset_night_light_times(reach_settings_model *model)
{
    model->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_FROM] =
        model->night_light_schedule.from_minute;
    model->night_light_times[REACH_SETTINGS_NIGHT_LIGHT_TO] = model->night_light_schedule.to_minute;
    reach_settings_model_focus_night_light_part(model, -1);
}

void reach_settings_model_set_night_light_schedule(
    reach_settings_model *model, const reach_config_night_light_schedule *schedule, int32_t animate)
{
    if (model == nullptr || schedule == nullptr)
    {
        return;
    }
    const float target = schedule->enabled ? 1.0f : 0.0f;
    if (!animate)
    {
        reach_motion_set(&model->night_light_schedule_toggle, target);
    }
    else if (model->night_light_schedule.enabled != schedule->enabled)
    {
        reach_settings_animate(&model->night_light_schedule_toggle, target,
                               REACH_MOTION_PRESET_BOUNCY);
    }
    if (model->night_light_schedule.enabled == schedule->enabled &&
        model->night_light_schedule.from_minute == schedule->from_minute &&
        model->night_light_schedule.to_minute == schedule->to_minute)
    {
        return;
    }
    model->night_light_schedule = *schedule;
    reach_settings_model_reset_night_light_times(model);
}

void reach_settings_model_focus_night_light_part(reach_settings_model *model, int32_t part)
{
    model->night_light_focused_part = part;
    reach_settings_night_light_clear_input(model);
}

void reach_settings_model_step_night_light_part(reach_settings_model *model, int32_t steps)
{
    if (model->night_light_focused_part < 0)
    {
        return;
    }
    static constexpr int32_t minutes[REACH_SETTINGS_TIME_PART_COUNT] = {
        REACH_SETTINGS_MINUTES_PER_HOUR, 1, REACH_SETTINGS_NOON};
    int32_t *time =
        &model->night_light_times[model->night_light_focused_part / REACH_SETTINGS_TIME_PART_COUNT];
    const int32_t change =
        steps * minutes[model->night_light_focused_part % REACH_SETTINGS_TIME_PART_COUNT] %
        REACH_CONFIG_MINUTES_PER_DAY;
    *time = (*time + change + REACH_CONFIG_MINUTES_PER_DAY) % REACH_CONFIG_MINUTES_PER_DAY;
    model->night_light_typed_digit = -1;
}

void reach_settings_model_wheel_night_light_part(reach_settings_model *model, int32_t delta)
{
    const int32_t total = model->night_light_wheel + delta;
    const int32_t steps = total / REACH_SETTINGS_WHEEL_NOTCH;
    model->night_light_wheel = total % REACH_SETTINGS_WHEEL_NOTCH;
    if (steps != 0)
    {
        reach_settings_model_step_night_light_part(model, steps);
    }
}

void reach_settings_model_type_night_light_part(reach_settings_model *model, uint32_t character)
{
    if (model->night_light_focused_part < 0)
    {
        return;
    }
    const int32_t part = model->night_light_focused_part % REACH_SETTINGS_TIME_PART_COUNT;
    int32_t *time =
        &model->night_light_times[model->night_light_focused_part / REACH_SETTINGS_TIME_PART_COUNT];
    const int32_t afternoon = *time >= REACH_SETTINGS_NOON ? REACH_SETTINGS_NOON : 0;
    if (character == 'a' || character == 'A' || character == 'p' || character == 'P')
    {
        const int32_t pm = character == 'p' || character == 'P';
        *time = *time % REACH_SETTINGS_NOON + (pm ? REACH_SETTINGS_NOON : 0);
        model->night_light_typed_digit = -1;
        return;
    }
    if (character < '0' || character > '9' || part == REACH_SETTINGS_TIME_PERIOD)
    {
        return;
    }

    const int32_t digit = (int32_t)(character - '0');
    const int32_t first = model->night_light_typed_digit;
    const int32_t value = first < 0 ? digit : first * 10 + digit;
    const int32_t complete = first >= 0 || digit > (part == REACH_SETTINGS_TIME_HOUR ? 1 : 5);
    const int32_t minute = *time % REACH_SETTINGS_MINUTES_PER_HOUR;
    if (part == REACH_SETTINGS_TIME_MINUTE)
    {
        *time += value - minute;
    }
    else if (value > 12)
    {
        *time = value * REACH_SETTINGS_MINUTES_PER_HOUR + minute;
    }
    else if (value > 0 || complete)
    {
        *time = value % 12 * REACH_SETTINGS_MINUTES_PER_HOUR + minute + afternoon;
    }

    if (complete)
    {
        reach_settings_model_focus_night_light_part(model, model->night_light_focused_part + 1);
    }
    else
    {
        model->night_light_typed_digit = digit;
    }
}
