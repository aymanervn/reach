# Pending work

Open items only.

## Planned

- Show the Top Bar on every monitor. The monitor adapter tracks one controlled device (`controlled_device` in `monitor_win32.cpp`) and `reach_host_frame_surfaces` runs for the primary only, so each needs per-monitor state; `reach_host_clear_unclaimed_work_areas` must then skip claimed monitors instead of the primary.
- A renderer-backed scroll container (`rendering.md`, Scrolling).
- An installer that puts Reach in `Program Files`, because the `reachService` task runs as admin (`reach_service_task_win32.cpp`) from a folder normal programs can write to. Decide with it: manual installs into a writable folder, moving existing installs, and who restarts Reach after an update.
- The admin part of an update must prove its files are genuine: it unpacks into the temp folder (`reach_updater_temp_dir`), and the zip's hash is checked only at download.
- Replace the Shift+right-click Win32 context menu in `reachMenu.exe` by enumerating third-party shell extensions (`IContextMenu` / `IExplorerCommand`) into Reach's own menu (`src/tools/reach_menu/reach_menu.cpp`, `src/features/context_menu/`).
- Move harmless desktop file operations (`New folder`, `New file`, `Copy path`, `Rename`, quiet `Move`, `Run as admin`, `Print`, `Create shortcut`) out of `reachMenu.exe` into an in-process Windows adapter so `reachMenu.exe` isolates only third-party shell extensions (`src/tools/reach_menu/reach_menu.cpp`, `src/adapters/windows/item_menu_win32.cpp`).

## Bugs

