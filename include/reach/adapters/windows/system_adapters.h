#ifndef REACH_ADAPTERS_WINDOWS_SYSTEM_ADAPTERS_H
#define REACH_ADAPTERS_WINDOWS_SYSTEM_ADAPTERS_H

#include "reach/ports/app_update.h"
#include "reach/ports/audio_volume.h"
#include "reach/ports/bluetooth.h"
#include "reach/ports/clipboard.h"
#include "reach/ports/clock.h"
#include "reach/ports/desktop_items.h"
#include "reach/ports/input_language.h"
#include "reach/ports/input_source.h"
#include "reach/ports/item_drag.h"
#include "reach/ports/item_menu.h"
#include "reach/ports/media_controls.h"
#include "reach/ports/monitor.h"
#include "reach/ports/notification_listener.h"
#include "reach/ports/popup_capture.h"
#include "reach/ports/power_session.h"
#include "reach/ports/recycle_bin.h"
#include "reach/ports/file_picker.h"
#include "reach/ports/screen_time_store.h"
#include "reach/ports/system_controls.h"
#include "reach/ports/system_sound.h"
#include "reach/ports/system_stats.h"
#include "reach/ports/tray_provider.h"
#include "reach/ports/user_account.h"
#include "reach/ports/wallpaper_service.h"
#include "reach/ports/wifi.h"
#include "reach/ports/windows_update.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_windows_create_audio_volume(reach_audio_volume_port *out_port);
    reach_result reach_windows_create_system_controls(reach_system_controls_port *out_port);
    reach_result reach_windows_create_wifi(reach_wifi_port *out_port);
    reach_result reach_windows_create_bluetooth(reach_bluetooth_port *out_port);
    reach_result
    reach_windows_create_notification_listener(reach_notification_listener_port *out_port);
    reach_result reach_windows_create_system_sound(reach_system_sound_port *out_port);
    reach_result reach_windows_create_file_picker(reach_file_picker_port *out_port);
    reach_result reach_windows_create_power_session(reach_power_session_port *out_port);
    reach_result reach_windows_screen_time_path(uint16_t *path, size_t path_count);
    reach_result reach_windows_create_screen_time_store(const uint16_t *path,
                                                        reach_screen_time_store_port *out_port);
    reach_result reach_windows_create_media_controls(reach_media_controls_port *out_port);
    reach_result reach_windows_create_clock(reach_clock_port *out_port);
    reach_result reach_windows_create_input_language(reach_input_language_port *out_port);
    reach_result reach_windows_create_system_stats(reach_system_stats_port *out_port);
    reach_result reach_windows_create_monitor_list(reach_monitor_port *out_port);
    reach_result reach_windows_create_user_account(reach_user_account_port *out_port);
    reach_result reach_windows_create_tray_provider(reach_tray_provider_port *out_port);
    reach_result reach_windows_create_recycle_bin(reach_recycle_bin_port *out_port);
    reach_result reach_windows_create_desktop_items(reach_desktop_items_port *out_port);
    reach_result reach_windows_create_item_menu(reach_item_menu_port *out_port);
    reach_result reach_windows_create_item_drag(reach_item_drag_port *out_port);
    reach_result reach_windows_create_clipboard_provider(reach_clipboard_port *out_port);
    reach_result reach_windows_create_input_source(reach_input_source_port *out_port);
    reach_result reach_windows_create_popup_capture(reach_popup_capture_port *out_port);
    reach_result reach_windows_create_wallpaper_service(reach_wallpaper_service_port *out_port);
    reach_result reach_windows_create_windows_update(reach_windows_update_port *out_port);
    reach_result reach_windows_create_app_update(reach_app_update_port *out_port);

#ifdef __cplusplus
}
#endif

#endif
