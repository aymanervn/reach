#ifndef REACH_TESTS_TEST_PORT_STUBS_H
#define REACH_TESTS_TEST_PORT_STUBS_H

#ifdef REACH_PORTS_APP_LAUNCHER_H
static inline reach_result reach_test_stub_app_launcher_allow_foreground(reach_app_launcher *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_app_launcher_launch(reach_app_launcher *,
                                                               const reach_app_launch_request *,
                                                               reach_app_launch_failure *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_app_launcher_resolve_system_tool(reach_app_launcher *, reach_system_tool,
                                                 reach_app_launch_request *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_app_launcher_destroy(reach_app_launcher *)
{
}
static inline reach_app_launcher_port reach_test_stub_app_launcher_port(void)
{
    reach_app_launcher_port port = {};
    port.ops.allow_foreground = reach_test_stub_app_launcher_allow_foreground;
    port.ops.launch = reach_test_stub_app_launcher_launch;
    port.ops.resolve_system_tool = reach_test_stub_app_launcher_resolve_system_tool;
    port.ops.destroy = reach_test_stub_app_launcher_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_AUDIO_VOLUME_H
static inline reach_result reach_test_stub_audio_volume_get_state(void *,
                                                                  reach_audio_volume_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_audio_volume_set_level(void *, float)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_audio_volume_set_muted(void *, int32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_audio_volume_get_input_state(void *,
                                                                        reach_audio_volume_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_audio_volume_set_input_level(void *, float)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_audio_volume_set_input_muted(void *, int32_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_audio_volume_list_sessions(void *, reach_audio_volume_session_list *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_audio_volume_list_output_devices(void *, reach_audio_output_device_list *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_audio_volume_set_session_level(void *, const uint16_t *,
                                                                          float)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_audio_volume_set_session_muted(void *, const uint16_t *,
                                                                          int32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_audio_volume_set_default_output_device(void *,
                                                                                  const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_audio_volume_start_watching(void *, reach_audio_volume_change_callback_any_thread,
                                            void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_audio_volume_stop_watching(void *)
{
}
static inline void reach_test_stub_audio_volume_destroy(void *)
{
}
static inline reach_audio_volume_port reach_test_stub_audio_volume_port(void)
{
    reach_audio_volume_port port = {};
    port.get_state = reach_test_stub_audio_volume_get_state;
    port.set_level = reach_test_stub_audio_volume_set_level;
    port.set_muted = reach_test_stub_audio_volume_set_muted;
    port.get_input_state = reach_test_stub_audio_volume_get_input_state;
    port.set_input_level = reach_test_stub_audio_volume_set_input_level;
    port.set_input_muted = reach_test_stub_audio_volume_set_input_muted;
    port.list_sessions = reach_test_stub_audio_volume_list_sessions;
    port.list_output_devices = reach_test_stub_audio_volume_list_output_devices;
    port.set_session_level = reach_test_stub_audio_volume_set_session_level;
    port.set_session_muted = reach_test_stub_audio_volume_set_session_muted;
    port.set_default_output_device = reach_test_stub_audio_volume_set_default_output_device;
    port.start_watching = reach_test_stub_audio_volume_start_watching;
    port.stop_watching = reach_test_stub_audio_volume_stop_watching;
    port.destroy = reach_test_stub_audio_volume_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_CLIPBOARD_H
static inline reach_result reach_test_stub_clipboard_start(reach_clipboard_provider *,
                                                           reach_clipboard_changed_callback, void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_clipboard_stop(reach_clipboard_provider *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_clipboard_capture_current(reach_clipboard_provider *,
                                                                     reach_clipboard_item *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_clipboard_read_text(reach_clipboard_provider *,
                                                               uint16_t *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t reach_test_stub_clipboard_has_files(reach_clipboard_provider *)
{
    return 0;
}
static inline reach_result reach_test_stub_clipboard_restore(reach_clipboard_provider *, uint64_t)
{
    return REACH_OK;
}
static inline void reach_test_stub_clipboard_release(reach_clipboard_provider *, uint64_t)
{
}
static inline void reach_test_stub_clipboard_destroy(reach_clipboard_provider *)
{
}
static inline reach_result reach_test_stub_clipboard_set_image(reach_clipboard_provider *,
                                                               const reach_image_view *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_clipboard_save_item(reach_clipboard_provider *, uint64_t,
                                                               reach_clipboard_save_ready_callback,
                                                               void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_clipboard_write_save_on_worker(reach_clipboard_save_request *)
{
}
static inline void reach_test_stub_clipboard_destroy_save_any_thread(reach_clipboard_save_request *)
{
}
static inline reach_clipboard_port reach_test_stub_clipboard_port(void)
{
    reach_clipboard_port port = {};
    port.ops.start = reach_test_stub_clipboard_start;
    port.ops.stop = reach_test_stub_clipboard_stop;
    port.ops.capture_current = reach_test_stub_clipboard_capture_current;
    port.ops.restore = reach_test_stub_clipboard_restore;
    port.ops.read_text = reach_test_stub_clipboard_read_text;
    port.ops.has_files = reach_test_stub_clipboard_has_files;
    port.ops.release = reach_test_stub_clipboard_release;
    port.ops.destroy = reach_test_stub_clipboard_destroy;
    port.ops.set_image = reach_test_stub_clipboard_set_image;
    port.ops.save_item = reach_test_stub_clipboard_save_item;
    port.ops.write_save_on_worker = reach_test_stub_clipboard_write_save_on_worker;
    port.ops.destroy_save_any_thread = reach_test_stub_clipboard_destroy_save_any_thread;
    return port;
}
#endif

#ifdef REACH_PORTS_CLOCK_H
static inline reach_result reach_test_stub_clock_sample_local(reach_clock_source *,
                                                              reach_clock_sample *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_clock_destroy(reach_clock_source *)
{
}
static inline reach_clock_port reach_test_stub_clock_port(void)
{
    reach_clock_port port = {};
    port.ops.sample_local = reach_test_stub_clock_sample_local;
    port.ops.destroy = reach_test_stub_clock_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_CONFIG_STORE_H
static inline reach_result reach_test_stub_config_store_begin_transaction(reach_config_store *)
{
    return REACH_OK;
}
static inline void reach_test_stub_config_store_end_transaction(reach_config_store *)
{
}
static inline reach_result reach_test_stub_config_store_load(reach_config_store *,
                                                             reach_config_snapshot *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_config_store_save(reach_config_store *,
                                                             const reach_config_snapshot *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_config_store_destroy(reach_config_store *)
{
}
static inline reach_config_store_port reach_test_stub_config_store_port(void)
{
    reach_config_store_port port = {};
    port.ops.begin_transaction = reach_test_stub_config_store_begin_transaction;
    port.ops.end_transaction = reach_test_stub_config_store_end_transaction;
    port.ops.load = reach_test_stub_config_store_load;
    port.ops.save = reach_test_stub_config_store_save;
    port.ops.destroy = reach_test_stub_config_store_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_DESKTOP_ITEMS_H
static inline reach_result
reach_test_stub_desktop_items_list_on_worker(reach_desktop_items_source *, reach_desktop_item *,
                                             size_t, size_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_desktop_items_start_watch(reach_desktop_items_source *,
                                          void (*changed_on_worker)(void *), void *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_desktop_items_stop_watch(reach_desktop_items_source *)
{
}
static inline reach_result
reach_test_stub_desktop_items_load_on_worker(reach_desktop_items_source *,
                                             reach_desktop_placement *, size_t, size_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_desktop_items_save_on_worker(reach_desktop_items_source *,
                                             const reach_desktop_placement *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_desktop_items_destroy(reach_desktop_items_source *)
{
}
static inline reach_desktop_items_port reach_test_stub_desktop_items_port(void)
{
    reach_desktop_items_port port = {};
    port.ops.list_on_worker = reach_test_stub_desktop_items_list_on_worker;
    port.ops.start_watch = reach_test_stub_desktop_items_start_watch;
    port.ops.stop_watch = reach_test_stub_desktop_items_stop_watch;
    port.ops.load_placements_on_worker = reach_test_stub_desktop_items_load_on_worker;
    port.ops.save_placements_on_worker = reach_test_stub_desktop_items_save_on_worker;
    port.ops.destroy = reach_test_stub_desktop_items_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_FILE_BROWSER_H
static inline reach_result reach_test_stub_file_browser_open_default(reach_file_browser *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_file_browser_open_path(reach_file_browser *,
                                                                  const uint16_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_file_browser_reveal_path(reach_file_browser *,
                                                                    const uint16_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_file_browser_open_shell_location(reach_file_browser *,
                                                                            const uint16_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_file_browser_open_recycle_bin(reach_file_browser *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t reach_test_stub_file_browser_path_exists(reach_file_browser *,
                                                               const uint16_t *)
{
    return 0;
}
static inline void reach_test_stub_file_browser_destroy(reach_file_browser *)
{
}
static inline reach_file_browser_port reach_test_stub_file_browser_port(void)
{
    reach_file_browser_port port = {};
    port.ops.open_default = reach_test_stub_file_browser_open_default;
    port.ops.open_path = reach_test_stub_file_browser_open_path;
    port.ops.reveal_path = reach_test_stub_file_browser_reveal_path;
    port.ops.open_shell_location = reach_test_stub_file_browser_open_shell_location;
    port.ops.open_recycle_bin = reach_test_stub_file_browser_open_recycle_bin;
    port.ops.path_exists = reach_test_stub_file_browser_path_exists;
    port.ops.destroy = reach_test_stub_file_browser_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_FILE_HANDLERS_H
static inline reach_result
reach_test_stub_file_handlers_start_watching(reach_file_handler_provider *,
                                             reach_file_open_request_callback_any_thread, void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_file_handlers_stop_watching(reach_file_handler_provider *)
{
}
static inline reach_result
reach_test_stub_file_handlers_list_handlers(reach_file_handler_provider *, const uint16_t *,
                                            reach_file_handler_list *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_file_open_outcome
reach_test_stub_file_handlers_open_with_handler(reach_file_handler_provider *, const uint16_t *,
                                                uint64_t)
{
    return REACH_FILE_OPEN_FAILED;
}
static inline int32_t reach_test_stub_file_handlers_pick_program(reach_file_handler_provider *,
                                                                 uint16_t *, size_t)
{
    return 0;
}
static inline reach_file_open_outcome
reach_test_stub_file_handlers_open_with_program(reach_file_handler_provider *, const uint16_t *,
                                                const uint16_t *)
{
    return REACH_FILE_OPEN_FAILED;
}
static inline reach_result
reach_test_stub_file_handlers_show_system_chooser(reach_file_handler_provider *, const uint16_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_file_handlers_destroy(reach_file_handler_provider *)
{
}
static inline reach_file_handlers_port reach_test_stub_file_handlers_port(void)
{
    reach_file_handlers_port port = {};
    port.ops.start_watching = reach_test_stub_file_handlers_start_watching;
    port.ops.stop_watching = reach_test_stub_file_handlers_stop_watching;
    port.ops.list_handlers = reach_test_stub_file_handlers_list_handlers;
    port.ops.open_with_handler = reach_test_stub_file_handlers_open_with_handler;
    port.ops.pick_program = reach_test_stub_file_handlers_pick_program;
    port.ops.open_with_program = reach_test_stub_file_handlers_open_with_program;
    port.ops.show_system_chooser = reach_test_stub_file_handlers_show_system_chooser;
    port.ops.destroy = reach_test_stub_file_handlers_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_FOREGROUND_WATCHER_H
static inline reach_result
reach_test_stub_foreground_watcher_start(reach_foreground_watcher *,
                                         reach_foreground_watcher_callback, void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_foreground_watcher_stop(reach_foreground_watcher *)
{
    return REACH_OK;
}
static inline reach_window_id
reach_test_stub_foreground_watcher_foreground(const reach_foreground_watcher *)
{
    return 0;
}
static inline void reach_test_stub_foreground_watcher_destroy(reach_foreground_watcher *)
{
}
static inline reach_foreground_watcher_port reach_test_stub_foreground_watcher_port(void)
{
    reach_foreground_watcher_port port = {};
    port.ops.start = reach_test_stub_foreground_watcher_start;
    port.ops.stop = reach_test_stub_foreground_watcher_stop;
    port.ops.foreground = reach_test_stub_foreground_watcher_foreground;
    port.ops.destroy = reach_test_stub_foreground_watcher_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_INPUT_SOURCE_H
static inline reach_result reach_test_stub_input_source_start(reach_input_source *,
                                                              reach_input_event_callback, void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_input_source_stop(reach_input_source *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_input_source_get_pointer_position(reach_input_source *,
                                                                             reach_point_i32 *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_input_source_set_pointer_region(reach_input_source *,
                                                                           uint32_t,
                                                                           const reach_rect_union *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_input_source_get_window_manipulation(reach_input_source *,
                                                     reach_window_manipulation *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_input_source_destroy(reach_input_source *)
{
}
static inline reach_input_source_port reach_test_stub_input_source_port(void)
{
    reach_input_source_port port = {};
    port.ops.start = reach_test_stub_input_source_start;
    port.ops.stop = reach_test_stub_input_source_stop;
    port.ops.get_pointer_position = reach_test_stub_input_source_get_pointer_position;
    port.ops.set_pointer_region = reach_test_stub_input_source_set_pointer_region;
    port.ops.get_window_manipulation = reach_test_stub_input_source_get_window_manipulation;
    port.ops.destroy = reach_test_stub_input_source_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_INSTALLED_APPS_H
static inline reach_result reach_test_stub_installed_apps_enumerate(reach_installed_apps *,
                                                                    reach_installed_app_list *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_installed_apps_uninstall(reach_installed_apps *,
                                                                    const reach_installed_app *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_installed_apps_manage(reach_installed_apps *,
                                                                 const reach_installed_app *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_installed_apps_thread_attach_on_worker(reach_installed_apps *)
{
}
static inline void reach_test_stub_installed_apps_thread_detach_on_worker(reach_installed_apps *)
{
}
static inline void reach_test_stub_installed_apps_destroy(reach_installed_apps *)
{
}
static inline reach_installed_apps_port reach_test_stub_installed_apps_port(void)
{
    reach_installed_apps_port port = {};
    port.ops.enumerate = reach_test_stub_installed_apps_enumerate;
    port.ops.uninstall = reach_test_stub_installed_apps_uninstall;
    port.ops.manage = reach_test_stub_installed_apps_manage;
    port.ops.thread_attach_on_worker = reach_test_stub_installed_apps_thread_attach_on_worker;
    port.ops.thread_detach_on_worker = reach_test_stub_installed_apps_thread_detach_on_worker;
    port.ops.destroy = reach_test_stub_installed_apps_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_ITEM_DRAG_H
static inline reach_result
reach_test_stub_item_drag_drag_on_worker(reach_item_drag *, const reach_desktop_item *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_item_drag_set_cancelled_any_thread(reach_item_drag *, int32_t)
{
}
static inline int32_t reach_test_stub_item_drag_is_over_other_app(reach_item_drag *, int32_t,
                                                                  int32_t)
{
    return 0;
}
static inline reach_result reach_test_stub_item_drag_accept_drops(reach_item_drag *,
                                                                  const reach_window_id *, size_t,
                                                                  reach_item_drop_callback, void *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t
reach_test_stub_item_drag_save_drop_on_worker(reach_item_drag *, reach_item_drop_callback_on_worker,
                                              void *)
{
    return 0;
}
static inline void reach_test_stub_item_drag_finish(reach_item_drag *)
{
}
static inline void reach_test_stub_item_drag_destroy(reach_item_drag *)
{
}
static inline reach_item_drag_port reach_test_stub_item_drag_port(void)
{
    reach_item_drag_port port = {};
    port.ops.drag_on_worker = reach_test_stub_item_drag_drag_on_worker;
    port.ops.set_cancelled_any_thread = reach_test_stub_item_drag_set_cancelled_any_thread;
    port.ops.is_over_other_app = reach_test_stub_item_drag_is_over_other_app;
    port.ops.accept_drops = reach_test_stub_item_drag_accept_drops;
    port.ops.save_drop_on_worker = reach_test_stub_item_drag_save_drop_on_worker;
    port.ops.finish_drag = reach_test_stub_item_drag_finish;
    port.ops.destroy = reach_test_stub_item_drag_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_ITEM_MENU_H
static inline reach_result reach_test_stub_item_menu_run_on_worker(reach_item_menu *,
                                                                   const reach_item_menu_request *,
                                                                   reach_item_menu_reply *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_item_menu_set_cancelled_any_thread(reach_item_menu *, int32_t)
{
}
static inline void reach_test_stub_item_menu_destroy(reach_item_menu *)
{
}
static inline reach_item_menu_port reach_test_stub_item_menu_port(void)
{
    reach_item_menu_port port = {};
    port.ops.run_on_worker = reach_test_stub_item_menu_run_on_worker;
    port.ops.set_cancelled_any_thread = reach_test_stub_item_menu_set_cancelled_any_thread;
    port.ops.destroy = reach_test_stub_item_menu_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_MEDIA_CONTROLS_H
static inline reach_result reach_test_stub_media_controls_get_state(void *,
                                                                    reach_media_controls_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_media_controls_get_cover(void *, uint64_t,
                                                                    reach_media_cover *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_media_controls_release_cover(void *, uint64_t)
{
}
static inline reach_result reach_test_stub_media_controls_previous_track(void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_media_controls_play_pause(void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_media_controls_next_track(void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_media_controls_start_watching(
    void *, reach_media_controls_change_callback_any_thread, void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_media_controls_stop_watching(void *)
{
}
static inline void reach_test_stub_media_controls_destroy(void *)
{
}
static inline reach_media_controls_port reach_test_stub_media_controls_port(void)
{
    reach_media_controls_port port = {};
    port.get_state = reach_test_stub_media_controls_get_state;
    port.get_cover = reach_test_stub_media_controls_get_cover;
    port.release_cover = reach_test_stub_media_controls_release_cover;
    port.previous_track = reach_test_stub_media_controls_previous_track;
    port.play_pause = reach_test_stub_media_controls_play_pause;
    port.next_track = reach_test_stub_media_controls_next_track;
    port.start_watching = reach_test_stub_media_controls_start_watching;
    port.stop_watching = reach_test_stub_media_controls_stop_watching;
    port.destroy = reach_test_stub_media_controls_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_MONITOR_H
static inline void reach_test_stub_monitor_destroy(reach_monitor_list *)
{
}
static inline reach_result reach_test_stub_monitor_refresh(reach_monitor_list *)
{
    return REACH_OK;
}
static inline size_t reach_test_stub_monitor_count(const reach_monitor_list *)
{
    return 0;
}
static inline int32_t reach_test_stub_monitor_get(const reach_monitor_list *, size_t,
                                                  reach_monitor_info *)
{
    return 0;
}
static inline int32_t reach_test_stub_monitor_primary(const reach_monitor_list *,
                                                      reach_monitor_info *)
{
    return 0;
}
static inline reach_result reach_test_stub_monitor_set_work_area(reach_monitor_list *,
                                                                 reach_rect_i32, reach_rect_i32)
{
    return REACH_OK;
}
static inline reach_monitor_port reach_test_stub_monitor_port(void)
{
    reach_monitor_port port = {};
    port.ops.destroy = reach_test_stub_monitor_destroy;
    port.ops.refresh = reach_test_stub_monitor_refresh;
    port.ops.count = reach_test_stub_monitor_count;
    port.ops.get = reach_test_stub_monitor_get;
    port.ops.primary = reach_test_stub_monitor_primary;
    port.ops.set_work_area = reach_test_stub_monitor_set_work_area;
    return port;
}
#endif

#ifdef REACH_PORTS_NOTIFICATION_LISTENER_H
static inline reach_result
reach_test_stub_notification_listener_start(void *, const reach_notification_listener_callbacks *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_notification_listener_request_list(void *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_notification_listener_request_remove(void *, const uint32_t *, uint32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_notification_listener_request_clear(void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_notification_listener_stop(void *)
{
}
static inline void reach_test_stub_notification_listener_destroy(void *)
{
}
static inline reach_notification_listener_port reach_test_stub_notification_listener_port(void)
{
    reach_notification_listener_port port = {};
    port.start = reach_test_stub_notification_listener_start;
    port.request_list = reach_test_stub_notification_listener_request_list;
    port.request_remove = reach_test_stub_notification_listener_request_remove;
    port.request_clear = reach_test_stub_notification_listener_request_clear;
    port.stop = reach_test_stub_notification_listener_stop;
    port.destroy = reach_test_stub_notification_listener_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_PLATFORM_WINDOW_H
static inline reach_result reach_test_stub_platform_window_show(reach_platform_window *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_hide(reach_platform_window *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_set_bounds(reach_platform_window *,
                                                                      reach_rect_f32)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_get_bounds(const reach_platform_window *,
                                                                      reach_rect_f32 *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline float reach_test_stub_platform_window_dpi_scale(const reach_platform_window *)
{
    return 0.0f;
}
static inline reach_result
reach_test_stub_platform_window_set_caption(reach_platform_window *,
                                            const reach_platform_window_caption *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_event_callback(reach_platform_window *,
                                                   reach_platform_window_event_callback, void *)
{
    return REACH_OK;
}
static inline int32_t
reach_test_stub_platform_window_has_pending_events(const reach_platform_window *)
{
    return 0;
}
static inline reach_result reach_test_stub_platform_window_dispatch_events(reach_platform_window *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_pointer_move_enabled(reach_platform_window *, int32_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_pointer_capture(reach_platform_window *, int32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_raise(reach_platform_window *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_minimize(reach_platform_window *)
{
    return REACH_OK;
}
static inline int32_t reach_test_stub_platform_window_is_minimized(const reach_platform_window *)
{
    return 0;
}
static inline int32_t reach_test_stub_platform_window_is_active(const reach_platform_window *)
{
    return 0;
}
static inline reach_window_id
reach_test_stub_platform_window_native_id(const reach_platform_window *)
{
    return 0;
}
static inline reach_result
reach_test_stub_platform_window_post_event_any_thread(reach_platform_window *, reach_ui_event_type)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_post_ui_event_any_thread(reach_platform_window *,
                                                         const reach_ui_event *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_input_passthrough(reach_platform_window *, int32_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_input_regions(reach_platform_window *, const reach_rect_f32 *,
                                                  size_t)
{
    return REACH_OK;
}
static inline void reach_test_stub_platform_window_destroy(reach_platform_window *)
{
}
static inline reach_result reach_test_stub_platform_window_set_input_presentation(
    reach_platform_window *, const reach_platform_window_input_presentation *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_take_keyboard_focus(reach_platform_window *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_platform_window_set_cursor_region(reach_platform_window *, const reach_rect_f32 *,
                                                  reach_cursor_kind)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_platform_window_set_clip_bounds(reach_platform_window *,
                                                                           const reach_rect_f32 *)
{
    return REACH_OK;
}
static inline reach_platform_window_port reach_test_stub_platform_window_port(void)
{
    reach_platform_window_port port = {};
    port.ops.show = reach_test_stub_platform_window_show;
    port.ops.hide = reach_test_stub_platform_window_hide;
    port.ops.set_bounds = reach_test_stub_platform_window_set_bounds;
    port.ops.get_bounds = reach_test_stub_platform_window_get_bounds;
    port.ops.dpi_scale = reach_test_stub_platform_window_dpi_scale;
    port.ops.set_caption = reach_test_stub_platform_window_set_caption;
    port.ops.set_event_callback = reach_test_stub_platform_window_set_event_callback;
    port.ops.has_pending_events = reach_test_stub_platform_window_has_pending_events;
    port.ops.dispatch_events = reach_test_stub_platform_window_dispatch_events;
    port.ops.set_pointer_move_enabled = reach_test_stub_platform_window_set_pointer_move_enabled;
    port.ops.set_pointer_capture = reach_test_stub_platform_window_set_pointer_capture;
    port.ops.raise = reach_test_stub_platform_window_raise;
    port.ops.minimize = reach_test_stub_platform_window_minimize;
    port.ops.is_minimized = reach_test_stub_platform_window_is_minimized;
    port.ops.is_active = reach_test_stub_platform_window_is_active;
    port.ops.native_id = reach_test_stub_platform_window_native_id;
    port.ops.post_event_any_thread = reach_test_stub_platform_window_post_event_any_thread;
    port.ops.post_ui_event_any_thread = reach_test_stub_platform_window_post_ui_event_any_thread;
    port.ops.set_input_passthrough = reach_test_stub_platform_window_set_input_passthrough;
    port.ops.set_input_regions = reach_test_stub_platform_window_set_input_regions;
    port.ops.destroy = reach_test_stub_platform_window_destroy;
    port.ops.set_input_presentation = reach_test_stub_platform_window_set_input_presentation;
    port.ops.take_keyboard_focus = reach_test_stub_platform_window_take_keyboard_focus;
    port.ops.set_cursor_region = reach_test_stub_platform_window_set_cursor_region;
    port.ops.set_clip_bounds = reach_test_stub_platform_window_set_clip_bounds;
    return port;
}
#endif

#ifdef REACH_PORTS_RENDER_BACKEND_H
static inline reach_result reach_test_stub_render_backend_begin_frame(reach_render_backend *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_render_backend_end_frame(reach_render_backend *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_render_backend_execute(reach_render_backend *, const reach_render_command_buffer *)
{
    return REACH_OK;
}
static inline void reach_test_stub_render_backend_release_icon(reach_render_backend *, uint64_t)
{
}
static inline void reach_test_stub_render_backend_set_ui_font(reach_render_backend *, int32_t)
{
}
static inline reach_result reach_test_stub_render_backend_measure_text(void *, const uint16_t *,
                                                                       float, int32_t,
                                                                       float *out_width)
{
    if (out_width != nullptr)
    {
        *out_width = 0.0f;
    }
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_render_backend_destroy(reach_render_backend *)
{
}
static inline reach_result reach_test_stub_render_backend_synchronize(reach_render_backend *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t
reach_test_stub_render_backend_retained_supported(const reach_render_backend *)
{
    return 0;
}
static inline reach_result
reach_test_stub_render_backend_presentation_complete(reach_render_backend *, uint64_t, int32_t *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_render_backend_request_commit(reach_render_backend *,
                                                                         uint64_t *out_fence)
{
    if (out_fence != nullptr)
    {
        *out_fence = 0;
    }
    return REACH_OK;
}
static inline int32_t reach_test_stub_render_backend_commit_complete(const reach_render_backend *,
                                                                     uint64_t)
{
    return 1;
}
static inline void reach_test_stub_render_backend_suspend(reach_render_backend *)
{
}
static inline int32_t
reach_test_stub_render_backend_content_sampling_required(const reach_render_backend *)
{
    return 0;
}
static inline reach_result reach_test_stub_render_backend_sample_content(reach_render_backend *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t
reach_test_stub_render_backend_window_thumbnails_supported(const reach_render_backend *)
{
    return 0;
}
static inline reach_render_backend_port reach_test_stub_render_backend_port(void)
{
    reach_render_backend_port port = {};
    port.ops.begin_frame = reach_test_stub_render_backend_begin_frame;
    port.ops.end_frame = reach_test_stub_render_backend_end_frame;
    port.ops.execute = reach_test_stub_render_backend_execute;
    port.ops.release_icon = reach_test_stub_render_backend_release_icon;
    port.ops.set_ui_font = reach_test_stub_render_backend_set_ui_font;
    port.ops.measure_text = reach_test_stub_render_backend_measure_text;
    port.ops.destroy = reach_test_stub_render_backend_destroy;
    port.ops.synchronize = reach_test_stub_render_backend_synchronize;
    port.ops.retained_supported = reach_test_stub_render_backend_retained_supported;
    port.ops.presentation_complete = reach_test_stub_render_backend_presentation_complete;
    port.ops.request_commit = reach_test_stub_render_backend_request_commit;
    port.ops.commit_complete = reach_test_stub_render_backend_commit_complete;
    port.ops.suspend = reach_test_stub_render_backend_suspend;
    port.ops.content_sampling_required = reach_test_stub_render_backend_content_sampling_required;
    port.ops.sample_content = reach_test_stub_render_backend_sample_content;
    port.ops.window_thumbnails_supported =
        reach_test_stub_render_backend_window_thumbnails_supported;
    return port;
}
#endif

#ifdef REACH_PORTS_SCREEN_HOTSPOT_H
static inline reach_result reach_test_stub_screen_hotspot_set_bounds(reach_screen_hotspot *,
                                                                     reach_rect_f32)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_screen_hotspot_show(reach_screen_hotspot *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_screen_hotspot_hide(reach_screen_hotspot *)
{
    return REACH_OK;
}
static inline reach_window_id reach_test_stub_screen_hotspot_native_id(const reach_screen_hotspot *)
{
    return 0;
}
static inline reach_result
reach_test_stub_screen_hotspot_set_callback(reach_screen_hotspot *, reach_screen_hotspot_callback,
                                            void *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline int32_t
reach_test_stub_screen_hotspot_has_pending_events(const reach_screen_hotspot *)
{
    return 0;
}
static inline reach_result reach_test_stub_screen_hotspot_dispatch_events(reach_screen_hotspot *)
{
    return REACH_OK;
}
static inline void reach_test_stub_screen_hotspot_destroy(reach_screen_hotspot *)
{
}
static inline reach_screen_hotspot_port reach_test_stub_screen_hotspot_port(void)
{
    reach_screen_hotspot_port port = {};
    port.ops.set_bounds = reach_test_stub_screen_hotspot_set_bounds;
    port.ops.show = reach_test_stub_screen_hotspot_show;
    port.ops.hide = reach_test_stub_screen_hotspot_hide;
    port.ops.native_id = reach_test_stub_screen_hotspot_native_id;
    port.ops.set_callback = reach_test_stub_screen_hotspot_set_callback;
    port.ops.has_pending_events = reach_test_stub_screen_hotspot_has_pending_events;
    port.ops.dispatch_events = reach_test_stub_screen_hotspot_dispatch_events;
    port.ops.destroy = reach_test_stub_screen_hotspot_destroy;
    return port;
}
static inline reach_result
reach_test_stub_screen_hotspot_factory_create(void *, reach_screen_hotspot_port *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_screen_hotspot_factory_port reach_test_stub_screen_hotspot_factory_port(void)
{
    reach_screen_hotspot_factory_port port = {};
    port.ops.create = reach_test_stub_screen_hotspot_factory_create;
    return port;
}
#endif

#ifdef REACH_PORTS_SURFACE_STACK_H
static inline reach_result reach_test_stub_surface_stack_commit(reach_surface_stack *,
                                                                const reach_surface_stack_entry *,
                                                                size_t, reach_window_id,
                                                                reach_window_id, reach_window_id,
                                                                int32_t)
{
    return REACH_OK;
}
static inline void reach_test_stub_surface_stack_destroy(reach_surface_stack *)
{
}
static inline reach_surface_stack_port reach_test_stub_surface_stack_port(void)
{
    reach_surface_stack_port port = {};
    port.ops.commit = reach_test_stub_surface_stack_commit;
    port.ops.destroy = reach_test_stub_surface_stack_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_SYSTEM_CONTROLS_H
static inline reach_result reach_test_stub_system_controls_get_network_state(void *,
                                                                             reach_network_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_system_controls_get_bluetooth_state(void *, reach_bluetooth_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_system_controls_request_bluetooth_enabled(void *,
                                                                                     int32_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_system_controls_get_power_state(void *,
                                                                           reach_power_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_system_controls_set_battery_saver_enabled(void *,
                                                                                     int32_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_system_controls_get_brightness_state(void *, reach_brightness_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_system_controls_set_brightness_level(void *, float)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_system_controls_get_observed_brightness_any_thread(void *, reach_brightness_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_system_controls_open_project_menu(void *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_system_controls_set_theme_modes(void *, reach_theme_mode, reach_theme_mode, int32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_system_controls_start_watching(
    void *, reach_system_controls_change_callback_any_thread, void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_system_controls_stop_watching(void *)
{
}
static inline void reach_test_stub_system_controls_destroy(void *)
{
}
static inline reach_system_controls_port reach_test_stub_system_controls_port(void)
{
    reach_system_controls_port port = {};
    port.get_network_state = reach_test_stub_system_controls_get_network_state;
    port.get_bluetooth_state = reach_test_stub_system_controls_get_bluetooth_state;
    port.request_bluetooth_enabled = reach_test_stub_system_controls_request_bluetooth_enabled;
    port.get_power_state = reach_test_stub_system_controls_get_power_state;
    port.set_battery_saver_enabled = reach_test_stub_system_controls_set_battery_saver_enabled;
    port.get_brightness_state = reach_test_stub_system_controls_get_brightness_state;
    port.set_brightness_level = reach_test_stub_system_controls_set_brightness_level;
    port.get_observed_brightness_any_thread =
        reach_test_stub_system_controls_get_observed_brightness_any_thread;
    port.open_project_menu = reach_test_stub_system_controls_open_project_menu;
    port.set_theme_modes = reach_test_stub_system_controls_set_theme_modes;
    port.start_watching = reach_test_stub_system_controls_start_watching;
    port.stop_watching = reach_test_stub_system_controls_stop_watching;
    port.destroy = reach_test_stub_system_controls_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_SYSTEM_SOUND_H
static inline void reach_test_stub_system_sound_play(void *, reach_system_sound, const uint16_t *)
{
}
static inline void reach_test_stub_system_sound_destroy(void *)
{
}
static inline reach_system_sound_port reach_test_stub_system_sound_port(void)
{
    reach_system_sound_port port = {};
    port.play = reach_test_stub_system_sound_play;
    port.destroy = reach_test_stub_system_sound_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_TERMINAL_LAUNCHER_H
static inline reach_result
reach_test_stub_terminal_launcher_launch(reach_terminal_launcher *,
                                         const reach_terminal_launch_request *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_terminal_launcher_icon_ref(reach_terminal_launcher *,
                                                                      uint16_t *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_terminal_launcher_destroy(reach_terminal_launcher *)
{
}
static inline reach_terminal_launcher_port reach_test_stub_terminal_launcher_port(void)
{
    reach_terminal_launcher_port port = {};
    port.ops.launch = reach_test_stub_terminal_launcher_launch;
    port.ops.icon_ref = reach_test_stub_terminal_launcher_icon_ref;
    port.ops.destroy = reach_test_stub_terminal_launcher_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_TRAY_PROVIDER_H
static inline reach_result reach_test_stub_tray_provider_refresh(reach_tray_provider *)
{
    return REACH_OK;
}
static inline int32_t reach_test_stub_tray_provider_needs_refresh(const reach_tray_provider *)
{
    return 0;
}
static inline size_t reach_test_stub_tray_provider_item_count(const reach_tray_provider *)
{
    return 0;
}
static inline reach_result reach_test_stub_tray_provider_item_at(const reach_tray_provider *,
                                                                 size_t, reach_tray_item *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_tray_provider_activate(reach_tray_provider *, uint32_t,
                                                                  reach_tray_action)
{
    return REACH_OK;
}
static inline int32_t reach_test_stub_tray_provider_take_retired_icon(reach_tray_provider *,
                                                                      uint64_t *)
{
    return 0;
}
static inline void reach_test_stub_tray_provider_release_retired_icon(reach_tray_provider *,
                                                                      uint64_t)
{
}
static inline void reach_test_stub_tray_provider_set_changed_callback(reach_tray_provider *,
                                                                      reach_tray_changed_callback,
                                                                      void *)
{
}
static inline void reach_test_stub_tray_provider_destroy(reach_tray_provider *)
{
}
static inline reach_tray_provider_port reach_test_stub_tray_provider_port(void)
{
    reach_tray_provider_port port = {};
    port.ops.refresh = reach_test_stub_tray_provider_refresh;
    port.ops.needs_refresh = reach_test_stub_tray_provider_needs_refresh;
    port.ops.item_count = reach_test_stub_tray_provider_item_count;
    port.ops.item_at = reach_test_stub_tray_provider_item_at;
    port.ops.activate = reach_test_stub_tray_provider_activate;
    port.ops.take_retired_icon = reach_test_stub_tray_provider_take_retired_icon;
    port.ops.release_retired_icon = reach_test_stub_tray_provider_release_retired_icon;
    port.ops.set_changed_callback = reach_test_stub_tray_provider_set_changed_callback;
    port.ops.destroy = reach_test_stub_tray_provider_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_WALLPAPER_SERVICE_H
static inline reach_result
reach_test_stub_wallpaper_service_set_wallpaper(reach_wallpaper_service *, const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wallpaper_service_set_monitor_wallpaper(reach_wallpaper_service *, size_t,
                                                        const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wallpaper_service_current_wallpaper(reach_wallpaper_service *, uint16_t *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_wallpaper_service_current_monitor_wallpaper(reach_wallpaper_service *, size_t,
                                                            uint16_t *, size_t)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline void reach_test_stub_wallpaper_service_destroy(reach_wallpaper_service *)
{
}
static inline reach_wallpaper_service_port reach_test_stub_wallpaper_service_port(void)
{
    reach_wallpaper_service_port port = {};
    port.ops.set_wallpaper = reach_test_stub_wallpaper_service_set_wallpaper;
    port.ops.set_monitor_wallpaper = reach_test_stub_wallpaper_service_set_monitor_wallpaper;
    port.ops.current_wallpaper = reach_test_stub_wallpaper_service_current_wallpaper;
    port.ops.current_monitor_wallpaper =
        reach_test_stub_wallpaper_service_current_monitor_wallpaper;
    port.ops.destroy = reach_test_stub_wallpaper_service_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_WALLPAPER_SURFACE_H
static inline reach_result reach_test_stub_wallpaper_surface_show(reach_wallpaper_surface *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wallpaper_surface_hide(reach_wallpaper_surface *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wallpaper_surface_set_bounds(reach_wallpaper_surface *,
                                                                        reach_rect_f32)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wallpaper_surface_set_blur(reach_wallpaper_surface *,
                                                                      const reach_motion *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wallpaper_surface_set_looks(reach_wallpaper_surface *,
                                                                       const reach_wallpaper_look *,
                                                                       const reach_wallpaper_look *,
                                                                       size_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wallpaper_surface_set_wallpaper(reach_wallpaper_surface *, const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wallpaper_surface_set_monitor_wallpaper(reach_wallpaper_surface *, size_t,
                                                        const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wallpaper_surface_clear_monitor_wallpaper(reach_wallpaper_surface *, size_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wallpaper_surface_clear(reach_wallpaper_surface *)
{
    return REACH_OK;
}
static inline reach_window_id
reach_test_stub_wallpaper_surface_desktop_window(const reach_wallpaper_surface *)
{
    return 0;
}
static inline void
reach_test_stub_wallpaper_surface_set_frame_callback(reach_wallpaper_surface *,
                                                     reach_wallpaper_frame_on_worker, void *)
{
}
static inline void reach_test_stub_wallpaper_surface_recover_device(reach_wallpaper_surface *)
{
}
static inline void reach_test_stub_wallpaper_surface_destroy(reach_wallpaper_surface *)
{
}
static inline reach_wallpaper_surface_port reach_test_stub_wallpaper_surface_port(void)
{
    reach_wallpaper_surface_port port = {};
    port.ops.show = reach_test_stub_wallpaper_surface_show;
    port.ops.hide = reach_test_stub_wallpaper_surface_hide;
    port.ops.set_bounds = reach_test_stub_wallpaper_surface_set_bounds;
    port.ops.set_blur = reach_test_stub_wallpaper_surface_set_blur;
    port.ops.set_looks = reach_test_stub_wallpaper_surface_set_looks;
    port.ops.set_wallpaper = reach_test_stub_wallpaper_surface_set_wallpaper;
    port.ops.set_monitor_wallpaper = reach_test_stub_wallpaper_surface_set_monitor_wallpaper;
    port.ops.clear_monitor_wallpaper = reach_test_stub_wallpaper_surface_clear_monitor_wallpaper;
    port.ops.clear = reach_test_stub_wallpaper_surface_clear;
    port.ops.desktop_window = reach_test_stub_wallpaper_surface_desktop_window;
    port.ops.set_frame_callback = reach_test_stub_wallpaper_surface_set_frame_callback;
    port.ops.recover_device = reach_test_stub_wallpaper_surface_recover_device;
    port.ops.destroy = reach_test_stub_wallpaper_surface_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_WIFI_H
static inline void reach_test_stub_wifi_thread_attach_on_worker(void *)
{
}
static inline void reach_test_stub_wifi_thread_detach_on_worker(void *)
{
}
static inline reach_result reach_test_stub_wifi_get_radio_state(void *, reach_wifi_radio_state *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_wifi_set_radio_enabled(void *, int32_t)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wifi_start_scan(void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wifi_read_networks(void *, reach_wifi_network_list *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_wifi_connect(void *, const reach_wifi_connect_request *,
                                                        reach_wifi_connect_result *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_wifi_disconnect(void *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_wifi_forget(void *, const uint16_t *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_wifi_start_watching(void *, reach_wifi_change_callback_any_thread, void *)
{
    return REACH_OK;
}
static inline void reach_test_stub_wifi_stop_watching(void *)
{
}
static inline void reach_test_stub_wifi_destroy(void *)
{
}
static inline reach_wifi_port reach_test_stub_wifi_port(void)
{
    reach_wifi_port port = {};
    port.thread_attach_on_worker = reach_test_stub_wifi_thread_attach_on_worker;
    port.thread_detach_on_worker = reach_test_stub_wifi_thread_detach_on_worker;
    port.get_radio_state = reach_test_stub_wifi_get_radio_state;
    port.set_radio_enabled = reach_test_stub_wifi_set_radio_enabled;
    port.start_scan = reach_test_stub_wifi_start_scan;
    port.read_networks = reach_test_stub_wifi_read_networks;
    port.connect = reach_test_stub_wifi_connect;
    port.disconnect = reach_test_stub_wifi_disconnect;
    port.forget = reach_test_stub_wifi_forget;
    port.start_watching = reach_test_stub_wifi_start_watching;
    port.stop_watching = reach_test_stub_wifi_stop_watching;
    port.destroy = reach_test_stub_wifi_destroy;
    return port;
}
#endif

#ifdef REACH_PORTS_WINDOW_MANAGER_H
static inline reach_result reach_test_stub_window_manager_start(reach_window_manager *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_window_manager_stop(reach_window_manager *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_window_manager_refresh(reach_window_manager *)
{
    return REACH_OK;
}
static inline int32_t reach_test_stub_window_manager_game_mode_active(const reach_window_manager *)
{
    return 0;
}
static inline int32_t reach_test_stub_window_manager_needs_refresh(const reach_window_manager *)
{
    return 0;
}
static inline size_t reach_test_stub_window_manager_window_count(const reach_window_manager *)
{
    return 0;
}
static inline reach_result reach_test_stub_window_manager_window_at(const reach_window_manager *,
                                                                    size_t, reach_window_snapshot *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_window_manager_frame_bounds(const reach_window_manager *,
                                                                       reach_window_id,
                                                                       reach_rect_f32 *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result reach_test_stub_window_manager_outer_bounds(const reach_window_manager *,
                                                                       reach_window_id,
                                                                       reach_rect_f32 *)
{
    return REACH_NOT_IMPLEMENTED;
}
static inline reach_result
reach_test_stub_window_manager_stream_windows(reach_window_manager *,
                                              const reach_window_placement *, size_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_window_manager_place_windows(reach_window_manager *, const reach_window_placement *,
                                             size_t, reach_window_placement_result *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_window_manager_measure_windows(reach_window_manager *, const reach_window_id *,
                                               size_t, reach_window_placement_result *)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_window_manager_set_window_hidden(reach_window_manager *, reach_window_id, int32_t)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_window_manager_hold_presses(reach_window_manager *, const reach_rect_i32 *, size_t)
{
    return REACH_OK;
}
static inline int32_t
reach_test_stub_window_manager_window_control_ready(const reach_window_manager *)
{
    return 1;
}
static inline reach_result
reach_test_stub_window_manager_start_window_control(reach_window_manager *)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_window_manager_activate(reach_window_manager *,
                                                                   reach_window_id)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_window_manager_minimize(reach_window_manager *,
                                                                   reach_window_id)
{
    return REACH_OK;
}
static inline reach_result reach_test_stub_window_manager_close(reach_window_manager *,
                                                                reach_window_id)
{
    return REACH_OK;
}
static inline reach_result
reach_test_stub_window_manager_restack(reach_window_manager *, const reach_window_restack_request *)
{
    return REACH_OK;
}
static inline void reach_test_stub_window_manager_destroy(reach_window_manager *)
{
}
static inline int32_t reach_test_stub_window_manager_is_foreground(const reach_window_manager *,
                                                                   reach_window_id)
{
    return 0;
}
static inline reach_window_manager_port reach_test_stub_window_manager_port(void)
{
    reach_window_manager_port port = {};
    port.ops.start = reach_test_stub_window_manager_start;
    port.ops.stop = reach_test_stub_window_manager_stop;
    port.ops.refresh = reach_test_stub_window_manager_refresh;
    port.ops.game_mode_active = reach_test_stub_window_manager_game_mode_active;
    port.ops.needs_refresh = reach_test_stub_window_manager_needs_refresh;
    port.ops.window_count = reach_test_stub_window_manager_window_count;
    port.ops.window_at = reach_test_stub_window_manager_window_at;
    port.ops.frame_bounds = reach_test_stub_window_manager_frame_bounds;
    port.ops.outer_bounds = reach_test_stub_window_manager_outer_bounds;
    port.ops.stream_windows = reach_test_stub_window_manager_stream_windows;
    port.ops.place_windows = reach_test_stub_window_manager_place_windows;
    port.ops.measure_windows = reach_test_stub_window_manager_measure_windows;
    port.ops.set_window_hidden = reach_test_stub_window_manager_set_window_hidden;
    port.ops.hold_presses = reach_test_stub_window_manager_hold_presses;
    port.ops.window_control_ready = reach_test_stub_window_manager_window_control_ready;
    port.ops.start_window_control = reach_test_stub_window_manager_start_window_control;
    port.ops.activate = reach_test_stub_window_manager_activate;
    port.ops.minimize = reach_test_stub_window_manager_minimize;
    port.ops.close = reach_test_stub_window_manager_close;
    port.ops.restack = reach_test_stub_window_manager_restack;
    port.ops.destroy = reach_test_stub_window_manager_destroy;
    port.ops.is_foreground = reach_test_stub_window_manager_is_foreground;
    return port;
}
#endif

#endif
