# Architecture

## Layers

Dependencies flow inward; outer layers may include inner ones, never the reverse.

```
support ← core ← protocol ← ports ← services ← features
                              ↑          ↑          ↑
                           adapters ────────────────┘
                              ↑
                    composition (reach_composition ← composition_root)
                              ↑
                       tools, apps (leaves)
```

- **support**: shared OS-neutral utilities (strings, motion, logging, lazy workers, crash-loop guards); standard library only.
- **core**: primitives and neutral data. No state, policy or OS; standard library only.
- **protocol**: cross-process contracts (Reach Service messages, shared memory, object names).
- **ports**: interfaces for every external boundary (`include/reach/ports/`).
- **adapters**: OS-specific implementations of ports (`adapters/windows/`; future OSes add sibling adapter folders); the only layer that touches the OS.
- **services**: shared in-process state, caches, threading and policy over ports.
- **features**: self-contained capsules; return semantic actions instead of calling ports.
- **composition**: pure generic runtime (`reach_composition`, links without OS or adapters) plus outer bootstrap (`composition_root.cpp`) wiring adapters, services and features.
- **tools / apps**: executables linking shared static libs; nothing depends on them.

`tools/check_architecture.py` enforces layer, cycle, comment and whole-port presence rules; `tools/check_inner_layers_compile.py` proves standalone inner headers and pure-inner libraries compile and link without OS headers or adapters.

## Features

- Every feature is a capsule: it owns its state, internal layout, animation, hit testing, input sequences and render commands behind `include/reach/features/feature_capsule.h`. Any non-capsule feature requires review approval.
- Features never include or name another feature, except shared `features/common` contracts.
- Interfeature behavior uses typed callbacks or slots exposed by a feature and wired by composition. Never create a port only for in-process routing.
- Alternative visual styles of one feature reuse its capsule, layout, controls and action routing. A style owns only its chrome, edge insets and app-side clearance (`reach_top_bar_apply_config`, `reach_top_bar_background_bounds`).
- Feature render functions and `const` state getters stay pure: no model mutations, motion starts or blocking icon fetches during draw; prefetch icons during arrange/update and look up read-only during draw (`reach_icon_service_prefetch`, `reach_icon_service_lookup`).
- Nested render groups push/pop through `reach_render_command_buffer_push_group`, `pop_group` and `resume_group` (`include/reach/core/render_commands.h`) instead of writing `commands->current_group_id` directly.

## Composition

- Composition is a generic runtime. Concrete feature knowledge lives only in two seams:
  - `feature_registry.cpp`: one `reach_feature_definition` per feature (factory, capsule ops, surface placement, layout spec), using public contracts only. Surface behavior comes from the feature (`reach_surface_traits`).
  - `interfeature_routes.cpp`: assigning callbacks and slots between features.
- Everything else in composition iterates definitions and runtimes generically: lifecycle, layout, presentation completion, input order and the frame pass. Never add a hand-maintained feature list, per-feature frame function or feature-named branch.
- Adding a feature touches only its header, `src/features/<feature>/`, one registry entry, one route if needed, tests, build and resources. Any other composition change requires review approval for the new generic contract.
- The layout manager stays pure: it owns cross-surface placement, layer, visibility and dependency order, and emits resolved bounds. Extend its generic declarations instead of adding feature branches.
- Definitions do not receive `reach_host` to regain arbitrary composition access.
- Feature definitions may declare `open_events` and `close_events` beside `toggle_events`. Composition's shell-wide fallbacks run only for events no feature consumed (`reach_host_dispatch_registered_events`).
- Surfaces are identified only by `reach_surface_key_for<T>()`, written only in the two seams. Slots come from definition order and are runtime detail: never add a numeric surface ID, index runtimes by slot or seed a slot from a constant.
- A definition is one self-contained block. Generic code reads behavior from definition fields and callbacks (flags, events, layout, redraw, lifecycle hooks); a new behavior gets a generic field, not a branch on which feature is running.
- Routes only assign callbacks and slots. They do not reach into another feature's runtime, renderer or dirty state.
- `reach_composition` compiles and links without OS SDK headers or adapters; `composition_root.cpp` is the outer bootstrap that wires adapters into `reach_host_dependencies`.
- `host_internal.h` holds shared composition contracts only (no threading primitives or per-service headers); leaf helpers live in `host_state.cpp` and pointer routing in `host_pointer.cpp`.
- Removing a feature is the reverse: delete its files, registry entry and route. Nothing generic, no host dependency, adapter or checker entry changes.

