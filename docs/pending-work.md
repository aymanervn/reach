# Pending work

Open items only.

## Needs the maintainer's decision

- Should Stage cover every monitor? Today it covers only the primary, so windows on other monitors stay in place while it is open. Low priority.
- Energy Saver still repairs a battery threshold that older builds overwrote (`REACH_LEGACY_SAVER_THRESHOLD_OVERRIDE` in `system_controls_win32.cpp`): keep it like the watchdog cleanup, or delete it as a legacy path.

## Planned by the maintainer

- Show the Top Bar on every monitor. The monitor adapter tracks one controlled device (`controlled_device` in `monitor_win32.cpp`) and `reach_host_frame_surfaces` runs for the primary only, so each needs per-monitor state; `reach_host_clear_unclaimed_work_areas` must then skip claimed monitors instead of the primary.
- A renderer-backed scroll container (`rendering.md`, Scrolling).
- An installer that puts Reach in `Program Files`, because the `reachService` task runs as admin (`reach_service_task_win32.cpp`) from a folder normal programs can write to. Decide with it: manual installs into a writable folder, moving existing installs, and who restarts Reach after an update.
- The admin part of an update must prove its files are genuine: it unpacks into the temp folder (`reach_updater_temp_dir`), and the zip's hash is checked only at download.

## Bugs

- Settings' loop draws an input-driven frame for every input event when nothing was animating before the wait (`settings_main.cpp`, `needed_frame_before_wait` branch); pace it with `reach_frame_clock_input_frame_due` like `reach_main.cpp`.
- Validate the workspace slide outside Stage on a deployed build (`src/features/workspace_slide/`): no flash when the overlay hands over to the real windows, thumbnail corners and shadows match the real windows, the first-frame delay after the key press, multi-monitor slides, and the icon fallback when ordinal 147 is missing (the slide should then not run).
- Validate that attention raised during a game bounces the icon after the game ends.
- Validate that a flashing owned dialog marks its root owner's icon (`reach_window_tracking_note_attention`), and that the separate watcher window receives `HSHELL_FLASH` (`attention_watcher_win32.cpp`).
- An app that withdraws its attention request stays marked until visited, because the shell hook reports a stopped flash and a title change alike (measured 2026-12-21).
- Renderer failures other than device loss are not logged (`reach_d2d_device_check`), so a failed frame's log line (`reach_host_recover_failed_frame`) gives only the surface slot and result.
- The Dock's edge-reveal window reaches 1 px past the primary's bottom edge and takes the top row of a monitor stacked below (measured 2026-12-16).
- The Top Bar's edge-reveal window starts 1 px above the primary and takes the bottom row of a monitor stacked above (`reach_bar_reveal_edge_bounds`).
- A failed Applications refresh clears its loading state without reporting the failure.
- The Launcher window is seven times taller than what it draws.
- The Launcher keeps a faint selection highlight on an empty tab.
- Store app windows show the name and icon of ApplicationFrameHost in the Switcher, the Dock and the window snap fill panel.
- Picking a window in the window snap fill panel places it before the landing covers it, so its card shows the resized app squashed for about two frames; placing it later needs a tick result that can return a focus action (`reach_window_snap_fill_pick`).
- Editing an embedded SVG does not rebuild `reach.exe` resources.
- Product-composed opacity motions fail render validation; worked around in the Dock window list.
- Game mode skips releasing retired resources (`reach_host_update` returns before `reach_host_drain_registered_render_resources`): Now Playing covers from tracks played in a game stay in memory until it ends, and the tray retire queue fills and then releases icons directly. Fold into the game mode rendering rework.
- Parallel Windows-adapter builds contend for one PDB.
- The documented Ninja build fails to link the programs that embed a manifest (`mt.exe` c10100a7) with CMake 3.31.6 and MSVC 19.44, because Debug links incrementally; `-DCMAKE_EXE_LINKER_FLAGS_DEBUG="/debug /INCREMENTAL:NO"` avoids it (measured 2026-12-19).
- Concurrent config INI verification failure (2026-10-12), not yet explained.
- WUC root completion callback is missing in repeated native diagnostics.
- Windows skips a process's unhandled exception filter once its running exe is renamed (measured 2026-11-25), and WER's dump keys no longer match the renamed image. Between an update's rename-aside and the restart, a crash leaves only a WER event.
- Leaving a hung app by Alt+Tab is untested since the click fix: dwm's "Not Responding" ghost took the foreground back (2026-11-25), and after a keyboard switch reach.exe holds no foreground rights to hand to the service (`reach_service_send_request`). Also untested: a Reach panel taking focus over a hung app.
- Reach's invisible edge-reveal window (`ReachScreenHotspotWindow`) became the foreground twice on 2026-12-04 (once when a ghost appeared, once before a Dock click that then did nothing).
- With a hung app in front, the Dock still treats the previously focused app as front, so clicking that app's icon minimizes it instead of activating it (2026-12-04).
- A launched app comes to the front only if Windows lets Reach hand over the foreground (`reach_windows_launch_for_user`); Reach never activates the new window itself. The Launcher waits until it is hidden before launching, so it no longer holds the foreground by then. Unmeasured; refusals log "the foreground could not be handed over" in events.log.
- Launched apps inherit Reach's start-time environment; environment variable changes reach new apps only after Reach restarts.
- Idle Watch starts during host creation. A full host stop ends its worker until the host is recreated (`host_lifecycle.cpp`, `idle_watch.cpp`).
- HEIC, HEIF and AVIF wallpapers need the Microsoft Store codecs; without them the decode fails with only a log line (`reach_wallpaper_prepare_frame`), and the monitor stays black or keeps its previous image.
- The wallpaper context-menu command is written only by `reachctl --install` (`reachctl_install_context_menus`); updates keep the older command, so earlier installs still break on paths with apostrophes until reinstalled.
- `reachctl --install` approved with another admin account installs the shell value and `reach.ini` for that account, not for the signed-in user (`reachctl_install_reach_shell`).
- An elevated `reachctl --start` that ends Reach while nobody holds the shell window leaves no shell: Windows does not restart it, and an elevated `reachctl` never starts Reach (`reachctl_start_reach_session`).
- Closing the window snap fill panel with Escape can bring another window to the front instead of the snapped one: Windows activates the next window while the service activates the right one, and the service loses (`activate.foreground failed` in `events.log`, `reach_host_flush_focus_restore`, measured 2026-12-23).
- A snapped window that is moved out of its spot by a program instead of a drag does not fill the screen the first time it is dropped on the top edge; the second drop works (measured with a test window, 2026-12-23).
- Snapping is untested on older integrated graphics, with a real touchscreen or pen, when dragging an admin window by hand, and for Windows Snap staying off after signing out and in.
- `reach_config_ini_tests` fails under parallel load because it waits a fixed time for file-change notifications (`wait_for_changes`).
- Each Reach restart moves the restore position of a maximized Chromium window up by the Top Bar height (measured with Claude, 2026-12-23): the work area is briefly unreserved, and the app writes its old position back in the changed coordinates. After several restarts it restores above the Top Bar.

