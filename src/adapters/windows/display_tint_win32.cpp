#include "display_color_win32.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "windows_adapters_internal.h"

#include <windows.h>

#include <math.h>
#include <stdlib.h>

static const int REACH_DISPLAY_TINT_LEVELS = 256;
static const int REACH_DISPLAY_TINT_READBACK_TOLERANCE = 256;
static const double REACH_DISPLAY_TINT_NEUTRAL_KELVIN = 6500.0;

struct reach_display_tint_ramp
{
    WORD channels[3][REACH_DISPLAY_TINT_LEVELS];
};

static double reach_display_tint_unit(double value)
{
    return value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
}

static void reach_display_tint_blackbody(double kelvin, double out_channels[3])
{
    const double scaled = kelvin / 100.0;
    out_channels[0] = 1.0;
    out_channels[1] =
        reach_display_tint_unit((99.4708025861 * log(scaled) - 161.1195681661) / 255.0);
    out_channels[2] =
        reach_display_tint_unit((138.5177312231 * log(scaled - 10.0) - 305.0447927307) / 255.0);
}

static reach_display_tint_ramp reach_display_tint_build_ramp(double kelvin)
{
    double tint[3] = {};
    double neutral[3] = {};
    reach_display_tint_blackbody(kelvin, tint);
    reach_display_tint_blackbody(REACH_DISPLAY_TINT_NEUTRAL_KELVIN, neutral);

    reach_display_tint_ramp ramp = {};
    for (int channel = 0; channel < 3; ++channel)
    {
        const double gain = reach_display_tint_unit(tint[channel] / neutral[channel]);
        for (int level = 0; level < REACH_DISPLAY_TINT_LEVELS; ++level)
        {
            ramp.channels[channel][level] = (WORD)(gain * level * 257.0 + 0.5);
        }
    }
    return ramp;
}

static int32_t reach_display_tint_ramps_match(const reach_display_tint_ramp *left,
                                              const reach_display_tint_ramp *right)
{
    for (int channel = 0; channel < 3; ++channel)
    {
        for (int level = 0; level < REACH_DISPLAY_TINT_LEVELS; ++level)
        {
            if (abs((int)left->channels[channel][level] - (int)right->channels[channel][level]) >
                REACH_DISPLAY_TINT_READBACK_TOLERANCE)
            {
                return 0;
            }
        }
    }
    return 1;
}

static int32_t reach_display_tint_write(const wchar_t *device_name,
                                        const reach_display_tint_ramp *ramp)
{
    HDC dc = CreateDCW(device_name, nullptr, nullptr, nullptr);
    if (dc == nullptr)
    {
        return 0;
    }
    reach_display_tint_ramp wanted = *ramp;
    reach_display_tint_ramp actual = {};
    const int32_t written = SetDeviceGammaRamp(dc, &wanted) && GetDeviceGammaRamp(dc, &actual) &&
                            reach_display_tint_ramps_match(&wanted, &actual);
    DeleteDC(dc);
    return written;
}

static void reach_display_tint_write_all(const reach_display_tint_ramp *ramp, int32_t include_hdr,
                                         size_t *out_written, size_t *out_failed)
{
    *out_written = 0;
    *out_failed = 0;
    DISPLAY_DEVICEW device = {};
    device.cb = sizeof(device);
    for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &device, 0); ++index)
    {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == 0 ||
            (!include_hdr && reach_windows_display_hdr_enabled(device.DeviceName)))
        {
            continue;
        }
        if (reach_display_tint_write(device.DeviceName, ramp))
        {
            ++*out_written;
        }
        else
        {
            ++*out_failed;
        }
    }
}

static reach_result reach_display_tint_set_temperature(int32_t kelvin)
{
    if (kelvin < REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN ||
        kelvin > REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const reach_display_tint_ramp ramp = reach_display_tint_build_ramp(kelvin);
    size_t written = 0;
    size_t failed = 0;
    reach_display_tint_write_all(&ramp, 0, &written, &failed);
    if (failed != 0)
    {
        reach_log_error("display tint refused by a display");
    }
    return written != 0 ? REACH_OK : REACH_ERROR;
}

static reach_result reach_display_tint_clear(void)
{
    const reach_display_tint_ramp ramp =
        reach_display_tint_build_ramp(REACH_DISPLAY_TINT_NEUTRAL_KELVIN);
    size_t written = 0;
    size_t failed = 0;
    reach_display_tint_write_all(&ramp, 1, &written, &failed);
    if (failed != 0)
    {
        reach_log_error("display tint not cleared on every display");
    }
    return failed == 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_windows_create_display_tint(reach_display_tint_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    out_port->set_temperature = reach_display_tint_set_temperature;
    out_port->clear = reach_display_tint_clear;
    return REACH_OK;
}
