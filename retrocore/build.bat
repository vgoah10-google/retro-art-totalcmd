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

REM --- RIPlib backend (RIPscrip renderer) ---------------------------------
REM retro_rip.cpp hosts RIPlib, a complete spec-accurate RIPscrip engine in
REM portable C99.  Build its static lib once (CMake + MSVC) if absent, then
REM fold it into retrocore.lib so consumers get the RIP symbols for free.
set "RIPLIB_DIR=%~dp0..\riplib"
set "RIPLIB_LIB=%RIPLIB_DIR%\build\Release\riplib.lib"
if not exist "%RIPLIB_LIB%" (
    echo [build] riplib.lib not found - configuring + building RIPlib...
    cmake -S "%RIPLIB_DIR%" -B "%RIPLIB_DIR%\build" -G "Visual Studio 17 2022" -A x64 -DRIPLIB_INSTALL=OFF -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded || exit /b 1
    cmake --build "%RIPLIB_DIR%\build" --config Release --target riplib || exit /b 1
)
if not exist "%RIPLIB_LIB%" (
    echo [ERROR] RIPlib static lib missing: %RIPLIB_LIB%
    exit /b 1
)
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   /c src\retro_core.cpp /Fo:build\retro_core.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   /c src\retro_ansi.cpp /Fo:build\retro_ansi.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_gzip.cpp /Fo:build\retro_gzip.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   /c src\retro_json.cpp /Fo:build\retro_json.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   /c src\retro_dur.cpp /Fo:build\retro_dur.obj /Iinclude /Isrc || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   /c src\retro_rip.cpp /Fo:build\retro_rip.obj /Iinclude /Isrc /I"%RIPLIB_DIR%\include" || exit /b 1
lib /nologo /out:build\retrocore.lib build\retro_core.obj build\retro_ansi.obj build\retro_gzip.obj build\retro_json.obj build\retro_dur.obj build\retro_rip.obj "%RIPLIB_LIB%" || exit /b 1
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
   probe.cpp build\retrocore.lib /Fe:build\retro_probe.exe /Fo:build\probe.obj /Iinclude || exit /b 1
echo.
echo [OK] Built build\retrocore.lib and build\retro_probe.exe
endlocal
