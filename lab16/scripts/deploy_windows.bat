@echo off
setlocal
cd /d "%~dp0.."
if not exist env.bat (
  echo Copy env.example.bat to env.bat and set the Qt/MinGW/CMake paths.
  exit /b 1
)
call env.bat
where cmake >nul 2>nul || exit /b 1
where mingw32-make >nul 2>nul || exit /b 1
where windeployqt >nul 2>nul || exit /b 1
cmake -S . -B build\release-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%QT_ROOT%" || exit /b 1
cmake --build build\release-mingw --parallel || exit /b 1
if exist dist\windows-stage rmdir /s /q dist\windows-stage
mkdir dist\windows-stage || exit /b 1
copy /y "build\release-mingw\DeployDemo.exe" "dist\windows-stage\DeployDemo.exe" >nul || exit /b 1
windeployqt --release --compiler-runtime --dir "dist\windows-stage" "dist\windows-stage\DeployDemo.exe" || exit /b 1
for %%F in ("platforms\qwindows.dll" "sqldrivers\qsqlite.dll" "imageformats\qsvg.dll" "iconengines\qsvgicon.dll" "tls\qschannelbackend.dll") do if not exist "dist\windows-stage\%%~F" (
  echo Missing plugin: %%~F
  exit /b 1
)
if exist dist\windows rmdir /s /q dist\windows
move "dist\windows-stage" "dist\windows" >nul || exit /b 1
echo Run dist\windows\DeployDemo.exe
