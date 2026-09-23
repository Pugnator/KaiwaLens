@echo off
REM ---------------------------------------------------------------------
REM  Publish a KaiwaLens release to kaiwalens.org (#360/#370).
REM
REM  One command, everything a release consists of:
REM    - bump the build number and COMMIT it, so the version on the server
REM      always corresponds to a commit and can never be reused
REM    - build BOTH installers at that version (the game and the OCR app)
REM    - cut both corpora - the game's trim and the reader's whole
REM      corpus - compress and checksum each
REM    - upload both installers, both corpora and their manifests
REM
REM  The clients read the manifests: each app checks its own on startup
REM  (kotoba_latest.json / kaiwa_latest.json), downloads the installer it
REM  names, verifies the sha256 and hands off to a silent install; the
REM  game and the phone read corpus_manifest.json, and KaiwaLens reads
REM  kaiwa_corpus_manifest.json, to get a corpus without compiling one.
REM
REM  The two corpora are different artifacts on purpose. The game's is
REM  trimmed to what the games read (~195 MB); the reader queries what
REM  that trim removes, so its corpus is the whole thing (871 MB, 277 MB
REM  compressed). Both are published separately from the application under
REM  CC BY-SA 4.0 with attribution - see THIRD-PARTY-NOTICES.md, which is
REM  what makes offering them at all permissible.
REM
REM  Usage:  release_upload.cmd                    -> bump, build, publish all
REM          release_upload.cmd 7                  -> force build number 7
REM          release_upload.cmd 7 nocorpus         -> skip both corpora
REM          release_upload.cmd 7 noreadercorpus   -> skip the 277 MB one
REM
REM  noreadercorpus is the routine case: the reader's corpus changes only
REM  when the dictionaries are rebuilt, and re-uploading 277 MB with every
REM  installer fix is a quarter of an hour spent publishing a file that is
REM  already there.
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "DEPLOY_HOST=phelectronics"
set "DOWNLOAD_ROOT=/var/www/kaiwalens.org/downloads"
set "CORPUS_ROOT=/var/www/kaiwalens.org/corpus"
set "BUILD_DIR=%~dp0build"
set "CLI=%BUILD_DIR%\bin\kaiwa_cli.exe"
set "WITH_CORPUS=1"
set "WITH_READER_CORPUS=1"
if /I "%~2"=="nocorpus" set "WITH_CORPUS=0"
if /I "%~2"=="nocorpus" set "WITH_READER_CORPUS=0"
if /I "%~2"=="noreadercorpus" set "WITH_READER_CORPUS=0"

REM  Bump first, and commit. A release that fails later has still burned a
REM  number, which is the right trade: numbers are cheap, and a version
REM  that was ever built must never be handed out twice.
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
set "APPSETUP=KaiwaLensInstaller-!VERSION!.exe"
echo     version !VERSION!

git -C "%~dp0." add "src/kaiwa_core/BUILD_NUMBER"
git -C "%~dp0." commit -q -m "Build !VERSION!"

echo.
echo ==^> Building the installer at !VERSION!
REM  Output goes to a log rather than nul: swallowing it meant a failed
REM  build printed only stray warnings and "FAILED", with the actual error
REM  discarded. Quiet on success, and on failure say where to look and
REM  show the end of it.
set "BUILD_LOG=%BUILD_DIR%\release_build.log"
cmake -S "%~dp0." -B "%BUILD_DIR%" -DKAIWA_BUILD_NUMBER=!BUILD_NUMBER! >"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo CMake configure failed. Full log: %BUILD_LOG%
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 25"
    goto :fail
)
REM  Both shells ship from one release: they share kaiwa_core, so a
REM  version that exists for one and not the other is a corpus/API skew
REM  waiting to happen.
cmake --build "%BUILD_DIR%" --target BuildKotobaInstaller BuildInstaller -j 12 >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo Build failed. Full log: %BUILD_LOG%
    REM  No pipes here: the escaping that cmd needs is not the escaping
    REM  PowerShell needs when this script is invoked from a PS prompt.
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 20"
    goto :fail
)
if not exist "%BUILD_DIR%\bin\%SETUP%" (
    echo ERROR: %BUILD_DIR%\bin\%SETUP% was not produced.
    exit /b 1
)
if not exist "%BUILD_DIR%\bin\%APPSETUP%" (
    echo ERROR: %BUILD_DIR%\bin\%APPSETUP% was not produced.
    exit /b 1
)

