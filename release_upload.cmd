@echo off
REM ---------------------------------------------------------------------
REM  Publish the Kotoba Battle installer and its update manifest (#370).
REM
REM  The game checks https://kaiwalens.org/downloads/kotoba_latest.json on
REM  startup and offers the download when the version there is newer than
REM  its own. It never installs anything itself - it opens the browser and
REM  lets the Inno setup do the job it already does.
REM
REM  Usage:  release_upload.cmd            -> bump, build, publish
REM          release_upload.cmd 7          -> force build number 7
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "DEPLOY_HOST=phelectronics"
set "WEB_ROOT=/var/www/kaiwalens.org/downloads"
set "BUILD_DIR=%~dp0build"

REM  Bump the build number FIRST, and commit it. Every published build then
REM  has a number that is unique, ordered, and traceable to a commit - and a
REM  release can never quietly reuse a version already on the server.
set "BUILD_FILE=%~dp0src\kaiwa_core\BUILD_NUMBER"
if not "%~1"=="" (
    echo ==^> Using build number %~1 as given
    >"%BUILD_FILE%" echo %~1
) else (
    echo ==^> Bumping the build number
    powershell -NoProfile -Command "$f='%BUILD_FILE%'; $n=0; if (Test-Path $f) { $n=[int]((Get-Content $f -First 1).Trim()) }; Set-Content -Path $f -Value ($n+1) -Encoding ascii"
    if errorlevel 1 goto :fail
)
for /f "usebackq delims=" %%b in ("%BUILD_FILE%") do set "BUILD_NUMBER=%%b"
for /f "usebackq delims=" %%v in ("%~dp0src\kaiwa_core\VERSION.txt") do set "BASE=%%v"
set "BASE=!BASE: =!"
set "BUILD_NUMBER=!BUILD_NUMBER: =!"
set "VERSION=!BASE!.!BUILD_NUMBER!"
set "SETUP=KotobaBattleInstaller-!VERSION!.exe"
echo     version !VERSION!

git -C "%~dp0." add "src/kaiwa_core/BUILD_NUMBER"
git -C "%~dp0." commit -q -m "Build !VERSION!"

echo.
echo ==^> Building the installer at !VERSION!
cmake -S "%~dp0." -B "%BUILD_DIR%" -DKAIWA_BUILD_NUMBER=!BUILD_NUMBER! >nul
if errorlevel 1 goto :fail
cmake --build "%BUILD_DIR%" --target BuildKotobaInstaller -j 12 >nul
if errorlevel 1 goto :fail

if not exist "%BUILD_DIR%\bin\%SETUP%" (
    echo ERROR: %BUILD_DIR%\bin\%SETUP% was not produced.
    exit /b 1
)
set "VERSION=!VERSION: =!"
set "SETUP=KotobaBattleInstaller-!VERSION!.exe"

if not exist "%BUILD_DIR%\bin\%SETUP%" (
    echo ERROR: %BUILD_DIR%\bin\%SETUP% not found.
    echo Build it first:  cmake --build build --target BuildKotobaInstaller
    exit /b 1
)

echo ==^> Checksumming %SETUP%
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$exe='%BUILD_DIR%\bin\%SETUP%';" ^
  "$h=(Get-FileHash $exe -Algorithm SHA256).Hash.ToLower();" ^
  "$m=[ordered]@{version='%VERSION%';" ^
  "  url='https://kaiwalens.org/downloads/%SETUP%';" ^
  "  sha256=$h; size_bytes=(Get-Item $exe).Length;" ^
  "  min_version='0.0.0'; notes='';" ^
  "  released=(Get-Date -Format s)};" ^
  "$enc=New-Object Text.UTF8Encoding($false);" ^
  "[IO.File]::WriteAllText('%BUILD_DIR%\kotoba_latest.json',($m|ConvertTo-Json),$enc);" ^
  "Write-Host ('sha256 ' + $h)"
if errorlevel 1 goto :fail

echo.
echo ==^> Uploading to %DEPLOY_HOST%:%WEB_ROOT%
ssh %DEPLOY_HOST% "mkdir -p %WEB_ROOT%"
if errorlevel 1 goto :fail

REM Installer first, manifest last: a client that reads the manifest must
REM never be pointed at a setup.exe that is still uploading.
scp "%BUILD_DIR%\bin\%SETUP%" %DEPLOY_HOST%:%WEB_ROOT%/%SETUP%.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\kotoba_latest.json" %DEPLOY_HOST%:%WEB_ROOT%/kotoba_latest.json.part
if errorlevel 1 goto :fail

ssh %DEPLOY_HOST% "set -e; cd %WEB_ROOT%; echo -n 'remote sha256: '; sha256sum %SETUP%.part | cut -d' ' -f1; mv %SETUP%.part %SETUP%; mv kotoba_latest.json.part kotoba_latest.json; chown www-data:www-data %SETUP% kotoba_latest.json; chmod 644 %SETUP% kotoba_latest.json; ls -lh %WEB_ROOT%"
if errorlevel 1 goto :fail

echo.
echo Published:
echo   https://kaiwalens.org/downloads/%SETUP%
echo   https://kaiwalens.org/downloads/kotoba_latest.json
exit /b 0

:fail
echo.
echo FAILED. Nothing was published (uploads land as .part first).
exit /b 1
