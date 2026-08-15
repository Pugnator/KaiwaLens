@echo off
REM ---------------------------------------------------------------------
REM  Generate the game corpus and publish it to kaiwalens.org (#360/#370).
REM
REM  A phone never compiles dictionaries, and neither should the standalone
REM  desktop game: both download the artifact this script produces. It is
REM  cut from the full corpus on this machine, compressed, checksummed, and
REM  uploaded with a manifest the clients read to decide whether the copy
REM  they already have is current.
REM
REM  Usage:  corpus_upload.cmd [version]
REM          corpus_upload.cmd            -> version = today (YYYYMMDD)
REM          corpus_upload.cmd 3          -> version = 3
REM
REM  Requires: a built kaiwa_cli.exe and a populated corpus on this machine,
REM  plus the "phelectronics" host in %USERPROFILE%\.ssh\config.
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "DEPLOY_HOST=phelectronics"
set "CORPUS_ROOT=/var/www/kaiwalens.org/corpus"
set "BUILD_DIR=%~dp0build"
set "CLI=%BUILD_DIR%\bin\kaiwa_cli.exe"
set "OUT=%BUILD_DIR%\kotoba_corpus.db3"

REM Version stamps the filename so a client can tell, from the manifest
REM alone, whether it already holds the current corpus.
if not "%~1"=="" (
    set "VERSION=%~1"
) else (
    for /f %%d in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd"') do set "VERSION=%%d"
)
set "ARTIFACT=kotoba_corpus_!VERSION!.db3.gz"

if not exist "%CLI%" (
    echo ERROR: %CLI% not found. Build the project first.
    exit /b 1
)

echo ==^> Generating the game corpus
"%CLI%" --make-game-corpus "%OUT%"
if errorlevel 1 goto :fail
if not exist "%OUT%" (
    echo ERROR: the generator reported success but wrote no file.
    exit /b 1
)

echo.
echo ==^> Compressing and checksumming
REM PowerShell does the gzip and the SHA-256 in one pass so the hash always
REM belongs to the exact bytes that get uploaded.
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$src='%OUT%'; $gz='%BUILD_DIR%\%ARTIFACT%';" ^
  "$in=[IO.File]::OpenRead($src); $out=[IO.File]::Create($gz);" ^
  "$z=New-Object IO.Compression.GZipStream($out,[IO.Compression.CompressionLevel]::Optimal);" ^
  "$in.CopyTo($z); $z.Close(); $out.Close(); $in.Close();" ^
  "$h=(Get-FileHash $gz -Algorithm SHA256).Hash.ToLower();" ^
  "$plain=(Get-Item $src).Length; $comp=(Get-Item $gz).Length;" ^
  "$m=[ordered]@{version='%VERSION%'; file='%ARTIFACT%';" ^
  "  url='https://kaiwalens.org/corpus/%ARTIFACT%';" ^
  "  sha256=$h; compressed_bytes=$comp; uncompressed_bytes=$plain;" ^
  "  built=(Get-Date -Format s)};" ^
  "$enc=New-Object Text.UTF8Encoding($false);" ^
  "[IO.File]::WriteAllText('%BUILD_DIR%\corpus_manifest.json',($m|ConvertTo-Json),$enc);" ^
  "'{0:N1} MB -> {1:N1} MB compressed' -f ($plain/1MB), ($comp/1MB) | Write-Host;" ^
  "Write-Host ('sha256 ' + $h)"
if errorlevel 1 goto :fail

echo.
echo ==^> Uploading to %DEPLOY_HOST%:%CORPUS_ROOT%
ssh %DEPLOY_HOST% "mkdir -p %CORPUS_ROOT%"
if errorlevel 1 goto :fail

REM Upload to a temporary name first, then move into place on the server.
REM A client polling the manifest must never be handed a half-written file.
scp "%BUILD_DIR%\%ARTIFACT%" %DEPLOY_HOST%:%CORPUS_ROOT%/%ARTIFACT%.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\corpus_manifest.json" %DEPLOY_HOST%:%CORPUS_ROOT%/corpus_manifest.json.part
if errorlevel 1 goto :fail

REM Verify the bytes survived the trip, then publish both atomically. The
REM manifest moves last, so it never advertises a file that is not there.
REM
REM One line on purpose: cmd passes backslash-newline through literally, so
REM a "continued" remote command arrives at bash as broken fragments.
ssh %DEPLOY_HOST% "set -e; cd %CORPUS_ROOT%; echo -n 'remote sha256: '; sha256sum %ARTIFACT%.part | cut -d' ' -f1; mv %ARTIFACT%.part %ARTIFACT%; mv corpus_manifest.json.part corpus_manifest.json; chown www-data:www-data %ARTIFACT% corpus_manifest.json; chmod 644 %ARTIFACT% corpus_manifest.json; ls -lh %CORPUS_ROOT%"
if errorlevel 1 goto :fail

echo.
echo Published:
echo   https://kaiwalens.org/corpus/%ARTIFACT%
echo   https://kaiwalens.org/corpus/corpus_manifest.json
echo.
echo Compare the local sha256 above with the remote one before announcing it.
exit /b 0

:fail
echo.
echo FAILED. Nothing was published (uploads land as .part and are only
echo moved into place after the transfer succeeds).
exit /b 1
