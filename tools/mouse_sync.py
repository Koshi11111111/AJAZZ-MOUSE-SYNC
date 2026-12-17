#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
mouse_sync.py - synchronizacja podświetlenia OpenRGB z myszką.

Skrypt łączy się z serwerem SDK OpenRGB (domyślnie 127.0.0.1:6742), znajduje
mysz (AJAZZ AJ139 PRO widziana w OpenRGB jako "Redragon M914 NIX (Wireless)")
i ustawia / resynchronizuje podświetlenie pozostałych urządzeń (RAM, płyta
główna, GPU, klawiatura, pasek WLED itd.).

Komendy:
    list     - lista urządzeń, diod i dostępnych trybów
    static   - kolor stały na myszce i wszystkich innych urządzeniach
    effect   - efekt (animacja programowa) na wszystkich urządzeniach
    mirror   - na żywo podąża za aktualnym trybem i kolorem myszki
    off      - gasi mysz i wszystkie urządzenia

Wymagania:
    - uruchomiony OpenRGB z włączonym serwerem SDK (Settings -> SDK Server)
    - biblioteka: python -m pip install openrgb-python
"""

from __future__ import annotations

import argparse
import colorsys
import math
import re
import sys
import time

try:
    from openrgb import OpenRGBClient
    from openrgb.utils import ModeColors, ModeFlags, RGBColor
except ImportError as exc:  # pragma: no cover
    sys.exit(
        "Brak biblioteki openrgb-python. Zainstaluj ją poleceniem:\n"
        "    python -m pip install openrgb-python\n"
        "(%s)" % exc
    )

try:  # spójne kodowanie polskich znaków przy przekierowanym wyjściu
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
except Exception:  # pragma: no cover
    pass


DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 6742
DEFAULT_MOUSE_PATTERN = r"m914|ajazz|aj139|redragon|vid_25a7"
DEFAULT_FPS = 25

# Efekty animowane klatka po klatce (pozostałe: static/off wysyłane są raz)
ANIMATED_EFFECTS = ("breathing", "rainbow", "spectrum", "color-wave", "colorful-breathing")

# Tryb sprzętowy myszki (nazwa w OpenRGB) -> efekt programowy
MOUSE_MODE_TO_EFFECT = {
    "static": "static",
    "breathing": "breathing",
    "rainbow wave": "rainbow",
    "spectrum cycle": "spectrum",
    "single color wave": "color-wave",
    "colorful breathing": "colorful-breathing",
    "off": "off",
}

# Efekt programowy -> tryb sprzętowy myszki
EFFECT_TO_MOUSE_MODE = {
    "static": "Static",
    "breathing": "Breathing",
    "rainbow": "Rainbow Wave",
    "spectrum": "Spectrum Cycle",
    "color-wave": "Single Color Wave",
    "colorful-breathing": "Colorful Breathing",
    "off": "Off",
}

EFFECTS = list(EFFECT_TO_MOUSE_MODE.keys())


class SyncError(Exception):
    """Błąd, który kończy działanie skryptu zrozumiałym komunikatem."""


# --------------------------------------------------------------------------- #
#  Kolory i pomocnicze
# --------------------------------------------------------------------------- #

def clamp(value, low=0, high=255):
    return max(low, min(high, int(round(value))))


def scale_color(color, factor):
    factor = max(0.0, min(1.0, factor))
    return RGBColor(
        clamp(color.red * factor),
        clamp(color.green * factor),
        clamp(color.blue * factor),
    )


def hsv_color(hue, sat=1.0, val=1.0):
    r, g, b = colorsys.hsv_to_rgb(
        hue % 1.0, max(0.0, min(1.0, sat)), max(0.0, min(1.0, val))
    )
    return RGBColor(clamp(r * 255), clamp(g * 255), clamp(b * 255))


def parse_color(text):
    """Parsuje kolor: 'ff00aa', '#ff00aa', '#f0a' albo '255,0,170'."""
    raw = text.strip()
    hex_part = raw.lstrip("#")
    if re.fullmatch(r"[0-9a-fA-F]{6}", hex_part):
        return RGBColor(*(int(hex_part[i:i + 2], 16) for i in (0, 2, 4)))
    if re.fullmatch(r"[0-9a-fA-F]{3}", hex_part):
        return RGBColor(*(int(c * 2, 16) for c in hex_part))
    match = re.fullmatch(r"(\d{1,3})\s*[,;\s]\s*(\d{1,3})\s*[,;\s]\s*(\d{1,3})", raw)
    if match:
        return RGBColor(*(clamp(int(v)) for v in match.groups()))
    raise argparse.ArgumentTypeError(
        "nieprawidłowy kolor %r (użyj np. ff00aa, #ff00aa, f0a, 255,0,170)" % text
    )


def color_to_hex(color):
    return "%02x%02x%02x" % (color.red, color.green, color.blue)


# --------------------------------------------------------------------------- #
#  Urządzenia
# --------------------------------------------------------------------------- #

def open_client(args):
    try:
        return OpenRGBClient(args.host, args.port, "mouse-sync")
    except Exception as exc:
        raise SyncError(
            "nie mogę połączyć się z serwerem SDK OpenRGB %s:%d (%s).\n"
            "  Uruchom OpenRGB i włącz: Settings -> SDK Server -> Start Server."
            % (args.host, args.port, exc)
        )


def find_mouse(client, pattern):
    """Znajduje mysz po nazwie lub lokalizacji (VID/PID) wg wzorca regex."""
    try:
        regex = re.compile(pattern, re.IGNORECASE)
    except re.error as exc:
        raise SyncError("błędny wzorzec --mouse %r (%s)" % (pattern, exc))
    matches = [
        device
        for device in client.devices
        if regex.search("%s %s" % (device.name, device.metadata.location))
    ]
    if not matches:
        names = "\n".join("  - " + d.name for d in client.devices) or "  (brak urządzeń)"
        raise SyncError(
            "nie znaleziono myszki pasującej do wzorca %r.\n"
            "  Urządzenia widoczne w OpenRGB:\n%s\n"
            "  Użyj opcji --mouse WZORZEC, aby wskazać właściwe." % (pattern, names)
        )
    return matches[0]


def collect_targets(client, mouse, exclude_pattern):
    """Zwraca listę urządzeń do synchronizacji (wszystko poza myszką)."""
    exclude = re.compile(exclude_pattern, re.IGNORECASE) if exclude_pattern else None
    targets = []
    for device in client.devices:
        if device.id == mouse.id or device is mouse:
            continue
        if exclude is not None and exclude.search(device.name):
            continue
        if not device.leds:
            continue
        targets.append(device)
    return targets


def find_mode(device, name):
    wanted = name.strip().lower()
    for mode in device.modes:
        if mode.name.strip().lower() == wanted:
            return mode
    return None


def ensure_per_led_mode(device, log):
    """Upewnia się, że urządzenie jest w trybie per-LED (zwykle 'Direct')."""
    active = device.modes[device.active_mode]
    if active.color_mode == ModeColors.PER_LED:
        return True
    for candidate in device.modes:
        if (candidate.color_mode == ModeColors.PER_LED
                and candidate.name.strip().lower() in ("direct", "custom")):
            device.set_mode(sanitize_mode(candidate))
            log("  %s: przełączam na tryb %r" % (device.name, candidate.name))
            return device.modes[device.active_mode].color_mode == ModeColors.PER_LED
    try:
        device.set_custom_mode()
    except Exception as exc:
        log("  ! %s: nie udało się włączyć trybu per-LED (%s)" % (device.name, exc))
    return device.modes[device.active_mode].color_mode == ModeColors.PER_LED


def prepare_targets(targets, log):
    ready = []
    for device in targets:
        try:
            if ensure_per_led_mode(device, log):
                ready.append(device)
            else:
                log("  ! %s: brak trybu per-LED - pomijam" % device.name)
        except Exception as exc:
            log("  ! %s: błąd inicjalizacji (%s) - pomijam" % (device.name, exc))
    return ready


def connect(args, log):
    """Łączy się z OpenRGB i przygotowuje: (klient, mysz, urządzenia docelowe)."""
    client = open_client(args)
    mouse = find_mouse(client, args.mouse)
    targets = collect_targets(client, mouse, args.exclude)
    ready = prepare_targets(targets, log)
    if not ready:
        log("  ! Brak urządzeń do synchronizacji (poza myszką).")
    log("  Mysz (źródło): %s" % mouse.name)
    log("  Urządzenia (cel): %s" % (", ".join(d.name for d in ready) or "-"))
    return client, mouse, ready



# --------------------------------------------------------------------------- #
#  Sterowanie myszką (sprzętowo) i odczyt jej stanu
# --------------------------------------------------------------------------- #

def read_mouse_state(mouse):
    """Odczytuje z myszki: nazwę trybu, kolor, szybkość (1-10), jasność (1-10)."""
    mouse.update()
    mode = mouse.modes[mouse.active_mode]
    color = mouse.colors[0] if mouse.colors else RGBColor(255, 255, 255)
    speed = mode.speed if mode.speed else 5
    brightness = mode.brightness if mode.brightness else 10
    return {
        "mode": mode.name,
        "color": color,
        "speed": clamp(speed, 1, 10),
        "brightness": clamp(brightness, 1, 10),
    }


def sanitize_mode(mode):
    """Porządkuje ModeData przed wysłaniem do OpenRGB.

    Część sterowników przysyła zera zamiast braku wartości (np. colors_min=0,
    colors_max=0 przy trybie bez koloru trybu), a openrgb-python wymaga wtedy
    None i odrzuca tryb błędem walidacji. Czyścimy pola, których tryb nie używa,
    i dociągamy brakujące wartości do dozwolonego zakresu.
    """
    flags = mode.flags
    if ModeFlags.HAS_SPEED not in flags:
        mode.speed = mode.speed_min = mode.speed_max = None
    else:
        low, high = sorted((int(mode.speed_min or 0), int(mode.speed_max or 0)))
        value = int(mode.speed) if mode.speed is not None else high
        mode.speed = max(low, min(high, value))
    if ModeFlags.HAS_BRIGHTNESS not in flags:
        mode.brightness = mode.brightness_min = mode.brightness_max = None
    else:
        low, high = sorted((int(mode.brightness_min or 0), int(mode.brightness_max or 0)))
        value = int(mode.brightness) if mode.brightness is not None else high
        mode.brightness = max(low, min(high, value))
    if ModeFlags.HAS_MODE_SPECIFIC_COLOR not in flags:
        mode.colors = mode.colors_min = mode.colors_max = None
    else:
        low = int(mode.colors_min or 0)
        high = int(mode.colors_max or 0)
        colors = list(mode.colors or [])
        if len(colors) < low:
            colors += [colors[-1] if colors else RGBColor(0, 0, 0)] * (low - len(colors))
        elif len(colors) > high:
            colors = colors[:high]
        if high < low:
            colors = colors[:low]
        mode.colors = colors
    return mode


def set_mouse_mode(mouse, mode_name, color, speed, brightness, log):
    """Ustawia na myszce tryb sprzętowy (z kolorem/szybkością/jasnością)."""
    mode = find_mode(mouse, mode_name)
    if mode is None:
        log("  ! mysz nie oferuje trybu %r - zostawiam jej aktualny tryb" % mode_name)
        return False
    if speed is not None and ModeFlags.HAS_SPEED in mode.flags:
        mode.speed = int(speed)
    if brightness is not None and ModeFlags.HAS_BRIGHTNESS in mode.flags:
        mode.brightness = int(brightness)
    if mode.color_mode == ModeColors.MODE_SPECIFIC and color is not None:
        count = int(mode.colors_max or mode.colors_min or 1)
        mode.colors = [color] * count
    sanitize_mode(mode)
    mouse.set_mode(mode)
    if color is not None and mode.color_mode == ModeColors.PER_LED:
        mouse.set_color(color, fast=True)
        mouse.update()
    log("  Mysz: tryb %r%s" % (
        mode.name, "" if color is None else " kolor #%s" % color_to_hex(color)))
    return True


# --------------------------------------------------------------------------- #
#  Efekty programowe (dla urządzeń innych niż mysz)
# --------------------------------------------------------------------------- #

def evaluate_effect(effect, t, pos, length, base, speed, brightness):
    """Zwraca kolor diody `pos` w strefie o długości `length` w chwili `t` [s].

    speed: 1-10 (skala jak w myszce), brightness: 1-10.
    """
    rate = 0.20 + 0.70 * (clamp(speed, 1, 10) - 1) / 9.0   # pełne cykle na sekundę
    bright = clamp(brightness, 1, 10) / 10.0
    along = pos / float(max(length - 1, 1))               # 0..1 wzdłuż strefy

    if effect == "off":
        return RGBColor(0, 0, 0)
    if effect == "static":
        return scale_color(base, bright)
    if effect == "breathing":
        pulse = 0.5 - 0.5 * math.cos(2.0 * math.pi * rate * t)
        return scale_color(base, bright * (0.12 + 0.88 * pulse))
    if effect == "spectrum":
        return hsv_color(rate * t, 1.0, bright)
    if effect == "rainbow":
        return hsv_color(rate * t - along, 1.0, bright)
    if effect == "color-wave":
        wave = 0.5 + 0.5 * math.sin(2.0 * math.pi * (rate * t - along))
        return scale_color(base, bright * (0.10 + 0.90 * wave))
    if effect == "colorful-breathing":
        pulse = 0.5 - 0.5 * math.cos(2.0 * math.pi * rate * t)
        return hsv_color(rate * t, 1.0, bright * (0.15 + 0.85 * pulse))
    raise ValueError("nieznany efekt: %r" % effect)



def render_device(device, effect, t, base, speed, brightness):
    """Buduje listę kolorów (po jednym na diodę) dla całego urządzenia."""
    colors = [RGBColor(0, 0, 0) for _ in device.leds]
    covered = set()
    for zone in device.zones:
        count = len(zone.leds)
        for pos, led in enumerate(zone.leds):
            colors[led.id] = evaluate_effect(effect, t, pos, count, base, speed, brightness)
            covered.add(led.id)
    if len(covered) < len(device.leds):
        fill = evaluate_effect(effect, t, 0, 1, base, speed, brightness)
        for index in range(len(device.leds)):
            if index not in covered:
                colors[index] = fill
    return colors


def push_frame(device, effect, t, base, speed, brightness):
    """Wysyła jedną klatkę animacji do urządzenia (bez czekania na odpowiedź)."""
    colors = render_device(device, effect, t, base, speed, brightness)
    device.set_colors(colors, fast=True)


def push_static(targets, effect, base, brightness, log):
    """Jednorazowe ustawienie koloru (static/off) na wszystkich urządzeniach."""
    ok = 0
    for device in targets:
        try:
            push_frame(device, effect, 0.0, base, 5, brightness)
            ok += 1
        except Exception as exc:
            log("  ! %s: %s" % (device.name, exc))
    return ok


def find_overriding_effect(targets, effect, base, brightness):
    """Sprawdza, czy kolory nie są nadpisywane przez inny efekt (np. wtyczkę).

    Zwraca listę nazw urządzeń, na których kolor różni się od wysłanego.
    """
    time.sleep(0.15)
    mismatched = []
    for device in targets:
        try:
            device.update()
            expected = render_device(device, effect, 0.0, base, 5, brightness)
            if list(device.colors) != expected:
                mismatched.append(device.name)
        except Exception:
            pass
    return mismatched


def run_animation(targets, effect, base, speed, brightness, args, log):
    """Pętla animacji efektu na urządzeniach docelowych."""
    fps = max(1, int(args.fps))
    period = 1.0 / fps
    alive = list(targets)
    failures = {}
    start = time.perf_counter()
    deadline = start + args.duration if args.duration else None
    next_frame = start
    log("  Efekt %s (speed=%d, jasność=%d/10, %d fps). %s" % (
        effect, speed, brightness, fps,
        "Ctrl+C kończy." if deadline is None else "Czas: %.1f s." % args.duration))
    try:
        while deadline is None or time.perf_counter() < deadline:
            t = time.perf_counter() - start
            for device in list(alive):
                try:
                    push_frame(device, effect, t, base, speed, brightness)
                    failures.pop(device.id, None)
                except Exception as exc:
                    failures[device.id] = failures.get(device.id, 0) + 1
                    if failures[device.id] >= 5:
                        alive.remove(device)
                        log("  ! %s: pomijam po serii błędów (%s)" % (device.name, exc))
            next_frame += period
            delay = next_frame - time.perf_counter()
            if delay > 0:
                time.sleep(delay)
            else:
                next_frame = time.perf_counter()
    except KeyboardInterrupt:
        log("\n  Przerwano (Ctrl+C) - kolory zostają na urządzeniach.")



# --------------------------------------------------------------------------- #
#  Komendy
# --------------------------------------------------------------------------- #

def cmd_list(args, log=print):
    client = open_client(args)
    log("Urządzenia widoczne w OpenRGB (%s:%d):" % (args.host, args.port))
    for index, device in enumerate(client.devices):
        mode = device.modes[device.active_mode].name if device.modes else "-"
        modes = ", ".join(m.name for m in device.modes)
        zones = ", ".join("%s:%d" % (z.name, len(z.leds)) for z in device.zones)
        log("[%d] %-36s typ=%-10s diody=%-3d tryb=%-12s strefy=%s" % (
            index, device.name, device.type.name, len(device.leds), mode, zones))
        log("     tryby: %s" % modes)
    try:
        mouse = find_mouse(client, args.mouse)
        log("Mysz (źródło): [%d] %s" % (mouse.id, mouse.name))
    except SyncError as exc:
        log("Uwaga: %s" % str(exc).splitlines()[0])
    return 0


def _apply_effect(args, effect, color, log=print):
    """Wspólna realizacja komend static / effect / off."""
    client, mouse, targets = connect(args, log)
    try:
        state = read_mouse_state(mouse)
    except Exception as exc:
        raise SyncError("nie mogę odczytać stanu myszki %s (%s)" % (mouse.name, exc))

    if effect == "off":
        color = None
    elif color is None:
        color = state["color"]

    speed = getattr(args, "speed", None)
    brightness = getattr(args, "brightness", None)

    # 1) mysz - jej tryb sprzętowy (jeśli istnieje odpowiednik)
    mouse_mode = EFFECT_TO_MOUSE_MODE.get(effect)
    if mouse_mode:
        try:
            set_mouse_mode(mouse, mouse_mode, color, speed, brightness, log)
        except Exception as exc:
            log("  ! mysz: nie udało się ustawić trybu (%s) - kontynuuję" % exc)

    # 2) wartości dla animacji programowej - po zmianie trybu odczytujemy stan myszki
    try:
        state = read_mouse_state(mouse)
    except Exception:
        pass
    speed = speed if speed is not None else state["speed"]
    brightness = brightness if brightness is not None else state["brightness"]
    if effect != "off":
        log("  Kolor: #%s (speed=%d, jasność=%d/10)" % (
            color_to_hex(color), speed, brightness))

    # 3) pozostałe urządzenia
    if effect == "off" or effect not in ANIMATED_EFFECTS:
        color = color or RGBColor(0, 0, 0)
        ok = push_static(targets, effect, color, brightness, log)
        log("  Ustawiono na %d/%d urządzeniach." % (ok, len(targets)))
        overridden = find_overriding_effect(targets, effect, color, brightness)
        if overridden:
            log("  ! UWAGA: kolory są nadpisywane na: %s" % ", ".join(overridden))
            log("    Zatrzymaj aktywny efekt w OpenRGB (zakładka Effects -> Stop),")
            log("    inaczej inny program/efekt będzie przykrywał synchronizację.")
    else:
        run_animation(targets, effect, color, speed, brightness, args, log)
    return 0


def cmd_static(args, log=print):
    return _apply_effect(args, "static", args.color, log)


def cmd_effect(args, log=print):
    return _apply_effect(args, args.effect_name, args.color, log)


def cmd_off(args, log=print):
    return _apply_effect(args, "off", None, log)



def cmd_mirror(args, log=print):
    client, mouse, targets = connect(args, log)
    if not targets:
        log("  Brak urządzeń do synchronizacji.")
        return 0

    fps = max(1, int(args.fps))
    period = 1.0 / fps
    poll_interval = max(0.2, float(args.poll))
    start = time.perf_counter()
    deadline = start + args.duration if args.duration else None
    next_poll = start
    next_frame = start
    alive = list(targets)
    failures = {}
    warned = set()

    effect = "static"
    base = RGBColor(255, 255, 255)
    speed = 5
    brightness = 10
    state_key = None
    changed = True

    log("  Tryb mirror: czytam tryb/kolor myszki co %.1f s. Ctrl+C kończy." % poll_interval)
    try:
        while deadline is None or time.perf_counter() < deadline:
            now = time.perf_counter()
            if now >= next_poll:
                try:
                    polled = read_mouse_state(mouse)
                except Exception as exc:
                    polled = None
                    log("  ! nie mogę odczytać stanu myszki (%s)" % exc)
                if polled is not None:
                    mode_key = polled["mode"].strip().lower()
                    new_effect = MOUSE_MODE_TO_EFFECT.get(mode_key)
                    if new_effect is None:
                        if mode_key not in warned:
                            warned.add(mode_key)
                            log("  ! nieznany tryb myszki %r - używam koloru stałego"
                                % polled["mode"])
                        new_effect = "static"
                    new_key = (new_effect, color_to_hex(polled["color"]),
                               polled["speed"], polled["brightness"])
                    if new_key != state_key:
                        state_key = new_key
                        changed = True
                        effect = new_effect
                        base = polled["color"]
                        speed = polled["speed"]
                        brightness = polled["brightness"]
                        log("  Mysz -> tryb=%r kolor=#%s speed=%d jasność=%d => efekt=%s"
                            % (polled["mode"], color_to_hex(base), speed, brightness, effect))
                next_poll = time.perf_counter() + poll_interval

            if changed or effect in ANIMATED_EFFECTS:
                t = time.perf_counter() - start
                for device in list(alive):
                    try:
                        push_frame(device, effect, t, base, speed, brightness)
                        failures.pop(device.id, None)
                    except Exception as exc:
                        failures[device.id] = failures.get(device.id, 0) + 1
                        if failures[device.id] >= 5:
                            alive.remove(device)
                            log("  ! %s: pomijam po serii błędów (%s)" % (device.name, exc))
                changed = False

            next_frame += period
            delay = next_frame - time.perf_counter()
            if delay > 0:
                time.sleep(delay)
            else:
                next_frame = time.perf_counter()
    except KeyboardInterrupt:
        log("\n  Przerwano (Ctrl+C) - kolory zostają na urządzeniach.")
    return 0



# --------------------------------------------------------------------------- #
#  Wiersz poleceń
# --------------------------------------------------------------------------- #

EPILOG = """\
Przykłady:
  python mouse_sync.py list
  python mouse_sync.py static ff0099          # kolor stały (mysz + reszta)
  python mouse_sync.py static                  # kolor stały = aktualny kolor myszki
  python mouse_sync.py effect breathing        # oddychanie (kolor jak w myszce)
  python mouse_sync.py effect rainbow --speed 7 --brightness 8
  python mouse_sync.py mirror                  # podąża za trybem/kolorami myszki
  python mouse_sync.py mirror --exclude wled   # bez paska WLED
  python mouse_sync.py off                     # wszystko zgaszone
  python mouse_sync.py mirror --duration 60    # mirror przez minutę

