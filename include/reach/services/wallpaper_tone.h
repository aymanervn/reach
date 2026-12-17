#ifndef REACH_SERVICES_WALLPAPER_TONE_H
#define REACH_SERVICES_WALLPAPER_TONE_H

#include "reach/core/geometry.h"
#include "reach/core/wallpaper_luminance.h"
#include "reach/ports/wallpaper_luminance.h"
#include "reach/support/layout.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_wallpaper_tone_mode
    {
        REACH_WALLPAPER_TONE_MODE_DISABLED = 0,
        REACH_WALLPAPER_TONE_MODE_AUTO = 1,
        REACH_WALLPAPER_TONE_MODE_LIGHT_TEXT = 2,
        REACH_WALLPAPER_TONE_MODE_DARK_TEXT = 3
    } reach_wallpaper_tone_mode;

    typedef enum reach_wallpaper_tone_suspend_reason
    {
        REACH_WALLPAPER_TONE_SUSPEND_GAME_MODE = 1u << 0,
        REACH_WALLPAPER_TONE_SUSPEND_SESSION_LOCKED = 1u << 1
    } reach_wallpaper_tone_suspend_reason;

    typedef struct reach_wallpaper_tone_service reach_wallpaper_tone_service;

    typedef void (*reach_wallpaper_tone_notify_any_thread)(void *user);

    reach_result
    reach_wallpaper_tone_service_create(reach_wallpaper_luminance_port port,
                                        reach_wallpaper_tone_notify_any_thread notify_any_thread,
                                        void *notify_user,
                                        reach_wallpaper_tone_service **out_service);
    void reach_wallpaper_tone_service_destroy(reach_wallpaper_tone_service *service);

    uint32_t reach_wallpaper_tone_service_register_target(reach_wallpaper_tone_service *service);
    void reach_wallpaper_tone_service_unregister_target(reach_wallpaper_tone_service *service,
                                                        uint32_t target_id);
    void reach_wallpaper_tone_service_set_target_strip(reach_wallpaper_tone_service *service,
                                                       uint32_t target_id,
                                                       reach_wallpaper_strip strip_bounds);
    void reach_wallpaper_tone_service_set_target_hidden(reach_wallpaper_tone_service *service,
                                                        uint32_t target_id, int32_t hidden);

    void reach_wallpaper_tone_service_set_mode(reach_wallpaper_tone_service *service,
                                               reach_wallpaper_tone_mode mode);
    void reach_wallpaper_tone_service_set_suspended(reach_wallpaper_tone_service *service,
                                                    uint32_t reason_mask, int32_t suspended);
    void reach_wallpaper_tone_service_request_measure(reach_wallpaper_tone_service *service);
    void reach_wallpaper_tone_service_notify_wallpaper_frame(reach_wallpaper_tone_service *service,
                                                             reach_rect_i32 monitor_bounds,
                                                             uint32_t width, uint32_t height,
                                                             const uint8_t *pixels, int32_t hdr);
    reach_wallpaper_tone
    reach_wallpaper_tone_service_tone(const reach_wallpaper_tone_service *service,
                                      uint32_t target_id);

#ifdef __cplusplus
}
#endif

#endif
