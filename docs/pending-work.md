# Pending work

Open items only.

## Needs the maintainer's decision

- Stage covers only the primary monitor, so windows on other monitors stay in place while it is open. Low priority.
- Planned by the maintainer: show the Top Bar on every monitor. The monitor adapter tracks one controlled device (`controlled_device` in `monitor_win32.cpp`) and `reach_host_frame_surfaces` runs for the primary only, so each needs per-monitor state; `reach_host_clear_unclaimed_work_areas` must then skip claimed monitors instead of the primary.
- Energy Saver still repairs a battery threshold that older builds overwrote (`REACH_LEGACY_SAVER_THRESHOLD_OVERRIDE` in `system_controls_win32.cpp`): keep it like the watchdog cleanup, or delete it as a legacy path.


## Bugs

- Settings toggle-animation test is timing-sensitive under Idle priority. Drive it from explicit timestamps.
- App Control worker test assumes a queued job has not started.
- Renderer failures other than device loss are not logged (`reach_d2d_device_check`), so a failed frame's log line (`reach_host_recover_failed_frame`) gives only the surface slot and result. The DirectComposition branch of `draw_layer` (`render_d2d_retained.cpp`) also has no surface memory budget.
- A hidden Dock parks its window below the primary monitor; with a monitor stacked below, that window covers a strip at its top and swallows clicks there. The retained reveal makes the strip taller by the slide distance.
- A failed Applications refresh clears its loading state without reporting the failure.
- Display settings has no overflow policy at short window heights.
- The Launcher window is seven times taller than what it draws.
- Editing an embedded SVG does not rebuild `reach.exe` resources.
- Product-composed opacity motions fail render validation; worked around in the Dock window list.
- A capsule tick's `request_update` does not keep frames running (`host_update.cpp:158`). Audit CPU animations that rely on it.
- `reach_frame_wait_tests` segfaults intermittently under `ctest` (14/20 runs on 2026-11-22 at `a0d362f`), never when run directly.
- Game mode skips releasing retired resources (`reach_host_update` returns before `reach_host_drain_registered_render_resources`): Now Playing covers from tracks played in a game stay in memory until it ends, and the tray retire queue fills and then releases icons directly. Fold into the game mode rendering rework.
- Parallel Windows-adapter builds contend for one PDB.
- Concurrent config INI verification failure (2026-10-12), not yet explained.
- WUC root completion callback is missing in repeated native diagnostics.
- Windows Error Reporting dump keys for Reach stay in HKLM after uninstall (`reach_crash_dump_register_local_dumps`); removing them belongs to uninstall in `reachctl`, which needs the maintainer.
- Windows skips a process's unhandled exception filter once its running exe is renamed (measured 2026-11-25), and WER's dump keys no longer match the renamed image. Between an update's rename-aside and the restart, a crash leaves only a WER event.
- Leaving a hung app by Alt+Tab is untested since the click fix: dwm's "Not Responding" ghost took the foreground back (2026-11-25), and after a keyboard switch reach.exe holds no foreground rights to hand to the service (`reach_service_send_request`). Also untested: a Reach panel taking focus over a hung app.
- reach.exe never verifies who serves the service pipe, and the service creates it without `FILE_FLAG_FIRST_PIPE_INSTANCE` (`reach_service.cpp:1266`); a process holding that name would receive window commands and the activation foreground grant (`reach_service_send_request`).
- Reach's invisible edge-reveal window (`ReachScreenHotspotWindow`) became the foreground twice on 2026-12-04 (once when a ghost appeared, once before a Dock click that then did nothing).
- With a hung app in front, the Dock still treats the previously focused app as front, so clicking that app's icon minimizes it instead of activating it (2026-12-04).
- A launched app comes to the front only if Windows lets Reach hand over the foreground (`reach_windows_launch_for_user`); Reach never activates the new window itself. The Launcher waits until it is hidden before launching, so it no longer holds the foreground by then. Unmeasured; refusals log "the foreground could not be handed over" in events.log.
- Launched apps inherit Reach's start-time environment; environment variable changes reach new apps only after Reach restarts.
- Other broadcasts still wait on every window: the theme change (`system_controls_win32.cpp:960`, `:970`), screen off (`power_session_win32.cpp:17`) and the work area (`monitor_win32.cpp:330`, 254 ms at boot).
- Idle Watch starts during host creation. A full host stop ends its worker until the host is recreated (`host_lifecycle.cpp`, `idle_watch.cpp`).
- HEIC, HEIF and AVIF wallpapers need the Microsoft Store codecs; without them the decode fails with only a log line (`reach_wallpaper_prepare_frame`), and the monitor stays black or keeps its previous image.
- The wallpaper context-menu command is written only by `reachctl --install` (`reachctl_install_context_menus`); updates keep the older command, so earlier installs still break on paths with apostrophes until reinstalled.
- Desktop widgets hide whenever the lowest visible window above the desktop belongs to an elevated process: stacking below it fails with access denied and `reach_platform_window_show_above_desktop` falls back to hiding (inferred from the measured denial against `ctfmon`'s window, not reproduced).

## Architecture debt (cleanup phase)

- `reach_feature_capsule_ops` is bound positionally with five identical signatures.
- `interfeature_routes.cpp` holds the window-list orchestration, not just slot assignment.
- Move feature-owned notification, control, resource and rendering adapters out of `feature_registry.cpp` during capsule cleanup. Keep the definitions and service wiring in composition.
- Shared contracts are not enforced yet: ordering values are literals in each definition (`feature_registry.cpp:1628-1971`), duplicate event owners and duplicate ordering values are accepted, off-UI seam callbacks are not named for their thread, and no UI-thread assertion helper or entry-point assertion exists.
- Thread rules that lived only in now-stripped comments: any thread for `reach_crash_report_build_id`, `reach_crash_dump_write_snapshot`, `reach_windows_shell_session_register`, `reach_window_take_foreground`, `get_observed_brightness` and `reach_system_status_observed_brightness`; the UI thread for `reach_crash_report_begin_run`, `reach_crash_report_end_run` and `reach_hang_guard_*`; a worker for `thread_attach` in the Bluetooth and Wi-Fi ports, `reach_windows_start_install_cleanup`, the config watch's `changed` and `reach_settings_on_config_file_changed`; the window-event thread for `reach_window_management_note_window_event`; the keyboard-hook thread for `reach_helper_touchpad_start` and `_stop`.
- Contracts that lived only in now-stripped comments and need names or asserts: ports returned by `create_surface_ports` belong to the host even on failure; `reach_host_create_with_dependencies` takes the dependencies and clears its input only on success; `reach_crash_dump_register_local_dumps` and `reach_windows_delete_watchdog_task` need an elevated caller.
- Numeric surface IDs remain: composition indexes state by `reach_surface_id` (`host->surface_participants[id]` in `host_surface_frames.cpp`) instead of `reach_surface_key_for<T>()` alone.
- Capsule state structs are public and composition reads them. A third of the public feature API is internals. Per-feature action enums remain in public headers.
- Dock and Launcher internals live in `core`.
- Point-in-rect is implemented 14 times with three semantics; `reach_rect_equal` is redefined 4 times.
- Clipboard owns a port directly; there is no clipboard service.
- Clipboard save's file write runs on a detached thread inside the clipboard adapter (`clipboard_win32.cpp`), outside any service; migrate together with the clipboard service item.
- On the UI thread: power commands, audio COM endpoint activations on every pointer move, and the clipboard lock during capture.
- Nested corners are not migrated in Battery saver rows, Clipboard, Switcher and Settings cards. `launcher_state.cpp:183` repeats the highlight inset.
- Consumers that read `.to` on composed motions need review.
- Clipboard preview keeps its own line splitter until the render port supports wrapping (`render_d2d_text.cpp:187`).

## GPU migration (remaining)

- Migrate resizable cards to one modern nine-grid representation (`CompositionNineGridBrush`) used while resizing and at rest, replacing the clip/painted pair in `reach_ui_motion_background_render` and the stretched tiles (`reach_render_push_stretched_chrome`).
- Dock to GPU: size fit and slot insertion/removal (`dock_feature.cpp`, `size_scale` and `slot_motions`). Reveal and reorder are done.
- Top Bar pill widths to GPU: Now Playing, current app, tray (`top_bar_feature.cpp:505`). The reveal slide stays on the CPU.
- Remaining consumers: Launcher results and resize, Settings expandable rows.
- Separate bar visuals from HWND movement and window push on one physical timeline.
- Live visual and total-workload acceptance for the migrated consumers: Quick Settings, Dock, Switcher, Clipboard, Settings controls, caret, loaders, marquee.
- Remove obsolete APIs, tracks, timers and sampled render state as each consumer completes.
- Stage samples on the CPU while two tracks with different start times drive one tile (`stage_render.cpp:963`), because `reach_motion_same_epoch` rejects the combination. Fix only on observed stutter: fitted cubic curves as a motion kind, stored by index in a command-buffer arena (groups are copied between buffers in `popup_render.cpp:732`, and the renderer keeps old groups at `render_d2d_retained.cpp:1627`), ending on exact layout values, with a sampled fallback for the segment cap.

## Not important

- Compiler warnings found in the 2026-10-11 audit.
- C4805 mixes `bool` and `int32_t` in `repeating |= ...` (`tests/now_playing_animation_tests.cpp:131`).
- A copy-pasted "push a text command" helper in five features; shell-thumbnail and string-copy helpers duplicated across adapters.
- `take` means opposite things on two adjacently named services.
- Quick Settings copies about 20 KB by value per frame for its render input.
- Accent preset follow-ups, until wallpaper accent work starts. The album-art accent keeps its own sRGB lightness clamp and alphas (`media_controls_win32.cpp:256-274`, `top_bar_now_playing.cpp:331`); move it to OKLCH with that work.
- Clipboard's close glyph hover opacity range is a literal (`clipboard_render.cpp:528`).
- Window thumbnails fall back to literal black when no background is set (`window_thumbnail_dwm.cpp:69`).
- Color feedback ignores the ambient parent group (harmless today).
- Screenshot: GDI capture is not HDR-aware, freezes all monitors in memory, and puts only `CF_DIB` on the clipboard.
- Bluetooth "connect" for an already-paired device is not implemented (accepted scope).
