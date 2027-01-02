#include "reach/core/wallpaper_look.h"

static const uint32_t REACH_WALLPAPER_COLORS[REACH_WALLPAPER_COLOR_COUNT] = {
    REACH_WALLPAPER_COLOR_DEFAULT, 0x1F3347u, 0x3F2A56u, 0x23443Au, 0x6B2F35u, 0xC9C4BAu};

int32_t reach_wallpaper_look_equal(const reach_wallpaper_look *a, const reach_wallpaper_look *b)
{
    return a->fit == b->fit && a->color == b->color;
}

uint32_t reach_wallpaper_color_preset(size_t index)
{
    return index < REACH_WALLPAPER_COLOR_COUNT ? REACH_WALLPAPER_COLORS[index]
                                               : REACH_WALLPAPER_COLOR_DEFAULT;
}

reach_color reach_wallpaper_color(uint32_t rgb)
{
    reach_color color = {(float)((rgb >> 16) & 0xFFu) / 255.0f,
                         (float)((rgb >> 8) & 0xFFu) / 255.0f, (float)(rgb & 0xFFu) / 255.0f, 1.0f};
    return color;
}

reach_rect_f32 reach_wallpaper_place(reach_wallpaper_fit fit, float picture_width,
                                     float picture_height, float monitor_width,
                                     float monitor_height)
{
    reach_rect_f32 placed = {0.0f, 0.0f, monitor_width, monitor_height};
    if (picture_width <= 0.0f || picture_height <= 0.0f)
    {
        return placed;
    }
    const float across = monitor_width / picture_width;
    const float down = monitor_height / picture_height;
    float scale = across > down ? across : down;
    if (fit == REACH_WALLPAPER_FIT_WHOLE)
    {
        scale = across < down ? across : down;
    }
    else if (fit == REACH_WALLPAPER_FIT_CENTER)
    {
        scale = 1.0f;
    }
    placed.width = picture_width * scale;
    placed.height = picture_height * scale;
    placed.x = (monitor_width - placed.width) * 0.5f;
    placed.y = (monitor_height - placed.height) * 0.5f;
    return placed;
}
