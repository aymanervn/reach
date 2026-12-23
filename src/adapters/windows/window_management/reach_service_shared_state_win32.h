#ifndef REACH_SERVICE_SHARED_STATE_WIN32_H
#define REACH_SERVICE_SHARED_STATE_WIN32_H

#include "reach/protocol/reach_service_protocol.h"

enum reach_service_shared_reader_event : uint32_t
{
    REACH_SERVICE_SHARED_EVENT_CONNECTED = 1,
    REACH_SERVICE_SHARED_EVENT_DISCONNECTED = 2,
    REACH_SERVICE_SHARED_EVENT_WINDOWS_CHANGED = 3,
    REACH_SERVICE_SHARED_EVENT_HOTKEYS_CHANGED = 4,
    REACH_SERVICE_SHARED_EVENT_GAME_MODE_CHANGED = 5,
    REACH_SERVICE_SHARED_EVENT_WINDOW_MANIPULATION_CHANGED = 6,
};

typedef void (*reach_service_shared_reader_callback_on_worker)(
    void *user, reach_service_shared_reader_event event);

reach_result reach_service_shared_writer_start(void);
void reach_service_shared_writer_stop(void);
reach_result reach_service_shared_publish_windows(const reach_service_window_snapshot *windows,
                                                  uint32_t window_count);
reach_result reach_service_shared_bump_window_sequence(void);
reach_result reach_service_shared_publish_window_manipulation(
    const reach_service_window_manipulation *manipulation);
reach_result reach_service_shared_finish_window_manipulation(
    const reach_service_window_manipulation *manipulation,
    const reach_service_window_snapshot *windows, uint32_t window_count);
reach_result reach_service_shared_publish_game_mode(int32_t active);
reach_result reach_service_shared_append_hotkey(uint32_t key, uint32_t action, uint32_t modifiers);
reach_result reach_service_shared_append_gesture(uint32_t ui_event);
void *reach_service_shared_placements_event(void);
int32_t reach_service_shared_window_hidden(uint64_t window);
uint64_t reach_service_shared_copy_press_areas(reach_service_press_area *out_areas,
                                               uint32_t max_areas, uint32_t *out_count);
reach_result reach_service_shared_drain_placements(uint64_t *io_last_sequence,
                                                   reach_service_window_placement *out_placements,
                                                   uint32_t max_placements, uint32_t *out_count);

reach_result
reach_service_shared_reader_subscribe(reach_service_shared_reader_callback_on_worker callback,
                                      void *user);
void reach_service_shared_reader_unsubscribe(void *user);
int32_t reach_service_shared_reader_connected(void);
uint32_t reach_service_shared_reader_writer_pid(void);
reach_result
reach_service_shared_publish_placements(const reach_service_window_placement *placements,
                                        uint32_t count);
reach_result reach_service_shared_set_window_hidden(uint64_t window, int32_t hidden);
reach_result reach_service_shared_publish_press_areas(const reach_service_press_area *areas,
                                                      uint32_t count);
reach_result reach_service_shared_copy_windows(reach_service_window_snapshot *windows,
                                               uint32_t max_windows, uint32_t *out_window_count);
reach_result reach_service_shared_copy_hotkeys_since(
    uint64_t last_consumed_event, reach_service_hotkey_record *records, uint32_t max_records,
    uint32_t *out_record_count, int32_t *out_missed, uint64_t *out_first_available,
    uint64_t *out_last_available);
reach_result reach_service_shared_copy_game_mode(int32_t *out_active);
reach_result
reach_service_shared_copy_window_manipulation(reach_service_window_manipulation *out_manipulation);

#endif
