#include "settings_pages_internal.h"

#include <algorithm>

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

reach_wallpaper_look reach_settings_model_monitor_wallpaper_look(const reach_settings_model *model,
                                                                 size_t monitor_index)
{
    return model->monitor_wallpaper_paths[monitor_index][0] != 0
               ? model->monitor_wallpaper_looks[monitor_index]
               : model->wallpaper_look;
}

reach_wallpaper_look reach_settings_model_wallpaper_look(const reach_settings_model *model)
{
    return reach_settings_model_monitor_wallpaper_look(model, model->wallpaper_monitor_index);
}

size_t reach_settings_wallpaper_color_index(uint32_t color)
{
    size_t index = 0;
    while (index < REACH_WALLPAPER_COLOR_COUNT && reach_wallpaper_color_preset(index) != color)
    {
        ++index;
    }
    return index;
}

static void reach_settings_model_refresh_wallpaper_look(reach_settings_model *model)
{
    const reach_wallpaper_look look = reach_settings_model_wallpaper_look(model);
    reach_motion_set(&model->wallpaper_fit_selection, (float)look.fit);
    reach_motion_set(&model->wallpaper_color_selection,
                     (float)reach_settings_wallpaper_color_index(look.color));
}

const reach_wallpaper_measure *
reach_settings_model_wallpaper_measure(const reach_settings_model *model, const uint16_t *path)
{
    for (size_t index = 0; index < model->wallpaper_measure_count; ++index)
    {
        const reach_wallpaper_measure *measure = &model->wallpaper_measures[index];
        if (measure->width > 0 && measure->height > 0 && reach_path_equals(measure->path, path))
        {
            return measure;
        }
    }
    return nullptr;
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
    model->wallpaper_look = config->wallpaper_look;
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        model->monitor_wallpaper_looks[index] = config->monitor_wallpaper_looks[index];
        reach_copy_utf16(model->monitor_wallpaper_paths[index], 260,
                         config->monitor_wallpaper_paths[index]);
    }
    reach_settings_model_refresh_same_wallpaper(model);
    reach_settings_model_refresh_wallpaper_look(model);
}

int32_t reach_settings_model_shows_wallpapers(const reach_settings_model *model,
                                              const reach_config_snapshot *config)
{
    if (!reach_utf16_equal(model->wallpaper_path, config->wallpaper_path) ||
        !reach_wallpaper_look_equal(&model->wallpaper_look, &config->wallpaper_look))
    {
        return 0;
    }
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        if (!reach_utf16_equal(model->monitor_wallpaper_paths[index],
                               config->monitor_wallpaper_paths[index]) ||
            (model->monitor_wallpaper_paths[index][0] != 0 &&
             !reach_wallpaper_look_equal(&model->monitor_wallpaper_looks[index],
                                         &config->monitor_wallpaper_looks[index])))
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
        reach_settings_model_refresh_wallpaper_look(model);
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
        reach_settings_model_refresh_wallpaper_look(model);
    }
}

static void reach_settings_model_own_wallpaper(reach_settings_model *model, size_t monitor_index,
                                               const uint16_t *path)
{
    model->monitor_wallpaper_looks[monitor_index] =
        reach_settings_model_monitor_wallpaper_look(model, monitor_index);
    reach_copy_utf16(model->monitor_wallpaper_paths[monitor_index], 260, path);
}

static void reach_settings_model_share_wallpaper(reach_settings_model *model, const uint16_t *path)
{
    model->wallpaper_look = reach_settings_model_wallpaper_look(model);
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
            reach_settings_model_own_wallpaper(model, index, model->wallpaper_path);
        }
    }
    model->wallpaper_look = model->monitor_wallpaper_looks[0];
    reach_copy_utf16(model->wallpaper_path, 260, model->monitor_wallpaper_paths[0]);
}

