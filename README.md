# OpenRGB Mouse Sync — AJAZZ AJ139 PRO / Redragon M914 NIX

OpenRGB plugin that synchronizes your **AJAZZ AJ139 PRO** mouse lighting with all other
RGB devices in OpenRGB (both directions) — and talks to the physical mouse with the
**native AJAZZ HID protocol**, because the generic OpenRGB `AresonController` writes
packets this firmware ignores.

> OpenRGB names the mouse **"Redragon M914 NIX (Wireless)"** — both mice use the same
> Areson platform (VID `25A7`, PID `FA7C`). The name is cosmetic; this plugin targets
> that device. To show **"AJAZZ AJ139 PRO (Wireless)"** instead, run
> `tools\patch_openrgb_name.ps1` (patching the two name strings in the installed
> `OpenRGB.exe`; backup `OpenRGB.exe.bak-redragon` is kept; re-run after an OpenRGB
> update — the plugin recognizes both names).
>
> Optional: branch `ajazz-3-modes` in the `Koshi11111111/OpenRGB` fork is OpenRGB built
> with a trimmed Areson controller — the mouse then exposes **only the three modes the
> AJ139 PRO firmware really implements**: `Static` (Steady), `Breathing`, `Off`, and is
> named **"AJAZZ AJ139 PRO (Wireless)"** out of the box (no exe patch needed). The other
> OpenRGB modes (`Rainbow Wave`, `Spectrum Cycle`, `Single Color Wave`, `Colorful
> Breathing`) have no hardware effect in this firmware — stock OpenRGB still lists them
> and the plugin then streams colors to the mouse (~5 Hz, idle only) or mirrors the
> Effects plugin.

## Features

* **Mouse → everything**: change color or mode on the mouse in OpenRGB → all other
  devices follow instantly. Modes `Static`, `Breathing`, `Rainbow Wave`,
  `Spectrum Cycle`, `Single Color Wave`, `Colorful Breathing`, `Off` are emulated in
  software on the other devices — and on the **physical mouse** too: the AJAZZ
  firmware only has two hardware effects (`Steady`, `Breathing`), so for the other
  modes the plugin puts the mouse in `Steady` and streams the animation colors to it.
* **Smooth cursor**: the firmware pauses mouse-movement reporting for a moment on
  every feature-report packet, so color updates are only sent while the mouse is idle
  (moving the mouse never stutters; the colors animate when the mouse rests). Movement
  is detected with **Raw Input** (works also in games that capture the cursor, where
  `GetCursorPos` never moves) with a `GetCursorPos` fallback. Nothing is ever written to
  the OpenRGB mouse controller (`AresonController`) in the background — its HID reports
  stall movement too (v1.1.1 fix; v1.1.0 still mirrored Effects colors through it).
* **Everything → mouse (two-way)**: change the color on any other device in OpenRGB
  (motherboard, RAM, GPU, strip…) → the mouse is set to `Static` with that color and
  every device receives it. (The new color must be solid and stable for ~0.8 s.)
* **Physical mouse actually changes**: the plugin sends the captured AJAZZ feature-report
  packets (mode + brightness + speed + color) straight to the HID device — see
  [`PROTOCOL.md`](PROTOCOL.md).
