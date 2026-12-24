# Boundaries

## Features

- Every feature is a capsule: it owns its state, internal layout, animation, hit testing, input sequences and render commands, behind the uniform hooks in `include/reach/features/feature_capsule.h`. If a feature cannot be a capsule, stop and get the maintainer's approval.
- Features never include or name another feature, except shared `features/common` contracts.
- Interfeature behavior uses typed callbacks or slots that a feature exposes. Composition assigns them. Never create a port only for in-process routing.
- Alternative visual styles of one feature reuse its capsule, layout, controls and action routing. A style owns only its chrome, edge insets and app-side clearance (`reach_top_bar_apply_config`, `reach_top_bar_background_bounds`).

## Composition

- Composition is a generic runtime. Concrete feature knowledge lives only in two seams:
  - `feature_registry.cpp`: one `reach_feature_definition` per feature (factory, capsule ops, surface spec, layout spec), using public contracts only.
  - `interfeature_routes.cpp`: assigning callbacks and slots between features.
- Everything else in composition iterates definitions and runtimes generically: lifecycle, layout, presentation completion, input order and the frame pass. Never add a hand-maintained feature list, per-feature frame function or feature-named branch.
- A new feature may change only its header, `src/features/<feature>/`, one registry entry, one route if needed, tests, build and resources. Any other composition change is an exception: stop, name the missing generic contract and ask the maintainer.
- The layout manager stays pure: it owns cross-surface placement, layer, visibility and dependency order, and emits resolved bounds. Extend its generic declarations instead of adding feature branches.
- Definitions do not receive `reach_host` to regain arbitrary composition access.
- Feature definitions may declare `open_events` and `close_events` beside `toggle_events`. Composition's shell-wide fallbacks run only for events no feature consumed (`reach_host_dispatch_registered_events`).
- Surfaces are identified only by `reach_surface_key_for<T>()`, written only in the two seams. Slots come from definition order and are runtime detail: never add a numeric surface ID, index runtimes by slot or seed a slot from a constant.
- A definition is one self-contained block. Generic code reads behavior from definition fields and callbacks (flags, events, layout, redraw, lifecycle hooks); a new behavior gets a generic field, not a branch on which feature is running.
- Routes only assign callbacks and slots. They do not reach into another feature's runtime, renderer or dirty state.
- Removing a feature is the reverse: delete its files, registry entry and route. Nothing generic, no host dependency, adapter or checker entry changes.

## Shared contracts

- Anything one feature's value can break in another is a declared contract, checked by the registry or `tools/check_architecture.py`, or listed in `pending-work.md` until a check exists. Never leave it a silent convention.
- Ordering values (surface layer, edge-reveal layer, pointer priority, layout priority) are named constants in one ordering table in `feature_registry.cpp`, so the full stack and hit order read top to bottom. Definitions never use literals. Registration rejects duplicate values in the same ordering.
- Each routed or toggle event has one owning definition. An event that several definitions handle (Escape) must be in an explicit shared set; registration rejects any other duplicate.
- Every callback across a seam runs on the UI thread unless its name says otherwise (`_on_worker`, `_any_thread`). UI-thread entry points `REACH_ASSERT` the thread; work finished off the UI thread returns through a posted event.
- A new shared value or callback adds its declaration and check in the same commit.

## Ports, adapters, services

- A port expresses a generic Reach contract, not a thin copy of an OS API. OS code stays in adapters.
- Ports and host dependencies describe capabilities, never feature identities: window behavior is `reach_platform_window_flag` bits, native surfaces come from `create_surface_ports`. No per-feature role, field, factory or list.
- Ongoing OS-derived state lives in a service over its port; the service owns refresh, snapshots, caching, threading, generations and policy. A direct read is fine only when it is simple and stateless.
- `reach_config_service` is the only owner of live config in a process. Features read snapshot copies and submit typed mutations. Only composition and bootstrap code hold `reach_config_store_port`.
- A surface that owns work-area policy publishes management and reservation intent with its geometry and far-edge clearance. Composition derives the band without knowing feature styles; the monitor port applies it (`manage_monitor_work_area`, `reserve_monitor_work_area`, `set_work_area`).

## Confirmed workarounds

