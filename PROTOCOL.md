# AJAZZ AJ139 PRO — HID lighting protocol (reverse engineered)

Reverse engineered by sniffing the official AJAZZ driver (`OemDrv.exe`, "JM03") with
Frida hooks on `HidD_SetFeature` / `HidD_GetFeature` (hid.dll). Everything below was
confirmed on real hardware (AJAZZ AJ139 PRO / wireless dongle).

## Device / transport

* USB HID, VID `0x25A7` (Areson), PID `0xFA7C` (wireless dongle; wired mouse is `0xFA7B`).
* Product string: `2.4G Wireless Receiver`.
* Target collection: interface 1, **usage page `0xFF02`, usage `0x0002`** (`Col07`).
* Report descriptor of that collection: one **feature report, report ID `0x08`, 16 data bytes**.
* Transport: HID feature report — `HidD_SetFeature` (hidapi: `send_feature_report`) with
  17-byte buffer: `[0]=0x08 report id`, `[1..16]` data.
* The built-in OpenRGB `AresonController` writes to the same feature report but with a
  different layout/checksum, which this firmware ignores. The packets below are the ones
  the AJAZZ driver actually uses.

## Packet format

All packets are 17 bytes: `buf[0] = 0x08` (report ID), `buf[1] = command`, `buf[2..15]` payload,
`buf[16] = checksum`.

```
checksum = (0x55 - sum(buf[0..15])) & 0xFF
```

The checksum is calculated over **all** bytes 0..15 (including the report ID).

### "Begin" packet

Always sent right before a `0x07` packet, ~30 ms earlier:

```
08 03 00 00 00 00 00 00 00 00 00 00 00 00 00 00 4A
```

### Lighting mode + brightness

```
08 07 00 00 4C 06 <mode> <55-mode> <bright> <55-bright> 05 50 00 00 00 00 CK
```

* `mode` + complement (`0x55 - mode`) and `bright` + complement (`0x55 - bright`) —
  the firmware stores two complemented pairs; `0x05 0x50` is also a complement pair
  (presumably speed, constant `0x05` in every capture).
* `bright` is 0..255 (the AJAZZ driver's brightness slider raw value).
* With `mode=2`, `bright=0xFF`: `... CK = 0xF5`.
* **Timing**: this firmware needs roughly 300–400 ms after a mode change before it
  accepts a color update for the new mode (400 ms is what the plugin uses).

### Color (works in every mode)

```
08 07 00 00 2C 04 RR GG BB <C5> 00 00 00 00 00 00 C1
C5 = (0x55 - R - G - B) & 0xFF
```

`C5` complements the RGB triplet so that the total 16-byte sum is constant →
the final checksum byte is always `0xC1`.

The color must be sent **after** the mode packet (after the ~400 ms settle time).
Sending the color while the previous mode is still active sets the previous mode's color.

### OFF

```
08 07 00 00 4C 02 00 55 00 00 00 00 00 00 00 00 A3
```

(observed right before switching back to Steady; treated as the "off" command).

### Heartbeat / keep-alive (not needed for control)

The AJAZZ driver sends this every 30 s:

```
08 04 00 00 00 00 00 00 00 00 00 00 00 00 00 00 49
```

## Sequence used by the plugin

```
08 03 …            (begin)
08 07 … 4C 06 …    (mode + brightness)
sleep 400 ms
08 03 …            (begin)
08 07 … 2C 04 …    (color)
```

## Mode values

| Value | OpenRGB mouse mode name | AJAZZ UI name  | Verified on hardware |
|------:|-------------------------|----------------|----------------------|
| `0x01` | Static                 | Steady         | yes                  |
| `0x02` | Breathing              | Breathing      | yes                  |
| `0x03` | Rainbow Wave           | Streaming      | no (assumed, UI order) |
| `0x04` | Spectrum Cycle         | Neon           | no (assumed, UI order) |
| `0x05` | Single Color Wave      | Single color flow | no (assumed, UI order) |
| `0x06` | Colorful Breathing     | Colorful breathing | no (assumed, UI order) |
| `0x07` | Off                    | OFF            | no (plugin uses the `4C 02 00 55` packet for OFF) |

The mapping lives in `plugin/OpenRGBMouseSyncPlugin.cpp` (`aj_mode_map`);
unverified values can be corrected there after a quick test with the AJAZZ UI.

## How it was captured (for future reverse engineering)

* Frida (`frida`, `frida-tools` pip packages) attached to `OemDrv.exe` (spawned via
  `frida.get_local_device().spawn([exe])`), `Interceptor.attach` on
  `HidD_SetFeature` / `HidD_GetFeature` inside `hid.dll`
  (wait for `hid.dll` via `Process.attachModuleObserver`, it is loaded after spawn).
* Every feature report the AJAZZ UI sends when changing color / brightness / mode was
  logged with timestamps, then the byte layout and the checksum were derived from the
  diffs between packets.
