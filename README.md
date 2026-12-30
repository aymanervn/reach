# Reach

> A Direct2d based lightweight Windows 11 desktop replacement.

## Screenshots

<table>
<tr>
<td width="50%" align="center"><img src="./resources/readme/reach-desktop.png" alt="Desktop with widgets, dark theme"><br><sub>Desktop with widgets, dark theme</sub></td>
<td width="50%" align="center"><img src="./resources/readme/reach-theme.png" alt="Theme settings, light theme"><br><sub>Theme settings, light theme</sub></td>
</tr>
<tr>
<td width="50%" align="center"><img src="./resources/readme/reach-stage.png" alt="Stage, all your open windows at a glance"><br><sub>Stage, all your open windows at a glance</sub></td>
<td width="50%" align="center"><img src="./resources/readme/reach-launcher.png" alt="Launcher"><br><sub>Launcher</sub></td>
</tr>
<tr>
<td width="50%" align="center"><img src="./resources/readme/reach-clipboard.png" alt="Clipboard history"><br><sub>Clipboard history</sub></td>
<td width="50%" align="center"><img src="./resources/readme/reach-updates.png" alt="Reach and Windows updates"><br><sub>Reach and Windows updates</sub></td>
</tr>
</table>

## Important notice

Reach replaces Windows Explorer, nothing gets deleted, only an entry in the registry gets changed. With reach running a few apps that rely on windows explorer break, most importantly Windows settings. I haven't tested other Windows Store apps as I don't use them.

## Features

- Animated wallpapers through Wallpaper Engine are supported
- Split screen: WIN + arrow keys snaps the focused window, pressing again maximizes it. Works both horizontally and vertically
- Window layouts: drag a window to a screen edge or onto the layout picker, then fill the other spots from your open windows. Snapped windows come forward together, share a draggable edge and return to their places after display changes
- Saved layouts: right-click a shared edge to save it, then open the apps back in place from the Launcher's Layouts tab
- Screenshots: WIN + Shift + S lets you select a region of the screen and copies it straight to the clipboard
- Clipboard history supporting text and image previews, items slide into place when the list changes
- Windows security updates can be searched and installed from Reach's settings app
- No distractions
- Clean design with beautiful spring based animations
- Multiple theme, style, font and accent color selection options with an optional glass effect, and supports both dark and light themes
- Enhanced features, a lot of quality of life improvements over Windows explorer
- Stage manager with live window thumbnails and smooth animations
- ALT + Tab shows a preview of every open window in the current workspace, including minimized ones
- Three-finger touchpad swipes, also over admin windows: left and right switch apps, up opens Stage, down closes it or shows the desktop
- Up to 8 workspaces: switch with WIN + Tab and WIN + Shift + Tab, a four-finger swipe left or right, or the top bar. Add and close them in Stage, and drag windows between them
- Configurable screen off, sleep, shutdown and restart timer
- System HUD for hardware keys such as brightness, audio controls and media
- Launcher finds apps, files, Windows tools and control panel pages, autocompletes as you type and remembers your last search. Hold Shift to launch an app as admin
- You can run commands directly from the launcher, start by typing ! followed by a command to run it in the windows terminal if its installed
- Auto hide top bar and dock, or keep either of them fixed on screen
- Resize the dock by dragging its top edge, it can also hold the recycle bin
- Optional desktop widgets: clock and date, system monitor, now playing, calendar, stopwatch and pomodoro
- Quick settings with Wi-Fi, Bluetooth and sound pages, including the volume of individual apps
- Topbar displays live system statistics such as network speed, CPU and RAM usage
- Animations run at the screen's max refresh rate and automatically drop to 60fps when battery saver is on
- Keyboard language switch button
- Hovering the top of the screen pulls down the topbar and moves full screen window further below in a smooth animation, or simply shows over it, configurable in settings
- Built to never visibly break: Reach recovers instantly. If Reach itself crashes, Windows restarts it right away, if it freezes it restarts itself after about 10 seconds, and it falls back to Explorer only if a version keeps crashing on start
- Crash reports and logs are autosaved
- Reach can be updated from its settings app
- Almost no idle CPU usage, and very low usage overrall <0.02% (measured on an 8 core Ryzen 7 7800X3D with system information read every 1s). base memory usage depends on the number of monitors, clipboard content and the number of apps on dock and in the tray, as well as the now playing metadata, it starts at around 120MB

## Future plans

- Desktop icons are not supported

## Requirements

- Microsoft Visual C++ Redistributable for Visual Studio 2015–2022 (x64)
- The retriever search service will have to be installed and running. You can get it from https://github.com/aymanervn/retriever

## Build

To build Reach, run:

```powershell
cmake -B build
cmake --build build --config Release --target reach_release_zip
```

This produces a zip file with the distributables.

## Installation

Extract Reach to the folder where you want to keep it. Open PowerShell as administrator in that folder and run

```powershell
./reachctl --install
```

Windows starts `reach.exe` directly from this folder instead of Explorer. Sign out and back in to start Reach, or, if Explorer is already closed, just run in a *NON* elevated powershell

```powershell
./reachctl --start
```

**Before moving or renaming the folder**, run `./reachctl --reset` from a terminal without admin rights and approve the administrator prompt. Then move the folder and run `./reachctl --install` from the new location. Otherwise Windows may have no shell to start at your next sign-in.

For notifications, Reach signs its identity package locally, deletes the private key and trusts the public certificate on this PC. The package is registered for the current user. An update may request administrator approval to set this up. If you decline, Reach still starts. You can retry by running `./reachctl --install` as administrator. Reset removes this installation's registration and certificate.

You also need the retriever service installed and running to use the launcher feature.

To go back to Windows Explorer, open Reach Settings > Updates and click "Reset…" next to Windows Explorer, then "Click again". Windows then asks for administrator approval to remove Reach's service task and turn the touch keyboard back on; if you decline, the reset still works but the task and the notification certificate stay and the touch keyboard stays off. If Reach does not respond, run this from a terminal without admin rights:

```powershell
./reachctl --reset
```

Your open apps stay open. If you declined the approval, the `reachService` scheduled task and the notification certificate stay behind unused and the touch keyboard stays off; to undo all of it, run this as admin:

```powershell
./reachctl --remove-service
```

## Contributing

If you would like to contribute, read [CONTRIBUTING.md](./CONTRIBUTING.md) before changing Reach. It describes the working rules, verification and which docs under `docs/` to read for each area.

## License

MIT — see [LICENSE](./LICENSE) for details.