- The Quick Settings Project tile injects Win+P (`reach_system_controls_open_project_menu`); Windows has no API for that flyout.
- DWM draws host backdrop brushes black until the shell publishes the session WNF state `WNF_IMSN_TRANSPARENCYPOLICY`, which only Explorer's immersive shell does; the compat host publishes it from the transparency, high-contrast and battery-saver state (`reach_desktop_host_publish_transparency_policy`).
- Live window thumbnails on every surface come from the undocumented `dwmapi` ordinal 147 (`DwmpCreateSharedThumbnailVisual`) as DirectComposition visuals the compositor animates; its properties are fixed at creation. When unsupported, `REACH_RENDER_COMMAND_WINDOW_THUMBNAIL` draws the app's icon centered on `surface.item` (`render_d2d_thumbnail.cpp`).
- Reach's supervision rests on the undocumented `SetShellWindow` and on Windows restarting the shell when the process that last took the shell window exits with any code but 1 (measured 2026-12-21; `shell_session_win32.cpp`).
- Windows has no event for keyboard-layout changes; the input-language adapter treats the creation of an app's `MSCTFIME UI` window, which Windows recreates on every layout change, as the change signal (`reach_input_language_start_watching`, measured 2026-12-04).
- A process Reach cannot open (UAC's `consent.exe`) still yields its executable path through the undocumented `NtQuerySystemInformation(SystemProcessIdInformation)`, so its windows keep an identity (`reach_window_query_process_image_path`).
- Focusing Reach surfaces and app windows attaches to the real input threads of the target and the foreground window to bypass the foreground lock, through one function (`reach_window_take_foreground_any_thread`). A console window's input thread is its conhost.exe thread, and hung threads are never attached: attaching to one blocked the caller (measured 2026-11-25).
- Wallpaper apps attach a new child window to Reach's `WorkerW` on every wallpaper change; the adaptive Top Bar measures the wallpaper on that creation (measured 2026-12-16).
- Windows has no API to replace the prompt for files without a default app; Reach registers the class object of OpenWith.exe's Execute Unknown CLSID with its undocumented launcher interface (`REACH_OPEN_WITH_CLSID` in `file_handlers_win32.cpp`). Worker calls post to the STA thread instead of using `SendMessageW` so COM activation is never input-synchronous; UWP handlers launch through `IApplicationActivationManager::ActivateForFile`, and ProgID handlers (including Desktop Bridge and `edit`-only apps such as Paint) launch through `ShellExecuteExW` with `SEE_MASK_CLASSNAME` because `IAssocHandler::Invoke` can either fail with `E_FAIL` or bounce back to Execute Unknown (`reach_file_handlers_call_worker`, `reach_windows_open_with_handler_for_user`, measured 2026-12-24).
- OpenWith.exe can place its dialog outside its monitor's work area; the desktop host moves it onto the cursor's monitor (`reach_desktop_host_recentre_open_with`).
- Without Explorer, `runas` on a packaged app's `shell:AppsFolder` item fails with 0x80040154 and its executable in the package store refuses a direct start; an admin launch falls back to the app's execution alias, found through the undocumented layout of its `IO_REPARSE_TAG_APPEXECLINK` data (`reach_app_execution_alias_find`).
- Windows Terminal's execution alias starts `wt.exe`, not the `WindowsTerminal.exe` its manifest names; it is the only app whose alias may start a different program (`reach_app_execution_alias_target_is_app`).
- UWP apps (Windows Settings, Windows Security) need a shell to manage their windows; `reachUwp.exe` does it with undocumented Windows interfaces called by slot number: `UwpWindowLifecycleManager`, `UniversalAppModelInProc` and ApplicationFrameHost's frame manager (`reach_uwp.cpp`, measured 2026-12-22).
- Windows suspends open Store apps when `reachUwp.exe` exits, and a new `UwpWindowLifecycleManager` instance has no lifecycle context for pre-existing windows, leaving adopted windows frozen; on startup `reachUwp.exe` detaches and destroys leftover frames, cloaks any orphaned Store app windows and ends their processes so apps reopen cleanly (`reach_uwp_clean_up_leftovers`, measured 2026-12-24).
- Only the process that owns the shell window may cloak UWP windows and grant the foreground freely, so `reach.exe` does this for `reachUwp.exe` over a private pipe through the undocumented `user32` ordinals 2509 and 2510 (`reach_uwp_host_run`). When the Windows key is pressed, Windows ends the process if the thread that took the 2509 key has stopped reading messages for a few seconds, so a dedicated message-loop thread takes it (`reach_uwp_host_access_thread`, measured 2026-12-23).
- Store apps learn that a window is shown, hidden or closed, ask to close or swap their own windows, and confirm user-initiated closes (`confirmAppClose`) through undocumented slots of `WindowInProc`, `IUniversalAppModel`, `UniversalAppModelInProc` and its request watcher (`reach_uwp_set_visible`, `reach_uwp_close`, `reach_uwp_request_close`, `reach_uwp_accept_requests`). Windows drops an app's requests unless the handlers are added after the connection to `sihost` exists, so they are added once the first model call succeeds (measured 2026-12-24).
- Whether an app opens its own window on each launch (Calculator), the size it wants and whether it launches full screen come from undocumented slots of `IUniversalAppModel` and the `DisableShowingMainViewOnActivation` window property (`reach_uwp_opens_own_window`, `reach_uwp_launch_size`, `reach_uwp_launch_full_screen`). `ApplicationView.TryResizeView`, `SetPreferredMinSize`, full-screen mode and title bar updates reach the shell only through the undocumented `ImmersiveShellBroker` class (`IWindowSizingBroker`, `IFullScreenBroker` and `ITitleBarAppearanceBroker`), which Explorer registers; `reachUwp.exe` registers them, logs refused service GUIDs once per app, forwards minimum sizes through `Windows.ApplicationView.PreferredMinSize.*` properties and `IApplicationFrame::SetMinimumSize`, toggles full screen through `IApplicationFrame::SetChromeOptions`, size-constraint overrides and `UniversalAppModelInProc::SetFullScreenMode`, refreshes `CTitleBar` colors, `ExtendViewIntoTitleBar` and drag regions on broker callbacks, and commits `SetBounds`/`SetVisibleBounds` after `CoreWindow` reports `EVENT_OBJECT_LOCATIONCHANGE` from asynchronous placement so XAML never lays out against stale window dimensions or re-enters input-synchronous COM calls (`reach_uwp_offer_broker`, `reach_uwp_apply_minimum_size`, `reach_uwp_set_full_screen`, `reach_uwp_on_window_title_bar`, `reach_uwp_layout`, `reach_uwp_commit_bounds`, measured 2026-12-24).
- With Windows' own Snap off, Windows sends no event when a maximized title bar is pressed. `reachService` listens to the mouse only while a maximized window is in front, and hands a loosened or snapped window back to Windows' own move with the undocumented `SC_MOVE | HTCAPTION` command (`reach_drag_restart`, measured 2026-12-23). Store app frames ignore that command, so the mouse hook moves them until release (`reach_drag_carry`). A finger or pen moves the pointer past `ClipCursor`, so at the Top Bar the hook takes over those drags too (`reach_drag_take_over`).
- Windows rescales the size of a window that is not per-monitor DPI aware when it is placed from another awareness, so placement runs in the app's own DPI awareness with the rectangle converted to it (`reach_window_placement_enter_app_scale`, measured 2026-12-23).
- Store app frames ignore asynchronous placement while their app is suspended or minimized, so they are placed and restored with direct calls unless they are hung (`reach_window_placement_needs_direct_call`, measured 2026-12-23).
- Windows swallows Alt+F4 on Store app frames in the kernel and posts undocumented `SHELLHOOK` message `0x20` to the `SetTaskmanWindow` window, so Reach's taskman window forwards it as `WM_SYSCOMMAND` `SC_CLOSE` (`reach_platform_window_register_taskman`, `reach_window_proc`, measured 2026-12-24).
- A Store app frame receives its AppUserModelID shortly after it is created, so its metadata is not cached before the ID is there (`reach_helper_awaits_app_id`, measured 2026-12-23).
- Windows reports a foreground change before it raises the window, so a restack below the foreground window raises that window first (`reach_window_management_restack`, measured 2026-12-23).

## Polling

- Polling is prohibited unless the maintainer approves a narrow exception.
- Approved exceptions, none of them a precedent: `system_stats` (`src/services/system_stats.cpp`), the hang guard (`src/adapters/windows/hang_guard_win32.cpp`), which wakes only while the UI thread works and at most once per 5 s, and Idle Watch (`REACH_IDLE_WATCH_RECHECK_MILLISECONDS` in `src/services/idle_watch.cpp`), which rechecks every 30 s only while a due timer waits for an app that keeps the PC awake.
