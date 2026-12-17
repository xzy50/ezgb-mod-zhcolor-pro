@echo off
setlocal enabledelayedexpansion
rem ============================================================================
rem  EZ-Flash Junior 1.06 Chinese Color Custom Kernel Pro (v9.1 Pro)
rem  Windows Build Helper — Requires GBDK-2020 4.5.0 (set GBDK_HOME=C:\gbdk)
rem  Recommended on Windows: run `make` under MSYS2 / Git Bash / WSL2 for
rem  bit-identical parallel builds with the official Makefile.
rem ============================================================================
cd /d "%~dp0"

if not "%GBDK_HOME%"=="" (
  set "GBDK=%GBDK_HOME%"
) else if exist "%~dp0..\gbdk\bin\lcc.exe" (
  set "GBDK=%~dp0..\gbdk"
) else (
  set "GBDK=C:\gbdk"
)

if not exist "%GBDK%\bin\lcc.exe" (
  echo [ERROR] lcc.exe not found at "%GBDK%\bin\lcc.exe".
  echo Please install GBDK-2020 4.5.0 and set GBDK_HOME=C:\path\to\gbdk
  exit /b 1
)

where make >nul 2>nul
if %ERRORLEVEL% EQU 0 (
  make LANG=zh GBDK_HOME="%GBDK%" %*
  exit /b %ERRORLEVEL%
)

echo [INFO] GNU make not found in PATH. Please install GNU make (MSYS2 / Git for Windows / WSL) and run: make
exit /b 1
