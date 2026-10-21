# Build sherpa-onnx's shared C API for Windows x64 on the application's own
# ONNX Runtime (the one tools\build_onnxruntime_windows.ps1 builds with
# DirectML), so Hear can decode on the GPU.
#
# sherpa-onnx's prebuilt Windows archive is compiled without DirectML: asked
# for "directml" it says "DirectML is for Windows only. Fallback to cpu!". Its
# own DirectML switch would call OrtSessionOptionsAppendExecutionProvider_DML,
# an import that only a DirectML onnxruntime.dll exports, so the library would
# not even load beside the CPU runtime. tools\patches\sherpa-onnx-<version>-
# directml.patch asks for "DML" by name through the generic call instead, and
# falls back to the CPU where the runtime has no DirectML. The result has the
# layout cmake/sherpa_onnx.cmake consumes:
#
#   <dest>\include\sherpa-onnx\c-api\c-api.h
#   <dest>\lib\sherpa-onnx-c-api.dll, sherpa-onnx-c-api.lib
#   <dest>\LICENSE
#
#   powershell -File tools\build_sherpa_onnx_windows.ps1 <version> <ort-dir> <dest>
#
# <ort-dir> is a staged ONNX Runtime (include\, lib\onnxruntime.dll and .lib).
# cmake/sherpa_onnx.cmake runs this itself when KAIWA_WITH_DIRECTML is ON. The
# source and its build live in %LOCALAPPDATA%\kaiwa-sherpa (or
# KAIWA_SHERPA_WORK), outside the repository; the staged result is kept there
# for other build trees. Only what Hear uses is built: recognition and voice
# detection through the C API (no TTS, diarization, websocket or samples).
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OrtDir,
    [Parameter(Mandatory = $true)][string]$Dest
)
$ErrorActionPreference = 'Stop'

$repository = Split-Path -Parent $PSScriptRoot
$patch = Join-Path $repository "tools\patches\sherpa-onnx-$Version-directml.patch"
if (-not (Test-Path $patch)) { throw "no patch for sherpa-onnx $Version at $patch" }
$OrtDir = (Resolve-Path $OrtDir).Path
foreach ($f in 'include\onnxruntime_cxx_api.h', 'lib\onnxruntime.dll', 'lib\onnxruntime.lib') {
    if (-not (Test-Path (Join-Path $OrtDir $f))) { throw "$OrtDir holds no $f" }
}

$work = $env:KAIWA_SHERPA_WORK
if (-not $work) { $work = Join-Path $env:LOCALAPPDATA 'kaiwa-sherpa' }
$src = Join-Path $work "src-$Version"
$build = Join-Path $work "build-$Version"
# The patch's hash names the result, so a changed patch is built again rather
# than an older build reused (cmake/sherpa_onnx.cmake names its copy alike).
$patchHash = (Get-FileHash -Algorithm SHA256 $patch).Hash.Substring(0, 8).ToLowerInvariant()
$stage = Join-Path $work "stage-$Version-dml-$patchHash"

function Invoke-Native([string]$what, [scriptblock]$command) {
    & $command
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)" }
}

