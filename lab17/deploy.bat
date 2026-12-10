@echo off
setlocal
cd /d "%~dp0"
if not exist env.bat (
  echo Copy env.example.bat to env.bat and set Qt, MinGW and CMake paths.
  exit /b 1
)
call env.bat
cmake -S . -B build\release-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=%QT_ROOT%" || exit /b 1
cmake --build build\release-mingw --parallel || exit /b 1
if exist dist\windows-stage rmdir /s /q dist\windows-stage
mkdir dist\windows-stage || exit /b 1
copy /y "build\release-mingw\PlatformDemo.exe" "dist\windows-stage\PlatformDemo.exe" >nul || exit /b 1
windeployqt --release --compiler-runtime --dir "dist\windows-stage" "dist\windows-stage\PlatformDemo.exe" || exit /b 1
for %%F in ("platforms\qwindows.dll" "imageformats\qsvg.dll" "iconengines\qsvgicon.dll") do if not exist "dist\windows-stage\%%~F" (
  echo Missing plugin: %%~F
  exit /b 1
)
if exist dist\windows rmdir /s /q dist\windows
move "dist\windows-stage" "dist\windows" >nul || exit /b 1
echo Run dist\windows\PlatformDemo.exe
