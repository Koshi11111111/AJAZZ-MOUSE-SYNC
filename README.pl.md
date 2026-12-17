# OpenRGB Mouse Sync — AJAZZ AJ139 PRO / Redragon M914 NIX

Plugin do OpenRGB, który synchronizuje podświetlenie myszki **AJAZZ AJ139 PRO**
z wszystkimi pozostałymi urządzeniami RGB w OpenRGB (dwukierunkowo) — a do fizycznej
myszki mówi **natywnym protokołem AJAZZ**, bo generyczny sterownik `AresonController`
w OpenRGB wysyła pakiety, których to firmware nie przyjmuje.

> OpenRGB nazywa mysz **„Redragon M914 NIX (Wireless)”** — obie myszki używają tej samej
> platformy Areson (VID `25A7`, PID `FA7C`). Nazwa jest tylko kosmetyczna; plugin celuje
> w to urządzenie.

## Funkcje

* **Mysz → reszta**: zmień kolor lub tryb na myszce w OpenRGB → pozostałe urządzenia
  dostosowują się od razu. Tryby sprzętowe (`Static`, `Breathing`, `Rainbow Wave`,
  `Spectrum Cycle`, `Single Color Wave`, `Colorful Breathing`, `Off`) są odtwarzane
  programowo na innych urządzeniach.
* **Reszta → mysz (dwukierunkowo)**: zmień kolor na dowolnym innym urządzeniu w OpenRGB
  (płyta, RAM, GPU, pasek…) → mysz dostaje `Static` z tym kolorem, a wszystkie urządzenia
  są przemalowane. (Nowy kolor musi być jednolity i utrzymać się ~0,8 s.)
* **Fizyczna mysz naprawdę się zmienia**: plugin wysyła do urządzenia HID przechwycone
  pakiety AJAZZ (tryb + jasność + kolor) — szczegóły w [`PROTOCOL.md`](PROTOCOL.md).
* Działa jako plugin w GUI OpenRGB (API v5), bez Pythona/skryptów; opcjonalny fallback
  w Pythonie jest w [`tools/`](tools).

## Instalacja (Windows)

1. Zainstaluj [OpenRGB](https://openrgb.org/) (Windows 64-bit, testowane z **1.1**).
   Zalecana usługa OpenRGB (serwer SDK); alternatywnie *Settings → SDK Server → Start Server*.
2. Pobierz najnowszy zip z zakładki **Releases** (`OpenRGBMouseSync-vX.Y.Z.zip`).
3. Rozpakuj i uruchom **`install.bat`** (działa z dowolnego folderu/zipa/pendrive’a; nie
   wymaga admina poza ewentualnym uruchomieniem usługi OpenRGB). Instalator:
   * zamyka GUI OpenRGB, jeśli działa,
   * kopiuje `OpenRGBMouseSyncPlugin.dll` do `%APPDATA%\OpenRGB\plugins`,
   * wpisuje/włącza plugin w `%APPDATA%\OpenRGB\OpenRGB.json` (kopia: `.bak`),
   * sprawdza usługę OpenRGB i urządzenie HID `25A7:FA7C`,
   * na koniec uruchamia OpenRGB.
4. `uninstall.bat` usuwa plugin i jego wpis w konfiguracji.

Ręcznie: skopiuj `OpenRGBMouseSyncPlugin.dll` do `%APPDATA%\OpenRGB\plugins\` i zrestartuj OpenRGB.

## Użycie

Otwórz OpenRGB → na górnym pasku pojawi się zakładka **„Mouse Sync”** (oraz wpis w menu tray).

* Zmień kolor/tryb na **urządzeniu myszy** → wszystko podąża (mysz + reszta).
* Zmień jednolity kolor na **dowolnym innym urządzeniu** → mysz i reszta podążają.
* **Zakładka Mouse Sync**: włącz/wyłącz synchronizację, dwukierunkowość, regex pomijanych
  urządzeń (np. `wled` albo `G513`), interwał (250–5000 ms), przycisk „Ustaw teraz…”.
* Ustawienia w `%APPDATA%\OpenRGB\OpenRGB.json` (klucz `MouseSync`).
* Log diagnostyczny: `%APPDATA%\OpenRGB\MouseSync.log`.

## Jak to działa

* Timer 1 s + callbacki zmian kontrolerów obserwują stan myszki i pozostałych urządzeń.
* Zmiana na myszce → do fizycznej myszki lecą pakiety tryb+jasność i kolor (protokół AJAZZ,
  `Sleep(400)` między trybem a kolorem), a stan idzie na resztę urządzeń (kolory per-LED
  albo animacja 25 fps dla trybów animowanych).
* Zmiana na urządzeniu docelowym → po 0,8 s stabilności nowy kolor staje się „masterem”,
  mysz dostaje `Static` i wszystko jest przemalowane.
* Urządzenia animowane przez inny program po SDK (np. Aurora dla klawiatury G513) są
  wykrywane jako „external” (niejednolita zmiana) i pomijane na 60 s, potem ponawiane —
  plugin z nimi nie walczy.
* Czarny (`#000000`) na urządzeniu docelowym jest ignorowany jako kolor źródłowy.

## Znane ograniczenia

* Potwierdzone na sprzęcie ID trybów: `01 = Steady/Static`, `02 = Breathing`.
  `03..06` (Streaming/Neon/Single color flow/Colorful breathing) przyjęte wg kolejności UI
  AJAZZ — jeśli któryś się nie zgadza, popraw `aj_mode_map` w pluginie.
  `Off` wysyła przechwycony pakiet `4C 02 00 55`.
* Zmiana koloru/trybu zamraża GUI OpenRGB na ~0,5 s (firmware potrzebuje ~400 ms między
  trybem a kolorem).
* Aktywny efekt z wtyczki **OpenRGB Effects** nadpisuje kolory — zatrzymaj go (`Effects → Stop`).
* Plugin działa w procesie GUI OpenRGB (usługa OpenRGB nie ładuje pluginów).

## Budowanie ze źródeł

Wymagania: Visual Studio 2022 Build Tools (C++ + Windows SDK), Qt 6.8.3 `msvc2022_64`
(qtbase) — np. `pip install aqtinstall && python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives qtbase -O C:\Qt`.

```
plugin\fetch_sdk.ps1            # pobiera przypięte nagłówki SDK OpenRGB do sdk\
plugin\build.bat                # qmake + nmake -> plugin\build\OpenRGBMouseSyncPlugin.dll
                                # (albo: plugin\build.ps1 -QtDir C:\Qt\6.8.3\msvc2022_64)
```

Nagłówki w `sdk\` pochodzą z commita OpenRGB `8e16de27858cf2be6af54a33ce003df74cb9fd3e`
(OpenRGB 1.1, plugin API v5).

## Fallback: skrypt Python

`tools/mouse_sync.py` (wymaga `pip install openrgb-python`) daje tę samą logikę bez pluginu:
`list`, `static`, `effect`, `mirror`, `off` (`tools/start_mirror.bat` uruchamia `mirror`).
Nie uruchamiaj go równocześnie z pluginem.

## Licencja

* Kod pluginu, opis protokołu i instalator: **GPL-2.0-or-later** (patrz `LICENSE`).
* Używa nagłówków OpenRGB Plugin SDK (GPL-2.0-or-later, © Andrew Honse / OpenRGB) oraz
  `nlohmann/json` (MIT, © Niels Lohmann).
* Protokół odtworzony z driverskiego oprogramowania w celu interoperacyjności; projekt
  niezwiązany z AJAZZ, Redragon ani OpenRGB.
