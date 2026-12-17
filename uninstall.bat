@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0uninstall.ps1" %*
set RC=%ERRORLEVEL%
echo %* | findstr /I "Silent" >nul
if errorlevel 1 pause
exit /b %RC%
