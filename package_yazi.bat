@echo off
REM ============================================================================
REM package_yazi.bat - Build RetroArtCore + CLI tools and package a standalone
REM                    Yazi plugin release archive for Windows:
REM                      dist\retro-art-yazi-<VERSION>-win-x64.zip
REM
REM Usage: package_yazi.bat
REM ============================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set /p VER=<VERSION
set "VER=%VER: =%"
if "%VER%"=="" set "VER=1.6.0"

echo [1/3] Building retrocore and retro_render (v%VER%)...
pushd retrocore
call build.bat
if errorlevel 1 ( popd & echo [ERROR] retrocore build failed. & exit /b 1 )
popd
pushd retrobin
call build.bat
if errorlevel 1 ( popd & echo [ERROR] retro_render build failed. & exit /b 1 )
popd

echo [2/3] Staging release package...
set "PKG_NAME=retro-art-yazi-%VER%-win-x64"
set "STAGE_ROOT=dist\_stage_yazi_win"
set "PKG_DIR=%STAGE_ROOT%\%PKG_NAME%"
set "OUT_ZIP=dist\%PKG_NAME%.zip"

if not exist dist mkdir dist
if exist "%STAGE_ROOT%" rmdir /s /q "%STAGE_ROOT%"
if exist "%OUT_ZIP%" del /f /q "%OUT_ZIP%"

mkdir "%PKG_DIR%\bin"
mkdir "%PKG_DIR%\plugin\retro-art.yazi"
mkdir "%PKG_DIR%\samples"

copy /y VERSION "%PKG_DIR%\VERSION" >nul
powershell -NoProfile -ExecutionPolicy Bypass -Command "$t = Get-Content -LiteralPath 'retrobin\yazi_pkg\README.txt' -Raw -Encoding UTF8; $t = $t.Replace('@VERSION@', '%VER%'); $enc = New-Object System.Text.UTF8Encoding($false); [System.IO.File]::WriteAllText('%PKG_DIR%\README.txt', $t, $enc); [System.IO.File]::WriteAllText('%PKG_DIR%\README.md', $t, $enc)"
copy /y retrobin\yazi_pkg\install.bat "%PKG_DIR%\" >nul
copy /y retrobin\yazi_pkg\status.bat "%PKG_DIR%\" >nul
copy /y retrobin\yazi_pkg\uninstall.bat "%PKG_DIR%\" >nul
copy /y retrobin\yazi_pkg\yazi_manage.ps1 "%PKG_DIR%\" >nul

copy /y retrobin\build\retro_render.exe "%PKG_DIR%\bin\" >nul
copy /y retrocore\build\retro_probe.exe "%PKG_DIR%\bin\" >nul

copy /y retrobin\retro-art.yazi\main.lua "%PKG_DIR%\plugin\retro-art.yazi\" >nul
copy /y retrobin\retro-art.yazi\init.lua "%PKG_DIR%\plugin\retro-art.yazi\" >nul
copy /y VERSION "%PKG_DIR%\plugin\retro-art.yazi\VERSION" >nul

copy /y examples\belinda.ans "%PKG_DIR%\samples\sample.ans" >nul
copy /y retrobin\fixtures\sample.cast "%PKG_DIR%\samples\sample.cast" >nul

echo [3/3] Creating %OUT_ZIP% ...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Compress-Archive -Path '%PKG_DIR%' -DestinationPath '%OUT_ZIP%' -Force"
if errorlevel 1 ( echo [ERROR] Compress-Archive failed. & exit /b 1 )

rmdir /s /q "%STAGE_ROOT%"

echo.
echo [OK] Created release package: %OUT_ZIP%
echo      Extract and run install.bat / status.bat / uninstall.bat
endlocal