REM  Refuse to publish a build whose DLLs are not all in build\bin.
REM
REM  0.40.24 shipped a game that would not start: libcurl imports
REM  libbrotlidec and three more, none of which were being copied. It got
REM  through every check because this machine has MSYS2 on PATH, so the
REM  binaries resolved locally and even a launch test passed. The installers
REM  package build\bin\*.dll, so what is missing there is missing for the
REM  user and the application does not start at all.
REM
REM  The checker walks the import graph against build\bin alone and never
REM  consults PATH, which is the only way to see this from a dev machine.
echo ==^> Checking the shipped DLL set
python "%~dp0tools\check_shipped_dlls.py" "%BUILD_DIR%"
if errorlevel 1 (
    echo.
    echo Refusing to publish: the list above is missing from build\bin and
    echo the installers would ship an application that cannot start.
    echo Add them to UCRT64_RUNTIME_DLLS in CMakeLists.txt.
    goto :fail
)

echo ==^> Checksumming the installers
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$enc=New-Object Text.UTF8Encoding($false);" ^
  "foreach ($p in @(@{exe='%SETUP%'; man='kotoba_latest.json'}," ^
  "                 @{exe='%APPSETUP%'; man='kaiwa_latest.json'})) {" ^
  "  $exe='%BUILD_DIR%\bin\' + $p.exe;" ^
  "  $h=(Get-FileHash $exe -Algorithm SHA256).Hash.ToLower();" ^
  "  $m=[ordered]@{version='!VERSION!';" ^
  "    url=('https://kaiwalens.org/downloads/' + $p.exe);" ^
  "    sha256=$h; size_bytes=(Get-Item $exe).Length;" ^
  "    min_version='0.0.0'; notes='';" ^
  "    released=(Get-Date -Format s)};" ^
  "  [IO.File]::WriteAllText(('%BUILD_DIR%\' + $p.man),($m|ConvertTo-Json),$enc);" ^
  "  Write-Host ('    ' + $p.exe + ' sha256 ' + $h) }"
if errorlevel 1 goto :fail

set "ARTIFACT="
if "%WITH_CORPUS%"=="1" (
    if not exist "%CLI%" (
        echo ERROR: %CLI% not found - cannot cut a corpus.
        exit /b 1
    )
    echo.
    echo ==^> Generating the game corpus
    "%CLI%" --make-game-corpus "%BUILD_DIR%\kotoba_corpus.db3"
    if errorlevel 1 (
        echo Corpus generation failed - is the full corpus present on this machine?
        goto :fail
    )

    for /f %%d in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd"') do set "CORPUS_VERSION=%%d"
    set "ARTIFACT=kotoba_corpus_!CORPUS_VERSION!.db3.gz"

    echo ==^> Compressing and checksumming the corpus
    powershell -NoProfile -ExecutionPolicy Bypass -Command ^
      "$ErrorActionPreference='Stop';" ^
      "$src='%BUILD_DIR%\kotoba_corpus.db3'; $gz='%BUILD_DIR%\!ARTIFACT!';" ^
      "$in=[IO.File]::OpenRead($src); $out=[IO.File]::Create($gz);" ^
      "$z=New-Object IO.Compression.GZipStream($out,[IO.Compression.CompressionLevel]::Optimal);" ^
      "$in.CopyTo($z); $z.Close(); $out.Close(); $in.Close();" ^
      "$h=(Get-FileHash $gz -Algorithm SHA256).Hash.ToLower();" ^
      "$plain=(Get-Item $src).Length; $comp=(Get-Item $gz).Length;" ^
      "$m=[ordered]@{version='!CORPUS_VERSION!'; file='!ARTIFACT!';" ^
      "  url='https://kaiwalens.org/corpus/!ARTIFACT!';" ^
      "  sha256=$h; compressed_bytes=$comp; uncompressed_bytes=$plain;" ^
      "  built=(Get-Date -Format s)};" ^
      "$enc=New-Object Text.UTF8Encoding($false);" ^
      "[IO.File]::WriteAllText('%BUILD_DIR%\corpus_manifest.json',($m|ConvertTo-Json),$enc);" ^
      "'    {0:N1} MB -> {1:N1} MB compressed' -f ($plain/1MB), ($comp/1MB) | Write-Host;" ^
      "Write-Host ('    corpus sha256 ' + $h)"
    if errorlevel 1 goto :fail
)

