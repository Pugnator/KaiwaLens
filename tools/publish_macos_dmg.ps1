<#
.SYNOPSIS
Publish a Mac disk image to kaiwalens.org beside the Windows installer and
the Linux package.

.DESCRIPTION
tools/macos_dmg.sh builds build-macos-release/KaiwaLens-<version>-macos.dmg
and its .sha256 on the Mac. Copy both here (scp mac:<repo>/build-macos-release/
KaiwaLens-*-macos.dmg* .), then:

    tools\publish_macos_dmg.ps1 -Dmg .\KaiwaLens-0.90.2-macos.dmg

It does what release_upload.cmd does for the other two packages: checks the
file against its .sha256, writes the manifest kaiwa_latest-macos-dmg.json
(the shape of kaiwa_latest.json, plus platform), uploads both as .part,
compares the server's checksum, renames them into place and removes older
Mac images. The home page reads that manifest for its macOS download; the
application does not.

The image is signed ad hoc and not notarized until there is a Developer ID
(tools/macos_dmg.sh), and the home page says how to open it.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Dmg,
    [string]$DeployHost = 'phelectronics',
    [string]$DownloadRoot = '/var/www/kaiwalens.org/downloads'
)
$ErrorActionPreference = 'Stop'

$file = Get-Item -LiteralPath $Dmg
if ($file.Name -notmatch '^KaiwaLens-(\d+\.\d+\.\d+)-macos\.dmg$') {
    throw "Expected KaiwaLens-<major.minor.build>-macos.dmg, got $($file.Name)"
}
$version = $Matches[1]

# The checksum the Mac wrote, and the file's own: they must agree before
# anything leaves this machine.
$sumFile = "$($file.FullName).sha256"
if (-not (Test-Path -LiteralPath $sumFile)) { throw "$sumFile is missing: copy it from the Mac with the image" }
$expected = ((Get-Content -LiteralPath $sumFile -TotalCount 1) -split '\s+')[0].ToLower()
$actual = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLower()
if ($expected -ne $actual) { throw "$($file.Name) does not match its .sha256 ($actual, expected $expected)" }
Write-Host "==> $($file.Name)  $([math]::Round($file.Length / 1MB)) MB  sha256 $actual"

$manifestName = 'kaiwa_latest-macos-dmg.json'
$manifest = Join-Path $file.DirectoryName $manifestName
$m = [ordered]@{
    version     = $version
    url         = "https://kaiwalens.org/downloads/$($file.Name)"
    sha256      = $actual
    size_bytes  = $file.Length
    platform    = 'macos-universal-dmg'
    min_version = '0.0.0'
    notes       = ''
    released    = (Get-Date -Format s)
}
[IO.File]::WriteAllText($manifest, ($m | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))

Write-Host "==> Uploading to $DeployHost"
& ssh $DeployHost "mkdir -p $DownloadRoot"
if ($LASTEXITCODE -ne 0) { throw 'ssh failed' }
# Payload first as .part, manifest last, as release_upload.cmd does: a page
# reading the manifest is never pointed at a file still uploading.
& scp $file.FullName "${DeployHost}:$DownloadRoot/$($file.Name).part"
if ($LASTEXITCODE -ne 0) { throw 'upload of the image failed' }
& scp $manifest "${DeployHost}:$DownloadRoot/$manifestName.part"
if ($LASTEXITCODE -ne 0) { throw 'upload of the manifest failed' }

Write-Host '==> Verifying and publishing'
$remote = (& ssh $DeployHost "sha256sum $DownloadRoot/$($file.Name).part | cut -d' ' -f1").Trim()
if ($remote -ne $actual) {
    & ssh $DeployHost "rm -f $DownloadRoot/$($file.Name).part $DownloadRoot/$manifestName.part"
    throw "The server's copy differs ($remote); nothing was published"
}
$name = $file.Name
& ssh $DeployHost ("set -e; cd $DownloadRoot; mv $name.part $name; mv $manifestName.part $manifestName; " +
    "chown www-data:www-data $name $manifestName; chmod 644 $name $manifestName; " +
    "find . -maxdepth 1 -name 'KaiwaLens-*-macos.dmg' -not -name '$name' -delete")
if ($LASTEXITCODE -ne 0) { throw 'publishing on the server failed' }
Write-Host "Published KaiwaLens $version for macOS:"
Write-Host "  https://kaiwalens.org/downloads/$name"
Write-Host "  https://kaiwalens.org/downloads/$manifestName"
