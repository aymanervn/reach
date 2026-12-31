#include "settings_pages_internal.h"

const uint16_t *reach_settings_wallpaper_page_title(void)
{
    return (const uint16_t *)u"Wallpaper";
}

void reach_settings_model_set_wallpaper(reach_settings_model *model, const uint16_t *path)
{
    if (model == nullptr || path == nullptr || reach_utf16_equal(model->wallpaper_path, path))
    {
        return;
    }
    reach_copy_utf16(model->wallpaper_path, 260, path);
    model->wallpaper_preview = 0;
    model->wallpaper_width = 0;
    model->wallpaper_height = 0;
    model->wallpaper_unkept = 0;
    model->wallpaper_problem = REACH_WALLPAPER_KEEP_OK;
}

const uint16_t *reach_settings_model_wallpaper(const reach_settings_model *model)
{
    return model != nullptr ? model->wallpaper_path : (const uint16_t *)u"";
}

void reach_settings_model_set_wallpaper_problem(reach_settings_model *model,
                                                reach_wallpaper_keep_status problem,
                                                const uint16_t *source)
{
    if (model != nullptr)
    {
        model->wallpaper_problem = problem;
        reach_copy_utf16(model->wallpaper_problem_path, 260,
                         source != nullptr ? source : (const uint16_t *)u"");
    }
}

static void reach_settings_model_add_wallpaper_picture(reach_settings_model *model,
                                                       const uint16_t *path, int32_t removable)
{
    reach_settings_wallpaper_picture *picture =
        &model->wallpaper_pictures[model->wallpaper_picture_count++];
    *picture = {};
    reach_copy_utf16(picture->path, 260, path);
    picture->removable = removable;
}

int32_t reach_settings_wallpaper_in_use(const reach_config_snapshot *config, const uint16_t *path)
{
    if (reach_path_equals(path, config->wallpaper_path))
    {
        return 1;
    }
    for (const auto &monitor_path : config->monitor_wallpaper_paths)
    {
        if (reach_path_equals(path, monitor_path))
        {
            return 1;
        }
    }
    return 0;
}

void reach_settings_model_set_wallpaper_pictures(reach_settings_model *model,
                                                 const reach_wallpaper_listing *listing,
                                                 const reach_config_snapshot *in_use)
{
    if (model == nullptr || listing == nullptr || in_use == nullptr)
    {
        return;
    }
    if (reach_utf16_equal(listing->shown, model->wallpaper_path))
    {
        model->wallpaper_width = listing->shown_width;
        model->wallpaper_height = listing->shown_height;
    }
    model->wallpaper_picture_count = 0;
    model->wallpaper_unkept = model->wallpaper_path[0] != 0;
    for (size_t index = 0; index < listing->count; ++index)
    {
        if (reach_path_equals(listing->paths[index], model->wallpaper_path))
        {
            model->wallpaper_unkept = 0;
        }
    }
    if (model->wallpaper_unkept)
    {
        reach_settings_model_add_wallpaper_picture(model, model->wallpaper_path, 0);
    }
    for (size_t index = 0; index < listing->count; ++index)
    {
        const uint16_t *path = listing->paths[index];
        reach_settings_model_add_wallpaper_picture(model, path,
                                                   !reach_settings_wallpaper_in_use(in_use, path));
    }
}

void reach_settings_model_remove_wallpaper_picture(reach_settings_model *model, size_t index)
{
    if (model == nullptr || index >= model->wallpaper_picture_count)
    {
        return;
    }
    --model->wallpaper_picture_count;
    for (size_t at = index; at < model->wallpaper_picture_count; ++at)
    {
        model->wallpaper_pictures[at] = model->wallpaper_pictures[at + 1];
    }
}

void reach_settings_model_scroll_wallpaper(reach_settings_model *model, float delta)
{
    if (model != nullptr)
    {
        (void)reach_scroll_view_scroll_by(&model->wallpaper_scroll, delta,
                                          reach_motion_now_seconds());
    }
}
