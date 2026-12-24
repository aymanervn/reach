#include "reach/adapters/windows/system_adapters.h"

#include "reach/ports/system_sound.h"

#include <windows.h>
#include <mmsystem.h>

static void reach_system_sound_play(void *, reach_system_sound sound)
{
    if (sound == REACH_SYSTEM_SOUND_NOTIFICATION)
    {
        PlaySoundW(L"Notification.Default", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
    }
}

static void reach_system_sound_destroy(void *)
{
}

reach_result reach_windows_create_system_sound(reach_system_sound_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    out_port->play = reach_system_sound_play;
    out_port->destroy = reach_system_sound_destroy;
    return REACH_OK;
}