static void reach_settings_model_set_wallpaper_look(reach_settings_model *model,
                                                    reach_wallpaper_look look)
{
    const size_t index = model->wallpaper_monitor_index;
    if (reach_settings_model_wallpaper_per_monitor(model))
    {
        reach_settings_model_split_wallpaper(model);
    }
    if (model->monitor_wallpaper_paths[index][0] != 0)
    {
        model->monitor_wallpaper_looks[index] = look;
    }
    if (model->monitor_wallpaper_paths[index][0] == 0 || index == 0)
    {
        model->wallpaper_look = look;
    }
}

int32_t reach_settings_model_select_wallpaper_fit(reach_settings_model *model, size_t fit)
{
    reach_wallpaper_look look = reach_settings_model_wallpaper_look(model);
    if (fit >= REACH_SETTINGS_WALLPAPER_FIT_COUNT || look.fit == (reach_wallpaper_fit)fit)
    {
        return 0;
    }
    look.fit = (reach_wallpaper_fit)fit;
    reach_settings_model_set_wallpaper_look(model, look);
    reach_settings_animate(&model->wallpaper_fit_selection, (float)fit, REACH_MOTION_PRESET_BOUNCY);
    return 1;
}

int32_t reach_settings_model_select_wallpaper_color(reach_settings_model *model, size_t index)
{
    reach_wallpaper_look look = reach_settings_model_wallpaper_look(model);
    if (index >= REACH_WALLPAPER_COLOR_COUNT || look.color == reach_wallpaper_color_preset(index))
    {
        return 0;
    }
    const bool shown =
        reach_settings_wallpaper_color_index(look.color) < REACH_WALLPAPER_COLOR_COUNT;
    look.color = reach_wallpaper_color_preset(index);
    reach_settings_model_set_wallpaper_look(model, look);
    if (shown)
    {
        reach_settings_animate(&model->wallpaper_color_selection, (float)index,
                               REACH_MOTION_PRESET_BOUNCY);
    }
    else
    {
        reach_motion_set(&model->wallpaper_color_selection, (float)index);
    }
    return 1;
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
        reach_settings_model_own_wallpaper(model, monitor_index, path);
    }
    else if (reach_settings_model_wallpaper_per_monitor(model))
    {
        reach_settings_model_own_wallpaper(model, monitor_index, path);
        reach_settings_model_split_wallpaper(model);
    }
    else if (model->wallpaper_monitor_count > 1)
    {
        reach_settings_model_share_wallpaper(model, path);
    }
    else
    {
        model->wallpaper_look = reach_settings_model_wallpaper_look(model);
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
    reach_settings_model_refresh_wallpaper_look(model);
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
    const size_t count = std::min(listing->count, (size_t)REACH_WALLPAPER_LIBRARY_CAPACITY);
    for (size_t index = 0; index < count; ++index)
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
    const size_t shown_count = std::min(listing->shown_count, (size_t)REACH_MAX_WALLPAPER_MONITORS);
    const size_t count = std::min(listing->count, (size_t)REACH_WALLPAPER_LIBRARY_CAPACITY);
    model->wallpaper_has_more = listing->has_more;
    model->wallpaper_measure_count = shown_count;
    std::copy_n(listing->shown, shown_count, model->wallpaper_measures);
    model->wallpaper_picture_count = 0;
    for (size_t index = 0; index < reach_settings_wallpaper_connected_count(model); ++index)
    {
        const uint16_t *path = reach_settings_model_monitor_wallpaper(model, index);
        if (path[0] != 0 && !reach_settings_wallpaper_listing_holds(listing, path) &&
            !reach_settings_model_lists_wallpaper(model, path) &&
            model->wallpaper_picture_count < REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY)
        {
            reach_settings_model_add_wallpaper_picture(model, path, 1);
        }
    }
    for (size_t index = 0; index < count && model->wallpaper_picture_count <
                                                REACH_SETTINGS_WALLPAPER_PICTURE_CAPACITY;
         ++index)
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
