@echo off
REM ---------------------------------------------------------------------
REM  Build the Windows installer, and nothing else (#360).
REM
REM  release_upload.cmd already builds these, but it also bumps the build
REM  number, COMMITS it, cuts a corpus and uploads to kaiwalens.org. That is
REM  the wrong tool for "I changed something, give me an installer to try":
REM  every such build would burn a release number and push to the server.
REM  This does the build half on its own.
REM
REM  Usage:  build_installers.cmd            -> a custom build, version .99999
REM          build_installers.cmd 7          -> force build number 7
REM
REM  WHY 99999 BY DEFAULT. A local build that took the last release tag's
REM  number (v<major>.<minor>.<n>, as a plain CMake configure does) would
REM  stamp the number of the LAST RELEASE - producing an installer that
REM  claims to be a published version and is not. 99999 is above anything CI
REM  will reach, so a custom build always outranks the release it was built
REM  from and the updater never offers to "upgrade" it backwards.
REM
REM  It builds with MSVC, the Windows release toolchain, in the msvc-full
REM  preset's tree, build-msvc-full (docs/windows_build_decisions.md, 004).
REM  installer/kaiwa.iss.in takes its payload from the configured binary
REM  directory, so the installer ships this tree's files and no other's.
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "ROOT=%~dp0"
set "BUILD_DIR=%ROOT%build-msvc-full"
set "BUILD_LOG=%BUILD_DIR%\installers.log"
set "INNO=%ProgramFiles(x86)%\Inno Setup 6"

if /I "%~1"=="--help" goto :usage
if /I "%~1"=="-h" goto :usage

set "BUILD_NUMBER=99999"
if not "%~1"=="" set "BUILD_NUMBER=%~1"

call "%ROOT%tools\msvc_env.cmd"
if errorlevel 1 exit /b 1

REM  Inno Setup is invoked by the CMake targets as a bare `ISCC.exe`, so it
REM  has to be on PATH. Adding the default location is friendlier than
REM  failing at the last step of a twenty-minute build.
where ISCC.exe >nul 2>&1
if errorlevel 1 if exist "%INNO%\ISCC.exe" set "PATH=%INNO%;%PATH%"
where ISCC.exe >nul 2>&1
if errorlevel 1 (
    echo ERROR: ISCC.exe is not on PATH and was not at
    REM  !INNO!, not %%INNO%%: the path contains "(x86)", and cmd expands
    REM  %%VAR%% while PARSING the block, so that ")" closes the if early and
    REM  the script dies with "\Inno was unexpected at this time". Delayed
    REM  expansion happens after parsing, where the parenthesis is just text.
    echo        !INNO!
    echo        Install Inno Setup 6, or add it to PATH.
    exit /b 1
)

for /f "usebackq delims=" %%v in ("%ROOT%src\kaiwa_core\VERSION.txt") do set "BASE=%%v"
set "BASE=!BASE: =!"
set "VERSION=!BASE!.!BUILD_NUMBER!"
set "APPSETUP=KaiwaLensInstaller-!VERSION!.exe"

echo ==^> Version !VERSION!
if "%~1"=="" echo     ^(custom build; pass a number to override^)

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

REM  A fresh tree takes the preset: its toolchain file, vcpkg triplet and
REM  options are what make it the MSVC build. After that a plain configure
REM  keeps them and changes only the build number.
if not exist "%BUILD_DIR%\CMakeCache.txt" (
    echo ==^> Configuring the msvc-full preset
    cmake --preset msvc-full >"%BUILD_LOG%" 2>&1
    if errorlevel 1 (
        echo.
        echo CMake configure failed. Full log: %BUILD_LOG%
        powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 25"
        goto :fail
    )
)

echo ==^> Configuring
cmake -S "%ROOT%." -B "%BUILD_DIR%" -DKAIWA_BUILD_NUMBER=!BUILD_NUMBER! >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo CMake configure failed. Full log: %BUILD_LOG%
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 25"
    goto :fail
)

REM  The models are not a dependency of BuildInstaller, but kaiwa.iss.in
REM  lists build\bin\models\* with NO skipifsourcedoesntexist - deliberately,
REM  since an installer without them yields an app that silently cannot OCR
REM  (#294). Without this step that guard fires at the very end of the build.
echo ==^> Fetching OCR models
cmake --build "%BUILD_DIR%" --target PaddleOCRModels >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo Model fetch failed. The KaiwaLens installer cannot be built without
    echo the PP-OCR models. Full log: %BUILD_LOG%
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 20"
    goto :fail
)

echo ==^> Building the installer
cmake --build "%BUILD_DIR%" --target BuildInstaller >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo Build failed. Full log: %BUILD_LOG%
    REM  No pipes: the escaping cmd needs is not the escaping PowerShell
    REM  needs when this script is invoked from a PS prompt.
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 20"
    goto :fail
)

REM  Same DLL check the release script gates on. A local installer that
REM  that is missing a runtime DLL behaves exactly like the released one did:
REM  fine here, dead on any machine without the same DLLs installed.
echo ==^> Checking the shipped DLL set
python "%ROOT%tools\check_shipped_dlls.py" "%BUILD_DIR%"
if errorlevel 1 (
    echo.
    echo The installer would ship an application that cannot start.
    goto :fail
)

REM  Named explicitly rather than globbed. A stale installer from an earlier
REM  version sitting in bin\ would otherwise pass for this one's output.
if not exist "%BUILD_DIR%\bin\!APPSETUP!" (
    echo ERROR: %BUILD_DIR%\bin\!APPSETUP! was not produced.
    goto :fail
)

echo.
echo ==^> Done
powershell -NoProfile -Command ^
  "foreach ($n in @('!APPSETUP!')) {" ^
  "  $f = Get-Item ('%BUILD_DIR%\bin\' + $n);" ^
  "  '{0,14:N0} bytes  {1}' -f $f.Length, $f.FullName }"
exit /b 0

:usage
echo Build the Windows installer at a custom version.
echo.
echo   build_installers.cmd          version ^<major.minor^>.99999
echo   build_installers.cmd 7        version ^<major.minor^>.7
echo.
echo Neither form takes a build number, tags git, or touches kaiwalens.org - use
echo release_upload.cmd to publish.
exit /b 0

:fail
echo.
echo FAILED. Nothing was installed or published.
if exist "%BUILD_LOG%" echo Build log: %BUILD_LOG%
exit /b 1
