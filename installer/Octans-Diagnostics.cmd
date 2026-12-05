@echo off
setlocal EnableExtensions DisableDelayedExpansion

set "cli=%~dp0octans-cli.exe"
if not exist "%cli%" (
    echo octans-cli.exe was not found. Keep this file next to Octans.exe.
    pause
    exit /b 1
)

set "report=%TEMP%\Octans-Diagnostics-%RANDOM%-%RANDOM%.txt"
(
    "%cli%" --version && "%cli%" probe --redact
) > "%report%" 2>&1
if errorlevel 1 (
    echo Could not collect Octans diagnostics.
    if exist "%report%" type "%report%"
    pause
    exit /b 1
)

start "" "%SystemRoot%\System32\notepad.exe" "%report%"
if errorlevel 1 (
    echo Open the diagnostic report at "%report%".
    pause
    exit /b 1
)
