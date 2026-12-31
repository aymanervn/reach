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
    return model != nullptr ? model->dock_size : REACH_CONFIG_DOCK_SIZE_MAX;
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

void reach_settings_model_set_wallpaper(reach_settings_model *model, const uint16_t *path)
{
    if (model == nullptr || path == nullptr)
    {
        return;
    }
    if (!reach_utf16_equal(model->wallpaper_path, path))
    {
        reach_copy_utf16(model->wallpaper_path, 260, path);
        model->wallpaper_status = REACH_WALLPAPER_KEEP_OK;
    }
}

void reach_settings_model_set_wallpaper_status(reach_settings_model *model,
                                               reach_wallpaper_keep_status status)
{
    if (model != nullptr)
    {
        model->wallpaper_status = status;
    }
}

const uint16_t *reach_settings_model_wallpaper(const reach_settings_model *model)
{
    return model != nullptr ? model->wallpaper_path : (const uint16_t *)u"";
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
