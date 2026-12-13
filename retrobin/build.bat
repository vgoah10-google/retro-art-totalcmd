@echo off
REM Build the Yazi CLI renderer: retro_render.exe
REM Links RetroArtCore static library + zlib.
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
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /DRETRO_VER_STR=%VER% ^
   retro_render.cpp ^
   /Fe:build\retro_render.exe /Fo:build\^
   /I..\retrocore\include ^
   /link /SUBSYSTEM:CONSOLE /MACHINE:X64 ^
   ..\retrocore\build\retrocore.lib
if errorlevel 1 (
    echo [ERROR] Build failed.
    exit /b 1
)
echo.
echo [OK] Built build\retro_render.exe
endlocal
