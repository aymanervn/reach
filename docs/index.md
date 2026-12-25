# Contributing to Reach

Keep behavior working while moving the structure toward one coherent, reusable architecture.

## Who this is for

These docs are for anyone changing Reach, human or LLM. **The maintainer** is the project owner (`.github/CODEOWNERS`). "Ask the maintainer" means: a contributor raises it in the issue, or proposes it in the PR and explains it in the description; an LLM asks the person it works with. Nothing that needs the maintainer's approval is merged without it.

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

`tools/check_architecture.py` enforces layer, cycle, comment, and Port Rule 3 rules; `tools/check_inner_layers_compile.py` verifies standalone header and pure-inner compilation/linking without OS headers.

## Read before working

| Work touches | Read |
|---|---|
| layers, capsules, composition, ports, services, config, polling | `docs/boundaries.md` |
| rendering, motion, GPU/CPU, scrolling, theme, typography, borders | `docs/rendering.md` |
| pointer input, popups, edge reveals, bar visibility | `docs/interaction.md` |
| Dock, Stage, Switcher, activation, game mode, HUD, tray | `docs/features.md` |
| Windows adapters, UWP, `reachService`, `reachctl`, OS workarounds | `docs/windows-workarounds.md` |
| planning, or "what is left" | `docs/pending-work.md` |

## Working rules

- Trace the behavior end to end. Before adding a solution, search the repo for one that already handles the same responsibility; reuse it or extract a shared one at the innermost valid layer.
- Existing code is evidence, not proof of intent. Do not promote a precedent to a rule.
- Investigate suspicious platform code before changing it; it may be an undocumented workaround. Do not preserve structural debt only because it works.
- Finish migrations through the whole call and data path and delete superseded paths, APIs and dead code in scope. No compatibility or legacy path survives the migration commit.
- A migration or refactor changes structure only. Keep lifecycle order, event routing, pointer priority, focus restore, z-order and game-mode filtering identical. If a change is unavoidable, stop, explain it and ask the maintainer before making it.
- Never make a check pass by exempting a file or path in `tools/check_architecture.py`; fix the code or ask the maintainer. Delete checker entries whose files or symbols no longer exist.
- Never fix an unrelated finding during a task. Record it in `docs/pending-work.md`; it is fixed later in its own change (for contributors, its own PR), never inside the current one.
- The project is in a stabilization phase: a change fixes one scoped bug and records architectural violations it finds. Repo-wide cleanup is not open until the maintainer opens it.
- When evidence conflicts or a choice would materially change the architecture, explain it and ask the maintainer.
- For a visual bug, get an exact repro and live evidence before fixing. Never call it fixed until the maintainer confirms it on a deployed build.
- Comments are banned in all code, including tests, tools and build files, because LLMs read them as approval to repeat what they describe. The exceptions are the generator banner at the top of a generated file and two tagged comments: `WORKAROUND: reason` and `WIP: what is unfinished`. A tagged comment covers only its one place and never extends anywhere else. A contributor may add one in a change and names it in the PR description; it stands only once the maintainer approves it in review. An LLM adds one only after the person it works with agrees. `third_party/` is not Reach code.

## Verification

- Build and check with `cmake -B build -G Ninja`, `cmake --build build` (it also runs `tools/check_architecture.py`), `ctest --test-dir build`, `python tools/check_inner_layers_compile.py --build build` and `clang-format --dry-run --Werror` (clang-format 23) on changed files.
- Run the relevant build, `ctest`, `tools/check_architecture.py` and `clang-format --dry-run --Werror`, in proportion to the change. Search for old APIs and stale paths afterwards.
- New tests only guard fatal crashes: worst-case render-budget overflow in `tests/host_layout_tests.cpp`. No new helper, framework, motion, rendering or UI tests. Edit an existing test only when a change breaks it. Use `REACH_ASSERT` at invariants.
- The maintainer validates visible behavior on a deployed build. Never add scripts or tests that check visible behavior automatically, such as screenshot or window-state checks.

## Commits

- One line in conventional style: `type (component): details`, for example `fix (dock): resize the dock by dragging its top rim`.
- No body, co-author or attribution lines: commit with `git commit -m "<line>"` only.

## Keeping these docs

- `boundaries.md`, `rendering.md`, `interaction.md`, `features.md` and `windows-workarounds.md` hold only rules and workarounds the maintainer confirmed. Existing code never adds a rule.
- A new rule needs the maintainer's approval and is one line that points to symbols or paths instead of copying code.
- Do not add migration or change-log docs. Record behavior to validate in `pending-work.md` and history in the commit message.
- `pending-work.md` holds open work only: one line per item, with `file:line` evidence when useful. Delete an item when it is done.