if (-not (Test-Path (Join-Path $stage 'lib\sherpa-onnx-c-api.dll'))) {
    if (-not (Test-Path (Join-Path $src '.git'))) {
        if (Test-Path $src) { Remove-Item -Recurse -Force $src }
        New-Item -ItemType Directory -Force $work | Out-Null
        Invoke-Native 'git clone' {
            git -c advice.detachedHead=false clone --depth 1 --branch "v$Version" `
                https://github.com/k2-fsa/sherpa-onnx.git $src
        }
    }
    # The patch on a clean tree, every time: a rerun after a failed build
    # neither applies it twice nor builds without it.
    Invoke-Native 'git checkout' { git -C $src checkout -- . }
    Invoke-Native 'git apply' { git -C $src apply --whitespace=nowarn $patch }

    $tmp = Join-Path $work 'tmp'
    New-Item -ItemType Directory -Force $tmp | Out-Null
    $env:TEMP = $tmp
    $env:TMP = $tmp
    # MSYS2 out of the build, as in tools\build_onnxruntime_windows.ps1: its
    # headers in front of MSVC's break the compile.
    foreach ($var in 'OPENSSL_ROOT_DIR', 'PKG_CONFIG_PATH', 'CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH',
                     'LIBRARY_PATH', 'CMAKE_PREFIX_PATH') {
        Remove-Item "env:$var" -ErrorAction SilentlyContinue
    }
    $env:PATH = ($env:PATH -split ';' | Where-Object { $_ -and $_ -notmatch '(?i)\\msys64\\' }) -join ';'

    # Visual Studio 2022's developer environment: cl, Ninja and CMake.
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -version '[17.0,18.0)' -products * -latest -property installationPath
    if (-not $vs) { throw 'Visual Studio 2022 with the C++ tools is required' }
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null

    # sherpa-onnx takes a ready runtime from these instead of downloading its
    # own. Forward slashes: they end up in its generated install script, where
    # "C:\Users" is an invalid escape.
    $env:SHERPA_ONNXRUNTIME_INCLUDE_DIR = (Join-Path $OrtDir 'include') -replace '\\', '/'
    $env:SHERPA_ONNXRUNTIME_LIB_DIR = (Join-Path $OrtDir 'lib') -replace '\\', '/'

    # The build folder is kept: a rerun after a failure does not compile all
    # of it again.
    $install = Join-Path $build 'install'
    Invoke-Native 'sherpa-onnx configure' {
        cmake -S $src -B $build -G Ninja `
            -DCMAKE_BUILD_TYPE=Release `
            -DCMAKE_INSTALL_PREFIX="$install" `
            -DCMAKE_POLICY_VERSION_MINIMUM=3.5 `
            -DBUILD_SHARED_LIBS=ON `
            -DSHERPA_ONNX_USE_STATIC_CRT=OFF `
            -DSHERPA_ONNX_ENABLE_C_API=ON `
            -DSHERPA_ONNX_ENABLE_TTS=OFF `
            -DSHERPA_ONNX_ENABLE_SPEAKER_DIARIZATION=OFF `
            -DSHERPA_ONNX_ENABLE_PORTAUDIO=OFF `
            -DSHERPA_ONNX_ENABLE_WEBSOCKET=OFF `
            -DSHERPA_ONNX_ENABLE_BINARY=OFF `
            -DSHERPA_ONNX_BUILD_C_API_EXAMPLES=OFF `
            -DSHERPA_ONNX_ENABLE_PYTHON=OFF `
            -DSHERPA_ONNX_ENABLE_TESTS=OFF `
            -DSHERPA_ONNX_ENABLE_JNI=OFF
    }
    Invoke-Native 'sherpa-onnx build' { cmake --build $build --config Release }
    Invoke-Native 'sherpa-onnx install' { cmake --install $build --config Release }

    $dll = Get-ChildItem $install -Recurse -Filter 'sherpa-onnx-c-api.dll' | Select-Object -First 1
    $lib = Get-ChildItem $install -Recurse -Filter 'sherpa-onnx-c-api.lib' | Select-Object -First 1
    $header = Get-ChildItem $install -Recurse -Filter 'c-api.h' |
        Where-Object { $_.FullName -match '\\sherpa-onnx\\c-api\\' } | Select-Object -First 1
    if (-not $dll -or -not $lib -or -not $header) { throw "the build installed no C API under $install" }

    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    New-Item -ItemType Directory -Force (Join-Path $stage 'include\sherpa-onnx\c-api'), (Join-Path $stage 'lib') | Out-Null
    Copy-Item $header.FullName (Join-Path $stage 'include\sherpa-onnx\c-api')
    Copy-Item $dll.FullName, $lib.FullName (Join-Path $stage 'lib')
    Copy-Item (Join-Path $src 'LICENSE') $stage
}

if (Test-Path $Dest) { Remove-Item -Recurse -Force $Dest }
New-Item -ItemType Directory -Force $Dest | Out-Null
Copy-Item (Join-Path $stage '*') $Dest -Recurse
Write-Host "sherpa-onnx $Version (x64, DirectML by name) staged at $Dest"
