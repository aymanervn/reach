#include "reach/adapters/windows/system_adapters.h"

#include "reach/ports/system_sound.h"

#include <windows.h>
#include <mmsystem.h>

#include <memory>
#include <new>
#include <wchar.h>

struct reach_system_sound_request
{
    wchar_t custom_path[MAX_PATH];
};

static void CALLBACK reach_system_sound_play_on_worker(PTP_CALLBACK_INSTANCE instance,
                                                       void *context)
{
    std::unique_ptr<reach_system_sound_request> request(
        static_cast<reach_system_sound_request *>(context));
    (void)CallbackMayRunLong(instance);
    if (request->custom_path[0] != 0 &&
        PlaySoundW(request->custom_path, nullptr, SND_FILENAME | SND_SYNC | SND_NODEFAULT))
    {
        return;
    }
    (void)PlaySoundW(L"Notification.Default", nullptr, SND_ALIAS | SND_SYNC | SND_NODEFAULT);
}

static void reach_system_sound_play(void *, reach_system_sound sound, const uint16_t *custom_path)
{
    if (sound != REACH_SYSTEM_SOUND_NOTIFICATION)
    {
        return;
    }
    std::unique_ptr<reach_system_sound_request> request(new (std::nothrow)
                                                            reach_system_sound_request());
    if (request == nullptr)
    {
        return;
    }
    if (custom_path != nullptr)
    {
        (void)wcsncpy_s(request->custom_path, reinterpret_cast<const wchar_t *>(custom_path),
                        _TRUNCATE);
    }
    if (TrySubmitThreadpoolCallback(reach_system_sound_play_on_worker, request.get(), nullptr))
    {
        (void)request.release();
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
