# Build ONNX Runtime with the DirectML provider from source, for Windows x64.
#
# Microsoft's DirectML package (Microsoft.ML.OnnxRuntime.DirectML) stops at
# 1.24.4, and Hear runs sherpa-onnx in the application's process on the
# application's own onnxruntime.dll: sherpa-onnx asks for API 28 and refuses
# 1.24 ("The requested API version [28] is not available"). So the runtime
# that gives OCR the GPU has to be the version Hear needs, built here. The
# result has the layout cmake/onnxruntime.cmake consumes:
#
#   <dest>\include\*.h                 (onnxruntime_cxx_api.h, dml_provider_factory.h, ...)
#   <dest>\lib\onnxruntime.dll, onnxruntime.lib, onnxruntime_providers_shared.dll
#   <dest>\lib\DirectML.dll            (the redistributable ORT builds against;
#                                       Windows' own copy in System32 is too old)
#   <dest>\LICENSE, <dest>\ThirdPartyNotices.txt, <dest>\DirectML-LICENSE.txt
#
#   powershell -File tools\build_onnxruntime_windows.ps1 <version> <dest>
#
# cmake/onnxruntime.cmake runs this itself when KAIWA_WITH_DIRECTML is ON and
# <dest> holds no DirectML runtime. The source and its build live outside the
# repository, in %LOCALAPPDATA%\kaiwa-ort (or KAIWA_ORT_WORK): several GB that
# must not sync, under a short path. The staged result is kept there too, so a
# second build tree copies it instead of compiling for an hour again.
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$Dest
)
$ErrorActionPreference = 'Stop'

$work = $env:KAIWA_ORT_WORK
if (-not $work) { $work = Join-Path $env:LOCALAPPDATA 'kaiwa-ort' }
$src = Join-Path $work "src-$Version"
$stage = Join-Path $work "stage-$Version-dml"

function Invoke-Native([string]$what, [scriptblock]$command) {
    & $command
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)" }
}

if (-not (Test-Path (Join-Path $stage 'lib\DirectML.dll'))) {
    if (-not (Test-Path (Join-Path $src '.git'))) {
        if (Test-Path $src) { Remove-Item -Recurse -Force $src }
        New-Item -ItemType Directory -Force $work | Out-Null
        Invoke-Native 'git clone' {
            git clone --depth 1 --branch "v$Version" --recurse-submodules --shallow-submodules `
                https://github.com/microsoft/onnxruntime.git $src
        }
    }

    # ORT's build script needs Python 3.10+; the py launcher picks the newest.
    $py = 'py'
    Invoke-Native 'Python 3.10+ check' { & $py -3 -c 'import sys; sys.exit(sys.version_info < (3, 10))' }

    # A temporary folder of the build's own: ORT restores DirectML with
    # nuget.exe, which locks %TEMP%\NuGetScratch, and a scratch folder left
    # behind by an elevated process refuses the lock ("Unable to obtain lock
    # file access").
    $tmp = Join-Path $work 'tmp'
    New-Item -ItemType Directory -Force $tmp | Out-Null
    $env:TEMP = $tmp
    $env:TMP = $tmp

    # MSYS2 out of the build, as tools\msvc_env.cmd takes it out of ours: an
    # OPENSSL_ROOT_DIR of C:\msys64\ucrt64 put MinGW's C headers in front of
    # MSVC's, and nothing compiled.
    foreach ($var in 'OPENSSL_ROOT_DIR', 'PKG_CONFIG_PATH', 'CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH',
                     'LIBRARY_PATH', 'CMAKE_PREFIX_PATH') {
        Remove-Item "env:$var" -ErrorAction SilentlyContinue
    }
    $env:PATH = ($env:PATH -split ';' | Where-Object { $_ -and $_ -notmatch '(?i)\\msys64\\' }) -join ';'

    # The newest Visual Studio 2022 toolset, and at least 14.40: the DirectML
    # provider's static_assert(false) in templates (P2593) fails on 14.38,
    # which the generator picks by default here. The installer bundles the
    # newest redistributable (cmake/vcruntime.cmake), as a runtime built with
    # 14.4x needs.
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -version '[17.0,18.0)' -products * -latest -property installationPath
    $toolset = Get-ChildItem (Join-Path $vs 'VC\Tools\MSVC') -Directory |
        ForEach-Object { [version]$_.Name } | Where-Object { $_ -ge [version]'14.40' } |
        Sort-Object -Descending | Select-Object -First 1
    if (-not $toolset) { throw "Visual Studio 2022 at $vs has no MSVC toolset 14.40 or later" }
    $msvcToolset = "$($toolset.Major).$($toolset.Minor)"

    Push-Location $src
    try {
        Invoke-Native 'ONNX Runtime build' {
            & $py -3 tools\ci_build\build.py `
                --build_dir build `
                --config Release `
                --build_shared_lib `
                --parallel `
                --use_dml `
                --skip_tests `
                --skip_submodule_sync `
                --compile_no_warning_as_error `
                --cmake_generator 'Visual Studio 17 2022' `
                --msvc_toolset $msvcToolset `
                --cmake_extra_defines CMAKE_POLICY_VERSION_MINIMUM=3.5 onnxruntime_BUILD_UNIT_TESTS=OFF
        }
    }
    finally {
        Pop-Location
    }

    $built = Join-Path $src 'build\Release\Release'
    foreach ($f in 'onnxruntime.dll', 'onnxruntime.lib', 'onnxruntime_providers_shared.dll') {
        if (-not (Test-Path (Join-Path $built $f))) { throw "the build produced no $built\$f" }
    }
    # The DirectML redistributable ORT restored and linked against
    # (build\packages\Microsoft.AI.DirectML.<version>\bin\x64-win).
    $dml = Get-ChildItem (Join-Path $src 'build\packages') -Recurse -Filter DirectML.dll |
        Where-Object { $_.FullName -match '\\bin\\x64-win\\' } | Select-Object -First 1
    if (-not $dml) { throw 'the build restored no x64 DirectML.dll' }
    $dmlPackage = $dml.Directory.Parent.Parent.FullName

    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    New-Item -ItemType Directory -Force (Join-Path $stage 'include'), (Join-Path $stage 'lib') | Out-Null
    Copy-Item (Join-Path $src 'include\onnxruntime\core\session\*.h') (Join-Path $stage 'include')
    Copy-Item (Join-Path $src 'include\onnxruntime\core\providers\dml\dml_provider_factory.h') (Join-Path $stage 'include')
    foreach ($f in 'onnxruntime.dll', 'onnxruntime.lib', 'onnxruntime_providers_shared.dll') {
        Copy-Item (Join-Path $built $f) (Join-Path $stage 'lib')
    }
    Copy-Item $dml.FullName (Join-Path $stage 'lib')
    Copy-Item (Join-Path $src 'LICENSE'), (Join-Path $src 'ThirdPartyNotices.txt') $stage
    Copy-Item (Join-Path $dmlPackage 'LICENSE.txt') (Join-Path $stage 'DirectML-LICENSE.txt')
}

if (Test-Path $Dest) { Remove-Item -Recurse -Force $Dest }
New-Item -ItemType Directory -Force $Dest | Out-Null
Copy-Item (Join-Path $stage '*') $Dest -Recurse
Write-Host "ONNX Runtime $Version (x64, DirectML) staged at $Dest"
