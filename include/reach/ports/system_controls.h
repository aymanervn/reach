#ifndef REACH_PORTS_SYSTEM_CONTROLS_H
#define REACH_PORTS_SYSTEM_CONTROLS_H

#include "reach/core/theme.h"
#include "reach/core/system_state.h"
#include "reach/core/bluetooth.h"
#include "reach/support/util.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SYSTEM_CONTROLS_CHANGE_NETWORK (1u << 0)
#define REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH (1u << 1)
#define REACH_SYSTEM_CONTROLS_CHANGE_POWER (1u << 2)
#define REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS (1u << 3)
#define REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH_REQUEST (1u << 4)
#define REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS_OBSERVED (1u << 5)
#define REACH_SYSTEM_CONTROLS_CHANGE_ALL                                                           \
    (REACH_SYSTEM_CONTROLS_CHANGE_NETWORK | REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH |               \
     REACH_SYSTEM_CONTROLS_CHANGE_POWER | REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS)

    typedef void (*reach_system_controls_change_callback_any_thread)(void *user,
                                                                     uint32_t change_flags);

    typedef struct reach_system_controls_port
    {
        void *userdata;

        reach_result (*get_network_state)(void *userdata, reach_network_state *out_state);

        reach_result (*get_bluetooth_state)(void *userdata, reach_bluetooth_state *out_state);

        reach_result (*set_bluetooth_enabled)(void *userdata, int32_t enabled);

        reach_result (*request_bluetooth_enabled)(void *userdata, int32_t enabled);

        reach_result (*get_power_state)(void *userdata, reach_power_state *out_state);

        reach_result (*set_battery_saver_enabled)(void *userdata, int32_t enabled);

        reach_result (*get_brightness_state)(void *userdata, reach_brightness_state *out_state);

        reach_result (*set_brightness_level)(void *userdata, float level);

        reach_result (*get_observed_brightness_any_thread)(void *userdata,
                                                           reach_brightness_state *out_state);

        reach_result (*open_project_menu)(void *userdata);

        reach_result (*set_theme_modes)(void *userdata, reach_theme_mode system_mode,
                                        reach_theme_mode app_mode, int32_t enable_transparency);

        reach_result (*start_watching)(void *userdata,
                                       reach_system_controls_change_callback_any_thread callback,
                                       void *callback_user);

        void (*stop_watching)(void *userdata);

        void (*destroy)(void *userdata);
    } reach_system_controls_port;

#ifdef __cplusplus
}
#endif

#endif
