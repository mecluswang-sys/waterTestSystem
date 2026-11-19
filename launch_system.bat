@echo off
setlocal
cd /d "%~dp0"
echo Starting the single-PC Water Test System overview...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\launch_overview.ps1"
if errorlevel 1 pause
