@echo off

REM Clean up any existing build files
if exist build del /f /s /q build 1>nul

REM Run CMake to generate build files
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWAKA_WITH_TESTS=OFF -DWAKA_WITH_QT_GUI=OFF -DWAKA_WITH_CMDTOOL=ON

REM Build the project
cmake --build build --clean-first