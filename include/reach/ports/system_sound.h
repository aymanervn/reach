#ifndef REACH_PORTS_SYSTEM_SOUND_H
#define REACH_PORTS_SYSTEM_SOUND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_system_sound
    {
        REACH_SYSTEM_SOUND_NOTIFICATION = 0
    } reach_system_sound;

    typedef struct reach_system_sound_port
    {
        void *userdata;

        void (*play)(void *userdata, reach_system_sound sound, const uint16_t *custom_path);

        void (*destroy)(void *userdata);
    } reach_system_sound_port;

#ifdef __cplusplus
}
#endif
#endif
