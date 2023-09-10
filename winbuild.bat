@echo off

REM Clean up any existing build files
if exist build del /f /s /q build 1>nul
if exist build rmdir /s /q build

REM Run CMake to generate build files
cmake -B build -G "MinGW Makefiles" -DDEBUG_ENABLE=0

REM Build the project
cmake --build build --clean-first