## Shared contracts

- Anything one feature's value can break in another is a declared contract, checked by the registry or `tools/check_architecture.py`, or listed in `docs/pending-work.md` until a check exists. Never leave it a silent convention.
- Ordering values (surface layer, edge-reveal layer, pointer priority, layout priority) are named constants in one ordering table in `feature_registry.cpp`, so the full stack and hit order read top to bottom. Definitions never use literals. Registration rejects duplicate values in the same ordering.
- Each routed or toggle event has one owning definition. An event that several definitions handle (Escape) must be in an explicit shared set; registration rejects any other duplicate.
- Every callback across a seam runs on the UI thread unless its name says otherwise (`_on_worker`, `_any_thread`). UI-thread entry points `REACH_ASSERT` the thread; work finished off the UI thread returns through a posted event.
- A new shared value or callback adds its declaration and check in the same commit.

## Ports, adapters, services

- A port expresses a generic Reach contract, not a thin copy of an OS API. OS code stays in adapters, and there are no ghost layers or folder/module cycles (`tools/check_architecture.py`, `tools/check_inner_layers_compile.py`).
- Whole-port presence: every function in a non-empty port is required; an absent capability leaves the whole port empty. Services and composition check presence with `REACH_PORT_PRESENT` / `REACH_FLAT_PORT_PRESENT` (`include/reach/ports/port_contract.h`), never per-function null checks, and tests start fakes from `tests/test_port_stubs.h`.
- Services borrow injected ports and never destroy caller-owned handles; whoever creates a port destroys it, including on partial failure.
- Ports pass explicit types, value copies and opaque tokens — never raw memory layouts or implicit lifetimes (e.g. `reach_wallpaper_frame` format/stride, `reach_file_handler` id, `destroy_save_any_thread`).
- Stateful worker services expose symmetric start/stop, own their threads deterministically (reuse `reach_lazy_worker` for on-demand workers; never detach threads or run timed joins that leak shared state), and assert UI-thread entry with `REACH_ASSERT_UI_THREAD()`.
- Ports and host dependencies describe capabilities, never feature identities: window behavior is `reach_platform_window_flag` bits, native surfaces come from `create_surface_ports`. No per-feature role, field, factory or list.
- Ongoing OS-derived state lives in a service over its port; the service owns refresh, snapshots, caching, threading, generations and policy. A direct read is fine only when it is simple and stateless.
- `reach_config_service` is the only owner of live config in a process. Features read snapshot copies and submit typed mutations. Only composition and bootstrap code hold `reach_config_store_port`.
- A surface that owns work-area policy publishes management and reservation intent with its geometry and far-edge clearance. Composition derives the band without knowing feature styles; the monitor port applies it (`manage_monitor_work_area`, `reserve_monitor_work_area`, `set_work_area`).

## Polling

- Polling is prohibited except for review-approved narrow exceptions.
- Approved exceptions (never a precedent): `system_stats` (`src/services/system_stats.cpp`), the hang guard (`src/adapters/windows/hang_guard_win32.cpp`, wakes only while the UI thread works and at most once per 5 s) and Idle Watch (`REACH_IDLE_WATCH_RECHECK_MILLISECONDS` in `src/services/idle_watch.cpp`, rechecks every 30 s only while a due timer waits for an app keeping the PC awake).
