# Deinstalator pluginu "Mouse Sync (AJAZZ AJ139 PRO)".
# Uzycie: uninstall.bat  lub  uninstall.ps1 -Silent
param([switch]$Silent)

$ErrorActionPreference = "Stop"
$PluginName    = "Mouse Sync (AJAZZ AJ139 PRO)"
$PluginDllName = "OpenRGBMouseSyncPlugin.dll"

function Ask([string]$q) {
    if ($Silent) { return $true }
    $a = Read-Host "$q [T/n]"
    if ($a -eq "" -or $a -match "^[tTyY]") { return $true }
    return $false
}

Write-Host "=== OpenRGB Mouse Sync - deinstalator ===" -ForegroundColor Cyan

# zamknij GUI OpenRGB (uslugi nie ruszamy)
$svc = Get-CimInstance Win32_Service -Filter "Name='OpenRGB'" -ErrorAction SilentlyContinue
$svcPid = 0
if ($svc) { $svcPid = [int]$svc.ProcessId }
$guiProcs = @(Get-Process -Name OpenRGB -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $svcPid })
if ($guiProcs.Count -gt 0) {
    if (Ask "OpenRGB jest uruchomione - zamknac je teraz?") {
        $guiProcs | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 1500
    } else {
        Write-Host "Zamknij OpenRGB i uruchom deinstalator ponownie." -ForegroundColor Yellow
        exit 1
    }
}

# usun DLL
$target = Join-Path $env:APPDATA ("OpenRGB\plugins\" + $PluginDllName)
if (Test-Path $target) {
    Remove-Item -LiteralPath $target -Force
    Write-Host "Usunieto: $target" -ForegroundColor Green
} else {
    Write-Host "DLL nie byl zainstalowany ($target)."
}

# usun wpis z OpenRGB.json
$cfgPath = Join-Path $env:APPDATA "OpenRGB\OpenRGB.json"
if (Test-Path $cfgPath) {
    try {
        Copy-Item -LiteralPath $cfgPath -Destination ($cfgPath + ".bak") -Force
        $cfg = Get-Content -LiteralPath $cfgPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($cfg.Plugins -and $cfg.Plugins.plugins) {
            $list = @($cfg.Plugins.plugins | Where-Object { $_.name -ne $PluginName })
            $cfg.Plugins.plugins = $list
            $json = $cfg | ConvertTo-Json -Depth 32
            [System.IO.File]::WriteAllText($cfgPath, $json, (New-Object System.Text.UTF8Encoding($false)))
            Write-Host "OpenRGB.json: wpis pluginu usuniety (kopia: OpenRGB.json.bak)" -ForegroundColor Green
        }
    } catch {
        Write-Host "Uwaga: nie udalo sie zaktualizowac OpenRGB.json ($($_.Exception.Message))." -ForegroundColor Yellow
    }
}

Write-Host ""
Write-Host "Gotowe - plugin odinstalowany." -ForegroundColor Cyan
exit 0
