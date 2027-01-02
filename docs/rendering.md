# Rendering

## GPU and CPU

- Every surface defaults to retained GPU-composited presentation (`retained_presentation` in `include/reach/composition/surface_runtime.h`). One shared Windows.UI.Composition (WUC) `Compositor` (`reach_d2d_device`) is required for all non-thumbnail surfaces with no broken-compositor fallback; one shared `IDCompositionDesktopDevice` serves only `REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS` surfaces because live thumbnails need `dwmapi` ordinal 147 (`render_d2d_wuc.cpp`, `render_d2d_dcomp.cpp`).
- Prefer compositor-driven visual animation when appearance holds and total cost, latency, power and memory do not regress. Small gains count when the change is simple or helps several consumers.
- Resizable cards, fixed-height bars/pills, loader bars and notchless popups use `CompositionNineGridBrush` (`has_nine_grid` in `render_commands.h`, `reach_ui_motion_background_render` in `ui_controls.cpp`, `render_d2d_retained.cpp`), with neutral bevel-bordered glass surfaces sharing one full-bounds fill+bevel nine-grid layer (`rim_surface` composited via WUC `SOURCE_ATOP` with `IsCenterHollow(0)`) and non-neutral accent borders keeping `nine_grid_hollow` and `REACH_RENDER_FILL_BORDER_RING`; sliding-notch popups keep the narrow stretched path (`popup_render.cpp`).
- Layout decisions, input policy and native operations stay on the CPU. Each CPU-driven visual animation needs an explicit reason.
- A CPU path chosen for sync with CPU-placed content, exact pixels or rarity is design, not debt: single-epoch layout transitions run on the GPU while rare multi-epoch overlaps, live edge-drag resizes, overflow/scroll clamping and tight-monitor shedding fall back to CPU sampling (model case: `reach_dock_try_build_gpu_slots` in `dock_feature.cpp`). The Top Bar reveal slide stays one CPU path even when nothing is pushed so it stays locked to pushed app windows (`reach_top_bar_bar_position_frame`).
- Scale animations on raster icons rasterize at `max(start_size, end_size)` (downscale-only in motion) and re-rasterize once at native pixels on settle (`reach_dock_try_build_gpu_size_scale` in `dock_feature.cpp`).
- Live window thumbnails on every surface (Stage, Switcher, Dock window preview) move on the compositor via `REACH_RENDER_COMMAND_WINDOW_THUMBNAIL` inside retained render groups; when the renderer cannot host thumbnails (ordinal 147 missing), the command draws the app's icon centered on `surface.item`. Stage samples per frame only while one tile is driven by two moving tracks (`stage_motion.cpp`).
- Retained raster layers align their bitmap origin to integer physical pixels against their settled unit-scale world transform (`reach_d2d_sync_retained`); presentation frames, resting scroll offsets, and settled surface transitions keep integer origins (`reach_host_surface_presentation_frame_compute`, `reach_scroll_view_sync`, `reach_feature_transition_tick`) so features do not hand-align `group.bounds`.
- Reuse `reach_motion`, retained render groups and the presentation/native-overlay contracts. Never add a parallel animation mechanism.

## Motion

- On a composed or mapped motion (`reach_motion_affine` on a mapped motion, `reach_motion_combine`, `reach_motion_min`/`max`, `reach_motion_clamp`, layout-progress channels), `.from`/`.to` are the underlying progress, not the output. Read the settled value with `reach_motion_value_at(m, reach_motion_deadline(m))`. Use `.to` only on plain motions.
- Fixed positions come from metrics, DPI and page only. Positions that adapt to content or runtime size are allowed when they are computed from the current inputs in the same frame: never defaulted to 0 and corrected later, never clamped to hide a wrong value, never fed back from their own measured result.
- Bounce only on small physical elements; no bounce on popups, panels, Stage, the Top Bar or any opacity unless approved in review. Exceptions: Launcher open and height changes, and the Stage page slide at the first and last workspace.

## Scrolling

- Every scrollable view uses `features/common/scroll_view`. `reach_scroll_view` owns the offset motion, wheel/drag/glide policy, scrollbar and retained-or-CPU presentation. Features never keep their own scroll motion or redraw per frame to scroll.
- Windowed lists rebuild rows on scroll events over the motion's full `reach_motion_range` and re-evaluate hover when scrolling settles. `reach_scroll_view_value_at` is for event-time hit testing and row windows, not per-frame drawing.
- The only exception is the Settings app, which keeps CPU-sampled scrolling. Never copy that pattern into a shell surface.
- Keep scroll fixes scoped to the feature the task names. Do not start the renderer-backed scroll container; it is planned in `pending-work.md`.

## Theme

