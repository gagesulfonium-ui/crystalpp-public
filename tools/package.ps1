#requires -Version 5.1
<#
    crystal++ portable package
    Builds the Release executable and produces dist/crystal++-<version>-win64.zip
#>
param(
    [string]$Version = "1.6.0",
    [string]$BuildDir = "",
    [switch]$SkipBuild,
    [switch]$IncludeDocs
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$bin = if ($BuildDir) { Join-Path $BuildDir "bin" } else { Join-Path $root "build\bin" }
$dist = Join-Path $root "dist"

if (-not $SkipBuild) {
    & (Join-Path $root "build.ps1")
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

$exe = Join-Path $bin "CrystalPP.exe"
if (-not (Test-Path $exe)) { throw "CrystalPP.exe not found; build first" }

New-Item -ItemType Directory -Force -Path $dist | Out-Null
$stage = Join-Path $dist "crystal++-$Version-win64"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Copy-Item $exe $stage
foreach ($dir in @("shaders", "library", "examples")) {
    $src = Join-Path $bin $dir
    if (Test-Path $src) {
        Copy-Item -Recurse $src (Join-Path $stage $dir)
    }
}
foreach ($file in @("README.md", "CHANGELOG.md", "LICENSE", "THIRD_PARTY_NOTICES.md")) {
    $src = Join-Path $root $file
    if (Test-Path $src) { Copy-Item $src $stage }
}
if ($IncludeDocs -and (Test-Path (Join-Path $root "docs"))) {
    Copy-Item -Recurse (Join-Path $root "docs") (Join-Path $stage "docs")
}

# A small quick-start file next to the executable.
$readme = @"
crystal++ $Version (win64)
==========================

Run:          CrystalPP.exe
Open a file:  CrystalPP.exe path\to\structure.cif
Library:      CrystalPP.exe --library
Screenshot:   CrystalPP.exe --screenshot out.png --shot-ui --size 3840x2160

The 'shaders', 'library' and 'examples' folders must stay next to the executable.
Press F1 for the performance monitor, F5 to reload shaders, F12 for a window screenshot.
"@
Set-Content -Path (Join-Path $stage "QUICKSTART.txt") -Value $readme -Encoding UTF8

$zip = Join-Path $dist "crystal++-$Version-win64.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -CompressionLevel Optimal
Remove-Item -Recurse -Force $stage
Write-Host "Package: $zip" -ForegroundColor Green
Write-Host ("Size: {0:N1} MB" -f ((Get-Item $zip).Length / 1MB)) -ForegroundColor DarkGray
