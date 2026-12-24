#ifndef REACH_CORE_MOTION_PRESETS_H
#define REACH_CORE_MOTION_PRESETS_H

#include "reach/support/motion.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_motion_preset
    {
        REACH_MOTION_PRESET_SNAPPY = 0,
        REACH_MOTION_PRESET_SMOOTH,
        REACH_MOTION_PRESET_BOUNCY,
        REACH_MOTION_PRESET_PRESS,
        REACH_MOTION_PRESET_RELEASE,
        REACH_MOTION_PRESET_FADE_IN,
        REACH_MOTION_PRESET_FADE_OUT,
        REACH_MOTION_PRESET_CARD_FADE_IN,
        REACH_MOTION_PRESET_CARD_FADE_OUT,
        REACH_MOTION_PRESET_BAR_REVEAL,
        REACH_MOTION_PRESET_POPUP_RISE,
        REACH_MOTION_PRESET_POPUP_FADE_IN,
        REACH_MOTION_PRESET_PANEL_OPEN_BOUNCE,
        REACH_MOTION_PRESET_PANEL_GROW_BOUNCE,
        REACH_MOTION_PRESET_PANEL_SHRINK_BOUNCE,
        REACH_MOTION_PRESET_COUNT,
    } reach_motion_preset;

    reach_motion_spec reach_motion_preset_spec(reach_motion_preset preset);

#ifdef __cplusplus
}
#endif

#endif