- Features draw with semantic roles in `reach_theme` (`include/reach/core/theme.h`): `surface` (base, raised, card, item, well), `text` (primary, secondary, tertiary, quaternary, inverse), `fill` (primary for tracks, secondary for controls, tertiary for disabled controls), `border`, `divider`, `on_color`, `danger`, `pressed_overlay`, `artwork_scrim`, `status`, `accent` and `shadow`. A feature gets its own consumer-named token (`<consumer>_<element>[_<state>]_<role>`) only when no role fits; never add one that equals a role.
- Border-bearing backgrounds are opaque; Now Playing keeps its own translucency. Surfaces that cannot use WUC glass because they host live window thumbnails (`REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS`, such as Dock hover popups and Switcher) may use `theme->surface.base_translucent` (`REACH_SURFACE_TRANSLUCENT_OPACITY`, 90%).
- The color scheme adapts to fixed text, never the reverse. Text, glyph and knob colors keep their tokens on every background. Contrast is fixed by `reach_theme_resolve`: `accent.fill` at ≥4.5:1 with `text.primary`, `accent.text` at ≥4.5:1 on the elevated surface. New color sources feed the same resolver.
- Every color is authored in OKLCH in `tools/theme_palette.py`, which generates `src/core/theme_palette.h`; the architecture check fails when the header is stale. Features, apps and adapters take colors only from `reach_theme` tokens and never write literal colors, alphas or mix amounts. White tint bases for retained color feedback and image modulation are not colors.
- Grays share one tint (`NEUTRAL_TINT`) and come only from the per-mode steps in `NEUTRALS` (`tools/theme_palette.py`): surface base, raised and elevated, plus divider and an opaque border. Accents never tint grays.
- Text and glyph-like shapes are solid colors at full opacity at rest: one OKLCH lightness per level per mode in `TEXT_LEVELS`, never an alpha. Opacity changes only as a transition (fades, reveals), never as a resting color.
- Adding a new theme color requires review approval; the theme stays small.
- Areas behind content use `FILL` at a per-mode strength from `FILL_STRENGTHS` (`fill` roles). Knobs are pure white.
- Separators are the opaque `border` role at 1 display pixel (`reach_ui_separator_color`, `reach_ui_horizontal_separator_bounds`, `reach_ui_vertical_separator_bounds`); `reach_ui_separator_render` pixel-aligns separators itself.
- Exception: Analog time's and Square time's minute ticks use the opaque `border` role instead of a text strength; their hour ticks stay `text.primary` (`reach_widgets_analog_face`).
- Colors come from the nine families in `HUE_FAMILIES`, each with one hue and deep, bright and ink levels. Fills use deep in dark mode and bright in light mode; colored marks the reverse; small colored text in light mode uses ink. Red buttons with white glyphs stay deep in both modes.
- Keep ordinary [button feedback](interaction.md#button-feedback) neutral so the user's accent remains distinctive. Use `reach_theme.accent` for meaningful states such as an active toggle or the targeted menu row.
- For a transparent action button that gains a background on press, use an opaque neutral `reach_theme.surface` role distinct from its surroundings; on glass surfaces, use `fill.primary` (`reach_top_bar_push_button_background`).
- On Liquid Glass, a press may switch the glyph to another legible, full-opacity `reach_theme.text` role while leaving the glass exposed.
- Accent washes use one of `ACCENT_STRENGTHS` (faint, tint, selection, muted) on the resolved accent fill or text; `reach_theme_resolve` derives the `accent` roles, and controls take any blend amount from the theme (`accent.tint_amount`, passed as `reach_ui_selection_item_style.selected_tint`).
- Palette values are hand-tuned and stored in OKLCH; tint and hue stay shared, and lightness steps are chosen by eye, never generated by formula. Output stays 8-bit sRGB.
- Glass supports `Default` (`theme.glass`) and `Liquid Glass` (`theme.liquid_glass`, used by the Dock), with matrix coefficients and backdrop weights resolved for each preset and theme mode by `reach_glass_resolve_properties` (`theme.c`). Both apply a single `CLSID_D2D1ColorMatrix` composited `SOURCE_ATOP` over paint, followed by an optional `Rim` layer composited `SOURCE_ATOP` for analytical-SDF bevel borders (`render_d2d_wuc.cpp`).

## Shapes and text

- A rounded rectangle inside another uses the outer radius minus the gap between their edges (including borders), never below `REACH_RADIUS_MIN` (6 dp), so a deep inset never makes a square corner: `reach_nested_radius` in `include/reach/core/geometry.h`, from the actual inset. Never pick an independent radius token for nested shapes. Half-height capsules are not nested corners. The Launcher's autocomplete pill uses `REACH_RADIUS_SMALL`.
- Neutral rounded borders (`theme->border`, matched by `reach_theme_is_neutral_border`) emit a single shape with `border_bevel = 1` rendered via an analytical-SDF 3D specular bevel (`render_d2d_shapes.cpp`). Non-neutral accent, selection and knob borders keep the pixel-aligned opaque outer fill plus inset inner fill (`reach_render_push_bordered_background`). There is no rounded-rectangle stroke command.
- `REACH_BORDER_THICKNESS` (`include/reach/core/metrics.h`) is a DP metric. Padding and content metrics describe the inner box; outer size and placement account for both border sides (`reach_border_content_rect`).
- All UI text uses the tokens in `include/reach/core/typography.h`: xsmall 10, small 11, medium 13, large 15, xlarge 20, heading 22 (dp). Weight and color express hierarchy; features never use numeric text sizes.
