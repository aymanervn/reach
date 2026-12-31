#include "settings_pages_internal.h"

const uint16_t *reach_settings_wallpaper_page_title(void)
{
    return (const uint16_t *)u"Wallpaper";
}

static size_t reach_settings_wallpaper_connected_count(const reach_settings_model *model)
{
    return model->wallpaper_monitor_count > 0 ? model->wallpaper_monitor_count : 1;
}

static void reach_settings_model_refresh_same_wallpaper(reach_settings_model *model)
{
    model->wallpaper_same = 1;
    for (size_t index = 0; index < reach_settings_wallpaper_connected_count(model); ++index)
    {
        if (model->monitor_wallpaper_paths[index][0] != 0)
        {
            model->wallpaper_same = 0;
        }
    }
    reach_motion_set(&model->wallpaper_same_toggle, model->wallpaper_same ? 1.0f : 0.0f);
}

void reach_settings_model_set_wallpapers(reach_settings_model *model,
                                         const reach_config_snapshot *config)
{
    if (model == nullptr || config == nullptr ||
        reach_settings_model_shows_wallpapers(model, config))
    {
        return;
    }
    reach_copy_utf16(model->wallpaper_path, 260, config->wallpaper_path);
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        reach_copy_utf16(model->monitor_wallpaper_paths[index], 260,
                         config->monitor_wallpaper_paths[index]);
    }
    reach_settings_model_refresh_same_wallpaper(model);
}

int32_t reach_settings_model_shows_wallpapers(const reach_settings_model *model,
                                              const reach_config_snapshot *config)
{
    if (!reach_utf16_equal(model->wallpaper_path, config->wallpaper_path))
    {
        return 0;
    }
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        if (!reach_utf16_equal(model->monitor_wallpaper_paths[index],
                               config->monitor_wallpaper_paths[index]))
        {
            return 0;
        }
    }
    return 1;
}

void reach_settings_model_set_wallpaper_monitors(reach_settings_model *model,
                                                 const reach_rect_i32 *bounds, size_t count)
{
    if (model == nullptr || bounds == nullptr || count > REACH_MAX_WALLPAPER_MONITORS)
    {
        return;
    }
    for (size_t index = 0; index < count; ++index)
    {
        model->wallpaper_monitors[index].bounds = bounds[index];
    }
    if (model->wallpaper_monitor_count != count)
    {
        model->wallpaper_monitor_count = count;
        model->wallpaper_monitor_index = 0;
        reach_settings_model_refresh_same_wallpaper(model);
    }
}

const uint16_t *reach_settings_model_monitor_wallpaper(const reach_settings_model *model,
                                                       size_t monitor_index)
{
    if (model == nullptr || monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return (const uint16_t *)u"";
    }
    return model->monitor_wallpaper_paths[monitor_index][0] != 0
               ? model->monitor_wallpaper_paths[monitor_index]
               : model->wallpaper_path;
}

const uint16_t *reach_settings_model_wallpaper(const reach_settings_model *model)
{
    return model != nullptr
               ? reach_settings_model_monitor_wallpaper(model, model->wallpaper_monitor_index)
               : (const uint16_t *)u"";
}

static int32_t reach_settings_wallpaper_paths_hold(const uint16_t *shared,
                                                   const uint16_t monitor_paths[][260],
                                                   const uint16_t *path)
{
    if (reach_path_equals(path, shared))
    {
        return 1;
    }
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        if (reach_path_equals(path, monitor_paths[index]))
        {
            return 1;
        }
    }
    return 0;
}

int32_t reach_settings_model_uses_wallpaper(const reach_settings_model *model, const uint16_t *path)
{
    return reach_settings_wallpaper_paths_hold(model->wallpaper_path,
                                               model->monitor_wallpaper_paths, path);
}

int32_t reach_settings_wallpaper_in_use(const reach_config_snapshot *config, const uint16_t *path)
{
    return reach_settings_wallpaper_paths_hold(config->wallpaper_path,
                                               config->monitor_wallpaper_paths, path);
}

int32_t reach_settings_model_wallpaper_per_monitor(const reach_settings_model *model)
{
    return model != nullptr && model->wallpaper_monitor_count > 1 && !model->wallpaper_same;
}

void reach_settings_model_select_wallpaper_monitor(reach_settings_model *model,
                                                   size_t monitor_index)
{
    if (reach_settings_model_wallpaper_per_monitor(model) &&
        monitor_index < model->wallpaper_monitor_count)
    {
        model->wallpaper_monitor_index = monitor_index;
    }
}

static void reach_settings_model_share_wallpaper(reach_settings_model *model, const uint16_t *path)
{
    uint16_t shared[260] = {};
    reach_copy_utf16(shared, 260, path);
    reach_copy_utf16(model->wallpaper_path, 260, shared);
    for (auto &monitor_path : model->monitor_wallpaper_paths)
    {
        monitor_path[0] = 0;
    }
}