Uwagi:
  * Efekty na myszce działają w jej sprzęcie (tryby Static, Breathing,
    Rainbow Wave, Spectrum Cycle, Single Color Wave, Colorful Breathing),
    a na pozostałych urządzeniach są odtwarzane programowo w pętli.
    Fazy nie są zsynchronizowane co do milisekundy - mają ten sam efekt,
    kolor i zbliżoną prędkość (skala 1-10 jak w myszce).
  * W trybie `mirror` skrypt NICZEGO nie zmienia na myszce - tylko czyta
    jej stan i kopiuje na resztę. Możesz zmieniać tryb/kolor myszki
    w OpenRGB albo w programie AJAZZ, a reszta podąży za nią.
  * Skrypt wymaga włączonego serwera SDK w OpenRGB
    (Settings -> SDK Server -> Start Server).
"""


def build_parser():
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--host", default=DEFAULT_HOST,
                        help="adres serwera SDK OpenRGB (domyślnie %s)" % DEFAULT_HOST)
    common.add_argument("--port", type=int, default=DEFAULT_PORT,
                        help="port serwera SDK (domyślnie %d)" % DEFAULT_PORT)
    common.add_argument("--mouse", default=DEFAULT_MOUSE_PATTERN, metavar="WZORZEC",
                        help="regex nazwy/lokalizacji myszki (domyślnie: %s)" % DEFAULT_MOUSE_PATTERN)
    common.add_argument("--exclude", default=None, metavar="WZORZEC",
                        help="regex urządzeń, których skrypt nie dotyka (np. wled)")
    common.add_argument("--fps", type=int, default=DEFAULT_FPS,
                        help="klatki animacji na sekundę (domyślnie %d)" % DEFAULT_FPS)
    common.add_argument("--duration", type=float, default=0.0, metavar="SEK",
                        help="czas działania w sekundach (0 = bez końca, Ctrl+C przerywa)")

    parser = argparse.ArgumentParser(
        prog="mouse_sync.py",
        description="Synchronizacja podświetlenia OpenRGB z myszką "
                    "(AJAZZ AJ139 PRO / Redragon M914 NIX).",
        epilog=EPILOG,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    sub = parser.add_subparsers(dest="command", metavar="KOMENDA")
    sub.required = True

    p = sub.add_parser("list", parents=[common], help="pokaż urządzenia, diody i tryby")
    p.set_defaults(func=cmd_list)

    p = sub.add_parser("static", parents=[common],
                       help="kolor stały na myszce i wszystkich urządzeniach")
    p.add_argument("color", nargs="?", type=parse_color, default=None, metavar="KOLOR",
                   help="kolor: ff00aa / #ff00aa / f0a / 255,0,170 (brak = aktualny kolor myszki)")
    p.set_defaults(func=cmd_static)

    p = sub.add_parser("effect", parents=[common],
                       help="efekt/animacja na myszce i pozostałych urządzeniach")
    p.add_argument("effect_name", choices=EFFECTS, metavar="EFEKT",
                   help="jeden z: %s" % ", ".join(EFFECTS))
    p.add_argument("--color", type=parse_color, default=None, metavar="KOLOR",
                   help="kolor bazowy (brak = aktualny kolor myszki)")
    p.add_argument("--speed", type=int, default=5, metavar="1-10",
                   help="szybkość 1-10 (domyślnie 5)")
    p.add_argument("--brightness", type=int, default=None, metavar="1-10",
                   help="jasność 1-10 (brak = jak w myszce)")
    p.set_defaults(func=cmd_effect)

    p = sub.add_parser("mirror", parents=[common],
                       help="ciągłe odzwierciedlanie trybu i koloru myszki na reszcie")
    p.add_argument("--poll", type=float, default=1.5, metavar="SEK",
                   help="co ile sekund sprawdzać stan myszki (domyślnie 1.5)")
    p.set_defaults(func=cmd_mirror)

    p = sub.add_parser("off", parents=[common], help="zgaś mysz i wszystkie urządzenia")
    p.set_defaults(func=cmd_off)
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except SyncError as exc:
        print("BŁĄD: %s" % exc, file=sys.stderr)
        return 2
    except ConnectionError as exc:
        print("BŁĄD: połączenie z OpenRGB zostało przerwane (%s)." % exc, file=sys.stderr)
        return 3
    except KeyboardInterrupt:
        print("\nPrzerwano (Ctrl+C).")
        return 0


if __name__ == "__main__":
    sys.exit(main())

