@echo off
title OpenRGB - synchronizacja z myszka
cd /d "%~dp0"
python "%~dp0mouse_sync.py" mirror %*
echo.
pause
