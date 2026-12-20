#ifndef REACH_FEATURES_COMMON_REORDER_H
#define REACH_FEATURES_COMMON_REORDER_H

#include "reach/core/theme.h"
#include "reach/features/common/draggable.h"
#include "reach/support/motion.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_REORDER_KEY_NONE REACH_DRAGGABLE_TARGET_NONE

    typedef struct reach_reorder_position
    {
        uint64_t key;
        float value;
    } reach_reorder_position;

    typedef struct reach_reorder_slide
    {
        uint64_t key;
        reach_motion offset;
    } reach_reorder_slide;

    typedef struct reach_reorder_drag
    {
        reach_draggable gesture;
        uint64_t key;
        float grab_offset;
        float position;
        reach_motion snap;
        reach_drag_velocity velocity;
    } reach_reorder_drag;

    void reach_reorder_drag_reset(reach_reorder_drag *drag);
    void reach_reorder_drag_begin(reach_reorder_drag *drag, uint64_t key, int32_t x, int32_t y,
                                  float cursor, float position, double now_seconds);
    int32_t reach_reorder_drag_move(reach_reorder_drag *drag, float cursor, float minimum,
                                    float maximum, double now_seconds);
    int32_t reach_reorder_drag_release(reach_reorder_drag *drag, const float *rest,
                                       const reach_theme *theme, double now_seconds);
    int32_t reach_reorder_drag_active(const reach_reorder_drag *drag);
    int32_t reach_reorder_drag_holds(const reach_reorder_drag *drag, uint64_t key);
    float reach_reorder_drag_position(const reach_reorder_drag *drag);
    reach_motion reach_reorder_drag_offset(const reach_reorder_drag *drag, float rest);

    void reach_reorder_slides_reset(reach_reorder_slide *slides, size_t capacity);
    void reach_reorder_slides_rebind(reach_reorder_slide *slides, size_t capacity,
                                     const reach_reorder_position *previous, size_t previous_count,
                                     const reach_reorder_position *rest, size_t count,
                                     reach_reorder_drag *drag, const reach_theme *theme,
                                     double now_seconds);
    void reach_reorder_slide_start(reach_motion *offset, float distance, const reach_theme *theme,
                                   double now_seconds);
    reach_motion reach_reorder_slide_offset(const reach_reorder_slide *slide, uint64_t key);

    void reach_reorder_open_start(reach_motion *opening, const reach_theme *theme,
                                  double now_seconds);
    reach_motion reach_reorder_open_reveal(const reach_motion *opening);

#ifdef __cplusplus
}
#endif

#endif
