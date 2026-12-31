# Shell behavior

Shell-wide behavioral invariants that cut across layers and cannot be inferred by reading a single feature.

## App identity and activation

- `reach_application` is the canonical app record: optional AppUserModelID plus normalized runtime executable aliases (`reach_application_identity_matches`, `reach_window_tracking_refresh`). Launch target, shortcut, icon and title are not identity; never guess identity from names or publishers.
- Running-window pins resolve through `reach_application_resolver_port`: packaged apps keep packaged activation, unpackaged helpers use their parent executable only within the same install tree, otherwise use the observed executable. Runtime never invents pins or overwrites config; `reachctl` imports the Windows taskbar once only when creating a missing `reach.ini` (`reachctl_initialize_config`).
- Dock, Switcher and Stage share app activation: Dock keeps its foreground-minimize toggle using actual foreground (including owned dialogs), while remembered focus serves Switcher and returning from Reach surfaces. Clicking a Dock app with a window asking for attention activates that window, even on another workspace, before any other choice or minimize (`reach_dock_attention_window`).
- The latest pending app selection wins (close, minimize and snap requests are not selections). Surfaces take pointer input while presented (`reach_host_surface_presented`); capture and outside-press dismissal apply only while open.
- Stage open/close is one reversible transition until close commits its transparent frame (`reach_stage_set_open`, `reach_host_cancel_close_handoff`), with one close choreography for every trigger (`reach_stage_begin_close`): movement starts immediately, external window readiness never gates it, activation completion may only hold the aligned opaque frame, and foreground tracking is never written optimistically. On an app-click handoff, the activated window stays above the other relationships through teardown without forking close geometry, timing or teardown.
- The workspace slide shows the desktop as it is (widgets included) and moves only windows; Stage shows the bare wallpaper and fades widgets back in when it closes.

## Game mode

- Game mode suppresses Reach actions for the Windows key and its chords without consuming them (`src/tools/reach_service/hotkeys.cpp`).
- Alt-Tab, media/volume keys and horizontal workspace/switcher swipes stay active; vertical swipes are ignored. Switcher stays visible without minimizing the game, and committing another target exits the game through ordinary activation. Now Playing stays active with async metadata and covers.
- `system_stats` sampling stops during game mode and rebaselines after.
- Game mode never changes a monitor work area; a static Top Bar reservation stays applied (`reach_host_update_game_mode_surfaces`, `reach_host_sync_work_area_reservation`).

## Lifecycle

- Windows restarts `reach.exe` whenever the process that last took the shell window exits with any code except 1. Reach never starts Reach directly, so Reach and launched apps stay outside any job.
- Reach claims the shell window before anything that can fail and hands it to the desktop host later (`reach_windows_shell_session_claim`, `reach_windows_shell_session_register_any_thread`).
- A UI-thread pass retrieving no posted message for ~10 s is a hang: Reach dumps, logs and ends itself so Windows restarts it; after three hang restarts within 5 minutes it only dumps and logs (`reach_hang_guard_start`, `reach_hang_history_allow_restart`).
- Three starts within 60 s that none survive for 10 s first try rolling back once to `app.old\reach.exe` (`reach_windows_shell_session_try_rollback_previous`); if no previous build exists or it also fails, Reach falls back permanently to Explorer (shell value, direct start, tray notice) and exits without claiming (`reach_crash_loop_record_start`, `reach_windows_shell_session_fall_back`).
- Switching to Reach while Explorer runs requires a sign-out. With no shell running, `reach.exe` or `reachctl --start` starts Reach unelevated (`reach_windows_other_shell_running`); `reachctl --start` restarts a running Reach and starts one itself if Windows brings none back within 2.5 s. Installs and updates run through the self-contained `installer.exe` in the release ZIP (payload ZIP embedding `uninstallReach.exe`, `app\` and `retriever\` as RCDATA) into `Program Files\ReachDesktop`: it collects optional component choices in a D2D1/DWrite setup UI, elevates itself via UAC (`--elevated-install` / `--elevated-update`), extracts the payload under `%ProgramData%\ReachDesktop` and finishes per-user registration and launch unelevated via `reachctl --finish-user-install`. An update started from Settings downloads the release ZIP, `reachElevate` stages it in admin-only `staging\` and launches the staged `installer.exe --from-settings`. Uninstall runs through the installed `uninstallReach.exe`, which performs machine teardown and finishes user teardown via `reach_deploy_finish_user_uninstall`.
- On shell claim, Reach clears any non-primary monitor work area differing from its bounds so an ended shell leaves no stale reservation behind (`reach_host_clear_unclaimed_work_areas`); `reachctl` does not touch work areas.
- The first start of a newer version stamps `reach.ini` and runs the legacy watchdog cleanup once in the background (`reach_app_run_install_cleanup_once`, `reach_windows_start_install_cleanup`). This cleanup stays in every release; `reachctl` does not know the watchdog.
