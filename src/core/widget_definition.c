#include "reach/core/widget_definition.h"

#include <stddef.h>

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
        {(const uint16_t *)u"Clock & date",
         0,
         SMALL | MEDIUM,
         REACH_WIDGET_SIZE_MEDIUM,
         {{244, 144}, {220, 136}, {360, 190}, 0}},
        {(const uint16_t *)u"System monitor",
         1,
         MEDIUM | LARGE,
         REACH_WIDGET_SIZE_LARGE,
         {{320, 236}, {300, 224}, {440, 320}, 0}},
        {(const uint16_t *)u"Now playing",
         2,
         SMALL | MEDIUM,
         REACH_WIDGET_SIZE_SMALL,
         {{300, 196}, {280, 180}, {440, 280}, 0}},
        {(const uint16_t *)u"Calendar",
         3,
         SMALL | LARGE,
         REACH_WIDGET_SIZE_LARGE,
         {{300, 300}, {280, 278}, {420, 390}, 0}},
        {(const uint16_t *)u"Stopwatch",
         6,
         SMALL | MEDIUM,
         REACH_WIDGET_SIZE_MEDIUM,
         {{280, 160}, {240, 160}, {400, 240}, 0}},
        {(const uint16_t *)u"Pomodoro",
         7,
         MEDIUM,
         REACH_WIDGET_SIZE_MEDIUM,
         {{280, 200}, {260, 180}, {420, 280}, 0}},
        {(const uint16_t *)u"Analog time",
         8,
         SMALL,
         REACH_WIDGET_SIZE_SMALL,
         {{160, 160}, {100, 100}, {200, 200}, 1}},
        {(const uint16_t *)u"Square time",
         9,
         SMALL,
         REACH_WIDGET_SIZE_SMALL,
         {{160, 160}, {100, 100}, {200, 200}, 1}},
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

static int32_t reach_widget_clamp(int32_t value, int32_t minimum, int32_t maximum)
{
    return value < minimum ? minimum : (value > maximum ? maximum : value);
}

reach_widget_dimensions
reach_widget_free_dimensions_from_saved(const reach_widget_definition *definition, int32_t width,
                                        int32_t height)
{
    const reach_widget_free_sizing *free = &definition->free;
    if (width <= 0 || height <= 0)
    {
        return free->initial;
    }
    reach_widget_dimensions dimensions = {
        reach_widget_clamp(width, free->minimum.width, free->maximum.width),
        reach_widget_clamp(height, free->minimum.height, free->maximum.height)};
    if (free->square)
    {
        const int32_t side =
            dimensions.width < dimensions.height ? dimensions.width : dimensions.height;
        dimensions.width = side;
        dimensions.height = side;
    }
    return dimensions;
}

int32_t reach_widget_accepts_dimensions(const reach_widget_definition *definition, int32_t width,
                                        int32_t height)
{
    if (width <= 0 || height <= 0)
    {
        return 0;
    }
    const reach_widget_dimensions offered =
        reach_widget_size_dimensions(reach_widget_size_from_saved(definition, width, height));
    const reach_widget_dimensions free =
        reach_widget_free_dimensions_from_saved(definition, width, height);
    return (offered.width == width && offered.height == height) ||
           (free.width == width && free.height == height);
}
