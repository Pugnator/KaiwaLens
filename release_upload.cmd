@echo off
REM ---------------------------------------------------------------------
REM  Publish the Kotoba Battle installer and its update manifest (#370).
REM
REM  The game checks https://kaiwalens.org/downloads/kotoba_latest.json on
REM  startup and offers the download when the version there is newer than
REM  its own. It never installs anything itself - it opens the browser and
REM  lets the Inno setup do the job it already does.
REM
REM  Usage:  release_upload.cmd            -> version from VERSION.txt
REM          release_upload.cmd 0.41.0     -> explicit version
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "DEPLOY_HOST=phelectronics"
set "WEB_ROOT=/var/www/kaiwalens.org/downloads"
set "BUILD_DIR=%~dp0build"

if not "%~1"=="" (
    set "VERSION=%~1"
) else (
    for /f "usebackq delims=" %%v in ("%~dp0src\kaiwa_core\VERSION.txt") do set "VERSION=%%v"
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
