#ifndef REACH_CORE_WIDGET_DEFINITION_H
#define REACH_CORE_WIDGET_DEFINITION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_desktop_widget
    {
        REACH_WIDGET_CLOCK,
        REACH_WIDGET_SYSTEM,
        REACH_WIDGET_NOW_PLAYING,
        REACH_WIDGET_CALENDAR,
        REACH_WIDGET_STOPWATCH,
        REACH_WIDGET_POMODORO,
        REACH_WIDGET_ANALOG_TIME,
        REACH_WIDGET_SQUARE_TIME,
        REACH_MAX_DESKTOP_WIDGETS
    } reach_desktop_widget;

    typedef enum reach_widget_size
    {
        REACH_WIDGET_SIZE_SMALL,
        REACH_WIDGET_SIZE_MEDIUM,
        REACH_WIDGET_SIZE_LARGE,
        REACH_WIDGET_SIZE_COUNT
    } reach_widget_size;

    typedef struct reach_widget_dimensions
    {
        int32_t width;
        int32_t height;
    } reach_widget_dimensions;

    typedef struct reach_widget_free_sizing
    {
        reach_widget_dimensions initial;
        reach_widget_dimensions minimum;
        reach_widget_dimensions maximum;
        int32_t square;
    } reach_widget_free_sizing;

    typedef struct reach_widget_definition
    {
        const uint16_t *label;
        size_t ini_slot;
        uint32_t sizes;
        reach_widget_size default_size;
        reach_widget_free_sizing free;
    } reach_widget_definition;

    const reach_widget_definition *reach_widget_definition_at(size_t index);
    reach_widget_dimensions reach_widget_size_dimensions(reach_widget_size size);
    int32_t reach_widget_offers_size(const reach_widget_definition *definition,
                                     reach_widget_size size);
    reach_widget_size reach_widget_size_from_saved(const reach_widget_definition *definition,
                                                   int32_t width, int32_t height);
    reach_widget_dimensions
    reach_widget_free_dimensions_from_saved(const reach_widget_definition *definition,
                                            int32_t width, int32_t height);
    int32_t reach_widget_accepts_dimensions(const reach_widget_definition *definition,
                                            int32_t width, int32_t height);

#ifdef __cplusplus
}
#endif

#endif
