@echo off
REM Build retrocore static library + probe with MSVC (x64).
setlocal
set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
call "%VSDIR%\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [ERROR] Could not initialize x64 build environment.
    exit /b 1
)
if not exist build mkdir build
call "%~dp0golden_defaults.bat"

REM retro_rip.cpp is RetroArtCore's OWN self-contained RIPscrip engine
REM (no external RIPlib dependency).  It reuses retrocore's embedded CP437
REM font for RIP text.
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   /c src\retro_core.cpp /Fo:build\retro_core.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_ansi.cpp /Fo:build\retro_ansi.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_gzip.cpp /Fo:build\retro_gzip.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_json.cpp /Fo:build\retro_json.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_dur.cpp /Fo:build\retro_dur.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_rip.cpp /Fo:build\retro_rip.obj /Iinclude /Isrc || exit /b 1
lib /nologo /out:build\retrocore.lib build\retro_core.obj build\retro_ansi.obj build\retro_gzip.obj build\retro_json.obj build\retro_dur.obj build\retro_rip.obj || exit /b 1
set "VER=1.6.0"
if exist "..\VERSION" (
    for /f "usebackq delims=" %%v in ("..\VERSION") do set "VER=%%v"
)
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /DRETRO_VER_STR=%VER% ^
   probe.cpp build\retrocore.lib /Fe:build\retro_probe.exe /Fo:build\probe.obj /Iinclude || exit /b 1
echo.
echo [OK] Built build\retrocore.lib and build\retro_probe.exe
endlocal
