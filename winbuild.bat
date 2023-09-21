@echo off

REM Clean up any existing build files
if exist build del /f /s /q build 1>nul

REM Run CMake to generate build files
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug -DWAKA_WITH_TESTS=ON -DWITH_QT_GUI=OFF -DWITH_CMDTOOL=ON

REM Build the project
cmake --build build --clean-first