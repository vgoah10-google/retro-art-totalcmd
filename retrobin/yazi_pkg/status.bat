@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0yazi_manage.ps1" -Action status %*
exit /b %errorlevel%
