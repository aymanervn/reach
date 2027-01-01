#include "settings_pages_internal.h"
#include "reach/core/motion_presets.h"

int32_t reach_settings_model_set_dock_size(reach_settings_model *model, int32_t size)
{
    if (model == nullptr || size < REACH_CONFIG_DOCK_SIZE_MIN ||
        size > REACH_CONFIG_DOCK_SIZE_MAX || model->dock_size == size)
    {
        return 0;
    }
    model->dock_size = size;
    return 1;
}

int32_t reach_settings_model_dock_size(const reach_settings_model *model)
{
    return model != nullptr ? model->dock_size : REACH_CONFIG_DOCK_SIZE_DEFAULT;
}

void reach_settings_model_set_dock_auto_hide(reach_settings_model *model, int32_t auto_hide)
{
    if (model == nullptr)
    {
        return;
    }
    model->dock_auto_hide = auto_hide ? 1 : 0;
    reach_motion_set(&model->dock_auto_hide_toggle, model->dock_auto_hide ? 1.0f : 0.0f);
}

int32_t reach_settings_model_dock_auto_hide(const reach_settings_model *model)
{
    return model == nullptr || model->dock_auto_hide;
}

int32_t reach_settings_model_toggle_dock_auto_hide(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->dock_auto_hide = model->dock_auto_hide ? 0 : 1;
    reach_settings_animate(&model->dock_auto_hide_toggle, model->dock_auto_hide ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

void reach_settings_model_set_dock_recycle_bin(reach_settings_model *model, int32_t shown)
{
    if (model == nullptr)
    {
        return;
    }
    model->dock_recycle_bin = shown ? 1 : 0;
    reach_motion_set(&model->dock_recycle_bin_toggle, model->dock_recycle_bin ? 1.0f : 0.0f);
}

int32_t reach_settings_model_dock_recycle_bin(const reach_settings_model *model)
{
    return model == nullptr || model->dock_recycle_bin;
}

int32_t reach_settings_model_toggle_dock_recycle_bin(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->dock_recycle_bin = model->dock_recycle_bin ? 0 : 1;
    reach_settings_animate(&model->dock_recycle_bin_toggle, model->dock_recycle_bin ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

void reach_settings_model_set_desktop_icons(reach_settings_model *model, int32_t shown)
{
    if (model == nullptr)
    {
        return;
    }
    model->desktop_icons = shown ? 1 : 0;
    reach_motion_set(&model->desktop_icons_toggle, model->desktop_icons ? 1.0f : 0.0f);
}

int32_t reach_settings_model_desktop_icons(const reach_settings_model *model)
{
    return model != nullptr && model->desktop_icons;
}

int32_t reach_settings_model_toggle_desktop_icons(reach_settings_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    model->desktop_icons = model->desktop_icons ? 0 : 1;
    reach_settings_animate(&model->desktop_icons_toggle, model->desktop_icons ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

void reach_settings_model_set_desktop_icons_side(reach_settings_model *model,
                                                 reach_config_desktop_icons_side side)
{
    if (model == nullptr || side < REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT ||
        side > REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT)
    {
        return;
    }
    model->desktop_icons_side = side;
    reach_motion_set(&model->desktop_icons_side_selection, (float)side);
}

reach_config_desktop_icons_side
reach_settings_model_desktop_icons_side(const reach_settings_model *model)
{
    return model != nullptr ? model->desktop_icons_side : REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT;
}

int32_t reach_settings_model_select_desktop_icons_side(reach_settings_model *model,
                                                       reach_config_desktop_icons_side side)
{
    if (model == nullptr || side < REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT ||
        side > REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT || model->desktop_icons_side == side)
    {
        return 0;
    }
    model->desktop_icons_side = side;
    reach_settings_animate(&model->desktop_icons_side_selection, (float)side,
                           REACH_MOTION_PRESET_FADE_IN);
    return 1;
}

void reach_settings_model_set_dock_position(reach_settings_model *model,
                                            reach_config_dock_position position)
{
    if (model == nullptr || position < REACH_CONFIG_DOCK_POSITION_BOTTOM ||
        position > REACH_CONFIG_DOCK_POSITION_RIGHT)
    {
        return;
    }
    model->dock_position = position;
    reach_motion_set(&model->dock_position_selection, (float)position);
}

reach_config_dock_position reach_settings_model_dock_position(const reach_settings_model *model)
{
    return model != nullptr ? model->dock_position : REACH_CONFIG_DOCK_POSITION_BOTTOM;
}

int32_t reach_settings_model_select_dock_position(reach_settings_model *model,
                                                  reach_config_dock_position position)
{
    if (model == nullptr || position < REACH_CONFIG_DOCK_POSITION_BOTTOM ||
        position > REACH_CONFIG_DOCK_POSITION_RIGHT || model->dock_position == position)
    {
        return 0;
    }
    model->dock_position = position;
    reach_settings_animate(&model->dock_position_selection, (float)position,
                           REACH_MOTION_PRESET_FADE_IN);
    return 1;
}
