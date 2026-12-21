#include "reach/core/config.h"

#define REACH_WIDGET_SIZE_BIT(size) (1u << (size))

const reach_widget_definition *reach_widget_definition_at(size_t index)
{
    enum
    {
        SMALL = REACH_WIDGET_SIZE_BIT(REACH_WIDGET_SIZE_SMALL),
        MEDIUM = REACH_WIDGET_SIZE_BIT(REACH_WIDGET_SIZE_MEDIUM),
        LARGE = REACH_WIDGET_SIZE_BIT(REACH_WIDGET_SIZE_LARGE)
    };
    static const reach_widget_definition definitions[REACH_MAX_DESKTOP_WIDGETS] = {
        {(const uint16_t *)u"Clock & date", 0, SMALL | MEDIUM, REACH_WIDGET_SIZE_MEDIUM},
        {(const uint16_t *)u"System monitor", 1, MEDIUM | LARGE, REACH_WIDGET_SIZE_LARGE},
        {(const uint16_t *)u"Now playing", 2, SMALL | MEDIUM, REACH_WIDGET_SIZE_MEDIUM},
        {(const uint16_t *)u"Calendar", 3, SMALL | LARGE, REACH_WIDGET_SIZE_LARGE},
        {(const uint16_t *)u"Stopwatch", 6, SMALL | MEDIUM, REACH_WIDGET_SIZE_MEDIUM},
        {(const uint16_t *)u"Pomodoro", 7, MEDIUM, REACH_WIDGET_SIZE_MEDIUM},
        {(const uint16_t *)u"Analog time", 8, SMALL, REACH_WIDGET_SIZE_SMALL},
        {(const uint16_t *)u"Square time", 9, SMALL, REACH_WIDGET_SIZE_SMALL},
    };
    return index < REACH_MAX_DESKTOP_WIDGETS ? &definitions[index] : NULL;
}

reach_widget_dimensions reach_widget_size_dimensions(reach_widget_size size)
{
    static const reach_widget_dimensions dimensions[REACH_WIDGET_SIZE_COUNT] = {
        {160, 160}, {336, 160}, {336, 336}};
    return dimensions[size];
}

int32_t reach_widget_offers_size(const reach_widget_definition *definition, reach_widget_size size)
{
    return (definition->sizes & REACH_WIDGET_SIZE_BIT(size)) != 0;
}

reach_widget_size reach_widget_size_from_saved(const reach_widget_definition *definition,
                                               int32_t width, int32_t height)
{
    if (width <= 0 || height <= 0)
    {
        return definition->default_size;
    }
    const int64_t saved_area = (int64_t)width * height;
    reach_widget_size largest = definition->default_size;
    for (int32_t size = 0; size < REACH_WIDGET_SIZE_COUNT; ++size)
    {
        if (!reach_widget_offers_size(definition, (reach_widget_size)size))
        {
            continue;
        }
        largest = (reach_widget_size)size;
        const reach_widget_dimensions offered = reach_widget_size_dimensions(largest);
        if ((int64_t)offered.width * offered.height >= saved_area)
        {
            break;
        }
    }
    return largest;
}
