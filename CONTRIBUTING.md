# Contributing to Reach

Reach is a Windows 11 shell replacement with OS-neutral inner layers and self-contained feature capsules. Preserve existing behavior and keep changes within the layer boundaries below.

## Read before working

| Work touches | Read |
|---|---|
| layers, capsules, composition, ports, services, config, polling | `docs/architecture.md` |
| rendering, motion, GPU/CPU, scrolling, theme, typography, borders | `docs/rendering.md` |
| pointer input, button feedback, hover, popups, edge reveals, bar visibility | `docs/interaction.md` |
| app identity, activation, Stage close, game mode, shell lifecycle | `docs/shell.md` |
| Windows adapters, UWP, `reachService`, `reachctl`, OS workarounds | `docs/windows-workarounds.md` |
| planning, or "what is left" | `docs/pending-work.md` |

## Changes and review

- Ordinary scoped bug fixes and feature work inside the existing boundaries can be submitted directly.
- Changes that alter layer boundaries, shared contracts, checker rules, polling or comment exceptions, visual design rules, or core shell behavior require review approval: explain the trade-offs in an issue or PR description before merging.

## Working rules

- Trace behavior end to end. Before adding a helper or mechanism, search the repo for one with the same responsibility; reuse it or extract a shared one at the innermost valid layer.
- Existing code is evidence, not proof of intent. Do not treat an existing precedent as a rule.
- Investigate suspicious platform code before changing it; it may be a measured workaround (`docs/windows-workarounds.md`). Do not preserve structural debt only because it works.
- Finish migrations through the whole call and data path and delete superseded paths, APIs and dead code in scope. No compatibility or legacy path survives a migration commit.
- A refactor changes structure only: preserve lifecycle order, event routing, pointer priority, focus restore, z-order and game-mode filtering. If a behavior change is unavoidable, justify it explicitly for review.
- Keep each change scoped to one bug or feature. Record unrelated findings or architectural debt in `docs/pending-work.md` instead of mixing repo-wide cleanup into a change.
- Never make a check pass by exempting a file or path in `tools/check_architecture.py`; fix the code or get review approval. Delete checker entries whose files or symbols no longer exist.
- For visual bugs, confirm an exact repro before fixing and validate the fix on a live build.
- Comments are banned in all Reach code (including tests, tools and build files; `third_party/` is excluded). The only exceptions are generated-file banners and two review-approved tags scoped to a single site: `WORKAROUND: reason` and `WIP: what is unfinished`.

## Verification

- Build and check with `cmake -B build -G Ninja`, `cmake --build build` (runs `tools/check_architecture.py`), `ctest --test-dir build`, `python tools/check_inner_layers_compile.py --build build` and `clang-format --dry-run --Werror` (clang-format 23) on changed files.
- Run the checks proportional to the change and search for stale paths or old APIs afterwards.
- New tests only guard fatal crashes (such as worst-case render-budget overflow in `tests/host_layout_tests.cpp`). Do not add helper, framework, motion, rendering or UI tests, and never add automated screenshot or window-state checks. Edit an existing test only when a change breaks it. Use `REACH_ASSERT` for invariants.

## Commits

- One line in conventional style: `type (component): details`, for example `fix (dock): resize the dock by dragging its top rim`.
- No body, co-author or attribution lines: commit with `git commit -m "<line>"` only.

## Keeping the docs

- `docs/architecture.md`, `docs/rendering.md`, `docs/interaction.md` and `docs/shell.md` stay minimal and stable: one falsifiable rule per line pointing to symbols or paths, no copied code, no per-feature inventories. Adding or changing a rule requires review approval.
- `docs/windows-workarounds.md` is the only doc expected to grow, recording measured OS workarounds.
- `docs/pending-work.md` holds open work only (one line per item, with `file:line` when useful); delete items when done. Do not add migration or changelog docs.
