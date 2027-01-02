cmake_minimum_required(VERSION 3.20)

if(NOT REACH_VERSION)
    execute_process(
        COMMAND git describe --tags --abbrev=0 --match "v[0-9]*.[0-9]*.[0-9]*"
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE REACH_GIT_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE REACH_GIT_RESULT
    )
    if(REACH_GIT_RESULT EQUAL 0 AND REACH_GIT_TAG MATCHES "^v([0-9]+\.[0-9]+\.[0-9]+)$")
        set(REACH_VERSION "${CMAKE_MATCH_1}")
    else()
        set(REACH_VERSION "0.0.0")
    endif()
endif()
file(GLOB REACH_TAG_SOURCES LIST_DIRECTORIES false "${CMAKE_CURRENT_SOURCE_DIR}/.git/refs/tags/*")
foreach(REACH_TAG_SOURCE IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}/.git/packed-refs"
                                  "${CMAKE_CURRENT_SOURCE_DIR}/.git/FETCH_HEAD")
    if(EXISTS "${REACH_TAG_SOURCE}" AND NOT IS_DIRECTORY "${REACH_TAG_SOURCE}")
        list(APPEND REACH_TAG_SOURCES "${REACH_TAG_SOURCE}")
    endif()
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${REACH_TAG_SOURCES})

project(reach VERSION ${REACH_VERSION} LANGUAGES C CXX)

option(REACH_BUILD_TESTS "Build Reach test executables and register CTest tests" ON)
option(REACH_RUN_ARCHITECTURE_CHECK "Run architecture boundary checks as part of the default build" ON)

