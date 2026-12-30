#ifndef REACH_CORE_SYSTEM_STATE_H
#define REACH_CORE_SYSTEM_STATE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SYSTEM_NETWORK_LABEL_CAPACITY 128

    typedef enum reach_network_kind
    {
        REACH_NETWORK_KIND_NONE = 0,
        REACH_NETWORK_KIND_ETHERNET,
        REACH_NETWORK_KIND_WIFI
    } reach_network_kind;

    typedef struct reach_network_state
    {
        reach_network_kind kind;
        int32_t connected;
        uint16_t label[REACH_SYSTEM_NETWORK_LABEL_CAPACITY];
        int32_t signal_strength;
    } reach_network_state;

    typedef struct reach_power_state
    {
        int32_t has_battery;
        int32_t battery_percent;
        int32_t battery_saver_on;
        int32_t battery_charging;
        int32_t battery_seconds_remaining;
    } reach_power_state;

    typedef struct reach_brightness_state
    {
        int32_t available;
        float level;
    } reach_brightness_state;

    typedef struct reach_mobile_hotspot_state
    {
        int32_t available;
        int32_t enabled;
        int32_t changing;
        int32_t device_count;
    } reach_mobile_hotspot_state;

#ifdef __cplusplus
}
#endif

#endif
