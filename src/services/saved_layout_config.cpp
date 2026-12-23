#include "reach/services/saved_layout_config.h"

#include <cstring>

static int32_t reach_saved_text_same(const uint16_t *a, const uint16_t *b)
{
    return a[0] != 0 && reach_utf16_equal_ascii_case_insensitive(a, b);
}

static int32_t reach_saved_app_same(const reach_saved_app *a, const reach_saved_app *b)
{
    if (a->app_user_model_id[0] != 0 && b->app_user_model_id[0] != 0)
    {
        return reach_saved_text_same(a->app_user_model_id, b->app_user_model_id);
    }
    return reach_saved_text_same(a->runtime_path, b->runtime_path);
}

int32_t reach_saved_app_empty(const reach_saved_app *app)
{
    return app == nullptr || (app->app_user_model_id[0] == 0 && app->runtime_path[0] == 0);
}

int32_t reach_saved_app_matches(const reach_saved_app *app,
                                const reach_application_identity *identity)
{
    if (reach_saved_app_empty(app) || identity == nullptr)
    {
        return 0;
    }
    if (app->app_user_model_id[0] != 0 && identity->app_user_model_id[0] != 0)
    {
        return reach_saved_text_same(app->app_user_model_id, identity->app_user_model_id);
    }
    int32_t matches = 0;
    for (size_t index = 0; index < identity->runtime_path_count && !matches; ++index)
    {
        matches = reach_saved_text_same(app->runtime_path, identity->runtime_paths[index]);
    }
    return matches;
}

static int32_t reach_saved_layout_same(const reach_saved_layout *a, const reach_saved_layout *b)
{
    if (a->monitor != b->monitor || !reach_snap_layout_same_shape(&a->layout, &b->layout))
    {
        return 0;
    }
    for (size_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const reach_saved_app *left = &a->spots[spot].app;
        const reach_saved_app *right = &b->spots[spot].app;
        if (reach_saved_app_empty(left) != reach_saved_app_empty(right) ||
            (!reach_saved_app_empty(left) && !reach_saved_app_same(left, right)))
        {
            return 0;
        }
    }
    return 1;
}

static void reach_saved_layout_erase(reach_config_snapshot *snapshot, size_t index)
{
    for (size_t next = index + 1; next < snapshot->saved_layout_count; ++next)
    {
        snapshot->saved_layouts[next - 1] = snapshot->saved_layouts[next];
    }
    --snapshot->saved_layout_count;
    std::memset(&snapshot->saved_layouts[snapshot->saved_layout_count], 0,
                sizeof(snapshot->saved_layouts[0]));
}

static void reach_window_place_erase(reach_config_snapshot *snapshot, size_t index)
{
    for (size_t next = index + 1; next < snapshot->window_place_count; ++next)
    {
        snapshot->window_places[next - 1] = snapshot->window_places[next];
    }
    --snapshot->window_place_count;
    std::memset(&snapshot->window_places[snapshot->window_place_count], 0,
                sizeof(snapshot->window_places[0]));
}

reach_result reach_saved_layout_config_add(reach_config_snapshot *snapshot,
                                           const reach_saved_layout *layout, int32_t *out_changed)
{
    if (snapshot == nullptr || layout == nullptr || out_changed == nullptr ||
        !reach_snap_layout_valid(&layout->layout))
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_changed = 0;
    uint32_t id = 0;
    uint32_t highest = 0;
    for (size_t index = 0; index < snapshot->saved_layout_count;)
    {
        const reach_saved_layout *known = &snapshot->saved_layouts[index];
        highest = known->id > highest ? known->id : highest;
        if (reach_saved_layout_same(known, layout))
        {
            id = known->id;
            reach_saved_layout_erase(snapshot, index);
            continue;
        }
        ++index;
    }
    if (snapshot->saved_layout_count >= REACH_MAX_SAVED_LAYOUTS)
    {
        return REACH_ERROR;
    }
    reach_saved_layout *added = &snapshot->saved_layouts[snapshot->saved_layout_count++];
    *added = *layout;
    added->id = id != 0 ? id : highest + 1;
    *out_changed = 1;
    return REACH_OK;
}

reach_result reach_saved_layout_config_remove(reach_config_snapshot *snapshot, uint32_t id,
                                              int32_t *out_changed)
{
    if (snapshot == nullptr || id == 0 || out_changed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_changed = 0;
    for (size_t index = 0; index < snapshot->saved_layout_count; ++index)
    {
        if (snapshot->saved_layouts[index].id == id)
        {
            reach_saved_layout_erase(snapshot, index);
            *out_changed = 1;
            break;
        }
    }
    return REACH_OK;
}

reach_result reach_window_place_config_clear(reach_config_snapshot *snapshot,
                                             const reach_saved_app *app, int32_t *out_changed)
{
    if (snapshot == nullptr || reach_saved_app_empty(app) || out_changed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_changed = 0;
    for (size_t index = 0; index < snapshot->window_place_count;)
    {
        if (reach_saved_app_same(&snapshot->window_places[index].app, app))
        {
            reach_window_place_erase(snapshot, index);
            *out_changed = 1;
            continue;
        }
        ++index;
    }
    return REACH_OK;
}

reach_result reach_window_place_config_set(reach_config_snapshot *snapshot,
                                           const reach_window_place *place, int32_t *out_changed)
{
    if (place == nullptr || !reach_snap_layout_valid(&place->layout) ||
        place->spot >= reach_snap_layout_spot_count(&place->layout))
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (size_t index = 0; snapshot != nullptr && index < snapshot->window_place_count; ++index)
    {
        const reach_window_place *known = &snapshot->window_places[index];
        if (reach_saved_app_same(&known->app, &place->app) && known->monitor == place->monitor &&
            known->spot == place->spot && reach_snap_layout_equal(&known->layout, &place->layout))
        {
            if (out_changed != nullptr)
            {
                *out_changed = 0;
            }
            return REACH_OK;
        }
    }
    reach_result result = reach_window_place_config_clear(snapshot, &place->app, out_changed);
    if (result != REACH_OK)
    {
        return result;
    }
    if (snapshot->window_place_count >= REACH_MAX_WINDOW_PLACES)
    {
        reach_window_place_erase(snapshot, 0);
    }
    snapshot->window_places[snapshot->window_place_count++] = *place;
    *out_changed = 1;
    return REACH_OK;
}
