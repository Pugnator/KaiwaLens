[CmdletBinding()]
param(
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string[]]$Target = @('KAIWA_APP', 'KAIWA_CLI'),
    [switch]$Configure,
    [int]$Jobs = 8
)
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $repository
if (-not $VcpkgRoot) { $VcpkgRoot = Join-Path $repository 'build-msvc-tools/vcpkg' }
if (-not (Test-Path -LiteralPath (Join-Path $VcpkgRoot 'scripts/buildsystems/vcpkg.cmake'))) {
    throw 'Set VCPKG_ROOT or pass -VcpkgRoot pointing at a bootstrapped vcpkg checkout.'
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installation) { throw 'Visual Studio C++ x64 tools are required.' }
$env:PATH = ($env:PATH -split ';' | Where-Object { $_ -notmatch 'msys64' }) -join ';'
& (Join-Path $installation 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$env:VCPKG_ROOT = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$cache = Join-Path $repository 'build-msvc-full/vcpkg-cache'
$downloads = Join-Path $repository 'build-msvc-full/vcpkg-downloads'
New-Item -ItemType Directory -Path $cache, $downloads -Force | Out-Null
$env:VCPKG_DEFAULT_BINARY_CACHE = $cache
$env:VCPKG_DOWNLOADS = $downloads
if ($Configure -or -not (Test-Path -LiteralPath 'build-msvc-full/CMakeCache.txt')) {
    $ErrorActionPreference = 'Continue' # Windows PowerShell treats native stderr warnings as errors.
    cmake --preset msvc-full
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "MSVC configure failed: $LASTEXITCODE" }
}
$ErrorActionPreference = 'Continue'
cmake --build build-msvc-full --target @Target --parallel $Jobs
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw "MSVC build failed: $LASTEXITCODE" }
