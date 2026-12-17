# Buduje plugin OpenRGBMouseSyncPlugin.dll
# Wymaga: Visual Studio 2022 Build Tools (MSVC + Windows SDK) oraz Qt 6.8.3 msvc2022_64 (qtbase).
#   python -m pip install aqtinstall
#   python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives qtbase -O C:\nikt\Qt
param([string]$QtDir = "")

$ErrorActionPreference = "Stop"
$pluginDir = $PSScriptRoot
$repoRoot  = Split-Path $pluginDir -Parent

if (-not $QtDir) {
    $candidates = @(
        (Join-Path $repoRoot "Qt\6.8.3\msvc2022_64"),
        "C:\Qt\6.8.3\msvc2022_64",
        (Join-Path $env:LOCALAPPDATA "Qt\6.8.3\msvc2022_64")
    )
    foreach ($c in $candidates) {
        if (Test-Path (Join-Path $c "bin\qmake.exe")) { $QtDir = $c; break }
    }
}
if (-not $QtDir -or -not (Test-Path (Join-Path $QtDir "bin\qmake.exe"))) {
    Write-Host "Nie znaleziono Qt 6.8.3 (msvc2022_64). Pobierz np. przez aqtinstall:"
    Write-Host "  python -m pip install aqtinstall"
    Write-Host "  python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives qtbase -O C:\Qt"
    Write-Host "i uruchom ponownie: .\build.ps1 -QtDir C:\Qt\6.8.3\msvc2022_64"
    exit 1
}

# znajdz vcvars64.bat
$vcvars = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $inst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($inst) {
        $cand = Join-Path $inst "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path $cand) { $vcvars = $cand }
    }
}
if (-not $vcvars) {
    foreach ($c in @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")) {
        if (Test-Path $c) { $vcvars = $c; break }
    }
}
if (-not $vcvars) {
    Write-Host "Nie znaleziono Visual Studio (vcvars64.bat). Zainstaluj VS Build Tools z obsluga C++."
    exit 1
}

$qmake = Join-Path $QtDir "bin\qmake.exe"
Push-Location $pluginDir
try {
    $cmd = "`"$vcvars`" >nul && `"$qmake`" OpenRGBMouseSyncPlugin.pro && nmake"
    & cmd.exe /c $cmd
    if ($LASTEXITCODE -ne 0) { Write-Host "BUILD FAILED"; exit 1 }
} finally {
    Pop-Location
}
Write-Host ""
Write-Host "OK: build\OpenRGBMouseSyncPlugin.dll"
Write-Host "Skopiuj DLL do %APPDATA%\OpenRGB\plugins (albo uruchom install.bat z glownego katalogu repo)."
