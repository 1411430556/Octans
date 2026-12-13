@echo off
setlocal EnableExtensions DisableDelayedExpansion
if not exist "%~dp0Octans.exe" (
    echo Keep Octans-Diagnostics.cmd next to Octans.exe.
    pause
    exit /b 1
)
start "" "%~dp0Octans.exe" --diagnostics
