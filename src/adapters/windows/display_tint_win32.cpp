#include "display_color_win32.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/render_adapters.h"
#include "reach/core/config.h"
#include <windows.h>

#include <math.h>
#include <stdlib.h>

static const int REACH_DISPLAY_TINT_LEVELS = 256;
static const int REACH_DISPLAY_TINT_READBACK_TOLERANCE = 256;
static const double REACH_DISPLAY_TINT_NEUTRAL_KELVIN = 6500.0;
static const wchar_t REACH_DISPLAY_TINT_SESSION_KEY[] = L"Software\\ReachDisplayTint";

struct reach_display_tint_ramp
{
    WORD channels[3][REACH_DISPLAY_TINT_LEVELS];
};

struct reach_display_tint_record
{
    reach_display_tint_ramp original;
    reach_display_tint_ramp applied;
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

static reach_display_tint_ramp reach_display_tint_warm(const reach_display_tint_ramp *original,
                                                       double kelvin)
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
            ramp.channels[channel][level] = (WORD)(gain * original->channels[channel][level] + 0.5);
        }
    }
    return ramp;
}

static reach_display_tint_ramp reach_display_tint_linear(void)
{
    reach_display_tint_ramp ramp = {};
    for (int channel = 0; channel < 3; ++channel)
    {
        for (int level = 0; level < REACH_DISPLAY_TINT_LEVELS; ++level)
        {
            ramp.channels[channel][level] = (WORD)(level * 257);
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

static int32_t reach_display_tint_load_record(const wchar_t *device_name,
                                              reach_display_tint_record *out_record)
{
    DWORD size = sizeof(*out_record);
    return RegGetValueW(HKEY_CURRENT_USER, REACH_DISPLAY_TINT_SESSION_KEY, device_name,
                        RRF_RT_REG_BINARY, nullptr, out_record, &size) == ERROR_SUCCESS &&
           size == sizeof(*out_record);
}

static int32_t reach_display_tint_save_record(const wchar_t *device_name,
                                              const reach_display_tint_record *record)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REACH_DISPLAY_TINT_SESSION_KEY, 0, nullptr,
                        REG_OPTION_VOLATILE, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
    {
        return 0;
    }
    const LSTATUS status = RegSetValueExW(key, device_name, 0, REG_BINARY,
                                          reinterpret_cast<const BYTE *>(record), sizeof(*record));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

static int32_t reach_display_tint_write(HDC dc, reach_display_tint_ramp wanted,
                                        reach_display_tint_ramp *out_actual)
{
    const BOOL accepted = SetDeviceGammaRamp(dc, &wanted);
    reach_display_tint_ramp actual = {};
    if (!GetDeviceGammaRamp(dc, &actual))
    {
        return 0;
    }
    *out_actual = actual;
    return accepted && reach_display_tint_ramps_match(&wanted, &actual);
}

static int32_t reach_display_tint_apply(HDC dc, const wchar_t *device_name, int32_t kelvin)
{
    reach_display_tint_ramp current = {};
    if (!GetDeviceGammaRamp(dc, &current))
    {
        return 0;
    }
    reach_display_tint_record record = {};
    if (!reach_display_tint_load_record(device_name, &record) ||
        !reach_display_tint_ramps_match(&record.applied, &current))
    {
        record.original = current;
    }
    record.applied = reach_display_tint_warm(&record.original, kelvin);
    if (!reach_display_tint_save_record(device_name, &record))
    {
        return 0;
    }
    const int32_t written = reach_display_tint_write(dc, record.applied, &record.applied);
    (void)reach_display_tint_save_record(device_name, &record);
    return written;
}

static int32_t reach_display_tint_restore(HDC dc, const wchar_t *device_name)
{
    reach_display_tint_record record = {};
    if (!reach_display_tint_load_record(device_name, &record))
    {
        return 1;
    }
    reach_display_tint_ramp current = {};
    if (!GetDeviceGammaRamp(dc, &current))
    {
        return 0;
    }
    if (reach_display_tint_ramps_match(&record.applied, &current) &&
        !reach_display_tint_write(dc, record.original, &record.applied) &&
        !reach_display_tint_write(dc, reach_display_tint_linear(), &record.applied))
    {
        (void)reach_display_tint_save_record(device_name, &record);
        return 0;
    }
    (void)RegDeleteKeyValueW(HKEY_CURRENT_USER, REACH_DISPLAY_TINT_SESSION_KEY, device_name);
    return 1;
}

static reach_result reach_display_tint_set_temperature(int32_t kelvin)
{
    if (kelvin < REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN ||
        kelvin > REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = REACH_ERROR;
    DISPLAY_DEVICEW device = {};
    device.cb = sizeof(device);
    for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &device, 0); ++index)
    {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == 0 ||
            reach_windows_display_hdr_enabled(device.DeviceName))
        {
            continue;
        }
        HDC dc = CreateDCW(device.DeviceName, nullptr, nullptr, nullptr);
        if (dc != nullptr && reach_display_tint_apply(dc, device.DeviceName, kelvin))
        {
            result = REACH_OK;
        }
        else
        {
            reach_log_error("display tint refused by a display");
        }
        if (dc != nullptr)
        {
            DeleteDC(dc);
        }
    }
    return result;
}

static reach_result reach_display_tint_clear(void)
{
    reach_result result = REACH_OK;
    DISPLAY_DEVICEW device = {};
    device.cb = sizeof(device);
    for (DWORD index = 0; EnumDisplayDevicesW(nullptr, index, &device, 0); ++index)
    {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == 0)
        {
            continue;
        }
        HDC dc = CreateDCW(device.DeviceName, nullptr, nullptr, nullptr);
        if (dc == nullptr || !reach_display_tint_restore(dc, device.DeviceName))
        {
            reach_log_error("display tint not cleared on every display");
            result = REACH_ERROR;
        }
        if (dc != nullptr)
        {
            DeleteDC(dc);
        }
    }
    return result;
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
