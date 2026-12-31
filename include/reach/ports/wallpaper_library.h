#ifndef REACH_PORTS_WALLPAPER_LIBRARY_H
#define REACH_PORTS_WALLPAPER_LIBRARY_H

#include <stdint.h>

#include "reach/core/config.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_wallpaper_library_callback_any_thread)(void *user);

    typedef enum reach_wallpaper_keep_status
    {
        REACH_WALLPAPER_KEEP_OK = 0,
        REACH_WALLPAPER_KEEP_NEEDS_CODEC,
        REACH_WALLPAPER_KEEP_UNREADABLE,
        REACH_WALLPAPER_KEEP_COPY_FAILED
    } reach_wallpaper_keep_status;

    typedef struct reach_wallpaper_keep_result
    {
        reach_wallpaper_keep_status status;
        uint16_t path[260];
    } reach_wallpaper_keep_result;

    typedef struct reach_wallpaper_library_port
    {
        void *userdata;

        reach_result (*keep)(void *userdata, const uint16_t *source,
                             const reach_config_snapshot *in_use,
                             reach_wallpaper_library_callback_any_thread notify, void *user);

        int32_t (*take)(void *userdata, reach_wallpaper_keep_result *out_result);

        void (*destroy)(void *userdata);
    } reach_wallpaper_library_port;

#ifdef __cplusplus
}
#endif
#endif