if(REACH_BUILD_TESTS)
    enable_testing()
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(REACH_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(REACH_GENERATED_INCLUDE_DIR ${CMAKE_BINARY_DIR}/generated/include)
configure_file(
    ${REACH_INCLUDE_DIR}/reach/protocol/version.h.in
    ${REACH_GENERATED_INCLUDE_DIR}/reach/protocol/version.h
    @ONLY
)

file(GLOB REACH_WINDOWS_SDK_BIN_DIRS LIST_DIRECTORIES true
    "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/10.*")
list(SORT REACH_WINDOWS_SDK_BIN_DIRS COMPARE NATURAL ORDER DESCENDING)
list(TRANSFORM REACH_WINDOWS_SDK_BIN_DIRS APPEND "/x64")
find_program(REACH_MAKEAPPX makeappx
    HINTS "$ENV{WindowsSdkVerBinPath}/x64" ${REACH_WINDOWS_SDK_BIN_DIRS})
if (NOT REACH_MAKEAPPX)
    message(FATAL_ERROR "makeappx.exe was not found. Install the Windows 10/11 SDK; it builds the embedded identity package.")
endif()

set(REACH_GENERATED_IDENTITY_DIR ${CMAKE_BINARY_DIR}/generated/identity)
set(REACH_IDENTITY_PACKAGE_PATH ${REACH_GENERATED_IDENTITY_DIR}/reach_identity.msix)
set(REACH_IDENTITY_PACKAGE_CPP ${REACH_GENERATED_IDENTITY_DIR}/reach_identity_package.cpp)
set(REACH_IDENTITY_PACKAGE_H ${REACH_GENERATED_IDENTITY_DIR}/reach_identity_package.h)
add_custom_command(
    OUTPUT ${REACH_IDENTITY_PACKAGE_CPP} ${REACH_IDENTITY_PACKAGE_H}
    BYPRODUCTS ${REACH_IDENTITY_PACKAGE_PATH}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${REACH_GENERATED_IDENTITY_DIR}
    COMMAND "${REACH_MAKEAPPX}" pack /o /nv /d "${CMAKE_SOURCE_DIR}/resources/identity"
        /p "${REACH_IDENTITY_PACKAGE_PATH}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/embed_identity_package.py"
        --package "${REACH_IDENTITY_PACKAGE_PATH}"
        --manifest "${CMAKE_SOURCE_DIR}/resources/identity/AppxManifest.xml"
        --out-cpp "${REACH_IDENTITY_PACKAGE_CPP}"
        --out-h "${REACH_IDENTITY_PACKAGE_H}"
    DEPENDS
        ${CMAKE_SOURCE_DIR}/resources/identity/AppxManifest.xml
        ${CMAKE_SOURCE_DIR}/resources/identity/logo.png
        ${CMAKE_SOURCE_DIR}/tools/embed_identity_package.py
    COMMENT "Embedding identity package"
    VERBATIM
)
add_custom_target(reach_build_info
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DOUTPUT=${REACH_GENERATED_INCLUDE_DIR}/reach/protocol/build_info.h
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_info.cmake
    BYPRODUCTS ${REACH_GENERATED_INCLUDE_DIR}/reach/protocol/build_info.h
    COMMENT "Recording the build commit"
    VERBATIM
)

function(reach_configure_common target)
    target_include_directories(${target} PUBLIC
        ${REACH_INCLUDE_DIR}
        ${REACH_GENERATED_INCLUDE_DIR}
    )
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    target_compile_definitions(${target} PUBLIC
        UNICODE
        _UNICODE
    )
endfunction()

if(MSVC)
    add_compile_options("$<$<CONFIG:Release>:/Zi>")
endif()

function(reach_release_symbols target)
    if(MSVC)
        target_link_options(${target} PRIVATE
            "$<$<CONFIG:Release>:/DEBUG>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
        )
    endif()
endfunction()

function(reach_configure_windows target)
    target_compile_definitions(${target} PUBLIC
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
endfunction()

add_library(reach_support STATIC
    src/support/util.cpp
    src/support/diagnostics_log.cpp
    src/support/crash_loop.cpp
    src/support/crash_dump_prune.cpp
    src/support/hang_history.cpp
    src/support/lazy_worker.cpp
    src/support/render_recovery.cpp
    src/support/motion.cpp
    src/support/motion_clock.cpp
    src/support/workload.cpp
)

reach_configure_common(reach_support)
target_compile_features(reach_support PUBLIC
    cxx_std_17
)

add_library(reach_protocol STATIC
    src/protocol/reach_service_protocol.cpp
)

reach_configure_common(reach_protocol)
target_compile_features(reach_protocol PUBLIC
    cxx_std_17
)
target_link_libraries(reach_protocol PUBLIC
    reach_support
)

add_library(reach_services STATIC
    src/services/app_control.cpp
    src/services/bluetooth.cpp
    src/services/clipboard.cpp
    src/services/config.cpp
    src/services/desktop_items.cpp
    src/services/icon_service.cpp
    src/services/idle_watch.cpp
    src/services/item_drag.cpp
    src/services/item_menu.cpp
    src/services/monitor_topology.cpp
    src/services/night_light.cpp
    src/services/notifications.cpp
    src/services/now_playing.cpp
    src/services/file_open.cpp
    src/services/wallpaper_tone.cpp
    src/services/pin_config.cpp
    src/services/saved_layout_config.cpp
    src/services/power.cpp
    src/services/theme.cpp
    src/services/profile.cpp
    src/services/recycle_bin.cpp
    src/services/screen_capture.cpp
    src/services/search.cpp
    src/services/search_ranking.cpp
    src/services/clock.cpp
    src/services/input_language.cpp
    src/services/installed_apps.cpp
    src/services/system_stats.cpp
    src/services/system_status.cpp
    src/services/surface_layout.cpp
    src/services/tray.cpp
    src/services/uwp_host.cpp
    src/services/wallpaper.cpp
    src/services/wifi.cpp
    src/services/window_layout/window_layout.cpp
    src/services/window_layout/window_layout_memory.cpp
    src/services/window_parking.cpp
    src/services/window_tracking.cpp
)

reach_configure_common(reach_services)
target_compile_features(reach_services PUBLIC
    cxx_std_17
)
target_link_libraries(reach_services PUBLIC
    reach_support
)

add_library(reach_core STATIC
    src/core/application.c
    src/core/app_update.c
    src/core/wallpaper_look.c
    src/core/wallpaper_luminance.c
    src/core/bluetooth.c
    src/core/clipboard.c
    src/core/frame_clock.c
    src/core/motion_presets.c
    src/core/render_commands.c
    src/core/render_stretch.c
    src/core/snap_layout.cpp
    src/core/search.c
    src/core/startup_apps.c
    src/core/theme.c
    src/core/wifi.c
    src/core/widget_definition.c
)

reach_configure_common(reach_core)
target_link_libraries(reach_core PUBLIC reach_support)
target_compile_features(reach_core PUBLIC
    c_std_11
    cxx_std_17
)
target_link_libraries(reach_services PUBLIC
    reach_core
)

add_library(reach_features STATIC
    src/features/common/bar_visibility/bar_visibility.cpp
    src/features/common/blink/blink.cpp
    src/features/common/bluetooth_session/bluetooth_session.cpp
    src/features/common/draggable/draggable.cpp
    src/features/common/icon_feedback/icon_feedback.cpp
    src/features/common/keyed_rows/keyed_rows.cpp
    src/features/common/level_presentation/level_presentation.cpp
    src/features/common/loader/loader.cpp
    src/features/common/loader/loader_render.cpp
    src/features/common/notification_text/notification_text.cpp
    src/features/common/now_playing_artwork/now_playing_artwork.cpp
    src/features/common/progress_bar/progress_bar_render.cpp
    src/features/common/pressable/pressable.cpp
    src/features/common/page_track/page_track.cpp
    src/features/common/reorder/reorder.cpp
    src/features/common/section_reveal/section_reveal.cpp
    src/features/common/window_thumbnail/window_thumbnail.cpp
    src/features/common/selection_pill/selection_pill.cpp
    src/features/common/scroll_view/scroll_view.cpp
    src/features/common/scroll_view/scrollbar.cpp
    src/features/common/text_edit/text_edit.cpp
    src/features/common/ui_controls/ui_controls.cpp
    src/features/common/wifi_session/wifi_session.cpp
    src/features/battery/battery_contract.cpp
    src/features/battery/battery_feature.cpp
    src/features/battery/battery_interaction.cpp
    src/features/battery/battery_render.cpp
    src/features/clipboard/clipboard_contract.cpp
    src/features/clipboard/clipboard_feature.cpp
    src/features/clipboard/clipboard_interaction.cpp
    src/features/clipboard/clipboard_model.cpp
    src/features/clipboard/clipboard_render.cpp
    src/features/context_menu/context_menu_contract.cpp
    src/features/context_menu/context_menu_feature.cpp
    src/features/context_menu/context_menu_interaction.cpp
    src/features/context_menu/context_menu_render.cpp
    src/features/context_menu/window_preview_layout.cpp
    src/features/context_menu/window_preview_animation.cpp
    src/features/context_menu/window_preview_render.cpp
    src/features/common/window_preview/window_preview_layout.cpp
    src/features/dock/dock_contract.cpp
    src/features/dock/dock_attention.cpp
    src/features/dock/dock_feature.cpp
    src/features/dock/dock_interaction.cpp
    src/features/dock/dock_layout.cpp
    src/features/dock/dock_model.cpp
    src/features/dock/dock_render.cpp
    src/features/launcher/launcher_contract.cpp
    src/features/launcher/launcher_feature.cpp
    src/features/launcher/launcher_interaction.cpp
    src/features/launcher/launcher_layout.cpp
    src/features/launcher/launcher_render.cpp
    src/features/launcher/launcher_state.cpp
    src/features/common/presentation/presentation_animation.cpp
    src/features/common/popup/popup_render.cpp
    src/features/open_with/open_with_contract.cpp
    src/features/open_with/open_with_feature.cpp
    src/features/open_with/open_with_render.cpp
    src/features/quick_settings/quick_settings_contract.cpp
    src/features/quick_settings/quick_settings_feature.cpp
    src/features/quick_settings/quick_settings_interaction.cpp
    src/features/quick_settings/quick_settings_render.cpp
    src/features/window_snap/window_snap_contract.cpp
    src/features/window_snap/window_snap_backing.cpp
    src/features/window_snap/window_snap_edges.cpp
    src/features/window_snap/window_snap_feature.cpp
    src/features/window_snap/window_snap_fill.cpp
    src/features/window_snap/window_snap_glass.cpp
    src/features/window_snap/window_snap_landing.cpp
    src/features/window_snap/window_snap_picker.cpp
    src/features/stage/stage_contract.cpp
    src/features/stage/stage_feature.cpp
    src/features/stage/stage_interaction.cpp
    src/features/stage/stage_layout.cpp
    src/features/stage/stage_render.cpp
    src/features/stage/stage_motion.cpp
    src/features/system_hud/system_hud_contract.cpp
    src/features/system_hud/system_hud_feature.cpp
    src/features/system_hud/system_hud_render.cpp
    src/features/notification_list/notification_list_contract.cpp
    src/features/notification_list/notification_list_feature.cpp
    src/features/notification_list/notification_list_interaction.cpp
    src/features/notification_list/notification_list_model.cpp
    src/features/notification_list/notification_list_motion.cpp
    src/features/notification_list/notification_list_render.cpp
    src/features/notification_popups/notification_popups_contract.cpp
    src/features/notification_popups/notification_popups_feature.cpp
    src/features/notification_popups/notification_popups_interaction.cpp
    src/features/notification_popups/notification_popups_render.cpp
    src/features/workspace_slide/workspace_slide_contract.cpp
    src/features/workspace_slide/workspace_slide_feature.cpp
    src/features/screenshot/screenshot_contract.cpp
    src/features/screenshot/screenshot_feature.cpp
    src/features/screenshot/screenshot_render.cpp
    src/features/top_bar/top_bar_contract.cpp
    src/features/top_bar/top_bar_feature.cpp
    src/features/top_bar/top_bar_now_playing.cpp
    src/features/top_bar/top_bar_window_push.cpp
    src/features/top_bar/top_bar_interaction.cpp
    src/features/top_bar/top_bar_render.cpp
    src/features/top_bar/top_bar_tray.cpp
    src/features/switcher/switcher_contract.cpp
    src/features/switcher/switcher_feature.cpp
    src/features/switcher/switcher_render.cpp
    src/features/desktop_icons/desktop_icons_commands.cpp
    src/features/desktop_icons/desktop_icons_contract.cpp
    src/features/desktop_icons/desktop_icons_drag.cpp
    src/features/desktop_icons/desktop_icons_feature.cpp
    src/features/desktop_icons/desktop_icons_grid.cpp
    src/features/desktop_icons/desktop_icons_keys.cpp
    src/features/desktop_icons/desktop_icons_menu.cpp
    src/features/desktop_icons/desktop_icons_pointer.cpp
    src/features/desktop_icons/desktop_icons_render.cpp
    src/features/desktop_icons/desktop_icons_rename.cpp
    src/features/widgets/widgets_contract.cpp
    src/features/widgets/widgets_feature.cpp
)

reach_configure_common(reach_features)
target_compile_features(reach_features PUBLIC
    cxx_std_17
)
target_link_libraries(reach_features PUBLIC
    reach_core
    reach_services
    reach_support
)

add_library(reach_windows_support STATIC
    src/adapters/windows/diagnostics_log_win32.cpp
    src/adapters/windows/crash_local_dumps_win32.cpp
    src/adapters/windows/watchdog_retirement_win32.cpp
    src/adapters/windows/package_identity_win32.cpp
    src/adapters/windows/workload_metrics_win32.cpp
    ${REACH_IDENTITY_PACKAGE_CPP}
)

target_include_directories(reach_windows_support PRIVATE ${REACH_GENERATED_IDENTITY_DIR})
reach_configure_common(reach_windows_support)
reach_configure_windows(reach_windows_support)
target_compile_features(reach_windows_support PUBLIC
    cxx_std_17
)
target_link_libraries(reach_windows_support PUBLIC
    reach_support
)
target_link_libraries(reach_windows_support PRIVATE
    advapi32
    crypt32
    ncrypt
    ole32
    psapi
    runtimeobject
    shell32
    shlwapi
    user32
    uuid
    wintrust
)

add_library(reach_windows_service_core STATIC
    src/adapters/windows/touchpad_reports_win32.cpp
    src/adapters/windows/mouse_hook_thread_win32.cpp
    src/adapters/windows/window_management/reach_service_shared_state_win32.cpp
    src/adapters/windows/window_management/window_query_win32.cpp
    src/adapters/windows/window_management/window_focus_win32.cpp
)

reach_configure_common(reach_windows_service_core)
reach_configure_windows(reach_windows_service_core)
target_compile_features(reach_windows_service_core PUBLIC
    cxx_std_17
)
target_link_libraries(reach_windows_service_core PUBLIC
    reach_protocol
    reach_support
    reach_windows_support
)
target_link_libraries(reach_windows_service_core PRIVATE
    hid
    dwmapi
    shcore
    user32
    shell32
    shlwapi
    advapi32
    ole32
    propsys
    uuid
)

add_library(reach_windows_config STATIC
    src/adapters/windows/window_management/reach_service_task_win32.cpp
    src/adapters/windows/shell_registration_win32.cpp
    src/adapters/windows/config_ini.cpp
    src/adapters/windows/config_path_win32.cpp
    src/adapters/windows/utf16_file_win32.cpp
    src/adapters/windows/display_color_win32.cpp
    src/adapters/windows/display_tint_win32.cpp
    src/adapters/windows/taskbar_pin_blob.cpp
    src/adapters/windows/taskbar_pins_win32.cpp
    src/adapters/windows/application_resolver_win32.cpp
    src/adapters/windows/shortcut_win32.cpp
    src/adapters/windows/wallpaper_library_win32.cpp
    src/adapters/windows/wic_orientation_win32.cpp
)

reach_configure_common(reach_windows_config)
reach_configure_windows(reach_windows_config)
target_compile_features(reach_windows_config PUBLIC
    cxx_std_17
)
target_link_libraries(reach_windows_config PUBLIC
    reach_core
    reach_protocol
    reach_support
    reach_windows_support
)
target_link_libraries(reach_windows_config PRIVATE
    windowscodecs
    shell32
    shlwapi
    user32
    advapi32
    ole32
    oleaut32
    taskschd
    uuid
)

add_library(reach_windows_adapters STATIC
    src/adapters/windows/clipboard_win32.cpp
    src/adapters/windows/crash_dump_prune_win32.cpp
    src/adapters/windows/crash_dump_win32.cpp
    src/adapters/windows/crash_report_win32.cpp
    src/adapters/windows/hang_guard_win32.cpp
    src/adapters/windows/install_check_win32.cpp
    src/adapters/windows/shell_session_win32.cpp
    src/adapters/windows/window_win32.cpp
    src/adapters/windows/frame_wait_win32.cpp
    src/adapters/windows/desktop_host_helpers_win32.cpp
    src/adapters/windows/desktop_host_win32.cpp
    src/adapters/windows/desktop_surfaces_win32.cpp
    src/adapters/windows/desktop_wallpaper_apps_win32.cpp
    src/adapters/windows/open_with_watch_win32.cpp
    src/adapters/windows/transparency_policy_win32.cpp
    src/adapters/windows/render_device_hint_win32.cpp
    src/adapters/windows/render_d2d/render_d2d_backend.cpp
    src/adapters/windows/render_d2d/render_d2d_shared_device.cpp
    src/adapters/windows/render_d2d/render_d2d_recovery.cpp
    src/adapters/windows/render_d2d/render_d2d_device.cpp
    src/adapters/windows/render_d2d/render_d2d_device_loss.cpp
    src/adapters/windows/render_d2d/render_d2d_dcomp.cpp
    src/adapters/windows/render_d2d/render_d2d_wuc.cpp
    src/adapters/windows/render_d2d/render_d2d_frame.cpp
    src/adapters/windows/render_d2d/render_d2d_icons.cpp
    src/adapters/windows/render_d2d/render_d2d_svg.cpp
    src/adapters/windows/render_d2d/render_d2d_svg_document.cpp
    src/adapters/windows/render_d2d/render_d2d_shapes.cpp
    src/adapters/windows/render_d2d/render_d2d_shadow.cpp
    src/adapters/windows/render_d2d/render_d2d_shadow_scene.cpp
    src/adapters/windows/render_d2d/render_d2d_text.cpp
    src/adapters/windows/render_d2d/render_d2d_commands.cpp
    src/adapters/windows/render_d2d/render_d2d_retained.cpp
    src/adapters/windows/render_d2d/render_d2d_retained_policy.cpp
    src/adapters/windows/render_d2d/render_d2d_thumbnail.cpp
    src/adapters/windows/render_d2d/wallpaper_surface_win32.cpp
    src/adapters/windows/desktop_cells_win32.cpp
    src/adapters/windows/desktop_items_win32.cpp
    src/adapters/windows/item_drag_win32.cpp
    src/adapters/windows/item_menu_win32.cpp
    src/adapters/windows/recycle_bin_win32.cpp
    src/adapters/windows/search_retriever_win32.cpp
    src/adapters/windows/search_catalog_win32.cpp
    src/adapters/windows/search_file_rules_win32.cpp
    src/adapters/windows/search_tools_win32.cpp
    src/adapters/windows/app_execution_alias_win32.cpp
    src/adapters/windows/app_manifest_win32.cpp
    src/adapters/windows/app_launcher_win32.cpp
    src/adapters/windows/user_launch_win32.cpp
    src/adapters/windows/settings_launcher_win32.cpp
    src/adapters/windows/tray_win32.cpp
    src/adapters/windows/icon_shell.cpp
    src/adapters/windows/monochrome_icon.cpp
    src/adapters/windows/package_store_path.cpp
    src/adapters/windows/windows_icon_handle.cpp
    src/adapters/windows/input_language_win32.cpp
    src/adapters/windows/installed_apps_win32.cpp
    src/adapters/windows/input_win32.cpp
    src/adapters/windows/media_controls_win32.cpp
    src/adapters/windows/config_watch_win32.cpp
    src/adapters/windows/window_management/reach_service_client_win32.cpp
    src/adapters/windows/window_management/window_manager_win32.cpp
    src/adapters/windows/window_management/window_restored_bounds_win32.cpp
    src/adapters/windows/window_management/shell_access_win32.cpp
    src/adapters/windows/file_browser_win32.cpp
    src/adapters/windows/open_with_dialog_win32.cpp
    src/adapters/windows/file_handlers_win32.cpp
    src/adapters/windows/wallpaper_win32.cpp
    src/adapters/windows/popup_capture_win32.cpp
    src/adapters/windows/power_session_win32.cpp
    src/adapters/windows/audio_volume_win32.cpp
    src/adapters/windows/system_controls_network.cpp
    src/adapters/windows/system_controls_win32.cpp
    src/adapters/windows/wifi_profile.cpp
    src/adapters/windows/wifi_wlanapi.cpp
    src/adapters/windows/bluetooth_winrt.cpp
    src/adapters/windows/notification_listener_winrt.cpp
    src/adapters/windows/system_sound_win32.cpp
    src/adapters/windows/file_picker_win32.cpp
    src/adapters/windows/clock_win32.cpp
    src/adapters/windows/system_stats_win32.cpp
    src/adapters/windows/image_loader_win32.cpp
    src/adapters/windows/screen_capture_win32.cpp
    src/adapters/windows/wallpaper_luminance_win32.cpp
    src/adapters/windows/screen_hotspot_win32.cpp
    src/adapters/windows/surface_stack_win32.cpp
    src/adapters/windows/attention_watcher_win32.cpp
    src/adapters/windows/uwp_host_state_win32.cpp
    src/adapters/windows/uwp_host_win32.cpp
    src/adapters/windows/foreground_watcher_win32.cpp
    src/adapters/windows/monitor_win32.cpp
    src/adapters/windows/startup_apps_win32.cpp
    src/adapters/windows/user_account_win32.cpp
    src/adapters/windows/windows_update_wua.cpp
    src/adapters/windows/reach_update_winhttp.cpp
    src/adapters/windows/reach_update_release.cpp
)

add_library(reach_windows_deploy STATIC
    src/adapters/windows/deploy/deploy_lifecycle_win32.cpp
    src/adapters/windows/deploy/deploy_processes_win32.cpp
    src/adapters/windows/deploy/deploy_swap_win32.cpp
    src/adapters/windows/deploy/retriever_service_win32.cpp
    src/adapters/windows/deploy/deploy_uninstall_win32.cpp
)

reach_configure_common(reach_windows_deploy)
reach_configure_windows(reach_windows_deploy)
target_compile_features(reach_windows_deploy PUBLIC
    cxx_std_17
)
target_link_libraries(reach_windows_deploy PUBLIC
    reach_support
)
target_link_libraries(reach_windows_deploy PRIVATE
    reach_windows_adapters
    reach_windows_config
    advapi32
    bcrypt
    ole32
    oleaut32
    shell32
    shlwapi
    taskschd
    userenv
)

reach_configure_common(reach_windows_adapters)
reach_configure_windows(reach_windows_adapters)
target_compile_features(reach_windows_adapters PUBLIC
    cxx_std_17
)
target_include_directories(reach_windows_adapters PRIVATE
    third_party/retriever/include
)
target_link_libraries(reach_windows_adapters PUBLIC
    reach_core
    reach_protocol
    reach_support
    reach_windows_support
    reach_windows_service_core
    reach_windows_config
)
target_link_libraries(reach_windows_adapters PRIVATE
    d2d1
    dwrite
    dcomp
    d3d11
    dxgi
    dxguid
    user32
    shell32
    comctl32
    propsys
    shlwapi
    shcore
    advapi32
    wtsapi32
    crypt32
    ole32
    oleaut32
    taskschd
    CoreMessaging
    runtimeobject
    uuid
    windowscodecs
    dwmapi
    powrprof
    synchronization
    wlanapi
    winmm
    iphlpapi
    wbemuuid
    Wuguid
    winhttp
    bcrypt
    wer
)

add_library(reach_composition STATIC
    src/composition/feature_registry.cpp
    src/composition/host_app_control.cpp
    src/composition/host_config.cpp
    src/composition/host_bar_layout.cpp
    src/composition/host_event_dispatch.cpp
    src/composition/host_game_mode.cpp
    src/composition/host_edge_reveals.cpp
    src/composition/host_input_areas.cpp
    src/composition/host_icons.cpp
    src/composition/host_feature_actions.cpp
    src/composition/host_input.cpp
    src/composition/host_pointer.cpp
    src/composition/interfeature_routes.cpp
    src/composition/host_focus_restore.cpp
    src/composition/host_layout.cpp
    src/composition/host_lifecycle.cpp
    src/composition/host_menu.cpp
    src/composition/host_popup.cpp
    src/composition/host_popup_surface.cpp
    src/composition/host_state.cpp
    src/composition/host_surface_frames.cpp
    src/composition/host_surfaces.cpp
    src/composition/host_system_actions.cpp
    src/composition/host_update.cpp
    src/composition/host_window_tracking.cpp
    src/composition/surface_runtime.cpp
)

reach_configure_common(reach_composition)
target_compile_features(reach_composition PUBLIC
    c_std_11
    cxx_std_17
)
target_link_libraries(reach_composition PUBLIC
    reach_core
    reach_features
    reach_services
    reach_support
)
add_executable(reach WIN32
    src/composition/composition_root.cpp
    src/tools/reach_main.cpp
    src/tools/config_commands.cpp
    src/tools/display_tint_release.cpp
    resources/reach.rc
)

if (MSVC)
    target_link_options(reach PRIVATE
        "/STACK:8388608"
        "/MANIFEST:EMBED"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/app.manifest"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/package_identity.manifest"
    )
endif()

reach_configure_common(reach)
reach_release_symbols(reach)
add_dependencies(reach reach_build_info)
reach_configure_windows(reach)
target_compile_features(reach PRIVATE
    c_std_11
    cxx_std_17
)
target_link_libraries(reach PRIVATE
    reach_composition
    reach_core
    reach_features
    reach_support
    reach_windows_adapters
    d2d1
    dwrite
    dcomp
    d3d11
    dxgi
    dxguid
    user32
    shell32
    comctl32
    shlwapi
    shcore
    advapi32
    ole32
    oleaut32
    runtimeobject
    uuid
    windowscodecs
    dwmapi
    powrprof
    wlanapi
    iphlpapi
    wbemuuid
    Wuguid
)

add_library(reach_settings_feature STATIC
    src/apps/settings/feature/settings_account.cpp
    src/apps/settings/feature/settings_bluetooth.cpp
    src/apps/settings/feature/settings_bluetooth_layout.cpp
    src/apps/settings/feature/settings_bluetooth_render.cpp
    src/apps/settings/feature/settings_dock.cpp
    src/apps/settings/feature/settings_feature.cpp
    src/apps/settings/feature/settings_installed_apps.cpp
    src/apps/settings/feature/settings_monitors_scaling.cpp
    src/apps/settings/feature/settings_night_light.cpp
    src/apps/settings/feature/settings_power_sleep.cpp
    src/apps/settings/feature/settings_render.cpp
    src/apps/settings/feature/settings_render_common.cpp
    src/apps/settings/feature/settings_startup_apps.cpp
    src/apps/settings/feature/settings_top_bar.cpp
    src/apps/settings/feature/settings_update.cpp
    src/apps/settings/feature/settings_wallpaper.cpp
    src/apps/settings/feature/windows_update_policy.cpp
    src/apps/settings/feature/settings_wifi.cpp
    src/apps/settings/feature/settings_wifi_layout.cpp
    src/apps/settings/feature/settings_wifi_render.cpp
)
reach_configure_common(reach_settings_feature)
target_compile_features(reach_settings_feature PUBLIC cxx_std_17)
target_link_libraries(reach_settings_feature PUBLIC
    reach_core
    reach_features
    reach_support
)

add_executable(reach_settings WIN32
    src/apps/settings/app/settings_main.cpp
    src/apps/settings/app/settings_app.cpp
    resources/settings.rc
)
set_target_properties(reach_settings PROPERTIES OUTPUT_NAME "reachSettings")

if (MSVC)
    target_link_options(reach_settings PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/settings.manifest"
    )
endif()

reach_configure_common(reach_settings)
reach_release_symbols(reach_settings)
reach_configure_windows(reach_settings)
target_compile_features(reach_settings PRIVATE cxx_std_17)
target_link_libraries(reach_settings PRIVATE
    reach_core
    reach_settings_feature
    reach_support
    reach_windows_adapters
    reach_windows_deploy
    d2d1
    dwrite
    dcomp
    d3d11
    dxgi
    dxguid
    user32
    shell32
    comctl32
    shlwapi
    shcore
    advapi32
    ole32
    oleaut32
    runtimeobject
    uuid
    windowscodecs
    dwmapi
    powrprof
    wlanapi
    iphlpapi
    wbemuuid
    Wuguid
)

set(REACH_RELEASE_IMAGE "${CMAKE_CURRENT_SOURCE_DIR}/resources/reach.jpg")

add_executable(reachctl
    src/tools/config_commands.cpp
    src/tools/display_tint_release.cpp
    src/tools/reachctl/reachctl.cpp
    src/tools/reachctl/reachctl_common.cpp
    src/tools/reachctl/reachctl_session_commands.cpp
    src/tools/reachctl/reachctl_config_commands.cpp
    src/tools/reachctl/reachctl_context_menu.cpp
    src/tools/reachctl/reachctl_service.cpp
)

reach_configure_common(reachctl)
reach_configure_windows(reachctl)
target_compile_features(reachctl PRIVATE
    cxx_std_17
)
target_link_libraries(reachctl PRIVATE
    reach_services
    reach_support
    reach_windows_support
    reach_windows_config
    reach_windows_deploy
    shell32
    shlwapi
    user32
    advapi32
    ole32
    oleaut32
    taskschd
    uuid
)

add_executable(reach_service WIN32
    src/tools/reach_service/reach_service.cpp
    src/tools/reach_service/hotkeys.cpp
    src/tools/reach_service/press_hold.cpp
    src/tools/reach_service/window_actions.cpp
    src/tools/reach_service/window_drag.cpp
    src/tools/reach_service/window_placement.cpp
    src/tools/reach_service/sleep_restore.cpp
    src/tools/reach_service/touchpad.cpp
    src/tools/reach_service/touchpad_swipe.cpp
)
set_target_properties(reach_service PROPERTIES OUTPUT_NAME "reachService")

if (MSVC)
    target_link_options(reach_service PRIVATE
        "/STACK:8388608"
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/elevation_helper.manifest"
    )
endif()

reach_configure_common(reach_service)
reach_release_symbols(reach_service)
reach_configure_windows(reach_service)
target_compile_features(reach_service PRIVATE
    cxx_std_17
)
target_link_libraries(reach_service PRIVATE
    reach_protocol
    reach_support
    reach_windows_support
    reach_windows_service_core
    hid
    wtsapi32
    dwmapi
    shcore
    user32
    shell32
    shlwapi
    advapi32
    ole32
    propsys
    uuid
)

add_executable(reach_uwp WIN32
    src/tools/reach_uwp/reach_uwp.cpp
)
set_target_properties(reach_uwp PROPERTIES OUTPUT_NAME "reachUwp")

if (MSVC)
    target_link_options(reach_uwp PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/app.manifest"
    )
endif()

reach_configure_common(reach_uwp)
reach_release_symbols(reach_uwp)
add_dependencies(reach_uwp reach_build_info)
reach_configure_windows(reach_uwp)
target_compile_features(reach_uwp PRIVATE cxx_std_17)
target_link_libraries(reach_uwp PRIVATE
    reach_support
    reach_windows_adapters
    dwmapi
    ole32
    rpcrt4
    runtimeobject
    shcore
    user32
    uuid
)

add_executable(reach_menu WIN32
    src/tools/reach_menu/reach_menu.cpp
)
set_target_properties(reach_menu PROPERTIES OUTPUT_NAME "reachMenu")

if (MSVC)
    target_link_options(reach_menu PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/app.manifest"
    )
endif()

reach_configure_common(reach_menu)
reach_configure_windows(reach_menu)
target_compile_features(reach_menu PRIVATE cxx_std_17)
target_link_libraries(reach_menu PRIVATE
    reach_protocol
    reach_support
    reach_windows_support
    reach_windows_service_core
    ole32
    oleaut32
    shell32
    shlwapi
    user32
    uuid
)

add_dependencies(reach reach_uwp reach_menu)

add_executable(reach_update_helper WIN32
    src/tools/reach_update_helper.cpp
)

if (MSVC)
    target_link_options(reach_update_helper PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/elevation_helper.manifest"
    )
endif()

reach_configure_common(reach_update_helper)
reach_configure_windows(reach_update_helper)
target_compile_features(reach_update_helper PRIVATE cxx_std_17)
target_link_libraries(reach_update_helper PRIVATE
    reach_windows_adapters
    shell32
    ole32
    oleaut32
    Wuguid
)

add_executable(reach_elevate WIN32
    src/tools/reach_elevate/reach_elevate.cpp
)
set_target_properties(reach_elevate PROPERTIES OUTPUT_NAME "reachElevate")

if (MSVC)
    target_link_options(reach_elevate PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/elevation_helper.manifest"
    )
endif()

reach_configure_common(reach_elevate)
reach_release_symbols(reach_elevate)
reach_configure_windows(reach_elevate)
target_compile_features(reach_elevate PRIVATE cxx_std_17)
target_link_libraries(reach_elevate PRIVATE
    reach_support
    reach_windows_deploy
    reach_windows_config
    reach_windows_support
    shell32
    shlwapi
    user32
    advapi32
    ole32
)

add_executable(uninstall_reach WIN32
    src/tools/reach_setup/uninstaller_main.cpp
    src/tools/reach_setup/setup_ui.cpp
    resources/uninstaller.rc
)
set_target_properties(uninstall_reach PROPERTIES OUTPUT_NAME "uninstallReach")

if (MSVC)
    target_link_options(uninstall_reach PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/uninstaller.manifest"
    )
endif()

reach_configure_common(uninstall_reach)
reach_release_symbols(uninstall_reach)
reach_configure_windows(uninstall_reach)
target_compile_features(uninstall_reach PRIVATE cxx_std_17)
target_link_libraries(uninstall_reach PRIVATE
    reach_support
    reach_windows_deploy
    reach_windows_config
    reach_windows_support
    d2d1
    dwrite
    windowscodecs
    dwmapi
    shell32
    shlwapi
    user32
    advapi32
    ole32
)

set(REACH_INSTALLER_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated/installer)
set(REACH_INSTALLER_PAYLOAD_ZIP ${REACH_INSTALLER_GENERATED_DIR}/payload.zip)
set(REACH_INSTALLER_RC ${REACH_INSTALLER_GENERATED_DIR}/installer.rc)

file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/resources/favicon.ico" REACH_INSTALLER_ICON_PATH)
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/third_party/retriever/resources/retriever.ico"
     REACH_RETRIEVER_ICON_PATH)
file(TO_CMAKE_PATH "${REACH_INSTALLER_PAYLOAD_ZIP}" REACH_INSTALLER_PAYLOAD_ZIP_RC)

configure_file(
    ${CMAKE_SOURCE_DIR}/resources/installer.rc.in
    ${REACH_INSTALLER_RC}
    @ONLY
)

add_custom_command(
    OUTPUT ${REACH_INSTALLER_PAYLOAD_ZIP}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${REACH_INSTALLER_GENERATED_DIR}/stage
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${REACH_INSTALLER_GENERATED_DIR}/stage/app
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${REACH_INSTALLER_GENERATED_DIR}/stage/retriever
    COMMAND ${CMAKE_COMMAND} -E make_directory ${REACH_INSTALLER_GENERATED_DIR}/stage/app
    COMMAND ${CMAKE_COMMAND} -E make_directory ${REACH_INSTALLER_GENERATED_DIR}/stage/retriever
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:uninstall_reach>"
        ${REACH_INSTALLER_GENERATED_DIR}/stage
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:reach>"
        "$<TARGET_FILE:reach_settings>"
        "$<TARGET_FILE:reachctl>"
        "$<TARGET_FILE:reach_service>"
        "$<TARGET_FILE:reach_uwp>"
        "$<TARGET_FILE:reach_menu>"
        "$<TARGET_FILE:reach_elevate>"
        "$<TARGET_FILE:reach_update_helper>"
        "${REACH_RELEASE_IMAGE}"
        ${REACH_INSTALLER_GENERATED_DIR}/stage/app
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:retriever>"
        ${REACH_INSTALLER_GENERATED_DIR}/stage/retriever/retriever.exe
    COMMAND ${CMAKE_COMMAND} -E chdir ${REACH_INSTALLER_GENERATED_DIR}/stage
        ${CMAKE_COMMAND} -E tar cf "${REACH_INSTALLER_PAYLOAD_ZIP}" --format=zip
        uninstallReach.exe app retriever
    DEPENDS
        reach
        reach_settings
        reachctl
        reach_service
        reach_uwp
        reach_menu
        reach_elevate
        reach_update_helper
        uninstall_reach
        retriever
        ${REACH_RELEASE_IMAGE}
    COMMENT "Building installer payload"
    VERBATIM
)

add_executable(reach_installer WIN32
    src/tools/reach_setup/installer_main.cpp
    src/tools/reach_setup/setup_ui.cpp
    ${REACH_INSTALLER_RC}
)
set_target_properties(reach_installer PROPERTIES OUTPUT_NAME "installer")
set_property(SOURCE ${REACH_INSTALLER_RC} PROPERTY OBJECT_DEPENDS ${REACH_INSTALLER_PAYLOAD_ZIP})

if (MSVC)
    target_link_options(reach_installer PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/resources/installer.manifest"
    )
endif()

reach_configure_common(reach_installer)
reach_release_symbols(reach_installer)
reach_configure_windows(reach_installer)
target_compile_features(reach_installer PRIVATE cxx_std_17)
target_link_libraries(reach_installer PRIVATE
    reach_support
    reach_windows_deploy
    reach_windows_config
    reach_windows_support
    d2d1
    dwrite
    windowscodecs
    dwmapi
    shell32
    shlwapi
    user32
    advapi32
    ole32
)

add_subdirectory(third_party/retriever EXCLUDE_FROM_ALL)

set(REACH_DIST_ROOT "${CMAKE_BINARY_DIR}/dist")
set(REACH_DIST_DIR "${REACH_DIST_ROOT}/$<CONFIG>")
set(REACH_ZIP_PATH "${REACH_DIST_ROOT}/reach-v${PROJECT_VERSION}-windows-x64.zip")

add_custom_target(reach_release_zip
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${REACH_DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${REACH_DIST_DIR}"

    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:reach_installer>"
        "${REACH_DIST_DIR}"

    COMMAND ${CMAKE_COMMAND} -E chdir "${REACH_DIST_DIR}"
        ${CMAKE_COMMAND} -E tar "cfv" "${REACH_ZIP_PATH}" --format=zip
        "installer.exe"

    DEPENDS reach_installer
    BYPRODUCTS "${REACH_ZIP_PATH}"
    COMMENT "Creating Reach Release ZIP"
    VERBATIM
)

set(REACH_SYMBOLS_DIR "${REACH_DIST_ROOT}/$<CONFIG>-symbols")
set(REACH_SYMBOLS_ZIP_PATH "${REACH_DIST_ROOT}/reach-v${PROJECT_VERSION}-windows-x64-symbols.zip")
add_custom_target(reach_symbols_zip
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${REACH_SYMBOLS_DIR}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${REACH_SYMBOLS_DIR}/symbols"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_PDB_FILE:reach>"
        "$<TARGET_PDB_FILE:reach_settings>"
        "$<TARGET_PDB_FILE:reach_service>"
        "$<TARGET_PDB_FILE:reach_uwp>"
        "$<TARGET_PDB_FILE:reach_installer>"
        "$<TARGET_PDB_FILE:uninstall_reach>"
        "$<TARGET_PDB_FILE:reach_elevate>"
        "${REACH_SYMBOLS_DIR}/symbols"
    COMMAND ${CMAKE_COMMAND} -E chdir "${REACH_SYMBOLS_DIR}"
        ${CMAKE_COMMAND} -E tar "cfv" "${REACH_SYMBOLS_ZIP_PATH}" --format=zip
        "symbols"
    DEPENDS reach reach_settings reach_service reach_uwp reach_installer uninstall_reach
            reach_elevate
    BYPRODUCTS "${REACH_SYMBOLS_ZIP_PATH}"
    COMMENT "Creating Reach symbols ZIP"
    VERBATIM
)

add_executable(reach_tray_probe EXCLUDE_FROM_ALL
    src/tools/tray_probe.cpp
)

reach_configure_common(reach_tray_probe)
reach_configure_windows(reach_tray_probe)
target_compile_features(reach_tray_probe PRIVATE
    cxx_std_17
)
target_link_libraries(reach_tray_probe PRIVATE
    shell32
    user32
)

add_executable(reach_desktop_probe EXCLUDE_FROM_ALL
    src/tools/reach_desktop_probe.cpp
)
reach_configure_common(reach_desktop_probe)
reach_configure_windows(reach_desktop_probe)
target_compile_features(reach_desktop_probe PRIVATE cxx_std_17)
target_link_libraries(reach_desktop_probe PRIVATE
    user32
    gdi32
    ole32
    shell32
    shlwapi
    psapi
    shcore
    dwmapi
    wtsapi32
    comctl32
)

if(REACH_BUILD_TESTS)
add_executable(reach_svg_document_tests
    tests/svg_document_tests.cpp
    src/adapters/windows/render_d2d/render_d2d_svg_document.cpp
)

reach_configure_common(reach_svg_document_tests)
target_compile_features(reach_svg_document_tests PRIVATE
    cxx_std_17
)
target_include_directories(reach_svg_document_tests PRIVATE
    src/adapters/windows/render_d2d
)
target_compile_definitions(reach_svg_document_tests PRIVATE
    REACH_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

add_executable(reach_render_d2d_retained_tests
    tests/render_d2d_retained_tests.cpp
    src/adapters/windows/render_d2d/render_d2d_retained_policy.cpp
)

reach_configure_common(reach_render_d2d_retained_tests)
target_compile_features(reach_render_d2d_retained_tests PRIVATE
    cxx_std_17
)
target_include_directories(reach_render_d2d_retained_tests PRIVATE
    src/adapters/windows/render_d2d
)
target_link_libraries(reach_render_d2d_retained_tests PRIVATE
    reach_core
)

add_executable(reach_util_tests
    tests/util_tests.cpp
)

reach_configure_common(reach_util_tests)
target_compile_features(reach_util_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_util_tests PRIVATE
    reach_core
)

add_executable(reach_diagnostics_log_tests
    tests/diagnostics_log_tests.cpp
)

reach_configure_common(reach_diagnostics_log_tests)
target_compile_features(reach_diagnostics_log_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_diagnostics_log_tests PRIVATE
    reach_support
)

add_executable(reach_crash_loop_tests
    tests/crash_loop_tests.cpp
)

reach_configure_common(reach_crash_loop_tests)
target_compile_features(reach_crash_loop_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_crash_loop_tests PRIVATE
    reach_support
)

add_executable(reach_crash_dump_prune_tests
    tests/crash_dump_prune_tests.cpp
)

reach_configure_common(reach_crash_dump_prune_tests)
target_compile_features(reach_crash_dump_prune_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_crash_dump_prune_tests PRIVATE
    reach_support
)

add_executable(reach_render_device_loss_tests
    tests/render_device_loss_tests.cpp
    src/adapters/windows/render_d2d/render_d2d_device_loss.cpp
)

reach_configure_common(reach_render_device_loss_tests)
target_compile_features(reach_render_device_loss_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_render_device_loss_tests PRIVATE
    reach_support
)

add_executable(reach_render_recovery_tests
    tests/render_recovery_tests.cpp
)

reach_configure_common(reach_render_recovery_tests)
target_compile_features(reach_render_recovery_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_render_recovery_tests PRIVATE
    reach_support
)

add_executable(reach_shell_registration_tests
    tests/shell_registration_tests.cpp
    src/adapters/windows/shell_registration_win32.cpp
)

reach_configure_common(reach_shell_registration_tests)
target_compile_features(reach_shell_registration_tests PRIVATE
    cxx_std_17
)
target_include_directories(reach_shell_registration_tests PRIVATE
    src/adapters/windows
)
target_link_libraries(reach_shell_registration_tests PRIVATE
    reach_support
    advapi32
    shell32
    user32
)

add_executable(reach_now_playing_animation_tests
    tests/now_playing_animation_tests.cpp
)

reach_configure_common(reach_now_playing_animation_tests)
target_compile_features(reach_now_playing_animation_tests PRIVATE cxx_std_17)
target_include_directories(reach_now_playing_animation_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/features/top_bar
)
target_link_libraries(reach_now_playing_animation_tests PRIVATE reach_features)

add_executable(reach_pin_config_tests
    tests/pin_config_tests.cpp
)

add_executable(reach_package_store_path_tests
    tests/package_store_path_tests.cpp
    src/adapters/windows/package_store_path.cpp
)
reach_configure_common(reach_package_store_path_tests)
target_include_directories(reach_package_store_path_tests PRIVATE
    src/adapters/windows
)
target_compile_features(reach_package_store_path_tests PRIVATE cxx_std_17)

add_executable(reach_taskbar_pin_blob_tests
    tests/taskbar_pin_blob_tests.cpp
    src/adapters/windows/taskbar_pin_blob.cpp
)
reach_configure_common(reach_taskbar_pin_blob_tests)
target_include_directories(reach_taskbar_pin_blob_tests PRIVATE
    src/adapters/windows
)
target_compile_features(reach_taskbar_pin_blob_tests PRIVATE cxx_std_17)
target_link_libraries(reach_taskbar_pin_blob_tests PRIVATE reach_support)

reach_configure_common(reach_pin_config_tests)
target_compile_features(reach_pin_config_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_pin_config_tests PRIVATE
    reach_services
)

add_executable(reach_config_service_tests
    tests/config_service_tests.cpp
)

reach_configure_common(reach_config_service_tests)
target_compile_features(reach_config_service_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_config_service_tests PRIVATE
    reach_services
)

add_executable(reach_config_ini_tests
    tests/config_ini_tests.cpp
)

reach_configure_common(reach_config_ini_tests)
reach_configure_windows(reach_config_ini_tests)
target_compile_features(reach_config_ini_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_config_ini_tests PRIVATE
    reach_windows_adapters
)

add_executable(reach_layout_tests
    tests/layout_tests.cpp
)

reach_configure_common(reach_layout_tests)
target_compile_features(reach_layout_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_layout_tests PRIVATE
    reach_features
)

add_executable(reach_host_layout_tests
    tests/host_layout_tests.cpp
)

reach_configure_common(reach_host_layout_tests)
reach_configure_windows(reach_host_layout_tests)
target_include_directories(reach_host_layout_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/composition
)
target_compile_features(reach_host_layout_tests PRIVATE cxx_std_17)
target_link_libraries(reach_host_layout_tests PRIVATE reach_composition)

add_executable(reach_quick_settings_feature_tests
    tests/quick_settings_feature_tests.cpp
)

reach_configure_common(reach_quick_settings_feature_tests)
target_compile_features(reach_quick_settings_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_quick_settings_feature_tests PRIVATE
    reach_features
)

add_executable(reach_battery_feature_tests
    tests/battery_feature_tests.cpp
)

reach_configure_common(reach_battery_feature_tests)
target_compile_features(reach_battery_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_battery_feature_tests PRIVATE
    reach_features
)

add_executable(reach_system_hud_feature_tests
    tests/system_hud_feature_tests.cpp
)

reach_configure_common(reach_system_hud_feature_tests)
target_compile_features(reach_system_hud_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_system_hud_feature_tests PRIVATE
    reach_features
)

add_executable(reach_context_menu_feature_tests
    tests/context_menu_feature_tests.cpp
)

reach_configure_common(reach_context_menu_feature_tests)
target_compile_features(reach_context_menu_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_context_menu_feature_tests PRIVATE
    reach_features
)

add_executable(reach_app_control_tests
    tests/app_control_tests.cpp
)

reach_configure_common(reach_app_control_tests)
target_compile_features(reach_app_control_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_app_control_tests PRIVATE
    reach_services
)

add_executable(reach_switcher_feature_tests
    tests/switcher_feature_tests.cpp
)

reach_configure_common(reach_switcher_feature_tests)
target_compile_features(reach_switcher_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_switcher_feature_tests PRIVATE
    reach_features
)

add_executable(reach_wallpaper_service_tests
    tests/wallpaper_service_tests.cpp
)

reach_configure_common(reach_wallpaper_service_tests)
target_compile_features(reach_wallpaper_service_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_wallpaper_service_tests PRIVATE
    reach_services
)

add_executable(reach_now_playing_service_tests
    tests/now_playing_service_tests.cpp
)

reach_configure_common(reach_now_playing_service_tests)
target_compile_features(reach_now_playing_service_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_now_playing_service_tests PRIVATE
    reach_services
)

add_executable(reach_idle_watch_tests
    tests/idle_watch_tests.cpp
)

reach_configure_common(reach_idle_watch_tests)
target_compile_features(reach_idle_watch_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_idle_watch_tests PRIVATE
    reach_services
)

add_executable(reach_settings_feature_tests
    tests/settings_feature_tests.cpp
    tests/motion_clock_test_support.cpp
)

reach_configure_common(reach_settings_feature_tests)
target_compile_features(reach_settings_feature_tests PRIVATE cxx_std_17)
target_link_libraries(reach_settings_feature_tests PRIVATE reach_settings_feature)

add_executable(reach_stage_feature_tests
    tests/stage_feature_tests.cpp
)

reach_configure_common(reach_stage_feature_tests)
target_compile_features(reach_stage_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_stage_feature_tests PRIVATE
    reach_features
    reach_support
)

add_executable(reach_launcher_feature_tests
    tests/launcher_feature_tests.cpp
)

foreach(target IN ITEMS reach_host_layout_tests reach_context_menu_feature_tests
                        reach_stage_feature_tests reach_launcher_feature_tests)
    target_sources(${target} PRIVATE tests/motion_clock_test_support.cpp)
endforeach()

reach_configure_common(reach_launcher_feature_tests)
target_compile_features(reach_launcher_feature_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_launcher_feature_tests PRIVATE
    reach_features
    reach_support
)

add_executable(reach_clipboard_feature_tests
    tests/clipboard_model_tests.cpp
)

reach_configure_common(reach_clipboard_feature_tests)
target_compile_features(reach_clipboard_feature_tests PRIVATE cxx_std_17)
target_link_libraries(reach_clipboard_feature_tests PRIVATE reach_features)

add_executable(reach_text_edit_tests
    tests/text_edit_tests.cpp
)

reach_configure_common(reach_text_edit_tests)
target_compile_features(reach_text_edit_tests PRIVATE cxx_std_17)
target_link_libraries(reach_text_edit_tests PRIVATE reach_features)

add_executable(reach_search_ranking_tests
    tests/search_ranking_tests.cpp
    src/adapters/windows/search_file_rules_win32.cpp
    src/adapters/windows/search_tools_win32.cpp
)

reach_configure_common(reach_search_ranking_tests)
target_compile_features(reach_search_ranking_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_search_ranking_tests PRIVATE
    reach_services
)

add_executable(reach_dock_model_tests
    tests/dock_model_tests.cpp
    tests/motion_clock_test_support.cpp
)

reach_configure_common(reach_dock_model_tests)
target_compile_features(reach_dock_model_tests PRIVATE cxx_std_17)
target_link_libraries(reach_dock_model_tests PRIVATE reach_features)

add_executable(reach_pressable_tests
    tests/pressable_tests.cpp
)

reach_configure_common(reach_pressable_tests)
target_compile_features(reach_pressable_tests PRIVATE cxx_std_17)
target_link_libraries(reach_pressable_tests PRIVATE reach_features)

add_executable(reach_bar_visibility_tests
    tests/bar_visibility_tests.cpp
)

reach_configure_common(reach_bar_visibility_tests)
target_compile_features(reach_bar_visibility_tests PRIVATE cxx_std_17)
target_link_libraries(reach_bar_visibility_tests PRIVATE reach_features)

add_executable(reach_frame_clock_tests tests/frame_clock_tests.cpp)
reach_configure_common(reach_frame_clock_tests)
target_compile_features(reach_frame_clock_tests PRIVATE cxx_std_17)
target_link_libraries(reach_frame_clock_tests PRIVATE reach_features)

add_executable(reach_frame_wait_tests tests/frame_wait_tests.cpp)
reach_configure_common(reach_frame_wait_tests)
reach_configure_windows(reach_frame_wait_tests)
target_compile_features(reach_frame_wait_tests PRIVATE cxx_std_17)
target_link_libraries(reach_frame_wait_tests PRIVATE reach_windows_adapters)

add_executable(reach_loader_tests
    tests/loader_tests.cpp
)

reach_configure_common(reach_loader_tests)
target_compile_features(reach_loader_tests PRIVATE cxx_std_17)
target_link_libraries(reach_loader_tests PRIVATE reach_features)

add_executable(reach_window_tracking_tests
    tests/window_tracking_tests.cpp
)

reach_configure_common(reach_window_tracking_tests)
target_compile_features(reach_window_tracking_tests PRIVATE cxx_std_17)
target_link_libraries(reach_window_tracking_tests PRIVATE reach_services)

add_executable(reach_window_query_tests
    tests/window_query_tests.cpp
    src/adapters/windows/window_management/window_query_win32.cpp
)

reach_configure_common(reach_window_query_tests)
reach_configure_windows(reach_window_query_tests)
target_compile_features(reach_window_query_tests PRIVATE cxx_std_17)
target_link_libraries(reach_window_query_tests PRIVATE
    reach_support
    user32
    shell32
    ole32
    propsys
    uuid
)

add_executable(reach_wifi_tests
    tests/wifi_tests.cpp
    src/adapters/windows/wifi_profile.cpp
)

add_executable(reach_wifi_service_tests
    tests/wifi_service_tests.cpp
)
reach_configure_common(reach_wifi_service_tests)
target_compile_features(reach_wifi_service_tests PRIVATE cxx_std_17)
target_link_libraries(reach_wifi_service_tests PRIVATE reach_services)

reach_configure_common(reach_wifi_tests)
target_compile_features(reach_wifi_tests PRIVATE cxx_std_17)
target_link_libraries(reach_wifi_tests PRIVATE
    reach_core
    reach_support
)

add_executable(reach_bluetooth_tests
    tests/bluetooth_tests.cpp
)

reach_configure_common(reach_bluetooth_tests)
target_compile_features(reach_bluetooth_tests PRIVATE cxx_std_17)
target_link_libraries(reach_bluetooth_tests PRIVATE
    reach_core
    reach_support
)

add_executable(reach_system_status_tests
    tests/system_status_tests.cpp
)

add_executable(reach_installed_apps_service_tests
    tests/installed_apps_service_tests.cpp
)
reach_configure_common(reach_installed_apps_service_tests)
target_compile_features(reach_installed_apps_service_tests PRIVATE cxx_std_17)
target_link_libraries(reach_installed_apps_service_tests PRIVATE
    reach_services
    reach_support
)

reach_configure_common(reach_system_status_tests)
target_compile_features(reach_system_status_tests PRIVATE cxx_std_17)
target_link_libraries(reach_system_status_tests PRIVATE
    reach_services
    reach_core
    reach_support
)

add_executable(reach_system_controls_network_tests
    tests/system_controls_network_tests.cpp
    src/adapters/windows/system_controls_network.cpp
)

add_executable(reach_app_update_release_tests
    tests/app_update_release_tests.cpp
    src/adapters/windows/reach_update_release.cpp
)

reach_configure_common(reach_app_update_release_tests)
reach_configure_windows(reach_app_update_release_tests)
target_compile_features(reach_app_update_release_tests PRIVATE
    cxx_std_17
)
target_link_libraries(reach_app_update_release_tests PRIVATE
    bcrypt
)

reach_configure_common(reach_system_controls_network_tests)
reach_configure_windows(reach_system_controls_network_tests)
target_compile_features(reach_system_controls_network_tests PRIVATE
    cxx_std_17
)

    add_test(NAME reach_svg_document_tests COMMAND reach_svg_document_tests)
    add_test(NAME reach_render_d2d_retained_tests COMMAND reach_render_d2d_retained_tests)
    add_test(NAME reach_util_tests COMMAND reach_util_tests)
    add_test(NAME reach_diagnostics_log_tests COMMAND reach_diagnostics_log_tests)
    add_test(NAME reach_crash_loop_tests COMMAND reach_crash_loop_tests)
    add_test(NAME reach_crash_dump_prune_tests COMMAND reach_crash_dump_prune_tests)
    add_test(NAME reach_render_device_loss_tests COMMAND reach_render_device_loss_tests)
    add_test(NAME reach_render_recovery_tests COMMAND reach_render_recovery_tests)
    add_test(NAME reach_shell_registration_tests COMMAND reach_shell_registration_tests)
    add_test(NAME reach_now_playing_animation_tests COMMAND reach_now_playing_animation_tests)
    add_test(NAME reach_wifi_tests COMMAND reach_wifi_tests)
    add_test(NAME reach_wifi_service_tests COMMAND reach_wifi_service_tests)
    add_test(NAME reach_bluetooth_tests COMMAND reach_bluetooth_tests)
    add_test(NAME reach_pin_config_tests COMMAND reach_pin_config_tests)
    add_test(NAME reach_package_store_path_tests COMMAND reach_package_store_path_tests)
    add_test(NAME reach_taskbar_pin_blob_tests COMMAND reach_taskbar_pin_blob_tests)
    add_test(NAME reach_config_service_tests COMMAND reach_config_service_tests)
    add_test(NAME reach_config_ini_tests COMMAND reach_config_ini_tests)
    add_test(NAME reach_layout_tests COMMAND reach_layout_tests)
    add_test(NAME reach_host_layout_tests COMMAND reach_host_layout_tests)
    add_test(NAME reach_quick_settings_feature_tests COMMAND reach_quick_settings_feature_tests)
    add_test(NAME reach_battery_feature_tests COMMAND reach_battery_feature_tests)
    add_test(NAME reach_system_status_tests COMMAND reach_system_status_tests)
    add_test(NAME reach_installed_apps_service_tests COMMAND reach_installed_apps_service_tests)
    add_test(NAME reach_system_hud_feature_tests COMMAND reach_system_hud_feature_tests)
    add_test(NAME reach_context_menu_feature_tests COMMAND reach_context_menu_feature_tests)
    add_test(NAME reach_app_control_tests COMMAND reach_app_control_tests)
    add_test(NAME reach_switcher_feature_tests COMMAND reach_switcher_feature_tests)
    add_test(NAME reach_wallpaper_service_tests COMMAND reach_wallpaper_service_tests)
    add_test(NAME reach_now_playing_service_tests COMMAND reach_now_playing_service_tests)
    add_test(NAME reach_idle_watch_tests COMMAND reach_idle_watch_tests)
    add_test(NAME reach_settings_feature_tests COMMAND reach_settings_feature_tests)
    add_test(NAME reach_launcher_feature_tests COMMAND reach_launcher_feature_tests)
    add_test(NAME reach_stage_feature_tests COMMAND reach_stage_feature_tests)
    add_test(NAME reach_clipboard_feature_tests COMMAND reach_clipboard_feature_tests)
    add_test(NAME reach_text_edit_tests COMMAND reach_text_edit_tests)
    add_test(NAME reach_search_ranking_tests COMMAND reach_search_ranking_tests)
    add_test(NAME reach_system_controls_network_tests COMMAND reach_system_controls_network_tests)
    add_test(NAME reach_app_update_release_tests COMMAND reach_app_update_release_tests)
    add_test(NAME reach_dock_model_tests COMMAND reach_dock_model_tests)
    add_test(NAME reach_pressable_tests COMMAND reach_pressable_tests)
    add_test(NAME reach_bar_visibility_tests COMMAND reach_bar_visibility_tests)
    add_test(NAME reach_frame_clock_tests COMMAND reach_frame_clock_tests)
    add_test(NAME reach_frame_wait_tests COMMAND reach_frame_wait_tests)
    add_test(NAME reach_loader_tests COMMAND reach_loader_tests)
    add_test(NAME reach_window_tracking_tests COMMAND reach_window_tracking_tests)
    add_test(NAME reach_window_query_tests COMMAND reach_window_query_tests)
    add_test(
        NAME reach_architecture_checker_tests
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_architecture_tests.py
    )
endif()

if(REACH_RUN_ARCHITECTURE_CHECK)
    add_custom_target(check_architecture ALL
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_architecture.py
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Checking Reach architecture boundaries"
        VERBATIM
    )
else()
    add_custom_target(check_architecture
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_architecture.py
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Checking Reach architecture boundaries"
        VERBATIM
    )
endif()