- Settings' loop draws an input-driven frame for every input event when nothing was animating before the wait (`settings_main.cpp`, `needed_frame_before_wait` branch); pace it with `reach_frame_clock_input_frame_due` like `reach_main.cpp`.
- Validate that attention raised during a game bounces the icon after the game ends.
- Verify the interactive UAC approval path on an unelevated upgrade from a release without notification identity (`reachctl --start` invoking `reachElevate provision-identity`).
- Validate notification popups on a deployed build: a first start after identity setup, a second monitor, the Top Bar auto-hidden (`src/features/notification_popups/`).
- Silent and `SuppressPopup` toasts still show a popup and play Reach's notification sound, because WinRT `UserNotificationListener` does not expose `<audio silent="true"/>` or `SuppressPopup` (measured 2026-12-27; use Do Not Disturb or set notification sound to None).
- Validate the notification list where it was not tried by hand: game mode, a second monitor, the light theme, an app without an icon, and more than 200 saved notifications (`src/features/notification_list/`).
- Check the notification warm-up right after sign-in, offline and on release Windows builds (`reach_notification_listener_warm_up`): without it, `NotificationChanged` crashes `WpnUserService` (`wpncore.dll+0xd21db`) on 10.0.26300.
- Flashing a `ShowInTaskbar = false` owned dialog emits no `HSHELL_FLASH` to `RegisterShellHookWindow` on Windows 11, so its root owner's Dock icon is not marked (measured 2026-12-25; parent-window flashes work via `attention_watcher_win32.cpp`).
- An app that withdraws its attention request stays marked until visited, because the shell hook reports a stopped flash and a title change alike (measured 2026-12-21).
- Renderer failures other than device loss are not logged (`reach_d2d_device_check`), so a failed frame's log line (`reach_host_recover_failed_frame`) gives only the surface slot and result.
- `reach_frame_wait_tests` crashes in up to half of its runs, alone or in the suite: an access violation in `Windows.Devices.Radios.dll`, `WlanRadioManager.dll` after unload, or the test itself, so the system controls teardown (`test_power_notification_lifecycle`) is the suspect.
- `reach_host_find_open_app_window` refreshes window tracking and drops the `changed` result, so a change first seen there sends no window-change notify (`host_app_control.cpp:788`).
- The Dock's edge-reveal window reaches 1 px past the primary's bottom edge and takes the top row of a monitor stacked below (measured 2026-12-16).
- The Top Bar's edge-reveal window starts 1 px above the primary and takes the bottom row of a monitor stacked above (`reach_bar_reveal_edge_bounds`).
- When a full-screen game starts over a notification list that was clicked, the window that was in front before the click can jump to the front once, when game mode ends or on Alt+Tab out of the game: closing the list for the game arms the focus restore, and the host runs it only then.
- A failed Applications refresh clears its loading state without reporting the failure.
- The Launcher keeps a faint selection highlight on an empty tab.
- With no other window up, a new window that Windows refuses the foreground opens below `ReachDesktopSurface`: it is visible, but clicks go to the desktop (Notepad started by a background process, 3 of 3 first launches, measured 2026-12-24).
- Picking a window in the window snap fill panel places it before the landing covers it, so its card shows the resized app squashed for about two frames; placing it later needs a tick result that can return a focus action (`reach_window_snap_fill_pick`).
- Editing an embedded SVG does not rebuild `reach.exe` resources.
- Product-composed opacity motions fail render validation; worked around in the Dock window list.
- Parallel Windows-adapter builds contend for one PDB.
- Concurrent config INI verification failure (2026-10-12), not yet explained.
- WUC root completion callback is missing in repeated native diagnostics.
- Windows skips a process's unhandled exception filter once its running exe is renamed (measured 2026-11-25), and WER's dump keys no longer match the renamed image. Between an update's rename-aside and the restart, a crash leaves only a WER event.
- Leaving a hung app by Alt+Tab is untested since the click fix: dwm's "Not Responding" ghost took the foreground back (2026-11-25), and after a keyboard switch reach.exe holds no foreground rights to hand to the service (`reach_service_send_request`). Also untested: a Reach panel taking focus over a hung app.
- Reach's invisible edge-reveal window (`ReachScreenHotspotWindow`) became the foreground twice on 2026-12-04 (once when a ghost appeared, once before a Dock click that then did nothing).
- With a hung app in front, the Dock still treats the previously focused app as front, so clicking that app's icon minimizes it instead of activating it (2026-12-04).
- A launched app comes to the front only if Windows lets Reach hand over the foreground (`reach_windows_launch_for_user`); Reach never activates the new window itself. The Launcher waits until it is hidden before launching, so it no longer holds the foreground by then. Unmeasured; refusals log "the foreground could not be handed over" in events.log.
- Launched apps inherit Reach's start-time environment; environment variable changes reach new apps only after Reach restarts.
- HEIC, HEIF and AVIF wallpapers need the Microsoft Store codecs; without them the decode fails with only a log line (`reach_wallpaper_prepare_frame`), and the monitor stays black or keeps its previous image.
- The wallpaper context-menu command is written only by `reachctl --install` (`reachctl_install_context_menus`); updates keep the older command, so earlier installs still break on paths with apostrophes until reinstalled.
- `reachctl --install` approved with another admin account installs the shell value and `reach.ini` for that account, not for the signed-in user (`reachctl_install_reach_shell`).
- An elevated `reachctl --start` that ends Reach while nobody holds the shell window leaves no shell: Windows does not restart it, and an elevated `reachctl` never starts Reach (`reachctl_start_reach_session`).
- Closing the window snap fill panel with Escape can bring another window to the front instead of the snapped one: Windows activates the next window while the service activates the right one, and the service loses (`activate.foreground failed` in `events.log`, `reach_host_flush_focus_restore`, measured 2026-12-23).
- A snapped window that is moved out of its spot by a program instead of a drag does not fill the screen the first time it is dropped on the top edge; the second drop works (measured with a test window, 2026-12-23).
- Snapping is untested on older integrated graphics, with a real touchscreen or pen, when dragging an admin window by hand, and for Windows Snap staying off after signing out and in.
- `reach_config_ini_tests` fails under parallel load because it waits a fixed time for file-change notifications (`wait_for_changes`).
- Each Reach restart moves the restore position of a maximized Chromium window up by the Top Bar height (measured with Claude, 2026-12-23): the work area is briefly unreserved, and the app writes its old position back in the changed coordinates. After several restarts it restores above the Top Bar.
- `reachctl --reset` can leave Reach running beside Explorer, holding the shell window: ending `reach.exe` makes Windows restart it before Explorer takes over (`reachctl_reset_to_windows_shell`, measured 2026-12-24).

