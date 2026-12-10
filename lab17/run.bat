@echo off
setlocal
cd /d "%~dp0"
if not exist env.bat exit /b 1
call env.bat
start "" "build\release-mingw\PlatformDemo.exe"
