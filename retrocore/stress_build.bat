@echo off
REM Build stress_render.exe (crash reproduction harness).
setlocal
set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
call "%VSDIR%\vcvars64.bat" >nul 2>&1
if errorlevel 1 ( echo [ERROR] no MSVC & exit /b 1 )
if not exist build mkdir build
call "%~dp0golden_defaults.bat"
cl /nologo /O2 /W3 /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %GOLDEN_DEFINES% ^
   stress_render.cpp build\retrocore.lib /Fe:build\stress_render.exe /Fo:build\stress.obj ^
   /Iinclude /link /SUBSYSTEM:CONSOLE /MACHINE:X64 || exit /b 1
echo [OK] build\stress_render.exe
endlocal