#ifndef REACH_FEATURES_SYSTEM_HUD_COMMON_H
#define REACH_FEATURES_SYSTEM_HUD_COMMON_H

#include "reach/features/system_hud.h"
#include "reach/features/common/presentation.h"

struct reach_system_hud
{
    reach_system_hud_state state;
    reach_now_playing_service *now_playing;
    reach_feature_transition transition;
};

static inline size_t reach_system_hud_append_text(uint16_t *destination, size_t capacity,
                                                  size_t offset, const uint16_t *text)
{
    if (destination == nullptr || capacity == 0 || text == nullptr || offset >= capacity)
    {
        return offset;
    }
    while (text[0] != 0 && offset + 1 < capacity)
    {
        destination[offset++] = *text++;
    }
    destination[offset] = 0;
    return offset;
}

static inline int32_t reach_system_hud_is_app_message(reach_system_hud_kind kind)
{
    return kind == REACH_SYSTEM_HUD_APP_REMOVED || kind == REACH_SYSTEM_HUD_APP_LAUNCH_FAILED;
}

static inline int32_t reach_system_hud_is_toast(reach_system_hud_kind kind)
{
    return reach_system_hud_is_app_message(kind) || kind == REACH_SYSTEM_HUD_SCREENSHOT_COPIED ||
           kind == REACH_SYSTEM_HUD_LAYOUT_SAVED;
}

static inline void reach_system_hud_app_message(reach_system_hud_kind kind,
                                                const uint16_t *app_name, uint16_t *out,
                                                size_t capacity)
{
    static const uint16_t app_prefix[] = {'A', 'p', 'p', ' ', 0};
    static const uint16_t fallback[] = {'T', 'h', 'i', 's', ' ', 'a', 'p', 'p', 0};
    static const uint16_t launch_failed[] = {' ', 'c', 'o', 'u', 'l', 'd', ' ', 'n', 'o', 't', ' ',
                                             'b', 'e', ' ', 'o', 'p', 'e', 'n', 'e', 'd', '.', 0};
    static const uint16_t removed[] = {
        ' ', 'n', 'o', ' ', 'l', 'o', 'n', 'g', 'e', 'r', ' ', 'e', 'x', 'i', 's', 't', 's',
        ' ', 'a', 'n', 'd', ' ', 'h', 'a', 's', ' ', 'b', 'e', 'e', 'n', ' ', 'r', 'e', 'm',
        'o', 'v', 'e', 'd', ' ', 'f', 'r', 'o', 'm', ' ', 'D', 'o', 'c', 'k', '.', 0};
    if (out == nullptr || capacity == 0)
    {
        return;
    }
    out[0] = 0;
    size_t offset = 0;
    if (app_name != nullptr && app_name[0] != 0)
    {
        offset = reach_system_hud_append_text(out, capacity, offset, app_prefix);
        offset = reach_system_hud_append_text(out, capacity, offset, app_name);
    }
    else
    {
        offset = reach_system_hud_append_text(out, capacity, offset, fallback);
    }
    (void)reach_system_hud_append_text(out, capacity, offset,
                                       kind == REACH_SYSTEM_HUD_APP_LAUNCH_FAILED ? launch_failed
                                                                                  : removed);
}

static inline const uint16_t *reach_system_hud_fixed_message(reach_system_hud_kind kind)
{
    static const uint16_t screenshot_copied[] = {'S', 'c', 'r', 'e', 'e', 'n', 's', 'h', 'o',
                                                 't', ' ', 'c', 'o', 'p', 'i', 'e', 'd', 0};
    static const uint16_t layout_saved[] = {'S', 'a', 'v', 'e', 'd', ' ', 't', 'o', ' ',    'L',
                                            'a', 'u', 'n', 'c', 'h', 'e', 'r', ' ', 0x2192, ' ',
                                            'L', 'a', 'y', 'o', 'u', 't', 's', 0};
    return kind == REACH_SYSTEM_HUD_LAYOUT_SAVED ? layout_saved : screenshot_copied;
}

#endif