set "READER_ARTIFACT="
if "%WITH_READER_CORPUS%"=="1" (
    if not exist "%CLI%" (
        echo ERROR: %CLI% not found - cannot cut a corpus.
        exit /b 1
    )
    echo.
    echo ==^> Generating the reader corpus
    REM  No trimming: the reader queries every table the game trimmer cuts,
    REM  so this is a verified snapshot of this machine's corpus. It refuses
    REM  rather than publishing when a dictionary is missing here - that is
    REM  the whole point of the step, since a corpus published short of
    REM  UniDic silently degrades every install that downloads it.
    "%CLI%" --make-reader-corpus "%BUILD_DIR%\kaiwa_corpus.db3"
    if errorlevel 1 (
        echo Reader corpus generation failed - see the message above.
        goto :fail
    )

    for /f %%d in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd"') do set "READER_VERSION=%%d"
    set "READER_ARTIFACT=kaiwa_corpus_!READER_VERSION!.db3.gz"

    echo ==^> Compressing and checksumming the reader corpus ^(this takes a minute^)
    powershell -NoProfile -ExecutionPolicy Bypass -Command ^
      "$ErrorActionPreference='Stop';" ^
      "$src='%BUILD_DIR%\kaiwa_corpus.db3'; $gz='%BUILD_DIR%\!READER_ARTIFACT!';" ^
      "$in=[IO.File]::OpenRead($src); $out=[IO.File]::Create($gz);" ^
      "$z=New-Object IO.Compression.GZipStream($out,[IO.Compression.CompressionLevel]::Optimal);" ^
      "$in.CopyTo($z); $z.Close(); $out.Close(); $in.Close();" ^
      "$h=(Get-FileHash $gz -Algorithm SHA256).Hash.ToLower();" ^
      "$plain=(Get-Item $src).Length; $comp=(Get-Item $gz).Length;" ^
      "$m=[ordered]@{version='!READER_VERSION!'; file='!READER_ARTIFACT!';" ^
      "  url='https://kaiwalens.org/corpus/!READER_ARTIFACT!';" ^
      "  sha256=$h; compressed_bytes=$comp; uncompressed_bytes=$plain;" ^
      "  licence='CC BY-SA 4.0 - see LICENSE.txt beside this manifest';" ^
      "  built=(Get-Date -Format s)};" ^
      "$enc=New-Object Text.UTF8Encoding($false);" ^
      "[IO.File]::WriteAllText('%BUILD_DIR%\kaiwa_corpus_manifest.json',($m|ConvertTo-Json),$enc);" ^
      "'    {0:N1} MB -> {1:N1} MB compressed' -f ($plain/1MB), ($comp/1MB) | Write-Host;" ^
      "Write-Host ('    reader corpus sha256 ' + $h)"
    if errorlevel 1 goto :fail
)

echo.
echo ==^> Uploading to %DEPLOY_HOST%
ssh %DEPLOY_HOST% "mkdir -p %DOWNLOAD_ROOT% %CORPUS_ROOT%"
if errorlevel 1 goto :fail

REM  Payloads first as .part, manifests last: a client polling a manifest
REM  must never be pointed at a file that is still uploading.
scp "%BUILD_DIR%\bin\%SETUP%" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/%SETUP%.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\bin\%APPSETUP%" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/%APPSETUP%.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\kotoba_latest.json" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/kotoba_latest.json.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\kaiwa_latest.json" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/kaiwa_latest.json.part
if errorlevel 1 goto :fail

if "%WITH_CORPUS%"=="1" (
    scp "%BUILD_DIR%\!ARTIFACT!" %DEPLOY_HOST%:%CORPUS_ROOT%/!ARTIFACT!.part
    if errorlevel 1 goto :fail
    scp "%BUILD_DIR%\corpus_manifest.json" %DEPLOY_HOST%:%CORPUS_ROOT%/corpus_manifest.json.part
    if errorlevel 1 goto :fail
)

