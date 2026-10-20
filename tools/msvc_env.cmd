@echo off
REM ---------------------------------------------------------------------
REM  Enter the MSVC x64 developer environment in the CALLING cmd session:
REM
REM      call "%~dp0tools\msvc_env.cmd" || exit /b 1
REM
REM  MSVC is the default Windows toolchain (docs/windows_build_decisions.md,
REM  004). The release and installer scripts run from plain cmd or
REM  PowerShell, so they enter the environment themselves, the way
REM  tools/msvc_build.ps1 does for PowerShell:
REM
REM    - MSYS2 leaves PATH first, so its python, cmake, ninja and DLLs are
REM      not picked up in place of the native ones (a release check run with
REM      MSYS2's python had no fontTools; a DLL audit with MSYS2 on PATH
REM      resolved what the payload lacked: 0.40.24);
REM    - then vcvars64.bat, from Visual Studio 2022 with the x64 C++ tools,
REM      as vswhere reports it; not VS 18, whose newer STL headers reject
REM      the 2022 cl.exe that build was configured with (STL1001);
REM    - then vcpkg: VCPKG_ROOT as it was set BEFORE vcvars64.bat, else
REM      build\vcpkg. vcvars64.bat points VCPKG_ROOT at Visual
REM      Studio's own vcpkg, which lacks the manifest's pinned baseline and
REM      is not the one build was configured with. The binary
REM      cache and downloads stay inside build, as msvc_build.ps1
REM      keeps them, so a reconfigure from either reuses the other's work.
REM
REM  No setlocal: the point is to change the caller's environment. Every
REM  variable of its own is _MSVC_* and cleared at the end.
REM ---------------------------------------------------------------------

for %%i in ("%~dp0..") do set "_MSVC_REPO=%%~fi"
set "_MSVC_VCPKG=%VCPKG_ROOT%"
set "_MSVC_INSTALLER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if not exist "%_MSVC_INSTALLER%\vswhere.exe" (
    echo ERROR: vswhere.exe not found. Install Visual Studio 2022 with the
    echo        Desktop development with C++ workload.
    goto :fail
)
set "_MSVC_VS="
for /f "usebackq delims=" %%i in (`"%_MSVC_INSTALLER%\vswhere.exe" -latest -version [17.0^,18.0^) -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "_MSVC_VS=%%i"
if not defined _MSVC_VS (
    echo ERROR: no Visual Studio 2022 with the x64 C++ tools was found.
    goto :fail
)

REM  PowerShell does the splitting: a PATH entry may hold "(x86)", which cmd
REM  cannot carry through a parenthesised block without delayed expansion,
REM  and this script must not turn that on for its caller.
for /f "usebackq delims=" %%p in (`powershell -NoProfile -Command "($env:PATH -split ';' | Where-Object { $_ -and $_ -notmatch 'msys64' }) -join ';'"`) do set "PATH=%%p"

REM  vcvars64.bat runs vswhere.exe by name, from PATH.
set "PATH=%_MSVC_INSTALLER%;%PATH%"
call "%_MSVC_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl.exe >nul 2>&1
if errorlevel 1 (
    echo ERROR: vcvars64.bat did not put cl.exe on PATH.
    goto :fail
)

set "VCPKG_ROOT=%_MSVC_VCPKG%"
if not defined VCPKG_ROOT set "VCPKG_ROOT=%_MSVC_REPO%\build\vcpkg"
if not exist "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" (
    echo ERROR: no bootstrapped vcpkg at %VCPKG_ROOT%.
    echo        Set VCPKG_ROOT; see docs/MSVC-BUILD.md.
    goto :fail
)
if not defined VCPKG_DEFAULT_BINARY_CACHE set "VCPKG_DEFAULT_BINARY_CACHE=%_MSVC_REPO%\build\vcpkg-cache"
if not defined VCPKG_DOWNLOADS set "VCPKG_DOWNLOADS=%_MSVC_REPO%\build\vcpkg-downloads"
if not exist "%VCPKG_DEFAULT_BINARY_CACHE%" mkdir "%VCPKG_DEFAULT_BINARY_CACHE%"
if not exist "%VCPKG_DOWNLOADS%" mkdir "%VCPKG_DOWNLOADS%"

set "_MSVC_REPO="
set "_MSVC_VCPKG="
set "_MSVC_INSTALLER="
set "_MSVC_VS="
exit /b 0

:fail
set "_MSVC_REPO="
set "_MSVC_VCPKG="
set "_MSVC_INSTALLER="
set "_MSVC_VS="
exit /b 1