* **Breathing speed**: in `Breathing` mode the OpenRGB speed slider (1–5, exactly like
  the AJAZZ app; stock OpenRGB's 1–10 is mapped onto 1–5) goes into the speed byte of
  the AJAZZ mode packet (`<speed> <0x55-speed>`); changing the speed immediately resends
  the mode packet. `Static` has no speed (same as the original app).
* Runs inside OpenRGB GUI (plugin API v5), no Python/scripts needed; optional Python
  fallback is in [`tools/`](tools).

## Install (Windows)

1. Install [OpenRGB](https://openrgb.org/) (Windows 64-bit, tested with **1.1**).
   The OpenRGB service (SDK server) is recommended; otherwise enable
   *Settings → SDK Server → Start Server*.
2. Download the latest release zip (`OpenRGBMouseSync-vX.Y.Z.zip`) from the
   **Releases** page.
3. Unpack and run **`install.bat`** (works from any folder/zip/USB; no admin needed
   except for starting the OpenRGB service). It:
   * closes the OpenRGB GUI if running,
   * copies `OpenRGBMouseSyncPlugin.dll` to `%APPDATA%\OpenRGB\plugins`,
   * enables the plugin entry in `%APPDATA%\OpenRGB\OpenRGB.json` (backup: `.bak`),
   * checks the OpenRGB service and HID device `25A7:FA7C`,
   * starts OpenRGB again.
4. `uninstall.bat` removes the plugin and its config entry.

Manual alternative: copy `OpenRGBMouseSyncPlugin.dll` into `%APPDATA%\OpenRGB\plugins\`
and restart OpenRGB.

## Usage

Open OpenRGB → the **"Mouse Sync"** tab appears on the top bar (plus a tray-menu entry).

* Change color/mode on the **mouse device** → everything follows (mouse + other devices).
* Change a solid color on **any other device** → mouse and everything else follow.
* **Mouse Sync tab**: enable/disable sync, two-way toggle, excluded devices regex
  (e.g. `wled` or `G513`), poll interval (250–5000 ms), "apply now" button.
* Settings are stored in `%APPDATA%\OpenRGB\OpenRGB.json` (`MouseSync` key).
* Diagnostic log: `%APPDATA%\OpenRGB\MouseSync.log`.

## How it works

* A 1 s timer plus controller update callbacks watch the mouse state (OpenRGB mouse
  controller) and the other controllers.
* On mouse change → mode/brightness + color packets are sent to the physical mouse
  (AJAZZ protocol, `Sleep(400)` between mode and color) and the state is pushed to all
  other devices (direct per-LED colors or a 25 fps software animation for animated modes).
* AJAZZ packets are queued to a **worker thread** (the GUI never blocks): the worker
  sends mode → 400 ms → color, coalesces pending updates, throttles color-only updates
  to ~5 Hz and pauses them while the mouse moves (Raw Input `WM_INPUT` watcher +
  `GetCursorPos` fallback). For the software-emulated modes the worker also receives
  the animation frames of the mouse itself, so the physical mouse follows the effect
  (at a smooth ~5 Hz while idle).
* Effects streamed by another program (e.g. the OpenRGB Effects plugin) are detected
  per device (`color_streaming`); the first streaming device becomes the mirror color
  source for the mouse and is never mistaken for a static color. The mirrored color is
  sent to the physical mouse **only** through the native AJAZZ protocol (idle-gated) —
  the plugin never calls `SetColor()/UpdateLEDs()` on the OpenRGB mouse controller for
  mirroring, because every `AresonController` feature report (5 Hz) also makes the
  firmware pause movement reporting.
* On target-device change → the new solid color is adopted as master after 0.8 s
  stability; the mouse is set to `Static` with that color and everything is repainted.
* Devices that are animated by another program via SDK (e.g. Aurora driving a Logitech
  G513) are detected as "external" (non-solid color change) and skipped for 60 s, then
  retried — the plugin never fights them.
* Black (`#000000`) target state is ignored as a master color.

## Known limitations

* The AJAZZ firmware only has **two hardware lighting modes**: `01 = Steady`,
  `02 = Breathing`. Clicking every lighting mode in the AJAZZ driver app only ever
  emits those two packets (verified by sniffing all 7 UI buttons). OpenRGB modes
  `Rainbow Wave`, `Spectrum Cycle`, `Single Color Wave`, `Colorful Breathing` are
  therefore emulated: the mouse is put in `Steady` and receives streamed animation
  colors (~5 Hz). `Off` uses the captured `4C 02 00 55` packet.
* Each feature-report packet (color change, mode change — including the generic
  `AresonController` reports from OpenRGB itself) makes the firmware pause
  mouse-movement reporting for a moment (visible cursor stutter at high update rates).
  The plugin therefore sends color-only updates only while the mouse is idle and holds
  them back while it moves; it never writes to the OpenRGB mouse controller in a loop.
* An active effect from the **OpenRGB Effects plugin** overrides colors — stop it
  (`Effects → Stop`).
* Plugin runs in the OpenRGB GUI process (the OpenRGB service does not load plugins).

## Build from source

Requirements: Visual Studio 2022 Build Tools (C++ + Windows SDK), Qt 6.8.3 `msvc2022_64`
(qtbase) — e.g. `pip install aqtinstall && python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives qtbase -O C:\Qt`.

```
plugin\fetch_sdk.ps1            # downloads pinned OpenRGB plugin SDK headers into sdk\
plugin\build.bat                # qmake + nmake -> plugin\build\OpenRGBMouseSyncPlugin.dll
                                # (or: plugin\build.ps1 -QtDir C:\Qt\6.8.3\msvc2022_64)
```

Current `sdk\` headers are from OpenRGB commit
`8e16de27858cf2be6af54a33ce003df74cb9fd3e` (OpenRGB 1.1, plugin API v5).

## Fallback: Python script

`tools/mouse_sync.py` (needs `pip install openrgb-python`) offers the same sync logic
without the plugin: `list`, `static`, `effect`, `mirror`, `off`
(`tools/start_mirror.bat` starts `mirror`). Do not run it together with the plugin.

## Credits & license

* Plugin code, protocol notes and installer: **GPL-2.0-or-later** (see `LICENSE`).
* Uses OpenRGB plugin SDK headers (GPL-2.0-or-later, © Andrew Honse / OpenRGB contributors)
  and `nlohmann/json` (MIT, © Niels Lohmann).
* Protocol reverse engineered from the vendor driver for interoperability; not affiliated
  with AJAZZ, Redragon or OpenRGB.
