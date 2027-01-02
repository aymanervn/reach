#ifndef REACH_PORTS_WALLPAPER_LIBRARY_H
#define REACH_PORTS_WALLPAPER_LIBRARY_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/config.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_WALLPAPER_LIBRARY_CAPACITY 128

    typedef void (*reach_wallpaper_library_callback_any_thread)(void *user);

    typedef enum reach_wallpaper_keep_status
    {
        REACH_WALLPAPER_KEEP_OK = 0,
        REACH_WALLPAPER_KEEP_NEEDS_CODEC,
        REACH_WALLPAPER_KEEP_UNREADABLE,
        REACH_WALLPAPER_KEEP_COPY_FAILED
    } reach_wallpaper_keep_status;

    typedef enum reach_wallpaper_keep_reason
    {
        REACH_WALLPAPER_KEEP_TO_SHOW = 0,
        REACH_WALLPAPER_KEEP_TO_ADD,
        REACH_WALLPAPER_KEEP_REPLACED
    } reach_wallpaper_keep_reason;

    typedef struct reach_wallpaper_keep_result
    {
        reach_wallpaper_keep_status status;
        reach_wallpaper_keep_reason reason;
        size_t monitor_index;
        uint16_t source[260];
        uint16_t path[260];
    } reach_wallpaper_keep_result;

    typedef struct reach_wallpaper_measure
    {
        uint16_t path[260];
        uint32_t width;
        uint32_t height;
    } reach_wallpaper_measure;

    typedef struct reach_wallpaper_listing
    {
        size_t count;
        uint16_t paths[REACH_WALLPAPER_LIBRARY_CAPACITY][260];
        int32_t has_more;
        size_t shown_count;
        reach_wallpaper_measure shown[REACH_MAX_WALLPAPER_MONITORS];
    } reach_wallpaper_listing;

    typedef struct reach_wallpaper_library_port
    {
        void *userdata;

        reach_result (*keep)(void *userdata, const uint16_t *source,
                             reach_wallpaper_keep_reason reason, size_t monitor_index);

        reach_result (*remove)(void *userdata, const uint16_t *path);

        reach_result (*list)(void *userdata, const uint16_t *const *shown, size_t shown_count);

        int32_t (*take_kept)(void *userdata, reach_wallpaper_keep_result *out_result);

        int32_t (*take_listing)(void *userdata, reach_wallpaper_listing *out_listing);

        void (*destroy)(void *userdata);
    } reach_wallpaper_library_port;

#ifdef __cplusplus
}
#endif
#endif
