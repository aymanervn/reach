#ifndef REACH_FEATURES_COMMON_LEVEL_PRESENTATION_H
#define REACH_FEATURES_COMMON_LEVEL_PRESENTATION_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/render_commands.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_vector_icon_id reach_volume_level_icon(float level, int32_t muted);
    reach_vector_icon_id reach_wifi_signal_icon(int32_t signal_strength);
    void reach_level_format_whole_percent(uint16_t *dst, size_t dst_count, float level);

#ifdef __cplusplus
}
#endif

#endif
