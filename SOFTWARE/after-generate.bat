@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\AfterGenerate.ps1" -SoftwareRoot "%~dp0."
exit /b %errorlevel%
