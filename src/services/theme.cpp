#include "reach/services/theme.h"

#include "reach/support/util.h"

#include <new>

struct reach_theme_service
{
    reach_theme theme = {};
    uint32_t revision = 0;
};

static int32_t reach_theme_service_same_colors(const reach_theme *a, const reach_theme *b)
{
    return a->mode == b->mode && a->accent.fill.r == b->accent.fill.r &&
           a->accent.fill.g == b->accent.fill.g && a->accent.fill.b == b->accent.fill.b;
}

reach_result reach_theme_service_create(reach_theme_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = new (std::nothrow) reach_theme_service();
    if (*out_service == nullptr)
    {
        return REACH_ERROR;
    }
    reach_theme_resolve(REACH_THEME_MODE_DARK, nullptr, &(*out_service)->theme);
    return REACH_OK;
}

void reach_theme_service_destroy(reach_theme_service *service)
{
    REACH_ASSERT_UI_THREAD();
    delete service;
}

reach_theme_change reach_theme_service_apply_config(reach_theme_service *service,
                                                    const reach_config_snapshot *config)
{
    REACH_ASSERT_UI_THREAD();
    REACH_ASSERT(service != nullptr && config != nullptr);
    const reach_accent_pair accent =
        reach_accent_preset_pair(reach_accent_preset_clamp(config->accent_preset));
    reach_theme next = {};
    reach_theme_resolve(config->light_theme ? REACH_THEME_MODE_LIGHT : REACH_THEME_MODE_DARK,
                        &accent, &next);
    const int32_t glass_intensity = config->glass.enabled ? config->glass.intensity : 0;
    next.glass.intensity = glass_intensity;
    next.liquid_glass.intensity = glass_intensity;

    reach_theme_change change = REACH_THEME_CHANGE_NONE;
    if (!reach_theme_service_same_colors(&service->theme, &next))
    {
        change = REACH_THEME_CHANGE_COLORS;
    }
    else if (service->theme.glass.intensity != next.glass.intensity)
    {
        change = REACH_THEME_CHANGE_GLASS;
    }
    if (change != REACH_THEME_CHANGE_NONE)
    {
        service->theme = next;
        ++service->revision;
    }
    return change;
}

const reach_theme *reach_theme_service_theme(const reach_theme_service *service)
{
    REACH_ASSERT_UI_THREAD();
    REACH_ASSERT(service != nullptr);
    return &service->theme;
}

uint32_t reach_theme_service_revision(const reach_theme_service *service)
{
    REACH_ASSERT_UI_THREAD();
    REACH_ASSERT(service != nullptr);
    return service->revision;
}
