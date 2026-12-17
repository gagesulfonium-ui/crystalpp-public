# crystal++ — one-command build for Windows x64 (MSVC + CMake + Ninja).
#
#   .\build.ps1                  configure + build Release
#   .\build.ps1 -Clean           wipe the build directory first
#   .\build.ps1 -Config Debug    debug build
#   .\build.ps1 -Target CrystalPPTests   build the core test binary
#   .\build.ps1 -Run             build then launch
#   .\build.ps1 -Screenshot out.png -Scene library/quartz.cif
#
# No global CMake or environment setup is required: the script uses the copies
# bundled with Visual Studio when they exist.
param(
    [switch]$Clean,
    [ValidateSet('Release', 'RelWithDebInfo', 'Debug')]
    [string]$Config = 'Release',
    [string]$Target = 'CrystalPP',
    [switch]$Run,
    [string]$Screenshot = '',
    [string]$Scene = '',
    [int]$Width = 1600,
    [int]$Height = 1000,
    [switch]$Bench,
    [switch]$VerboseOutput
)

$ErrorActionPreference = 'Stop'
$root = [System.IO.Path]::GetFullPath($PSScriptRoot)
$buildDir = Join-Path $root 'build'
$logDir = Join-Path $root 'build\logs'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

function Find-VisualStudio {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $installed = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($installed) { return ($installed | Select-Object -First 1).Trim() }
    }
    foreach ($candidate in @("$env:ProgramFiles\Microsoft Visual Studio\2022\Community",
                            "$env:ProgramFiles\Microsoft Visual Studio\2022\Professional",
                            "$env:ProgramFiles\Microsoft Visual Studio\2022\Enterprise")) {
        if (Test-Path (Join-Path $candidate 'VC\Auxiliary\Build\vcvars64.bat')) { return $candidate }
    }
    throw 'Visual Studio with the C++ x64 toolchain was not found.'
}

$vsPath = Find-VisualStudio
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
$cmake = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) {
    $cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $cmakeCmd) { throw 'cmake.exe was not found (neither bundled with VS nor on PATH).' }
    $cmake = $cmakeCmd.Source
}
$ninja = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
if (-not (Test-Path $ninja)) {
    $ninjaCmd = Get-Command ninja -ErrorAction SilentlyContinue
    if ($ninjaCmd) { $ninja = $ninjaCmd.Source } else { $ninja = '' }
}

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host "Cleaning $buildDir" -ForegroundColor DarkGray
    Remove-Item -Recurse -Force $buildDir
}
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

$generatorArgs = "-G Ninja"
if ($ninja -and (Test-Path $ninja)) { $generatorArgs += " -DCMAKE_MAKE_PROGRAM=`"$ninja`"" }

$bat = @"
@echo off
set VSLANG=1033
call "$vcvars" >nul 2>&1
if errorlevel 1 (echo vcvars failed & exit /b 1)
cd /d "$root"
"$cmake" -S "$root" -B "$buildDir" $generatorArgs -DCMAKE_BUILD_TYPE=$Config
if errorlevel 1 exit /b 1
"$cmake" --build "$buildDir" --target $Target
exit /b %errorlevel%
"@

$batPath = Join-Path $logDir 'build.bat'
[System.IO.File]::WriteAllText($batPath, $bat, [System.Text.Encoding]::ASCII)

Write-Host "crystal++ build — $Config / $Target" -ForegroundColor Cyan
Write-Host "  Visual Studio : $vsPath" -ForegroundColor DarkGray
Write-Host "  CMake         : $cmake" -ForegroundColor DarkGray

$buildLog = Join-Path $logDir 'build.log'
cmd /c "`"$batPath`" > `"$buildLog`" 2>&1"
$exitCode = $LASTEXITCODE
if ($VerboseOutput -or $exitCode -ne 0) {
    Get-Content $buildLog | ForEach-Object { Write-Host $_ }
}
if ($exitCode -ne 0) {
    Write-Host "Build failed (exit $exitCode). Log: $buildLog" -ForegroundColor Red
    exit $exitCode
}

$exe = Join-Path $buildDir "bin\$Target.exe"
Write-Host "Built: $exe" -ForegroundColor Green

if ($Target -ne 'CrystalPP') { exit 0 }

if ($Screenshot) {
    $shotPath = [System.IO.Path]::GetFullPath((Join-Path $root $Screenshot))
    $argsList = @('--screenshot', $shotPath, '--size', "$Width" + 'x' + "$Height")
    if ($Scene) { $argsList += @('--scene', [System.IO.Path]::GetFullPath((Join-Path $root $Scene))) }
    if ($Bench) { $argsList += '--bench' }
    Write-Host "Rendering screenshot: $shotPath" -ForegroundColor Cyan
    & $exe @argsList
    if ($LASTEXITCODE -ne 0) { Write-Host "Screenshot failed (exit $LASTEXITCODE)" -ForegroundColor Red; exit $LASTEXITCODE }
    Write-Host "Screenshot written: $shotPath" -ForegroundColor Green
}
elseif ($Run) {
    Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)
}
