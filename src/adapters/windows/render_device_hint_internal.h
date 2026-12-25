#ifndef REACH_RENDER_DEVICE_HINT_INTERNAL_H
#define REACH_RENDER_DEVICE_HINT_INTERNAL_H

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_render_device_hint
    {
        REACH_RENDER_DEVICE_HINT_NONE = 0,
        REACH_RENDER_DEVICE_HINT_DISPLAY = 1,
        REACH_RENDER_DEVICE_HINT_RESUME = 2,
        REACH_RENDER_DEVICE_HINT_UNLOCK = 3
    } reach_render_device_hint;

    void reach_windows_render_device_hint(reach_render_device_hint hint);
    reach_render_device_hint reach_windows_render_device_take_hint(void);
    void reach_windows_render_device_set_hint_wake(void *event_handle);

#ifdef __cplusplus
}
#endif

#endif
