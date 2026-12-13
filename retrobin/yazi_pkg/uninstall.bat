@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0yazi_manage.ps1" -Action uninstall %*
exit /b %errorlevel%
