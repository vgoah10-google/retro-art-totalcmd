@echo off
REM ============================================================================
REM install_tc.bat - Build the Total Commander Lister plugin and package an
REM                  auto-install ZIP.
REM
REM Usage:   install_tc.bat
REM Output:  dist\RetroArtView-<ver>.zip
REM
REM The ZIP is a Total Commander "auto-install" package: it contains
REM RetroArtView.wlx64, a README.md and a pluginst.inf (UTF-16 LE) at the zip
REM root. When the user opens the zip in Total Commander (>= 6.5) or
REM double-clicks it, TC detects pluginst.inf and offers to install the plugin
REM automatically.
REM
REM TC picks the 64-bit plugin (.wlx64) automatically for a 64-bit TC even
REM though pluginst.inf's file= points to the 32-bit name .wlx. We ship the
REM 64-bit build; add a 32-bit build (build32.bat) if you need 32-bit support.
REM ============================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VER=1.6.0"
if exist "VERSION" (
    for /f "usebackq delims=" %%v in ("VERSION") do set "VER=%%v"
)
set "DIST=dist"
set "PKG=%DIST%\RetroArtView-%VER%"
set "ZIP=%DIST%\RetroArtView-%VER%.zip"

echo [1/4] Building retrocore...
pushd retrocore
call build.bat
if errorlevel 1 ( echo [ERROR] retrocore build failed. & exit /b 1 )
popd

echo [2/4] Building retroview (Total Commander Lister plugin)...
pushd retroview
call build.bat
if errorlevel 1 ( echo [ERROR] retroview build failed. & exit /b 1 )
popd

echo [3/4] Preparing package...
if not exist "%DIST%" mkdir "%DIST%"
if exist "%PKG%" rd /s /q "%PKG%" 2>nul
if exist "%PKG%" rmdir /s /q "%PKG%" 2>nul
mkdir "%PKG%" 2>nul
if not exist "%PKG%" (
    echo [ERROR] could not create package dir %PKG%.
    exit /b 1
)
copy /y retroview\build\RetroArtView.wlx64 "%PKG%\" >nul
if errorlevel 1 ( echo [ERROR] could not copy plugin. & exit /b 1 )
powershell -NoProfile -ExecutionPolicy Bypass -Command "$t = Get-Content -LiteralPath 'retroview\README_TC.md' -Raw -Encoding UTF8; $t = $t.Replace('@VERSION@', '%VER%'); [System.IO.File]::WriteAllText('%PKG%\README.md', $t, (New-Object System.Text.UTF8Encoding($false)))"
if errorlevel 1 ( echo [WARN] could not generate README.md. )
copy /y retroview\RetroArtView.ini.example "%PKG%\RetroArtView.ini.example" >nul
if errorlevel 1 ( echo [WARN] could not copy ini example. )

echo [4/4] Creating pluginst.inf + auto-install ZIP...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0make_tc_install.ps1" -StageDir "%PKG%" -ZipPath "%ZIP%" -Version "%VER%"
if errorlevel 1 (
    echo [ERROR] packaging failed.
    exit /b 1
)
if not exist "%ZIP%" ( echo [ERROR] could not create ZIP. & exit /b 1 )

echo.
echo [OK] Auto-install package created: %ZIP%
echo      Contents: RetroArtView.wlx64 + README.md + pluginst.inf
echo      Open it in Total Commander (or double-click it) to auto-install.
endlocal