## Architecture debt (cleanup phase)

- `reach_feature_capsule_ops` is bound positionally with five identical signatures.
- `interfeature_routes.cpp` holds the window-list orchestration, not just slot assignment.
- `core` holds presentation code beside neutral data: `scrollbar`, `theme`, `typography`, `ui_layout`, `ui_state` and `render_commands` (`include/reach/core/`). Rename or split the layer so it is not read as the domain.
- `host_feature_actions.cpp` duplicates the window-reverse, WorkerW and workspace-restack logic of `host_app_control.cpp` (`reach_host_feature_restack_active_workspace`, `reach_host_switch_workspace`).
- Workspaces and window parking have no rules in `features.md`, and its touchpad section still says any contact beyond three abandons the gesture, while four fingers now switch workspaces (`touchpad_swipe.cpp`).
- Move feature-owned notification, control, resource and rendering adapters out of `feature_registry.cpp` during capsule cleanup. Keep the definitions and service wiring in composition.
- `reach_helper_touchpad_start` and `_stop` must run on the reachService keyboard-hook thread (`hotkeys.cpp`); nothing asserts it.
- Contracts that lived only in now-stripped comments and need names or asserts: ports returned by `create_surface_ports` belong to the host even on failure; `reach_host_create_with_dependencies` takes the dependencies and clears its input only on success; `reach_crash_dump_register_local_dumps` and `reach_windows_delete_watchdog_task` need an elevated caller.
- Numeric surface IDs remain: composition indexes state by `reach_surface_id` (`host->surface_participants[id]` in `host_surface_frames.cpp`) instead of `reach_surface_key_for<T>()` alone.
- Capsule state structs are public and composition reads them. A third of the public feature API is internals. Per-feature action enums remain in public headers.
- Dock and Launcher internals live in `core`.
- Point-in-rect is implemented 14 times with three semantics; `reach_rect_equal` is redefined 4 times.
- Clipboard owns a port directly; there is no clipboard service.
- Open With and the window snap fill panel are exempt from the dismiss-guard check (`test_every_popup_names_the_control_that_holds_it_open`), like Context Menu and Window Preview; a generic definition field for surfaces without an owning control would replace the exemptions.
- Clipboard save's file write runs on a detached thread inside the clipboard adapter (`clipboard_win32.cpp`), outside any service; migrate together with the clipboard service item.
- Idle Watch wakes every 30 s to sample input idle time (`REACH_IDLE_WATCH_POLL_MILLISECONDS` in `idle_watch.cpp`): polling without an approved exception.
- On the UI thread: power commands and the clipboard lock during capture.
- Nested corners are not migrated in Battery saver rows, Clipboard, Switcher and Settings cards.
- Widget glyphs rest at an alpha: meter segments use `accent.text_tint` and `accent.text_muted`, the section divider `accent.text_tint` (`widgets_feature.cpp:1330-1456`).
- Consumers that read `.to` on composed motions need review.
- Springs now stop for real, so the "close enough" checks are no longer needed: `reach_page_track_settled_at`, `reach_stage_finish_settled_springs`, the search in `reach_stage_motion_event_seconds` and `REACH_WINDOW_SNAP_LANDING_ARRIVAL`. The old ending behind `reach_spring_brakes_to_rest` goes once the maintainer is sure of the new one.
- Clipboard preview keeps its own line splitter until the render port supports wrapping (`render_d2d_text.cpp:187`).
- `reach_helper_enum_windows_proc` decides whether a window is parked inside a Windows callback (`reach_service.cpp`).
- `reach_hang_guard_report` holds the policy of when to restart Reach inside an adapter (`hang_guard_win32.cpp`).
- `desktop_host_win32.cpp` owns wallpaper hosting, desktop focus and the shell role in one adapter.