if "%WITH_READER_CORPUS%"=="1" (
    scp "%BUILD_DIR%\!READER_ARTIFACT!" %DEPLOY_HOST%:%CORPUS_ROOT%/!READER_ARTIFACT!.part
    if errorlevel 1 goto :fail
    scp "%BUILD_DIR%\kaiwa_corpus_manifest.json" %DEPLOY_HOST%:%CORPUS_ROOT%/kaiwa_corpus_manifest.json.part
    if errorlevel 1 goto :fail
)

REM  The attribution the corpora are published under. Uploaded with them
REM  rather than assumed: CC BY-SA requires the licence to travel WITH the
REM  work, and a notice that lives only in the source tree does not.
scp "%~dp0installer\CORPUS-LICENSE.txt" %DEPLOY_HOST%:%CORPUS_ROOT%/LICENSE.txt.part
if errorlevel 1 goto :fail

echo ==^> Verifying and publishing
ssh %DEPLOY_HOST% "set -e; cd %DOWNLOAD_ROOT%; echo -n '    game remote sha256: '; sha256sum %SETUP%.part | cut -d' ' -f1; echo -n '    app  remote sha256: '; sha256sum %APPSETUP%.part | cut -d' ' -f1; mv %SETUP%.part %SETUP%; mv %APPSETUP%.part %APPSETUP%; mv kotoba_latest.json.part kotoba_latest.json; mv kaiwa_latest.json.part kaiwa_latest.json; chown www-data:www-data %SETUP% %APPSETUP% kotoba_latest.json kaiwa_latest.json; chmod 644 %SETUP% %APPSETUP% kotoba_latest.json kaiwa_latest.json"
if errorlevel 1 goto :fail

if "%WITH_CORPUS%"=="1" (
    ssh %DEPLOY_HOST% "set -e; cd %CORPUS_ROOT%; echo -n '    corpus remote sha256: '; sha256sum !ARTIFACT!.part | cut -d' ' -f1; mv !ARTIFACT!.part !ARTIFACT!; mv corpus_manifest.json.part corpus_manifest.json; chown www-data:www-data !ARTIFACT! corpus_manifest.json; chmod 644 !ARTIFACT! corpus_manifest.json"
    if errorlevel 1 goto :fail
)

if "%WITH_READER_CORPUS%"=="1" (
    ssh %DEPLOY_HOST% "set -e; cd %CORPUS_ROOT%; echo -n '    reader corpus remote sha256: '; sha256sum !READER_ARTIFACT!.part | cut -d' ' -f1; mv !READER_ARTIFACT!.part !READER_ARTIFACT!; mv kaiwa_corpus_manifest.json.part kaiwa_corpus_manifest.json; chown www-data:www-data !READER_ARTIFACT! kaiwa_corpus_manifest.json; chmod 644 !READER_ARTIFACT! kaiwa_corpus_manifest.json"
    if errorlevel 1 goto :fail
)

ssh %DEPLOY_HOST% "set -e; cd %CORPUS_ROOT%; mv LICENSE.txt.part LICENSE.txt; chown www-data:www-data LICENSE.txt; chmod 644 LICENSE.txt"
if errorlevel 1 goto :fail

REM  Outdated artifacts go AFTER the new ones are live: the manifests
REM  already point at the fresh files, so nothing a client can be reading
REM  is removed. Only the currently published installer and corpus stay;
REM  stale .part leftovers from failed runs go too. A cleanup hiccup must
REM  not fail a release that has already been published.
REM  Compatibility path for copies already in the field.
REM
REM  basic_settings.yml shipped update.url as /update/latest.json from the
REM  commit that added it, and that path never existed - so the update check
REM  404'd on every install and no released version was ever discoverable.
REM  Fixed in the client, but an installed copy runs the OLD binary: it reads
REM  the dead URL with old code and so can never reach the release carrying
REM  its own fix. Serving the manifest there too is the only way to break
REM  that circle.
REM
REM  A symlink, not a copy, so it cannot go stale against the real manifest.
REM  Removable once the field has rolled over onto builds >= 0.40.24, which
REM  read /downloads/kaiwa_latest.json directly.
echo ==^> Publishing the legacy /update/latest.json alias
ssh %DEPLOY_HOST% "set -e; mkdir -p /var/www/kaiwalens.org/update; ln -sfn %DOWNLOAD_ROOT%/kaiwa_latest.json /var/www/kaiwalens.org/update/latest.json; chown -h www-data:www-data /var/www/kaiwalens.org/update/latest.json"
if errorlevel 1 echo     WARNING: legacy update alias not published - installs older than 0.40.24 will not see this release.

