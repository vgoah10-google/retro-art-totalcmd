@echo off
REM ============================================================================
REM install_yazi.bat - Build retro_render.exe and install it as a Yazi
REM                   preview plugin on Windows.
REM
REM Usage:   install_yazi.bat
REM
REM Steps:
REM   1. Build retrocore + retro_render.exe
REM   2. Copy retro_render.exe into %LOCALAPPDATA%\retro-art\bin  (a PATH dir)
REM   3. Copy retro-art.yazi plugin into %APPDATA%\yazi\config\plugins\
REM   4. Append the previewer rules to %APPDATA%\yazi\config\yazi.toml
REM
REM The plugin reads the binary from PATH; we add the install dir to the
REM user PATH so Yazi can find it without touching the system PATH.
REM ============================================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "BIN_DIR=%LOCALAPPDATA%\retro-art\bin"
set "PLUGIN_DIR=%APPDATA%\yazi\config\plugins\retro-art.yazi"
set "YAZI_TOML=%APPDATA%\yazi\config\yazi.toml"

echo [1/4] Building retro_render...
pushd retrobin
call build.bat
if errorlevel 1 ( echo [ERROR] retro_render build failed. & exit /b 1 )
popd

echo [2/4] Installing binary...
if not exist "%BIN_DIR%" mkdir "%BIN_DIR%"
copy /y retrobin\build\retro_render.exe "%BIN_DIR%\" >nul
if errorlevel 1 ( echo [ERROR] could not copy binary. & exit /b 1 )

REM Add BIN_DIR to the user PATH if not already present.
for /f "tokens=2*" %%a in ('reg query "HKCU\Environment" /v PATH 2^>nul') do set "USER_PATH=%%b"
set "PATH_CHK=%USER_PATH%"
set "FOUND="
echo %PATH_CHK%| findstr /i /c:"%BIN_DIR%" >nul 2>&1 && set "FOUND=1"
if not defined FOUND (
    if defined USER_PATH (
        setx PATH "%USER_PATH%;%BIN_DIR%" >nul
    ) else (
        setx PATH "%BIN_DIR%" >nul
    )
    echo [INFO] Added "%BIN_DIR%" to the user PATH. Restart Yazi/shell to take effect.
) else (
    echo [INFO] "%BIN_DIR%" already on user PATH.
)

echo [3/4] Installing Yazi plugin...
if not exist "%PLUGIN_DIR%" mkdir "%PLUGIN_DIR%"
copy /y retrobin\retro-art.yazi\init.lua "%PLUGIN_DIR%\" >nul
if errorlevel 1 ( echo [ERROR] could not copy plugin. & exit /b 1 )

echo [4/4] Configuring yazi.toml...
if not exist "%YAZI_TOML%" goto :no_toml
REM Merge rules into the existing [plugin].prepend_previewers array (or
REM create it) without duplicating the [plugin] table. Uses a PowerShell
REM helper to do a safe textual merge.
copy /y "%YAZI_TOML%" "%TEMP%\yazi_toml.bak" >nul 2>&1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install_yazi_rules.ps1" -Toml "%YAZI_TOML%" >nul 2>&1
if errorlevel 1 (
    echo [WARN] Could not auto-configure yazi.toml; add these lines manually:
    echo        prepend_previewers = [
    echo          { name = "*.nfo", run = "retro-art" },
    echo          { name = "*.ans", run = "retro-art" },
    echo          { name = "*.xb",  run = "retro-art" },
    echo          { name = "*.rip", run = "retro-art" },
    echo          { name = "*.cast",run = "retro-art" },
    echo        ]
    goto :yazi_done
)
echo [INFO] retro-art previewers configured in %YAZI_TOML%.
goto :yazi_done

:no_toml
echo [ERROR] yazi.toml not found at %YAZI_TOML%.
echo         Create one from the Yazi docs, then re-run.
exit /b 1

:yazi_done

echo.
echo [OK] Yazi plugin installed.
echo      Binary : %BIN_DIR%\retro_render.exe
echo      Plugin : %PLUGIN_DIR%
echo      Config : %YAZI_TOML%
echo.
echo      Restart Yazi (or reload config) for the previewer to take effect.
endlocal
