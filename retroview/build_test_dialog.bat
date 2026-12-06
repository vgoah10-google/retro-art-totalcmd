@echo off
setlocal
set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build"
call "%VSDIR%\vcvars64.bat" >nul 2>&1
if not exist build mkdir build
cl /nologo /O2 /W3 /DUNICODE /D_UNICODE /EHsc test_settings_dialog.cpp /Fe:build\test_settings_dialog.exe /Fo:build\ /link /SUBSYSTEM:CONSOLE user32.lib gdi32.lib
if errorlevel 1 (echo [ERROR] build failed & exit /b 1)
echo [OK] Built build\test_settings_dialog.exe
endlocal
