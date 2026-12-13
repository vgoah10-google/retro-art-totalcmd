@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0yazi_manage.ps1" -Action install %*
exit /b %errorlevel%
