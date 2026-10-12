@echo off
REM ---------------------------------------------------------------------
REM  Publish a KaiwaLens release to kaiwalens.org (#360/#370).
REM
REM  One command, everything a release consists of:
REM    - take the next build number and TAG it (v<major>.<minor>.<n>, pushed),
REM      so the version on the server always names a commit and can never be
REM      reused; numbers only go up (tools/build_number.py)
REM    - build the KaiwaLens installer at that version
REM    - cut the reader's corpus, compress and checksum it
REM    - upload the installer, the corpus and their manifests
REM
REM  KaiwaLens is released alone (constitution 1.1.0). Kotoba Battle is
REM  frozen: its last installer, kotoba_latest.json, its game corpus and
REM  corpus_manifest.json stay on the server exactly as they are, and this
REM  script neither publishes nor deletes any of them. The game gets its
REM  own release script when it is split into its own project.
REM
REM  The client reads the manifests: KaiwaLens checks kaiwa_latest.json on
REM  startup, downloads the installer it names, verifies the sha256 and
REM  hands off to a silent install; it reads kaiwa_corpus_manifest.json to
REM  get a corpus without compiling one. The corpus is the whole thing
REM  (871 MB, 277 MB compressed), published separately from the
REM  application under CC BY-SA 4.0 with attribution - see
REM  THIRD-PARTY-NOTICES.md, which is what makes offering it at all
REM  permissible.
REM
REM  Since 0.70.43 the release is two packages: the Windows installer and
REM  the Linux .deb (spec 026 US6), built in the Ubuntu 26.04 baseline
REM  container with Docker (packaging/linux/build_deb_in_container.sh) so
REM  what is published is what CI tests. Each has its own manifest:
REM  kaiwa_latest.json for Windows, kaiwa_latest-linux-x86_64-deb.json for
REM  the .deb (specs/026-linux-port/contracts/update-manifest.md).
REM
REM  Usage:  release_upload.cmd                    -> next number, build, publish all
REM          release_upload.cmd 50                 -> build number 50 (must be above the last tag)
REM          release_upload.cmd 47                 -> resume 47, when v0.70.47 is on HEAD and nothing went out
REM          release_upload.cmd 7 nocorpus         -> skip the corpus
REM          release_upload.cmd 7 nocorpus nodeb   -> Windows only (no Docker here)
REM
REM  nocorpus is the routine case: the corpus changes only when the
REM  dictionaries are rebuilt, and re-uploading 277 MB with every installer
REM  fix is a quarter of an hour spent publishing a file that is already
REM  there. noreadercorpus, its old name, still works. nodeb is for a
REM  machine without the container; a release without the .deb leaves the
REM  Linux manifest at the previous version.
REM ---------------------------------------------------------------------
setlocal EnableDelayedExpansion

set "DEPLOY_HOST=phelectronics"
set "DOWNLOAD_ROOT=/var/www/kaiwalens.org/downloads"
set "CORPUS_ROOT=/var/www/kaiwalens.org/corpus"
REM  MSVC is the Windows release toolchain (docs/windows_build_decisions.md,
REM  004): the msvc-full preset's tree, built inside the developer
REM  environment tools\msvc_env.cmd enters below. GCC remains the ucrt64
REM  preset's `build` tree, and nothing here reads it.
set "BUILD_DIR=%~dp0build-msvc-full"
set "CLI=%BUILD_DIR%\bin\kaiwa_cli.exe"
set "WITH_READER_CORPUS=1"
if /I "%~2"=="nocorpus" set "WITH_READER_CORPUS=0"
if /I "%~2"=="noreadercorpus" set "WITH_READER_CORPUS=0"
set "WITH_DEB=1"
if /I "%~2"=="nodeb" set "WITH_DEB=0"
if /I "%~3"=="nodeb" set "WITH_DEB=0"
REM  The container image and volumes the Linux package is built in: the
REM  image mirrors .github/workflows/linux.yml's baseline; the volumes keep
REM  the build tree and the compiler cache between releases.
set "DEB_IMAGE=kaiwa-linux-2604:pw"
set "DEB_WORK_VOLUME=kaiwa-work-2604"
set "DEB_CCACHE_VOLUME=kaiwa-ccache-2604"
set "DEB_DIR=%BUILD_DIR%\linux-dist"

REM  The tests run here, before the number is taken, and nowhere else: not on commits,
REM  not on pushes (constitution 1.2.0, "Tests run before a version, not
REM  before a commit"). release_check.py brings the build up to date, runs
REM  the C++, OCR and Lua suites and the release checks, and a failure stops
REM  the release before it spends a number. It builds, so the MSVC
REM  environment comes first; that also takes MSYS2 off PATH. Its Python is
REM  the Windows one when the py launcher exists: MSYS2's python has no
REM  fontTools, and check_lang needs it.
call "%~dp0tools\msvc_env.cmd"
if errorlevel 1 (
    echo Not releasing: the MSVC build environment is not available.
    exit /b 1
)
where py >nul 2>&1
if errorlevel 1 (set "PY=python") else (set "PY=py -3")
set "CHECK_BUILD=%~1"
if "%CHECK_BUILD%"=="" (
    set "CHECK_ARGS=--run-tests"
) else (
    set "CHECK_ARGS=--run-tests --build-number %CHECK_BUILD%"
)
echo ==^> Testing before a build number is taken ^(this takes several minutes^)
%PY% "%~dp0tools\release_check.py" %CHECK_ARGS%
if errorlevel 1 (
    echo.
    echo Not releasing: the checks above failed. No build number was taken.
    exit /b 1
)

REM  Then take the number, and tag it. A release that fails later has still
REM  spent it, which is the right trade: numbers are cheap, and a version
REM  that was ever built must never be handed out twice. The tag goes on HEAD,
REM  which release_check.py has just found clean, and is pushed at once, so
REM  the number is claimed before anything is built. A pushed tag publishes
REM  nothing: no workflow starts on one.
for /f "usebackq delims=" %%b in (`%PY% "%~dp0tools\build_number.py" next %~1`) do set "BUILD_NUMBER=%%b"
if "!BUILD_NUMBER!"=="" (
    echo Not releasing: no build number - see the message above.
    exit /b 1
)
for /f "usebackq delims=" %%v in ("%~dp0src\kaiwa_core\VERSION.txt") do set "BASE=%%v"
set "BASE=!BASE: =!"
set "VERSION=!BASE!.!BUILD_NUMBER!"
set "APPSETUP=KaiwaLensInstaller-!VERSION!.exe"
set "DEB=kaiwalens_!VERSION!_amd64.deb"
set "DEB_MANIFEST=kaiwa_latest-linux-x86_64-deb.json"
echo ==^> Tagging v!VERSION!
%PY% "%~dp0tools\build_number.py" tag !BUILD_NUMBER!
if errorlevel 1 (
    echo Not releasing: v!VERSION! could not be tagged and pushed.
    exit /b 1
)

echo.
echo ==^> Building the installer at !VERSION!
REM  Output goes to a log rather than nul: swallowing it meant a failed
REM  build printed only stray warnings and "FAILED", with the actual error
REM  discarded. Quiet on success, and on failure say where to look and
REM  show the end of it.
set "BUILD_LOG=%BUILD_DIR%\release_build.log"
REM  A tree that was never configured takes the preset first: its toolchain
REM  file, vcpkg triplet and options are what make it the MSVC build.
if not exist "%BUILD_DIR%\CMakeCache.txt" (
    cmake --preset msvc-full >"%BUILD_LOG%" 2>&1
    if errorlevel 1 (
        echo.
        echo CMake configure failed. Full log: %BUILD_LOG%
        powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 25"
        goto :fail
    )
)
cmake -S "%~dp0." -B "%BUILD_DIR%" -DKAIWA_BUILD_NUMBER=!BUILD_NUMBER! >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo CMake configure failed. Full log: %BUILD_LOG%
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 25"
    goto :fail
)
cmake --build "%BUILD_DIR%" --target BuildInstaller -j 12 >>"%BUILD_LOG%" 2>&1
if errorlevel 1 (
    echo.
    echo Build failed. Full log: %BUILD_LOG%
    REM  No pipes here: the escaping that cmd needs is not the escaping
    REM  PowerShell needs when this script is invoked from a PS prompt.
    powershell -NoProfile -Command "Get-Content '%BUILD_LOG%' -Tail 20"
    goto :fail
)
if not exist "%BUILD_DIR%\bin\%APPSETUP%" (
    echo ERROR: %BUILD_DIR%\bin\%APPSETUP% was not produced.
    exit /b 1
)

REM  Refuse to publish a build whose DLLs are not all in the tree's bin.
REM
REM  0.40.24 shipped a game that would not start: libcurl imports
REM  libbrotlidec and three more, none of which were being copied. It got
REM  through every check because this machine has MSYS2 on PATH, so the
REM  binaries resolved locally and even a launch test passed. The installer
REM  packages build\bin\*.dll, so what is missing there is missing for the
REM  user and the application does not start at all.
REM
REM  The checker walks the import graph against the tree's bin alone and
REM  never consults PATH, which is the only way to see this from a dev
REM  machine. Under MSVC it reads imports with dumpbin.
echo ==^> Checking the shipped DLL set
python "%~dp0tools\check_shipped_dlls.py" "%BUILD_DIR%"
if errorlevel 1 (
    echo.
    echo Refusing to publish: the list above is missing from %BUILD_DIR%\bin
    echo and the installer would ship an application that cannot start.
    echo The Visual C++ runtime comes from cmake/vcruntime.cmake; a vcpkg
    echo library is copied by vcpkg's app-local step for the target using it.
    goto :fail
)

echo ==^> Checksumming the installer
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$enc=New-Object Text.UTF8Encoding($false);" ^
  "$exe='%BUILD_DIR%\bin\%APPSETUP%';" ^
  "$h=(Get-FileHash $exe -Algorithm SHA256).Hash.ToLower();" ^
  "$m=[ordered]@{version='!VERSION!';" ^
  "  url='https://kaiwalens.org/downloads/%APPSETUP%';" ^
  "  sha256=$h; size_bytes=(Get-Item $exe).Length;" ^
  "  min_version='0.0.0'; notes='';" ^
  "  released=(Get-Date -Format s)};" ^
  "[IO.File]::WriteAllText('%BUILD_DIR%\kaiwa_latest.json',($m|ConvertTo-Json),$enc);" ^
  "Write-Host ('    %APPSETUP% sha256 ' + $h)"
if errorlevel 1 goto :fail

if "%WITH_DEB%"=="1" (
    echo.
    echo ==^> Building the Linux package at !VERSION! ^(Docker, Ubuntu 26.04; a few minutes^)
    docker info >nul 2>&1
    if errorlevel 1 (
        echo.
        echo Docker is not running. Start Docker, or release the Windows
        echo installer alone with nodeb.
        goto :fail
    )
    REM  The image is code now (packaging/linux/Dockerfile, from the one
    REM  package list): a missing one is built, not a reason to stop. The
    REM  context is that folder alone, a few kilobytes.
    docker image inspect %DEB_IMAGE% >nul 2>&1
    if errorlevel 1 (
        echo     The image %DEB_IMAGE% is not here: building it from packaging\linux\Dockerfile
        docker build -t %DEB_IMAGE% "%~dp0packaging\linux" >"%BUILD_DIR%\release_image.log" 2>&1
        if errorlevel 1 (
            echo.
            echo The Linux build image did not build. Full log: %BUILD_DIR%\release_image.log
            powershell -NoProfile -Command "Get-Content '%BUILD_DIR%\release_image.log' -Tail 25"
            goto :fail
        )
    )
    if not exist "%DEB_DIR%" mkdir "%DEB_DIR%"
    REM  %~dp0 ends in a backslash, which Docker reads as escaping the colon.
    set "SRC_DIR=%~dp0"
    set "SRC_DIR=!SRC_DIR:~0,-1!"
    set "DEB_LOG=%BUILD_DIR%\release_deb.log"
    docker run --rm -v "!SRC_DIR!:/src:ro" -v "%DEB_DIR%:/out" -v %DEB_WORK_VOLUME%:/work -v %DEB_CCACHE_VOLUME%:/ccache %DEB_IMAGE% bash /src/packaging/linux/build_deb_in_container.sh !BUILD_NUMBER! >"!DEB_LOG!" 2>&1
    if errorlevel 1 (
        echo.
        echo The Linux package did not build. Full log: !DEB_LOG!
        powershell -NoProfile -Command "Get-Content '!DEB_LOG!' -Tail 25"
        goto :fail
    )
    if not exist "%DEB_DIR%\%DEB%" (
        echo ERROR: %DEB_DIR%\%DEB% was not produced. Log: !DEB_LOG!
        goto :fail
    )
    echo ==^> Checksumming the Linux package
    powershell -NoProfile -ExecutionPolicy Bypass -Command ^
      "$ErrorActionPreference='Stop';" ^
      "$enc=New-Object Text.UTF8Encoding($false);" ^
      "$deb='%DEB_DIR%\%DEB%';" ^
      "$h=(Get-FileHash $deb -Algorithm SHA256).Hash.ToLower();" ^
      "$m=[ordered]@{version='!VERSION!';" ^
      "  url='https://kaiwalens.org/downloads/%DEB%';" ^
      "  sha256=$h; size_bytes=(Get-Item $deb).Length;" ^
      "  platform='linux-x86_64-deb';" ^
      "  min_version='0.0.0'; notes='';" ^
      "  released=(Get-Date -Format s)};" ^
      "[IO.File]::WriteAllText('%BUILD_DIR%\%DEB_MANIFEST%',($m|ConvertTo-Json),$enc);" ^
      "Write-Host ('    %DEB% sha256 ' + $h)"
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
    "%CLI%" dict make-corpus "%BUILD_DIR%\kaiwa_corpus.db3"
    if errorlevel 1 (
        echo Reader corpus generation failed - see the message above.
        goto :fail
    )

    for /f %%d in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMddHHmm"') do set "READER_VERSION=%%d"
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
scp "%BUILD_DIR%\bin\%APPSETUP%" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/%APPSETUP%.part
if errorlevel 1 goto :fail
scp "%BUILD_DIR%\kaiwa_latest.json" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/kaiwa_latest.json.part
if errorlevel 1 goto :fail

if "%WITH_DEB%"=="1" (
    scp "%DEB_DIR%\%DEB%" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/%DEB%.part
    if errorlevel 1 goto :fail
    scp "%BUILD_DIR%\%DEB_MANIFEST%" %DEPLOY_HOST%:%DOWNLOAD_ROOT%/%DEB_MANIFEST%.part
    if errorlevel 1 goto :fail
)

if "%WITH_READER_CORPUS%"=="1" (
    scp "%BUILD_DIR%\!READER_ARTIFACT!" %DEPLOY_HOST%:%CORPUS_ROOT%/!READER_ARTIFACT!.part
    if errorlevel 1 goto :fail
    scp "%BUILD_DIR%\kaiwa_corpus_manifest.json" %DEPLOY_HOST%:%CORPUS_ROOT%/kaiwa_corpus_manifest.json.part
    if errorlevel 1 goto :fail
)

REM  The attribution the corpora are published under - the game corpus
REM  left on the server included. Uploaded with them rather than assumed:
REM  CC BY-SA requires the licence to travel WITH the work, and a notice
REM  that lives only in the source tree does not.
scp "%~dp0installer\CORPUS-LICENSE.txt" %DEPLOY_HOST%:%CORPUS_ROOT%/LICENSE.txt.part
if errorlevel 1 goto :fail

echo ==^> Verifying and publishing
ssh %DEPLOY_HOST% "set -e; cd %DOWNLOAD_ROOT%; echo -n '    remote sha256: '; sha256sum %APPSETUP%.part | cut -d' ' -f1; mv %APPSETUP%.part %APPSETUP%; mv kaiwa_latest.json.part kaiwa_latest.json; chown www-data:www-data %APPSETUP% kaiwa_latest.json; chmod 644 %APPSETUP% kaiwa_latest.json"
if errorlevel 1 goto :fail

if "%WITH_DEB%"=="1" (
    ssh %DEPLOY_HOST% "set -e; cd %DOWNLOAD_ROOT%; echo -n '    deb remote sha256: '; sha256sum %DEB%.part | cut -d' ' -f1; mv %DEB%.part %DEB%; mv %DEB_MANIFEST%.part %DEB_MANIFEST%; chown www-data:www-data %DEB% %DEB_MANIFEST%; chmod 644 %DEB% %DEB_MANIFEST%"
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
REM
REM  KaiwaLens files only. KotobaBattleInstaller-*.exe and
REM  kotoba_corpus_*.db3.gz are the frozen game's live downloads, named by
REM  kotoba_latest.json and corpus_manifest.json; a pattern that reaches
REM  them strands every copy of the game.
ssh %DEPLOY_HOST% "cd %DOWNLOAD_ROOT% && find . -maxdepth 1 -name 'KaiwaLensInstaller-*.exe' -not -name '%APPSETUP%' -delete; rm -f KaiwaLensInstaller-*.exe.part"
if errorlevel 1 echo     WARNING: server installer cleanup failed - old files remain.
REM  The .deb only when one was published this run: on a nodeb release the
REM  Linux manifest still names the previous package.
if "%WITH_DEB%"=="1" (
    ssh %DEPLOY_HOST% "cd %DOWNLOAD_ROOT% && find . -maxdepth 1 -name 'kaiwalens_*_amd64.deb' -not -name '%DEB%' -delete; rm -f kaiwalens_*_amd64.deb.part"
    if errorlevel 1 echo     WARNING: server .deb cleanup failed - old files remain.
    for %%f in ("%DEB_DIR%\kaiwalens_*_amd64.deb") do (
        if /I not "%%~nxf"=="%DEB%" del "%%f"
    )
)
REM  Corpus cleanup only when a corpus was published this run: on a
REM  nocorpus release the live manifest still points at an older
REM  artifact, and deleting it would strand every client.
if "%WITH_READER_CORPUS%"=="1" (
    ssh %DEPLOY_HOST% "cd %CORPUS_ROOT% && find . -maxdepth 1 -name 'kaiwa_corpus_*.db3.gz' -not -name '!READER_ARTIFACT!' -delete; rm -f kaiwa_corpus_*.db3.gz.part"
    if errorlevel 1 echo     WARNING: server reader-corpus cleanup failed - old files remain.
)
for %%f in ("%BUILD_DIR%\bin\KaiwaLensInstaller-*.exe") do (
    if /I not "%%~nxf"=="%APPSETUP%" del "%%f"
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
echo Published KaiwaLens !VERSION!:
echo   https://kaiwalens.org/downloads/%APPSETUP%
echo   https://kaiwalens.org/downloads/kaiwa_latest.json
if "%WITH_DEB%"=="1" (
    echo   https://kaiwalens.org/downloads/%DEB%
    echo   https://kaiwalens.org/downloads/%DEB_MANIFEST%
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
