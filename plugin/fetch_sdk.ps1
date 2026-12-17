# Pobiera naglowki OpenRGB Plugin SDK w wersji zgodnej z OpenRGB 1.1
# (commit 8e16de27858cf2be6af54a33ce003df74cb9fd3e) do ../sdk
param([string]$Commit = "8e16de27858cf2be6af54a33ce003df74cb9fd3e")

$ErrorActionPreference = "Stop"
$base = "https://raw.githubusercontent.com/CalcProgrammer1/OpenRGB/$Commit/"
$sdk  = Join-Path (Split-Path $PSScriptRoot -Parent) "sdk"

$files = @{
    "OpenRGBPluginInterface.h"                 = "OpenRGBPluginInterface.h"
    "filesystem.h"                             = "filesystem.h"
    "RGBController/RGBControllerInterface.h"   = "RGBController/RGBControllerInterface.h"
    "RGBController/RGBController.h"            = "RGBController/RGBController.h"
    "dependencies/json/nlohmann/json.hpp"      = "nlohmann/json.hpp"
}

foreach ($src in $files.Keys) {
    $dst = Join-Path $sdk $files[$src]
    $dir = Split-Path $dst -Parent
    if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    Write-Host "pobieram $src"
    Invoke-WebRequest -Uri ($base + $src) -OutFile $dst -UseBasicParsing
}
Write-Host "SDK pobrane do $sdk"