## GPU migration (remaining)

- Migrate resizable cards to one modern nine-grid representation (`CompositionNineGridBrush`) used while resizing and at rest, replacing the clip/painted pair in `reach_ui_motion_background_render` and the stretched tiles (`reach_render_push_stretched_chrome`).
- Dock to GPU: size fit and slot insertion/removal (`dock_feature.cpp`, `size_scale` and `slot_motions`). Reveal and reorder are done.
- Top Bar pill widths to GPU: Now Playing, current app, tray (`reach_top_bar_resolve_animated_width`). The reveal slide stays on the CPU.
- Remaining consumers: Launcher results and resize, Settings expandable rows.
- Separate bar visuals from HWND movement and window push on one physical timeline.
- Live visual and total-workload acceptance for the migrated consumers: Quick Settings, Dock, Switcher, Clipboard, Settings controls, caret, loaders, marquee.
- Remove obsolete APIs, tracks, timers and sampled render state as each consumer completes.
- Won't do (maintainer decision 2026-12-20): Stage samples on the CPU while two tracks with different start times drive one tile (`reach_stage_append_compositor_commands`), because `reach_motion_same_epoch` rejects the combination. Fix only on observed stutter: fitted cubic curves as a motion kind, stored by index in a command-buffer arena (groups are copied between buffers in `popup_render.cpp:734`, and the renderer keeps old groups at `render_d2d_retained.cpp:1627`), ending on exact layout values, with a sampled fallback for the segment cap.

## Not important

- Compiler warnings found in the 2026-10-11 audit.
- A copy-pasted "push a text command" helper in five features; shell-thumbnail and string-copy helpers duplicated across adapters.
- `take` means opposite things on two adjacently named services.
- Quick Settings copies about 20 KB by value per frame for its render input.
- Accent preset follow-ups, until wallpaper accent work starts. The album-art accent keeps its own sRGB lightness clamp and alphas (`media_controls_win32.cpp:232-251`, `top_bar_now_playing.cpp:331`); move it to OKLCH with that work.
- Clipboard's close glyph hover opacity range is a literal (`clipboard_render.cpp:528`).
- Color feedback ignores the ambient parent group (harmless today).
- Screenshot: GDI capture is not HDR-aware, freezes all monitors in memory, and puts only `CF_DIB` on the clipboard.
- Bluetooth "connect" for an already-paired device is not implemented (accepted scope).
