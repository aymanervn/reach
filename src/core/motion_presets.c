#include "reach/core/motion_presets.h"

#define REACH_SPRING(response, damping) {REACH_EASING_SPRING, (response), (damping), 0.0}
#define REACH_FADE(seconds) {REACH_EASING_EASE_OUT, 0.0f, 0.0f, (seconds)}

static const reach_motion_spec reach_motion_preset_specs[REACH_MOTION_PRESET_COUNT] = {
    [REACH_MOTION_PRESET_SNAPPY] = REACH_SPRING(0.24f, 1.0f),
    [REACH_MOTION_PRESET_SMOOTH] = REACH_SPRING(0.38f, 1.0f),
    [REACH_MOTION_PRESET_BOUNCY] = REACH_SPRING(0.34f, 0.78f),
    [REACH_MOTION_PRESET_PRESS] = REACH_SPRING(0.16f, 1.0f),
    [REACH_MOTION_PRESET_RELEASE] = REACH_SPRING(0.30f, 0.72f),
    [REACH_MOTION_PRESET_FADE_IN] = REACH_FADE(0.14),
    [REACH_MOTION_PRESET_FADE_OUT] = REACH_FADE(0.11),
    [REACH_MOTION_PRESET_CARD_FADE_IN] = REACH_FADE(0.05),
    [REACH_MOTION_PRESET_CARD_FADE_OUT] = REACH_FADE(0.18),
    [REACH_MOTION_PRESET_BAR_REVEAL] = REACH_SPRING(0.28f, 1.0f),
    [REACH_MOTION_PRESET_POPUP_RISE] = REACH_SPRING(0.30f, 1.0f),
    [REACH_MOTION_PRESET_POPUP_FADE_IN] = REACH_FADE(0.10),
    [REACH_MOTION_PRESET_PANEL_OPEN_BOUNCE] = REACH_SPRING(0.47f, 0.54f),
    [REACH_MOTION_PRESET_PANEL_GROW_BOUNCE] = REACH_SPRING(0.38f, 0.82f),
};

reach_motion_spec reach_motion_preset_spec(reach_motion_preset preset)
{
    if (preset < 0 || preset >= REACH_MOTION_PRESET_COUNT)
    {
        preset = REACH_MOTION_PRESET_SMOOTH;
    }
    return reach_motion_preset_specs[preset];
}
