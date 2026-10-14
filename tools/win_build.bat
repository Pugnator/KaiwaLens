@echo off
REM  The developer build: MSVC, the msvc-full preset, in build-msvc-full
REM  (docs/windows_build_decisions.md, 004). tools\msvc_build.ps1 enters the
REM  Visual Studio environment and builds the app and the CLI; arguments pass
REM  through, so `tools/win_build.bat -Configure` reconfigures first.
REM
REM  It no longer deletes the tree before building, as the GCC version of
REM  this script did: build-msvc-full holds vcpkg's binary cache, and a
REM  clean start rebuilds every dependency. The GCC build is
REM  `cmake --preset ucrt64` from an MSYS2 UCRT64 environment.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0msvc_build.ps1" %*
