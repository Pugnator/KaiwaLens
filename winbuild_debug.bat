@echo off

REM Clean up any existing build files
if exist build del /f /s /q build 1>nul

REM Run CMake to generate build files
cmake -B build -G Ninja -DKAIWA_LENS_WITH_QT_GUI=OFF -DKAIWA_LENS_WITH_CMDTOOL=OFF

REM Build the project
cmake --build build --config debug