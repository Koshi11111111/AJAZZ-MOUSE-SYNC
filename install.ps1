# Uniwersalny instalator pluginu "Mouse Sync (AJAZZ AJ139 PRO)" dla OpenRGB.
# Dziala z dowolnego miejsca (zip / pendrive), bez admina (poza ewentualnym uruchomieniem uslugi OpenRGB).
# Uzycie:  install.bat            (dwuklik, pyta o wszystko)
#          install.ps1 -Silent    (bez pytan)
#          install.ps1 -NoLaunch  (nie uruchamiaj OpenRGB na koncu)
param(
    [switch]$Silent,
    [switch]$NoLaunch
)

$ErrorActionPreference = "Stop"
$PluginName    = "Mouse Sync (AJAZZ AJ139 PRO)"
$PluginDesc    = "Synchronizuje podswietlenie OpenRGB z myszka (AJAZZ AJ139 PRO / Redragon M914 NIX) dwukierunkowo."
$PluginDllName = "OpenRGBMouseSyncPlugin.dll"
$ScriptDir     = $PSScriptRoot

function Ask([string]$q) {
    if ($Silent) { return $true }
    $a = Read-Host "$q [T/n]"
    if ($a -eq "" -or $a -match "^[tTyY]") { return $true }
    return $false
}

Write-Host "=== OpenRGB Mouse Sync - instalator ===" -ForegroundColor Cyan

