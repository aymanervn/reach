#include "desktop_host_internal.h"

// WORKAROUND: DWM draws host backdrop brushes black until WNF_IMSN_TRANSPARENCYPOLICY is 1, and
// only Explorer's immersive shell publishes it.
void reach_desktop_host_publish_transparency_policy(void)
{
    static const ULONGLONG wnf_imsn_transparency_policy = 0x0F950324A3BC4035ull;
    static int32_t published = -1;

    DWORD transparency = 1;
    DWORD size = sizeof(transparency);
    (void)RegGetValueW(HKEY_CURRENT_USER,
                       L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                       L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &size);
    HIGHCONTRASTW high_contrast = {sizeof(high_contrast)};
    bool high_contrast_on =
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high_contrast), &high_contrast, 0) &&
        (high_contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    SYSTEM_POWER_STATUS power = {};
    bool battery_saver_on = GetSystemPowerStatus(&power) && power.SystemStatusFlag != 0;

    DWORD allowed = transparency != 0 && !high_contrast_on && !battery_saver_on ? 1u : 0u;
    if (published == static_cast<int32_t>(allowed))
    {
        return;
    }

    typedef LONG(NTAPI * reach_publish_wnf_fn)(ULONGLONG, const void *, const void *, ULONG,
                                               const void *);
    reach_publish_wnf_fn publish = reinterpret_cast<reach_publish_wnf_fn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlPublishWnfStateData"));
    if (publish != nullptr &&
        publish(wnf_imsn_transparency_policy, nullptr, &allowed, sizeof(allowed), nullptr) >= 0)
    {
        published = static_cast<int32_t>(allowed);
    }
}
