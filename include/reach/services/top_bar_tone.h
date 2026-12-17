#ifndef REACH_SERVICES_TOP_BAR_TONE_H
#define REACH_SERVICES_TOP_BAR_TONE_H

#include "reach/core/config.h"
#include "reach/core/geometry.h"
#include "reach/core/wallpaper_luminance.h"
#include "reach/ports/wallpaper_luminance.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_top_bar_tone_service reach_top_bar_tone_service;

    typedef void (*reach_top_bar_tone_notify_any_thread)(void *user);

    reach_result
    reach_top_bar_tone_service_create(reach_wallpaper_luminance_port port,
                                      reach_top_bar_tone_notify_any_thread notify_any_thread,
                                      void *notify_user, reach_top_bar_tone_service **out_service);
    void reach_top_bar_tone_service_destroy(reach_top_bar_tone_service *service);

    void
    reach_top_bar_tone_service_set_config(reach_top_bar_tone_service *service,
                                          reach_config_top_bar_style style,
                                          reach_config_top_bar_transparent_text transparent_text);
    void reach_top_bar_tone_service_set_strip(reach_top_bar_tone_service *service,
                                              reach_wallpaper_strip strip_bounds);
    void reach_top_bar_tone_service_request_measure(reach_top_bar_tone_service *service);
    reach_top_bar_tone reach_top_bar_tone_service_tone(const reach_top_bar_tone_service *service);
    float reach_top_bar_tone_service_luminance(const reach_top_bar_tone_service *service);

#ifdef __cplusplus
}
#endif

#endif
