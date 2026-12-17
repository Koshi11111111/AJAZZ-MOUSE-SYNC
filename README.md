# OpenRGB Mouse Sync — AJAZZ AJ139 PRO / Redragon M914 NIX

OpenRGB plugin that synchronizes your **AJAZZ AJ139 PRO** mouse lighting with all other
RGB devices in OpenRGB (both directions) — and talks to the physical mouse with the
**native AJAZZ HID protocol**, because the generic OpenRGB `AresonController` writes
packets this firmware ignores.

> OpenRGB names the mouse **"Redragon M914 NIX (Wireless)"** — both mice use the same
> Areson platform (VID `25A7`, PID `FA7C`). The name is cosmetic; this plugin targets
> that device.

## Features

* **Mouse → everything**: change color or mode on the mouse in OpenRGB → all other
  devices follow instantly. Hardware modes `Static`, `Breathing`, `Rainbow Wave`,
  `Spectrum Cycle`, `Single Color Wave`, `Colorful Breathing`, `Off` are emulated in
  software on the other devices.
* **Everything → mouse (two-way)**: change the color on any other device in OpenRGB
  (motherboard, RAM, GPU, strip…) → the mouse is set to `Static` with that color and
  every device receives it. (The new color must be solid and stable for ~0.8 s.)
* **Physical mouse actually changes**: the plugin sends the captured AJAZZ feature-report
  packets (mode + brightness + color) straight to the HID device — see
  [`PROTOCOL.md`](PROTOCOL.md).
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
* On target-device change → the new solid color is adopted as master after 0.8 s
  stability; the mouse is set to `Static` with that color and everything is repainted.
* Devices that are animated by another program via SDK (e.g. Aurora driving a Logitech
  G513) are detected as "external" (non-solid color change) and skipped for 60 s, then
  retried — the plugin never fights them.
* Black (`#000000`) target state is ignored as a master color.

## Known limitations

* Verified mode IDs on hardware: `01 = Steady/Static`, `02 = Breathing`.
  `03..06` (Streaming/Neon/Single color flow/Colorful breathing) are assumed from the
  AJAZZ UI order — fix `aj_mode_map` in the plugin if one of them does not match.
  `Off` uses the captured `4C 02 00 55` packet.
* Changing color/mode freezes the OpenRGB GUI for ~0.5 s (the firmware needs ~400 ms
  between mode and color packets).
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