# 1) DLL pluginu
$dll = $null
foreach ($c in @(
    (Join-Path $ScriptDir $PluginDllName),
    (Join-Path $ScriptDir ("plugin\build\" + $PluginDllName)),
    (Join-Path $ScriptDir ("dist\" + $PluginDllName)))) {
    if (Test-Path $c) { $dll = $c; break }
}
if (-not $dll) {
    Write-Host "BLAD: nie znaleziono $PluginDllName obok instalatora." -ForegroundColor Red
    exit 1
}
Write-Host "Plugin DLL: $dll"

# 2) szukanie OpenRGB
function Find-OpenRGB {
    $cands = @(
        (Join-Path $env:ProgramFiles "OpenRGB\OpenRGB.exe"),
        (Join-Path ${env:ProgramFiles(x86)} "OpenRGB\OpenRGB.exe"),
        (Join-Path $env:LOCALAPPDATA "Programs\OpenRGB\OpenRGB.exe")
    )
    foreach ($c in $cands) { if ($c -and (Test-Path $c)) { return $c } }
    $roots = @(
        "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*",
        "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*",
        "HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*"
    )
    foreach ($r in $roots) {
        $items = Get-ItemProperty $r -ErrorAction SilentlyContinue | Where-Object { $_.DisplayName -match "OpenRGB" }
        foreach ($it in $items) {
            if ($it.InstallLocation) {
                $p = Join-Path $it.InstallLocation "OpenRGB.exe"
                if (Test-Path $p) { return $p }
            }
            if ($it.DisplayIcon) {
                $p = ($it.DisplayIcon -replace ",.*$", "").Trim('"')
                if (Test-Path $p) { return $p }
            }
        }
    }
    $cmd = Get-Command openrgb.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    return $null
}
$openrgb = Find-OpenRGB
if ($openrgb) { Write-Host "OpenRGB: $openrgb" } else { Write-Host "OpenRGB: nie znaleziono" -ForegroundColor Yellow }

# 3) zamknij GUI OpenRGB, jesli dziala (nie ruszamy uslugi)
$svc = Get-CimInstance Win32_Service -Filter "Name='OpenRGB'" -ErrorAction SilentlyContinue
$svcPid = 0
if ($svc) { $svcPid = [int]$svc.ProcessId }
$guiProcs = @(Get-Process -Name OpenRGB -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $svcPid })
if ($guiProcs.Count -gt 0) {
    if (Ask "OpenRGB jest uruchomione - zamknac je teraz, aby zaktualizowac plugin?") {
        $guiProcs | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 1500
    } else {
        Write-Host "Zamknij OpenRGB recznie i uruchom instalator ponownie." -ForegroundColor Yellow
        exit 1
    }
}

# 4) kopiowanie DLL
$pluginsDir = Join-Path $env:APPDATA "OpenRGB\plugins"
if (-not (Test-Path $pluginsDir)) { New-Item -ItemType Directory -Force -Path $pluginsDir | Out-Null }
$target = Join-Path $pluginsDir $PluginDllName
try {
    Copy-Item -LiteralPath $dll -Destination $target -Force
} catch {
    Write-Host "BLAD: nie moge zapisac $target ($($_.Exception.Message))." -ForegroundColor Red
    Write-Host "Zamknij OpenRGB i sprobuj ponownie."
    exit 1
}
Write-Host "Zainstalowano: $target" -ForegroundColor Green

# 5) wpis w OpenRGB.json (jesli istnieje)
$cfgPath = Join-Path $env:APPDATA "OpenRGB\OpenRGB.json"
if (Test-Path $cfgPath) {
    Copy-Item -LiteralPath $cfgPath -Destination ($cfgPath + ".bak") -Force
    try {
        $cfg = Get-Content -LiteralPath $cfgPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if (-not $cfg.Plugins) {
            $cfg | Add-Member -NotePropertyName Plugins -NotePropertyValue ([pscustomobject]@{ plugins = @() }) -Force
        }
        if (-not $cfg.Plugins.plugins) {
            $cfg.Plugins | Add-Member -NotePropertyName plugins -NotePropertyValue @() -Force
        }
        $list = @($cfg.Plugins.plugins)
        $found = $false
        for ($i = 0; $i -lt $list.Count; $i++) {
            if ($list[$i].name -eq $PluginName) { $list[$i].enabled = $true; $found = $true }
        }
        if (-not $found) {
            $list += [pscustomobject]@{ description = $PluginDesc; enabled = $true; name = $PluginName }
        }
        $cfg.Plugins.plugins = $list
        $json = $cfg | ConvertTo-Json -Depth 32
        [System.IO.File]::WriteAllText($cfgPath, $json, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "OpenRGB.json: plugin wpisany i wlaczony (kopia: OpenRGB.json.bak)" -ForegroundColor Green
    } catch {
        Write-Host "Uwaga: nie udalo sie zaktualizowac OpenRGB.json ($($_.Exception.Message))." -ForegroundColor Yellow
        Write-Host "Plugin i tak bedzie domyslnie wlaczony przy starcie OpenRGB."
    }
} else {
    Write-Host "OpenRGB.json jeszcze nie istnieje - plugin bedzie domyslnie wlaczony przy pierwszym starcie OpenRGB."
}

# 6) usluga OpenRGB (serwer SDK)
$svcState = Get-Service -Name OpenRGB -ErrorAction SilentlyContinue
if ($svcState) {
    if ($svcState.Status -ne "Running") {
        Write-Host "Usluga OpenRGB nie dziala - probuje uruchomic..."
        try { Start-Service -Name OpenRGB -ErrorAction Stop }
        catch { Write-Host "Nie udalo sie uruchomic uslugi (potrzebny administrator?): zrob to recznie w services.msc." -ForegroundColor Yellow }
    } else {
        Write-Host "Usluga OpenRGB: dziala (serwer SDK dostepny)." -ForegroundColor Green
    }
} else {
    Write-Host "Brak uslugi OpenRGB - w OpenRGB wlacz serwer SDK (Settings -> SDK Server -> Start Server)" -ForegroundColor Yellow
    Write-Host "(albo zainstaluj usluge OpenRGB w ustawieniach programu)."
}

# 7) czy widac mysz (HID 25A7:FA7C)
try {
    $pnp = Get-PnpDevice -PresentOnly -ErrorAction Stop | Where-Object { $_.InstanceId -match "VID_25A7&PID_FA7C" } | Select-Object -First 1
    if ($pnp) { Write-Host "Mysz AJAZZ: znaleziona ($($pnp.FriendlyName))" -ForegroundColor Green }
    else { Write-Host "Uwaga: nie widze HID 25A7:FA7C (mysz wylaczona / odbiornik odlaczony?)" -ForegroundColor Yellow }
} catch { }

# 8) brak OpenRGB -> instrukcja
if (-not $openrgb) {
    Write-Host ""
    Write-Host "UWAGA: nie znaleziono OpenRGB. Plugin jest zainstalowany, ale dziala tylko z OpenRGB." -ForegroundColor Yellow
    Write-Host "Pobierz OpenRGB (Windows 64-bit) z https://openrgb.org/ , rozpakuj np. do C:\Program Files\OpenRGB"
    Write-Host "i uruchom (mozesz tez zainstalowac usluge OpenRGB w jego ustawieniach)."
    if (Ask "Otworzyc strone openrgb.org w przegladarce?") { Start-Process "https://openrgb.org/" }
}

# 9) uruchom OpenRGB
if ($openrgb -and -not $NoLaunch) {
    Start-Process -FilePath $openrgb
    Write-Host "Uruchomiono OpenRGB - zakladka 'Mouse Sync' powinna byc na gornym pasku." -ForegroundColor Green
}

Write-Host ""
Write-Host "Gotowe. Log pluginu: %APPDATA%\OpenRGB\MouseSync.log" -ForegroundColor Cyan
exit 0

