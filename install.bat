@echo off
cd /d "%~dp0"
if not exist build\x64\kktsf.dll call build.bat || (echo Build failed. & pause & exit /b 1)
powershell -NoProfile -Command "Start-Process powershell -Verb RunAs -Wait -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File \"%~dp0scripts\install.ps1\"'"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\enable.ps1"
echo Done. Restart the apps you type in, then press Win+Space to switch input methods.
pause
