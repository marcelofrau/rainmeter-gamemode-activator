<p align="center">
  <img src="assets/social-preview.png" alt="Game Mode Activator" width="100%" />
</p>

<h1 align="center">Game Mode Activator</h1>

<p align="center">
  An ultra-lightweight native Windows tray utility that detects running games and signals <strong>Rainmeter</strong> (or any process-aware tool) via a zero-CPU marker process.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPLv3-blue.svg" alt="License: GPLv3" /></a>
  <a href="https://github.com/marcelofrau/rainmeter-gamemode-activator/releases/latest"><img src="https://img.shields.io/github/v/release/marcelofrau/rainmeter-gamemode-activator" alt="Latest Release" /></a>
  <img src="https://img.shields.io/badge/platform-Windows-0078D6.svg" alt="Platform: Windows" />
  <img src="https://img.shields.io/badge/language-C11%20%2F%20Win32-00599C.svg" alt="Language: C11 / Win32" />
  <img src="https://img.shields.io/badge/footprint-~2%20MB%20RAM-00B894.svg" alt="Footprint: ~2 MB RAM" />
</p>

---

## Highlights

- **Tiny footprint & zero dependencies** — Written in pure C11 and the native Win32 API. Links only against built-in Windows system DLLs (`USER32`, `GDI32`, `KERNEL32`, `SHELL32`, `COMCTL32`, `msvcrt`) and idles at **~2 MB private RAM** with **0% CPU**.
- **Smart anti-false-positive detection** — Accurately distinguishes real games (including windowed games like **Hytale**, **Minecraft Bedrock & Java**, and indies/emulators) from browsers, skinnable media players (WACUP, Winamp, VLC, mpv), Electron/Qt apps, overlays, and launchers.
- **Native Process List Manager GUI** — Built-in Win32 dialog to browse currently running apps or background processes, filter in real time by process name or window title, and add/remove entries from your blacklist or whitelist with instant hot-reload.
- **Quick tray controls** — Manual Game Mode override, direct editor shortcuts for blacklist/whitelist files, live list reload, and a custom interactive water-ripple **About** window.
- **Zero-CPU Rainmeter integration** — Spawns a tiny dormant `gamemode_active.exe` marker process while a game is active so Rainmeter can react cleanly with `Plugin=Process`.

---

## How It Works

Every 2 seconds (configurable with `--interval`), the foreground window is evaluated in strict priority order:

1. **User Whitelist (`gamemode_whitelist.txt`)** — Always activates Game Mode (highest priority).
2. **User Blacklist (`gamemode_blacklist.txt`)** — Never activates Game Mode (overrides built-in lists and heuristics).
3. **Built-in Known Games** — Popular games that often run windowed (e.g. `hytale.exe`, `hytaleclient.exe`, `minecraft.exe`, `minecraft.windows.exe`, **Minecraft Java** via `javaw.exe`/`java.exe` title or `LWJGL`, emulators, indie/strategy titles).
4. **Built-in Ignore List** — Common non-game software (browsers, audio/video players such as WACUP/Winamp/VLC/mpv/PotPlayer, terminals, IDEs, chat/productivity apps, game launchers, overlays, and system tools).
5. **Heuristics** *(automatically skipping minimized windows, `WS_EX_TOOLWINDOW` overlays/mini-players, and tiny windows)*:
   - **Fullscreen / Borderless 3D** — Fullscreen (or ≥ 85% borderless) window with Direct3D (`ddraw`/`d3d9`–`d3d12`), OpenGL, or Vulkan loaded (or protected by kernel anti-cheat where module inspection is blocked).
   - **Windowed Games** — Window ≥ 480×360 with dedicated game-input DLLs (`XInput`, `DirectInput`) or game engine/runtime DLLs (`UnityPlayer`, `LWJGL`, `steam_api`, `EOSSDK`, `FMOD`, `Bink2`, `PhysX`, `SDL2/3`, `OpenAL`).

### Marker Process (`gamemode_active.exe`)

When Game Mode activates, `gamemode_active.exe` (~18 KB) is launched in the background. It blocks indefinitely on an unsignaled kernel event (`WaitForSingleObject(..., INFINITE)`), consuming **0% CPU**. As soon as you leave the game, the marker process is terminated.

---

## Tray Menu

Click (left or right) the system tray icon to access:

