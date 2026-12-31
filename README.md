# Reach

A native Windows 11 desktop shell replacement built from scratch in C++, Direct2D, and `Windows.UI.Composition` — the entire desktop environment is a **~7 MB** binary designed to be calmer, faster, lighter, and more cohesive than `explorer.exe`.

![Reach desktop with transparent widgets, desktop icon, Top Bar, and Liquid Glass Dock](./resources/readme/reach-desktop.png)

Windows 11's default shell spans decades of mismatched toolkits, background WebView2 hosts, ads, and inconsistent motion. Reach does not skin, hook, or patch Explorer — it replaces the Windows shell cleanly through the `Winlogon\Shell` registry value without touching or deleting system files. **File Explorer windows still open normally** for browsing folders, Microsoft Store / UWP apps (including **Windows Settings** and **Windows Security**) work out of the box, and you can switch back to Explorer in one click at any time.

---

## Screenshots

![Stage & 8 Workspaces, 10-Preset Snap Layouts, and 10-Page Native Settings](./resources/readme/reach-showcase-workspace.png)

![Quick Settings, Image-Rich Clipboard, and Native Windows Notifications](./resources/readme/reach-showcase-surfaces.png)

---

## Reach vs. Windows 11 Explorer

And there is more...

| Area | Windows 11 Explorer | Reach |
|---|---|---|
| **Shell architecture** | `explorer.exe` + `StartMenuExperienceHost` + `SearchHost` (WebView2) + `ShellExperienceHost` + `Widgets` (WebView2) | 3 small native C++ processes (`reach.exe`, `reachService.exe`, `reachUwp.exe`) — **zero WebView2 / Electron** |
| **Desktop & Taskbar** | Taskbar, System Tray, Desktop Icons, Recycle Bin | Adaptive Top Bar (Split / Unified / Transparent), resizable Liquid Glass Dock (auto-imports your Explorer taskbar pins on install), Tray, Desktop Icons, Recycle Bin |
| **File browsing** | File Explorer windows | **Still uses File Explorer windows** (replacing the shell only replaces the desktop/taskbar host, not folder windows) |
| **Start & Search** | Start menu + Windows Search (`SearchIndexer` + Bing web results) | Instant keyboard Launcher (`Win`) + optional [retriever](https://github.com/aymanervn/retriever) NTFS MFT/USN engine (**< 1 ms** across 840k+ files, zero web ads) |
| **Workspaces & Overview** | Task View + Virtual Desktops | **8 workspaces** with animated slide, **Stage** live-thumbnail overview, drag windows between workspaces, 3/4-finger gestures (even over admin windows) |
| **Window Tiling** | 6 Snap Layout presets | **10 Snap Layout presets** (auto-flipped in portrait), open-window fill picker, shared draggable dividers, and **saved multi-app layouts** |
| **Widgets** | WebView2 Widgets feed with news/ads | **8 native transparent widgets** (System Monitor, Clock & Date, Analog/Square Time, Calendar, Now Playing, Stopwatch, Pomodoro) with automatic desktop-icon avoidance |
| **Screenshots** | Snipping Tool (separate app) | **Built in** (`Win+Shift+S`) — instant multi-monitor region capture straight to the clipboard with zero separate app launch |
| **Clipboard** | Windows Clipboard (`Win+V`) | **Built-in image-rich clipboard history** (`Win+V`) with inline image & text previews, pinning, spring-animated reordering, and one-click clear |
| **Themes & Appearance** | Light / Dark mode (inconsistent across legacy Win32 & WinUI surfaces) | **Full Dark & Light mode** across every surface, 8 OKLCH accent presets (≥ 4.5:1 contrast), adjustable glass blur, and optional Windows system/app theme sync |
| **UWP & Store Apps** | Native | **Supported out of the box** without any workarounds via `reachUwp.exe` (Windows Settings, Windows Security / Defender, Photos, Calculator all work) |
| **Game Mode** | Standard behavior | Automatic fullscreen game detection: suppresses stray `Win` presses so you don't accidentally drop out of a game, pauses system stats reading, keeps `Alt+Tab` & media keys working |
| **Updates & Recovery** | Windows Update | Built-in **Windows & Defender updater** + **Reach self-updater** with SHA-256 checks, hang auto-restart (~10 s), automatic rollback to the previous version, and Explorer fallback in case of any unexpected issues so you are never left without a desktop interface |

### What you get on top of Explorer
- **One coherent visual language (Dark & Light mode)**: Every bar, popup, menu, dialog, and settings page is rendered by the same native C++/Direct2D engine in both **Dark and Light themes** (with optional Windows system & app theme sync), hand-tuned OKLCH colors, analytical-SDF 3D-lit glass borders, and interruptible spring physics locked to your display's refresh rate.
- **Instant local search without bloat**: Sub-millisecond full-disk NTFS search across all drives, category filtering, admin launch, terminal `!commands`, and saved Snap Layouts — with zero Bing ads, Copilot prompts, or `SearchIndexer` disk churn.
- **Quiet, distraction-free desktop**: No news feed, no Microsoft account nudges, no web runtimes running in the background.
- **Power-user ergonomics built in**: Built-in hardware telemetry (CPU/RAM/GPU/VRAM/network in the Top Bar or widget), Wallpaper Engine compatibility out of the box, trackpad navigation gestures, and a built-in Settings app with customization support for changing Top Bar styles, Dock size, accent colors, and more.

### Honest trade-offs (what you should know first)
- **Primary-monitor Top Bar & Dock (for now)**: Multi-monitor desktops, wallpapers, window snapping, and dragging work across all monitors, while the Top Bar and Dock currently live on the primary monitor (per-monitor Top Bar is planned).
- **Explorer taskbar plugins don't load**: Tools that inject into `explorer.exe`'s taskbar (e.g., TranslucentTB, Windhawk Explorer mods, taskbar desk-bands) won't run because `explorer.exe` is not running as the shell, as expected by using reach, no Windows Explorer bloat running in the background.
- **Third-party file context menus**: Reach draws its own clean Direct2D right-click menus; when you need third-party Win32 shell extensions (7-Zip, Git, etc.), `Shift+Right-Click` opens the classic menu isolated in `reachMenu.exe` (direct integration into Reach's own right-click menu is planned).
- **Silent toast notifications**: Windows' `UserNotificationListener` API does not expose `<audio silent="true"/>` or `SuppressPopup`, so silent toasts still pop up unless Do Not Disturb is on or notification sound is set to None.
- **Screenshots (`Win+Shift+S`)**: Fast multi-monitor region capture to clipboard (`CF_DIB`), not HDR tone-mapped.
- **Windows 11 x64 only** (requires Visual C++ Redistributable).

---

## Footprint, Performance & Rendering

Measured live on a Release x64 dual-monitor desktop with 5 active widgets (including live System Monitor), Dock pins, tray icons, and live media playing (single-monitor setups use less):

| Metric | Reach | Typical Windows 11 Explorer Stack |
|---|---|---|
| **Shell RAM (Private)** | **~100–105 MB** total (`reach.exe`: 95 MB, `reachService.exe`: 2.6 MB, `reachUwp.exe`: 3.1 MB) | **350–700+ MB** combined (`explorer.exe` + `StartMenuExperienceHost` + `SearchHost` WebView2 + `ShellExperienceHost` + `Widgets` WebView2 + `SearchIndexer`) |
| **Optional File Search RAM** | **~105 MB** (`retriever.exe`, holding **844,235** NTFS file & folder records in memory across 3 drives; optional) | `SearchIndexer.exe` + `SearchHost.exe` + disk-backed ESE/SQLite database |
| **Idle CPU** | **0.02%** when static; **~0.06–0.2% total on an 8-core CPU** (<1% of 1 core) with 1 Hz System Monitor widgets active (**0% in Game Mode**) | Periodic telemetry, Search indexing, and WebView2 background wakeups |
| **Retriever Idle CPU** | **0.00%** (sleeps on the NTFS USN change journal until files change) | Periodic background disk crawling |
| **Rendering Pipeline** | **Retained GPU composition** (Direct2D + DirectComposition + `Windows.UI.Composition`) | Mixed Win32 GDI, XAML Islands, WinUI 3, and Chromium WebView2 |
| **Download / Install Size** | **3.96 MiB** download (`installer.exe`: 4.12 MiB) · **~7.4 MiB** total installed across all binaries | Built into Windows (+ hundreds of MB for Edge WebView2 runtime) |

### Why ~100 MB for a native C++ shell?
A bare Win32 window takes 5 MB, so ~100 MB can look surprising at first glance. Reach spends that memory intentionally so nothing ever stutters:
- **Retained GPU surfaces**: Direct2D, DirectComposition, and `Windows.UI.Composition` swap chains and backdrop-blur visual trees stay resident on the GPU/compositor rather than re-allocating on every open/close.
- **High-DPI multi-monitor wallpapers, icon caches, live DWM thumbnails, and clipboard images**: Pre-decoded and cached so opening Stage, Switcher, Dock previews, or Clipboard is instantaneous.
- **Zero hidden runtime bloat**: There is no Chromium, Electron, WebView2, .NET, or JavaScript VM behind Reach — ~100–105 MB is the entire desktop environment from Top Bar to notifications to widgets.

### GPU vs. CPU rendering
Reach is **GPU-composited**, not software-rendered:
- Every surface uses **retained GPU-composited presentation** backed by one shared `Windows.UI.Composition` compositor (`Direct2D` + `DirectComposition` for live DWM window thumbnails in Stage, `Alt+Tab` Switcher, and Dock hover previews).
- **Analytical-SDF 3D bevels, backdrop glass blur, Liquid Glass, nine-grid resizing, opacity fades, and spring transforms** run on the Windows compositor thread.
- The **CPU** handles layout, hit-testing, input state machines, and only rare per-frame paths that must stay pixel-locked to external app windows (such as live edge-drag resizing or pushing fullscreen windows beneath an auto-hidden Top Bar).
- **Event-driven loop**: When nothing is animating, Reach sleeps on OS events with zero idle render polling. When animations run, they match your display's maximum refresh rate and automatically step down to 60 Hz on Battery Saver.

---

## Instant Search: Launcher + Retriever

![Reach Launcher searching apps and NTFS files simultaneously](./resources/readme/reach-launcher.png)

Windows Search is notoriously slow, inconsistent, and cluttered with Bing web results. Reach pairs its native **Launcher** (`Win`) with [retriever](https://github.com/aymanervn/retriever) — an optional, bundled C++ Windows service that reads the **NTFS Master File Table (MFT)** directly and stays in sync via the **USN Change Journal**.

### Real measured search performance
Measured live against **3 NTFS volumes containing 689,569 files and 153,586 directories (844,235 total records)**:
- **Engine search time**: **0.35 ms** (`347 µs`)
- **End-to-end query over named pipe**: **1.17 ms**
- **Warm snapshot reload on boot**: **44 ms** (`15.7 ms` read + `28.4 ms` rebuild)
- **Idle CPU**: **0.00%**

| Capability | Windows 11 Search | Reach Launcher + Retriever |
|---|---|---|
| **Full-disk file search latency** | Seconds (or misses unindexed folders entirely) | **< 1 ms** across all NTFS drives |
| **Indexing overhead** | `SearchIndexer` crawls disk & reads file contents | Direct MFT scan + passive USN journal listener (**0% idle CPU**) |
| **Scope** | User libraries by default; misses system/dev folders | Every Win32 & Store app, Control Panel, saved Snap Layouts, and every file on your NTFS volumes |
| **Web ads / Bing / Copilot** | Injected into local queries by default | **None** — 100% local |
| **Category filtering** | Slow tab clicks | Instant keyboard tabs (`Ctrl+Tab`): `All`, `Apps`, `Executables`, `Docs`, `Images`, `Video`, `Music`, `Files`, `Layouts` |
| **Query power** | Basic substring | Substring, prefix, suffix, exact, full path, and shape patterns (`\d` digits, `\a` letters, `\p` punctuation) |
| **Power actions** | Right-click menu | `Tab` inline autocomplete · `Shift+Enter` Run as admin · `Ctrl+Enter` Open folder · `Alt` Show full paths · `!command` Run in Windows Terminal |

> [!NOTE]
> Retriever is selected by default in the installer, or you can uncheck it in one click if you already use another file search tool.

---

## Desktop Features

### Window Management & Navigation
- **8 Workspaces & Stage**: Switch workspaces with `Win+Tab` / `Win+Shift+Tab`, a 4-finger horizontal swipe, or the Top Bar's animated workspace slide. Open **Stage** for a live-thumbnail overview and drag windows straight onto another workspace.
- **10 Snap Layout Presets**: Halves, `2/3 + 1/3`, `1/3 + 2/3`, Thirds, Wide Middle, Stacked, `1+2`, `2+1`, `1/2`, and Quarters (auto-flipped in portrait). Drag to the top layout bar or screen edge, fill empty slots from open windows, resize tiled groups via shared dividers, or right-click a shared edge to **save the layout** and relaunch its apps in place from the Launcher.
- **Touchpad Gestures Everywhere**: 3-finger swipes (left/right switches apps, up opens Stage, down jumps to the pointed window or shows desktop) and 4-finger workspace swipes — working reliably even when an elevated admin window is focused.
- **Live `Alt+Tab` Switcher**: Smooth live DWM window thumbnails with spring motion; stays usable over fullscreen games without minimizing them.

### Desktop, Bars & Widgets
- **Adaptive Top Bar**: Choose Split, Unified, or Transparent styles with automatic wallpaper contrast adaptation (including animated Wallpaper Engine scenes), auto-hide with smooth window push over fullscreen apps, Now Playing controls, live System Monitor readouts, keyboard language switcher, notification bell, and full System Tray support.
- **Liquid Glass Dock**: Auto-imports your pinned Windows taskbar apps on first install, supports dragging the top rim to resize, auto-hide, live hover window previews, and attention bounce across workspaces.
- **8 Native Desktop Widgets**: Clock & Date, System Monitor (CPU load/clock, RAM usage/MT/s, GPU load/temp/clock, VRAM, network up/down), Now Playing, Calendar, Stopwatch, Pomodoro, Analog Time, and Square Time — freely resizable, optionally transparent, and automatically avoided by desktop icons.
- **Desktop Icons & Wallpaper Engine**: Full drag-and-drop, keyboard navigation, inline rename, `Ctrl+Z` undo, Recycle Bin, and animated Wallpaper Engine scenes out of the box alongside per-monitor static wallpapers.

### System Integration & Built-in Utilities
- **Quick Settings, Notifications & HUD**: Wi-Fi, Bluetooth, per-app volume sliders & output switching, Night Light (`3400K`–`6500K` + daily schedule), Display Projection, Do Not Disturb, Battery Saver, hardware volume/brightness HUD, and live Windows toast notifications with scrollable history.
- **Built-in Screenshots (`Win+Shift+S`) & Image-Rich Clipboard (`Win+V`)**: Instant multi-monitor region capture straight to the clipboard with no external snipping app, paired with a native clipboard history featuring live image thumbnails, text previews, pinning, spring-animated reordering, and one-click clear.
- **10-Page Native Settings App (`reachSettings.exe`)**: Wi-Fi, Bluetooth, Account, Startup Apps, Installed Applications, Energy & power timers, Theme (Dark/Light, 8 accents, glass intensity, JetBrains Mono or Windows system font), Display/DPI, Widgets, and Updates (Windows & Defender updates, File Search/Retriever management, Diagnostics cleanup, Reach updates, rollback, and uninstall).
- **Self-Healing Supervision**: Automatically dumps diagnostics and restarts on a ~10 s UI hang; if startup fails 3 times within 60 s, Reach first tries rolling back to `app.old` and, if that also fails, automatically restores Windows Explorer so you are never locked out.

### Keyboard & Gesture Cheatsheet

| Input | Action |
|---|---|
| `Win` | Open / close Launcher |
| `Win+Tab` / `Win+Shift+Tab` | Next / previous workspace |
| `Alt+Tab` | Live-thumbnail window Switcher |
| `Win+Arrow` | Snap left / right / top / bottom (press again to maximize) |
| `Win+V` | Clipboard history |
| `Win+Shift+S` | Region screenshot to clipboard |
| `Win+D` | Show desktop / minimize all |
| `Win+T` | Open Windows Terminal |
| 3-finger swipe (up / down / left / right) | Stage / jump to window or desktop / switch apps |
| 4-finger swipe (left / right) | Switch workspace |
| `Shift+Right-Click` (desktop / files) | Full Win32 shell extension context menu |

---

## Design Craft & Architecture

Reach is engineered as a long-term desktop shell, not a quick skin or prototype:
- **OKLCH Color System & Guaranteed Contrast**: Every color is authored in OKLCH ([tools/theme_palette.py](./tools/theme_palette.py)) across Dark and Light modes and 8 accent presets (Green default, Blue, Cyan, Teal, Purple, Lavender, Orange, Red). `reach_theme_resolve` mathematically enforces **≥ 4.5:1 WCAG contrast** for accent fills and text on every background.
- **Consistent Geometry & Input Physics**: Nested rounded corners always compute `outer_radius - inset` (never awkward square inner corners); every discrete button uses a full pressable disarm/rearm state machine; every animation runs on an interruptible spring engine that preserves velocity when redirected mid-motion.
- **Strict Layered Architecture**: Organized into 8 enforced layers (`support ← core ← protocol ← ports ← services ← features ← composition ← apps/tools`) where OS-neutral inner layers compile and link without Windows headers — verified automatically on every build by [tools/check_architecture.py](./tools/check_architecture.py), [tools/check_inner_layers_compile.py](./tools/check_inner_layers_compile.py), and 48 automated test suites.

---

## Requirements

- **Windows 11 (x64)**
- [Microsoft Visual C++ Redistributable for Visual Studio 2015–2022 (x64)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)

---

## Installation, Updating & Uninstalling

### Install
1. Download `reach-v<version>-windows-x64.zip` from [Releases](https://github.com/aymanervn/reach/releases) (~4 MiB).
2. Extract and run **`installer.exe`**.
3. Choose whether to include **Retriever** (highly recommended for seamless launcher experience, it is nabled by default), review the Windows privacy permission notes (Wi-Fi, notifications, and live-wallpaper contrast), and click **Install** (prompts for admin UAC).
4. Sign out and back in to start Reach. Your existing Windows taskbar pins, and wallpapers are imported into the Dock automatically on first install.

> [!NOTE]
> Reach installs cleanly to `C:\Program Files\ReachDesktop\` and stores your configuration in `%LOCALAPPDATA%\Reach\reach.ini`. For Windows notification access, the installer registers a local self-signed identity package, the key is deleted instantly.

### Update
Open **Reach Settings → Updates** and click **Update**. Reach downloads the release archive, verifies its SHA-256 checksum, swaps the installation cleanly (`app\` → `app.old\` for instant rollback), and restarts itself with an update notification.

### Uninstall
Open **Reach Settings → Updates → Uninstall Reach**, or run `C:\Program Files\ReachDesktop\uninstallReach.exe`. Reach restores Windows Explorer as your shell, removes its scheduled task, Retriever service (if installed by Reach), identity registration, settings folder, and program files cleanly, and launches Explorer immediately.

*(Power users & developers can also manage sessions via `reachctl.exe`.)*

---

## Build from Source

Requires CMake 3.20+, Ninja, MSVC (C++17), Windows 10/11 SDK (`makeappx.exe`), and Python 3:

```powershell
git clone --recursive https://github.com/aymanervn/reach.git
cd reach
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target all reach_release_zip
ctest --test-dir build --output-on-failure
```

This builds all binaries, runs the architecture checker, and outputs the self-contained installer ZIP at `build/dist/reach-v<version>-windows-x64.zip`.

---

## Contributing

Read [CONTRIBUTING.md](./CONTRIBUTING.md) before making changes. It documents the layer rules, verification commands, and which files under `docs/` cover each subsystem.

## License

MIT. See [LICENSE](./LICENSE).
