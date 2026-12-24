#ifndef REACH_FEATURES_SYSTEM_HUD_H
#define REACH_FEATURES_SYSTEM_HUD_H

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/ports/audio_volume.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/text_measure.h"
#include "reach/services/now_playing.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_system_hud reach_system_hud;

    reach_result reach_system_hud_create(reach_system_hud **out_hud);
    void reach_system_hud_destroy(reach_system_hud *hud);
    void reach_system_hud_force_close(reach_system_hud *hud);
    const reach_feature_capsule_ops *reach_system_hud_capsule_ops(void);
    void reach_system_hud_attach_now_playing(reach_system_hud *hud,
                                             reach_now_playing_service *service);
    void reach_system_hud_show_screenshot_copied(reach_system_hud *hud);
    void reach_system_hud_show_layout_saved(reach_system_hud *hud);
    const reach_feature_control_ops *reach_system_hud_control_ops(void);
    const reach_feature_surface_ops *reach_system_hud_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
