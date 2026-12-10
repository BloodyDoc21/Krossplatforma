@echo off
rem Copy this to env.bat and put your own Qt and compiler paths below.
set "QT_ROOT=C:\Qt\6.8.3\mingw_64"
set "MINGW_ROOT=C:\Qt\Tools\mingw1310_64"
set "CMAKE_ROOT=C:\Qt\Tools\CMake_64"
set "PATH=%QT_ROOT%\bin;%MINGW_ROOT%\bin;%CMAKE_ROOT%\bin;%PATH%"