static void reach_settings_model_split_wallpaper(reach_settings_model *model)
{
    for (size_t index = 0; index < model->wallpaper_monitor_count; ++index)
    {
        if (model->monitor_wallpaper_paths[index][0] == 0)
        {
            reach_copy_utf16(model->monitor_wallpaper_paths[index], 260, model->wallpaper_path);
        }
    }
    reach_copy_utf16(model->wallpaper_path, 260, model->monitor_wallpaper_paths[0]);
}

void reach_settings_model_choose_wallpaper(reach_settings_model *model, size_t monitor_index,
                                           const uint16_t *path)
{
    if (model == nullptr || path == nullptr || monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return;
    }
    if (monitor_index >= reach_settings_wallpaper_connected_count(model))
    {
        reach_copy_utf16(model->monitor_wallpaper_paths[monitor_index], 260, path);
    }
    else if (reach_settings_model_wallpaper_per_monitor(model))
    {
        reach_copy_utf16(model->monitor_wallpaper_paths[monitor_index], 260, path);
        reach_settings_model_split_wallpaper(model);
    }
    else if (model->wallpaper_monitor_count > 1)
    {
        reach_settings_model_share_wallpaper(model, path);
    }
    else
    {
        reach_copy_utf16(model->wallpaper_path, 260, path);
        model->monitor_wallpaper_paths[0][0] = 0;
    }
    model->wallpaper_problem = REACH_WALLPAPER_KEEP_OK;
}

void reach_settings_model_replace_wallpaper(reach_settings_model *model, const uint16_t *source,
                                            const uint16_t *kept)
{
    if (reach_path_equals(model->wallpaper_path, source))
    {
        reach_copy_utf16(model->wallpaper_path, 260, kept);
    }
    for (auto &monitor_path : model->monitor_wallpaper_paths)
    {
        if (reach_path_equals(monitor_path, source))
        {
            reach_copy_utf16(monitor_path, 260, kept);
        }
    }
}

int32_t reach_settings_model_keeps_wallpaper(const reach_settings_model *model,
                                             const uint16_t *path)
{
    for (size_t index = 0; index < model->wallpaper_picture_count; ++index)
    {
        const reach_settings_wallpaper_picture *picture = &model->wallpaper_pictures[index];
        if (!picture->unkept && reach_path_equals(picture->path, path))
        {
            return 1;
        }
    }
    return 0;
}

void reach_settings_model_toggle_same_wallpaper(reach_settings_model *model)
{
    if (model == nullptr || model->wallpaper_monitor_count < 2)
    {
        return;
    }
    if (model->wallpaper_same)
    {
        reach_settings_model_split_wallpaper(model);
    }
    else
    {
        reach_settings_model_share_wallpaper(model, reach_settings_model_wallpaper(model));
    }
    model->wallpaper_same = !model->wallpaper_same;
    model->wallpaper_monitor_index = 0;
    reach_settings_animate(&model->wallpaper_same_toggle, model->wallpaper_same ? 1.0f : 0.0f,
                           REACH_MOTION_PRESET_BOUNCY);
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
                                                       const uint16_t *path, int32_t unkept)
{
    reach_settings_wallpaper_picture *picture =
        &model->wallpaper_pictures[model->wallpaper_picture_count++];
    *picture = {};
    reach_copy_utf16(picture->path, 260, path);
    picture->unkept = unkept;
}

static int32_t reach_settings_model_lists_wallpaper(const reach_settings_model *model,
                                                    const uint16_t *path)
{
    for (size_t index = 0; index < model->wallpaper_picture_count; ++index)
    {
        if (reach_path_equals(model->wallpaper_pictures[index].path, path))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_settings_wallpaper_listing_holds(const reach_wallpaper_listing *listing,
                                                      const uint16_t *path)
{
    for (size_t index = 0; index < listing->count; ++index)
    {
        if (reach_path_equals(listing->paths[index], path))
        {
            return 1;
        }
    }
    return 0;
}

void reach_settings_model_set_wallpaper_pictures(reach_settings_model *model,
                                                 const reach_wallpaper_listing *listing)
{
    if (model == nullptr || listing == nullptr)
    {
        return;
    }
    reach_copy_utf16(model->wallpaper_measured_path, 260, listing->shown);
    model->wallpaper_width = listing->shown_width;
    model->wallpaper_height = listing->shown_height;
    model->wallpaper_picture_count = 0;
    for (size_t index = 0; index < reach_settings_wallpaper_connected_count(model); ++index)
    {
        const uint16_t *path = reach_settings_model_monitor_wallpaper(model, index);
        if (path[0] != 0 && !reach_settings_wallpaper_listing_holds(listing, path) &&
            !reach_settings_model_lists_wallpaper(model, path))
        {
            reach_settings_model_add_wallpaper_picture(model, path, 1);
        }
    }
    for (size_t index = 0; index < listing->count; ++index)
    {
        reach_settings_model_add_wallpaper_picture(model, listing->paths[index], 0);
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
