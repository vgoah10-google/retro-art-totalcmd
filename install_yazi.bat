@echo off
REM ============================================================================
REM install_yazi.bat - Build the Windows Yazi release package and install it.
REM
REM Usage:
REM   install_yazi.bat [--yazi-dir <dir>] [--bin-dir <dir>] [--init] [--no-path]
REM
REM For standalone distribution without Visual Studio, run package_yazi.bat
REM and distribute dist\retro-art-yazi-<VERSION>-win-x64.zip.
REM ============================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set /p VER=<VERSION
set "VER=%VER: =%"
if "%VER%"=="" set "VER=1.6.0"

call package_yazi.bat
if errorlevel 1 exit /b 1

set "PKG_NAME=retro-art-yazi-%VER%-win-x64"
set "ZIP_FILE=dist\%PKG_NAME%.zip"
set "TMP_EXTRACT=%TEMP%\retro_art_yazi_install_%RANDOM%"

if exist "%TMP_EXTRACT%" rmdir /s /q "%TMP_EXTRACT%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Expand-Archive -Path '%ZIP_FILE%' -DestinationPath '%TMP_EXTRACT%' -Force"
if errorlevel 1 ( echo [ERROR] Failed to extract %ZIP_FILE%. & exit /b 1 )

call "%TMP_EXTRACT%\%PKG_NAME%\install.bat" %*
set "RC=%errorlevel%"

rmdir /s /q "%TMP_EXTRACT%" >nul 2>&1
exit /b %RC%