## Architecture debt (cleanup phase)

- `core` holds presentation code beside neutral data: `theme`, `typography` and `render_commands` (`include/reach/core/`). Rename or split the layer so it is not read as the domain.
- On the UI thread: the clipboard lock during capture.
- Nested corners are not migrated in Battery saver rows, Clipboard, Switcher and Settings cards.
- Widget glyphs rest at an alpha: meter segments use `accent.text_tint` and `accent.text_muted`, the section divider `accent.text_tint` (`widgets_feature.cpp:1374-1503`).
- Consumers that read `.to` on composed motions need review.
- Springs now stop for real, so the "close enough" checks are no longer needed: `reach_page_track_settled_at`, `reach_stage_finish_settled_springs`, the search in `reach_stage_motion_event_seconds` and `REACH_WINDOW_SNAP_LANDING_ARRIVAL`. The old ending behind `reach_spring_brakes_to_rest` goes once the new ending is verified in daily use.
- Clipboard preview keeps its own line splitter until the render port supports wrapping (`render_d2d_text.cpp:187`).
- Port struct shapes vary across flat, ops-nested, and stateless ports; unify incrementally when touching a port family.
- Broad structural hubs to split when touched: `feature_contract.h`, `feature_capsule.h`, `host_lifecycle.cpp`, `host_surface_frames.cpp`, and `quick_settings_feature.cpp`.
- DWM/DirectComposition choreography still sits inside Stage, Window Snap, and Switcher capsules; extract behind generic compositor contracts before a renderer swap.
- Renderer swap seams: opaque `uint64_t` icon IDs, wallpaper frame upload, and retained-group lifecycle tie services/features to `render_d2d`.
- `reach_render_command` is a flat union-less ~1 KB struct; convert to a tagged union with a string arena if needed before a second renderer or during a memory pass.
- Generalize remaining inner-layer Windows vocabulary (`aumid`, Win32 path conventions, Settings-only couplings) when adding another OS adapter.

## GPU migration (remaining)

- Notification list height to GPU: it shrinks on the CPU while a short list closes up (`reach_notification_list_sync_height`), because the host draws the popup background from `visible_bounds` (`reach_host_render_popup_surface`).
- Live visual and total-workload acceptance for the migrated consumers: Quick Settings, Dock, Top Bar, Switcher, Clipboard, Launcher, Settings controls, caret, loaders, marquee.
- Won't do (2026-12-20): Stage samples on the CPU while two tracks with different start times drive one tile (`reach_stage_append_compositor_commands`), because `reach_motion_same_epoch` rejects the combination. Fix only on observed stutter: fitted cubic curves as a motion kind, stored by index in a command-buffer arena (groups are copied between buffers in `popup_render.cpp:717`, and the renderer keeps old groups at `render_d2d_retained.cpp:1742`), ending on exact layout values, with a sampled fallback for the segment cap.

## Not important

- A copy-pasted "push a text command" helper in five features; shell-thumbnail and string-copy helpers duplicated across adapters.
- `file_handlers_win32.cpp` still opens its own file dialog instead of using the `file_picker` port (`reach_file_handlers_pick_program_on_worker`).
- `take` means opposite things on two adjacently named services.
- Quick Settings copies about 20 KB by value per frame for its render input.
- Accent preset follow-ups, until wallpaper accent work starts. The album-art accent keeps its own sRGB lightness clamp and alpha (`media_controls_win32.cpp:633-709`, currently unused by Top Bar); move it to OKLCH with that work.
- Clipboard's close glyph hover opacity range is a literal (`clipboard_render.cpp:528`).
- Color feedback ignores the ambient parent group (harmless today).
- Screenshot: GDI capture is not HDR-aware, freezes all monitors in memory, and puts only `CF_DIB` on the clipboard.
- Bluetooth "connect" for an already-paired device is not implemented (accepted scope).