echo ==^> Removing outdated artifacts
REM  -not, never "!": with EnableDelayedExpansion cmd EATS a lone ! in
REM  the command line, which turned "delete everything EXCEPT the new
REM  installer" into "delete exactly the new installer" - the 0.40.12
REM  release published a manifest pointing at a file this line had just
REM  removed.
ssh %DEPLOY_HOST% "cd %DOWNLOAD_ROOT% && find . -maxdepth 1 -name 'KotobaBattleInstaller-*.exe' -not -name '%SETUP%' -delete; find . -maxdepth 1 -name 'KaiwaLensInstaller-*.exe' -not -name '%APPSETUP%' -delete; rm -f KotobaBattleInstaller-*.exe.part KaiwaLensInstaller-*.exe.part"
if errorlevel 1 echo     WARNING: server installer cleanup failed - old files remain.
if "%WITH_CORPUS%"=="1" (
    REM  Corpus cleanup only when a corpus was published this run: on a
    REM  nocorpus release the live manifest still points at an older
    REM  artifact, and deleting it would strand every client.
    ssh %DEPLOY_HOST% "cd %CORPUS_ROOT% && find . -maxdepth 1 -name 'kotoba_corpus_*.db3.gz' -not -name '!ARTIFACT!' -delete; rm -f kotoba_corpus_*.db3.gz.part"
    if errorlevel 1 echo     WARNING: server corpus cleanup failed - old files remain.
)
if "%WITH_READER_CORPUS%"=="1" (
    ssh %DEPLOY_HOST% "cd %CORPUS_ROOT% && find . -maxdepth 1 -name 'kaiwa_corpus_*.db3.gz' -not -name '!READER_ARTIFACT!' -delete; rm -f kaiwa_corpus_*.db3.gz.part"
    if errorlevel 1 echo     WARNING: server reader-corpus cleanup failed - old files remain.
)
for %%f in ("%BUILD_DIR%\bin\KotobaBattleInstaller-*.exe") do (
    if /I not "%%~nxf"=="%SETUP%" del "%%f"
)
for %%f in ("%BUILD_DIR%\bin\KaiwaLensInstaller-*.exe") do (
    if /I not "%%~nxf"=="%APPSETUP%" del "%%f"
)
if "%WITH_CORPUS%"=="1" (
    for %%f in ("%BUILD_DIR%\kotoba_corpus_*.db3.gz") do (
        if /I not "%%~nxf"=="!ARTIFACT!" del "%%f"
    )
)
if "%WITH_READER_CORPUS%"=="1" (
    for %%f in ("%BUILD_DIR%\kaiwa_corpus_*.db3.gz") do (
        if /I not "%%~nxf"=="!READER_ARTIFACT!" del "%%f"
    )
    REM  The uncompressed 871 MB snapshot has done its job once the archive
    REM  exists; the corpus it was copied from is still where it was.
    del "%BUILD_DIR%\kaiwa_corpus.db3"
)

echo.
echo Published !VERSION!:
echo   https://kaiwalens.org/downloads/%SETUP%
echo   https://kaiwalens.org/downloads/kotoba_latest.json
echo   https://kaiwalens.org/downloads/%APPSETUP%
echo   https://kaiwalens.org/downloads/kaiwa_latest.json
if "%WITH_CORPUS%"=="1" (
    echo   https://kaiwalens.org/corpus/!ARTIFACT!
    echo   https://kaiwalens.org/corpus/corpus_manifest.json
)
if "%WITH_READER_CORPUS%"=="1" (
    echo   https://kaiwalens.org/corpus/!READER_ARTIFACT!
    echo   https://kaiwalens.org/corpus/kaiwa_corpus_manifest.json
)
echo.
echo Compare each local sha256 with the remote one printed above.
exit /b 0

:fail
echo.
echo FAILED. Nothing was published (uploads land as .part and are only
echo moved into place after the transfer succeeds).
if exist "%BUILD_LOG%" echo Build log: %BUILD_LOG%
exit /b 1
