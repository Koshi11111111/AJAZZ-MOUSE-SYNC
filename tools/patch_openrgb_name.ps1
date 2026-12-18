# Zmienia nazwe myszki w zainstalowanym OpenRGB.exe:
#   "Redragon M914 NIX (Wireless)" -> "AJAZZ AJ139 PRO (Wireless)"
#   "Redragon M914 NIX"            -> "AJAZZ AJ139 PRO"
# (nazwa pochodzi z tabeli detektorow OpenRGB - AresonControllerDetect.cpp;
#  plugin nie moze jej zmienic, bo SDK ma tylko GetName()).
# Uruchom z prawami admina (patchuje plik w Program Files):
#   powershell -ExecutionPolicy Bypass -File patch_openrgb_name.ps1
# Kopia zapasowa: OpenRGB.exe.bak-redragon (w folderze OpenRGB).
# Po aktualizacji OpenRGB nazwa wroci - uruchom skrypt ponownie.
param(
    [string]$Exe = (Join-Path $env:ProgramFiles 'OpenRGB\OpenRGB.exe')
)
$ErrorActionPreference = 'Stop'
$bak = "$Exe.bak-redragon"

$pr = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $pr.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Potrzebne prawa administratora (UAC). Uruchamiam ponownie...'
    Start-Process powershell -Verb RunAs -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath)
    exit 0
}

# 1) zatrzymaj GUI (nie usluge) i usluge OpenRGB
$svc = Get-CimInstance Win32_Service -Filter "Name='OpenRGB'" -ErrorAction SilentlyContinue
$svcPid = if ($svc) { $svc.ProcessId } else { -1 }
Get-Process OpenRGB -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $svcPid } | ForEach-Object { Stop-Process -Id $_.Id -Force }
Start-Sleep -Milliseconds 800
if ($svc) { Stop-Service OpenRGB -Force; Start-Sleep -Seconds 2 }

# 2) backup (raz)
if (-not (Test-Path $bak)) { Copy-Item $Exe $bak -Force }

# 3) patch nazw w exe (te same dlugosci bajtow, reszta = NUL)
$bytes = [IO.File]::ReadAllBytes($Exe)
$latin = [Text.Encoding]::GetEncoding(28591).GetString($bytes)

function PadBytes([string]$s, [int]$len) {
    $b = New-Object byte[] $len
    $sb = [Text.Encoding]::ASCII.GetBytes($s)
    if ($sb.Length -gt $len) { throw "nowy string dluzszy niz stary: $s" }
    [Array]::Copy($sb, $b, $sb.Length)
    return ,$b
}

$oldW = 'Redragon M914 NIX (Wireless)'
$oldS = 'Redragon M914 NIX'
$offsets = New-Object System.Collections.Generic.List[int]
$i = 0
while (($i = $latin.IndexOf($oldS, $i)) -ge 0) { $offsets.Add($i); $i++ }

$cW = 0; $cS = 0
foreach ($off in $offsets) {
    if ($latin.Substring($off, $oldW.Length) -eq $oldW) {
        $pad = PadBytes 'AJAZZ AJ139 PRO (Wireless)' $oldW.Length
        [Array]::Copy($pad, 0, $bytes, $off, $oldW.Length)
        $cW++
    } else {
        $pad = PadBytes 'AJAZZ AJ139 PRO' $oldS.Length
        [Array]::Copy($pad, 0, $bytes, $off, $oldS.Length)
        $cS++
    }
}
Write-Host "patch: wireless=$cW wired=$cS"
if ($cW -lt 1) { throw 'nie znaleziono stringu "Redragon M914 NIX (Wireless)"' }
[IO.File]::WriteAllBytes($Exe, $bytes)

# 4) usluga z powrotem
if ($svc) { Start-Service OpenRGB; Start-Sleep -Seconds 1 }
Write-Host ('usluga: ' + (Get-Service OpenRGB -ErrorAction SilentlyContinue).Status)
Write-Host 'Gotowe - uruchom OpenRGB, mysz powinna nazywac sie "AJAZZ AJ139 PRO (Wireless)".'
