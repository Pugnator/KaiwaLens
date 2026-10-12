[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][string]$SourceDir,
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$IdentityName = 'KaiwaLens.Development',
    [string]$Publisher = 'CN=KaiwaLens Development',
    [string]$PublisherDisplayName = 'KaiwaLens',
    [string]$MakeAppx,
    [string]$PythonExecutable = 'python'
)
$ErrorActionPreference = 'Stop'
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
$SourceDir = (Resolve-Path -LiteralPath $SourceDir).Path
if ($Version -notmatch '^\d+\.\d+\.\d+\.0$') { throw 'MSIX version must have four numeric components with revision zero.' }
foreach ($component in $Version.Split('.')) {
    if ([int]$component -gt 65535) { throw 'MSIX version components must fit an unsigned 16-bit integer.' }
}
if ($IdentityName -notmatch '^[A-Za-z0-9.-]{3,50}$') { throw 'Invalid MSIX identity name.' }
if (-not $MakeAppx) {
    $command = Get-Command MakeAppx.exe -ErrorAction SilentlyContinue
    if ($command) { $MakeAppx = $command.Source }
    else {
        $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10/bin'
        $versions = Get-ChildItem -LiteralPath $kits -Directory |
            Where-Object { $_.Name -match '^10\.0\.\d+\.0$' } |
            Sort-Object { [version]$_.Name } -Descending
        foreach ($sdk in $versions) {
            $candidate = Join-Path $sdk.FullName 'x64/MakeAppx.exe'
            if (Test-Path -LiteralPath $candidate) { $MakeAppx = $candidate; break }
        }
    }
}
if (-not $MakeAppx -or -not (Test-Path -LiteralPath $MakeAppx)) { throw 'MakeAppx.exe is required. Install a Windows SDK.' }
& $PythonExecutable (Join-Path $SourceDir 'tools/check_shipped_dlls.py') $BuildDir --product-only
if ($LASTEXITCODE -ne 0) { throw 'MSIX payload has unresolved runtime dependencies.' }
$bin = Join-Path $BuildDir 'bin'
foreach ($name in @('kaiwa_app.exe', 'kaiwa_core.dll', 'onnxruntime.dll', 'ca-bundle.crt')) {
    if (-not (Test-Path -LiteralPath (Join-Path $bin $name))) { throw "Missing product payload: $name" }
}
foreach ($name in @('det.onnx', 'rec.onnx', 'japan_dict.txt')) {
    if (-not (Test-Path -LiteralPath (Join-Path $bin "models/ppocr/$name"))) { throw "Missing OCR model: $name" }
}
$stage = Join-Path $BuildDir ('msix/staging-' + [guid]::NewGuid().ToString('N'))
$app = Join-Path $stage 'app'
$assets = Join-Path $stage 'Assets'
New-Item -ItemType Directory -Path $app, $assets -Force | Out-Null
# Product files only: no test programs, build-tree marker, config.yml, or user databases.
foreach ($name in @('kaiwa_app.exe', 'kaiwa_core.dll', 'ca-bundle.crt')) {
    Copy-Item -LiteralPath (Join-Path $bin $name) -Destination $app
}
if (Test-Path -LiteralPath (Join-Path $bin 'kaiwa_cli.exe')) {
    Copy-Item -LiteralPath (Join-Path $bin 'kaiwa_cli.exe') -Destination $app
}
Get-ChildItem -LiteralPath $bin -Filter '*.dll' -File | Copy-Item -Destination $app -Force
Copy-Item -LiteralPath (Join-Path $bin 'models') -Destination $app -Recurse
Copy-Item -LiteralPath (Join-Path $BuildDir 'basic_settings.yml') -Destination $app
foreach ($folder in @('dicts', 'fonts')) {
    $from = Join-Path $BuildDir $folder
    $to = Join-Path $app $folder
    New-Item -ItemType Directory -Path $to -Force | Out-Null
    Get-ChildItem -LiteralPath $from -File |
        Where-Object { $_.Name -ne 'cmake_install.cmake' } | Copy-Item -Destination $to
}
foreach ($name in @('LICENSE', 'THIRD-PARTY-NOTICES.md')) {
    Copy-Item -LiteralPath (Join-Path $SourceDir $name) -Destination $app
}
Copy-Item -LiteralPath (Join-Path $SourceDir 'installer/kaiwa.ico') -Destination $app
Add-Type -AssemblyName System.Drawing
# The product ICO embeds PNG frames. GDI Icon.ToBitmap cannot decode its 256px
# frame reliably; load that PNG directly without adding an imaging dependency.
$iconBytes = [IO.File]::ReadAllBytes((Join-Path $SourceDir 'installer/kaiwa.ico'))
$count = [BitConverter]::ToUInt16($iconBytes, 4)
$best = -1; $offset = 0; $length = 0
for ($i = 0; $i -lt $count; $i++) {
    $entry = 6 + $i * 16
    $width = if ($iconBytes[$entry] -eq 0) { 256 } else { [int]$iconBytes[$entry] }
    $candidateOffset = [BitConverter]::ToUInt32($iconBytes, $entry + 12)
    $candidateLength = [BitConverter]::ToUInt32($iconBytes, $entry + 8)
    if ($width -gt $best -and $iconBytes[$candidateOffset] -eq 137 -and $iconBytes[$candidateOffset + 1] -eq 80) {
        $best = $width; $offset = [int]$candidateOffset; $length = [int]$candidateLength
    }
}
if ($best -lt 0) { throw 'The product icon has no PNG frame.' }
$iconStream = [IO.MemoryStream]::new($iconBytes, $offset, $length, $false, $true)
$original = [System.Drawing.Image]::FromStream($iconStream)
try {
    foreach ($entry in @(@('StoreLogo.png', 50), @('Square150x150Logo.png', 150), @('Square44x44Logo.png', 44))) {
        $size = [int]$entry[1]
        $bitmap = New-Object System.Drawing.Bitmap($size, $size)
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.Clear([System.Drawing.Color]::Transparent)
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.DrawImage($original, 0, 0, $size, $size)
            $bitmap.Save((Join-Path $assets $entry[0]), [System.Drawing.Imaging.ImageFormat]::Png)
        } finally { $graphics.Dispose(); $bitmap.Dispose() }
    }
} finally { $original.Dispose(); $iconStream.Dispose() }
$manifest = [IO.File]::ReadAllText((Join-Path $SourceDir 'installer/msix/AppxManifest.xml.in'))
foreach ($pair in @(@('@IDENTITY@', $IdentityName), @('@PUBLISHER@', $Publisher), @('@VERSION@', $Version), @('@PUBLISHER_NAME@', $PublisherDisplayName))) {
    $manifest = $manifest.Replace($pair[0], [Security.SecurityElement]::Escape($pair[1]))
}
[IO.File]::WriteAllText((Join-Path $stage 'AppxManifest.xml'), $manifest, (New-Object Text.UTF8Encoding($false)))
$output = Join-Path $bin "KaiwaLens-$Version-x64.msix"
& $MakeAppx pack /d $stage /p $output /o
if ($LASTEXITCODE -ne 0) { throw "MakeAppx validation/packing failed: $LASTEXITCODE" }
$evidence = [ordered]@{
    artifact = $output; sha256 = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash.ToLower()
    size_bytes = (Get-Item -LiteralPath $output).Length; identity = $IdentityName
    publisher = $Publisher; version = $Version; signed = $false; stage = $stage
}
[IO.File]::WriteAllText(($output + '.json'), ($evidence | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))
Write-Host "Unsigned MSIX candidate: $output"
Write-Host 'For Store submission, configure the exact Partner Center identity and publisher; signing and certification remain separate.'
