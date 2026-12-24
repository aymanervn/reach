#ifndef REACH_FEATURES_SCREENSHOT_INTERNAL_H
#define REACH_FEATURES_SCREENSHOT_INTERNAL_H

#include "reach/features/screenshot.h"

#ifdef __cplusplus
extern "C"
{
#endif

    void reach_screenshot_set_display(reach_screenshot *screenshot,
                                      const reach_display_environment *display);
    int32_t reach_screenshot_is_open(const reach_screenshot *screenshot);
    int32_t reach_screenshot_set_open(reach_screenshot *screenshot, int32_t open);
    int32_t reach_screenshot_arrange(reach_screenshot *screenshot, reach_rect_f32 monitor_bounds);
    reach_result reach_screenshot_append_render_commands(const reach_screenshot *screenshot,
                                                         const reach_theme *theme, float dpi_scale,
                                                         reach_render_command_buffer *out_commands);
    size_t reach_screenshot_take_retired_images(reach_screenshot *screenshot, uint64_t *out_ids,
                                                size_t capacity);
    size_t reach_screenshot_image_count(const reach_screenshot *screenshot);
    uint64_t reach_screenshot_image_at(const reach_screenshot *screenshot, size_t index);
    void reach_screenshot_release_image(reach_screenshot *screenshot, uint64_t image_id);
    void reach_screenshot_forget_images(reach_screenshot *screenshot);

#ifdef __cplusplus
}
#endif

#endif