| Option | Description |
| --- | --- |
| **Enable / Disable Game Mode** | Manually force Game Mode on or off. |
| **Manage Process Lists...** | Opens the native Win32 dialog to browse running apps, all processes, or saved list entries, filter live, and add/remove rules with immediate reload. |
| **Edit Blacklist** | Opens `gamemode_blacklist.txt` in your default text editor (auto-created with examples if missing). |
| **Edit Whitelist** | Opens `gamemode_whitelist.txt` in your default text editor (auto-created with examples if missing). |
| **Reload Lists** | Reloads both list files from disk and re-evaluates Game Mode immediately. |
| **About** | Shows version, credits, interactive water-ripple banner, and repository link. |
| **Quit** | Cleanly stops the marker process and exits. |

---

## Customizing Process Lists

Place either file next to the executable (or create/manage them directly from the tray menu):

- **`gamemode_blacklist.txt`** — Process names that should **never** trigger Game Mode.
- **`gamemode_whitelist.txt`** — Process names that should **always** trigger Game Mode.

Format rules:
- One executable name per line (e.g. `wacup.exe`, `minecraft.exe`), case-insensitive.
- Lines starting with `#` and blank lines are ignored.
- Up to **256 entries** per list.
- Whitelist always takes priority over blacklist.

---

## Rainmeter Integration

Use `Plugin=Process` to detect whether `gamemode_active.exe` is running:

```ini
[MeasureGameMode]
Measure=Plugin
Plugin=Process
ProcessName=gamemode_active.exe
UpdateDivider=2

[GameModeActive]
Measure=Calc
Formula=(MeasureGameMode > 0 ? 1 : 0)
Substitute="1":"#GREEN#","0":"#GRAY#"
```

Alternatively, use `RunCommand` with `--once` for on-demand single checks.

---

## Command-Line Options

```bash
rainmeter-gamemode-activator-1.4.0-win64.exe                # Run in tray (polls every 2s)
rainmeter-gamemode-activator-1.4.0-win64.exe --interval 1   # Custom poll interval in seconds
rainmeter-gamemode-activator-1.4.0-win64.exe --logfile app.log
rainmeter-gamemode-activator-1.4.0-win64.exe --once         # Check once and show result
rainmeter-gamemode-activator-1.4.0-win64.exe -v             # Open verbose console log
rainmeter-gamemode-activator-1.4.0-win64.exe --version
rainmeter-gamemode-activator-1.4.0-win64.exe --help
```

### Example Log Output

```text
[2026-12-19 21:30:01] === Game Mode Activator started ===
[2026-12-19 21:30:01] Logging to: gamemode.log
[2026-12-19 21:30:01] Interval: 2000ms
[2026-12-19 21:30:01] Loaded lists (whitelist: 1, blacklist: 12)
[2026-12-19 21:30:14] >> Spawned marker process (PID: 12345)
[2026-12-19 21:30:14] >> GAME STARTED: eldenring.exe (PID: 12344, Title: "ELDEN RING", Flags: fullscreen borderless dx)
[2026-12-19 21:45:02] << GAME STOPPED: eldenring.exe (PID: 12344)
[2026-12-19 21:45:02] << Terminated marker process
```

---

## Building from Source

**Requirements:** MinGW-w64 (`gcc` + `windres`) on Windows. Version is read from `version.txt`.

### PowerShell (Recommended)

```powershell
.\build.ps1              # Compiles both executables and packages a ZIP in dist/
.\build.ps1 -NoStrip     # Build without -O2 / -s stripping
.\build.ps1 -SkipClean   # Keep existing files in dist/
```

### Make

```bash
make                     # Builds both executables in dist/
make clean               # Removes dist/ and intermediate files
```

### Manual Compilation

```bash
# Resources
windres --target=pe-x86-64 -i resources.rc -o resources.o

# Marker process
gcc -O2 -s -std=c11 -mwindows -o dist/gamemode_active.exe src/gamemode_active.c

# Main application
gcc -Wall -Wextra -O2 -s -std=c11 -I. -DVERSION=\"1.4.0\" \
    -o dist/gamemode.exe \
    src/main.c src/detector.c src/logger.c src/process_mgr.c src/about_dlg.c resources.o \
    -lgdi32 -lpsapi -lcomctl32 -lshell32 -lm -mwindows
```

---

## License

Licensed under the **GNU General Public License v3.0 (GPLv3)** — see [LICENSE](LICENSE) for full terms.

Copyright © 2026 **Marcelo Frau**.

Tray state icons (`gamemode.ico`, `sleep_mode.ico`) by [Icons8](https://icons8.com/).
