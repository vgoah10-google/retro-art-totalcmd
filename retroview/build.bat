@echo off
REM Build the 64-bit Total Commander Lister plugin: RetroArtView.wlx64
REM Links the shared RetroArtCore static library.
setlocal
set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
call "%VSDIR%\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Could not initialize the x64 build environment.
    exit /b 1
)
if not exist build mkdir build
if not exist ..\retrocore\build\retrocore.lib (
    echo [ERROR] Build retrocore first: run retrocore\build.bat
    exit /b 1
)
set "VER=1.6.0"
if exist "..\VERSION" (
    for /f "usebackq delims=" %%v in ("..\VERSION") do set "VER=%%v"
)
cl /nologo /O2 /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /DRAV_VER_STR=%VER% /LD ^
   retroview.c retroview.def ^
   /Fe:build\RetroArtView.wlx64 /Fo:build\^
   /I..\retrocore\include ^
   /link /SUBSYSTEM:WINDOWS /MACHINE:X64 ^
   ..\retrocore\build\retrocore.lib ^
   kernel32.lib user32.lib gdi32.lib advapi32.lib shell32.lib comctl32.lib
if errorlevel 1 (
    echo [ERROR] Build failed.
    exit /b 1
)
echo.
echo [OK] Built build\RetroArtView.wlx64
endlocal
