param(
    [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
    [string]$BuildType = "Debug",
    [string[]]$Target = @("WaterTestSystem")
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = Split-Path -Parent $scriptDir
$buildDir = Join-Path $repoRoot "build-overview"
$prefixPath = Join-Path $repoRoot "build/vcpkg_installed/x64-windows"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "CMake was not found on PATH. Install CMake or open a VS Developer PowerShell."
}
if (-not (Test-Path $prefixPath)) {
    throw "Qt/Snap7 dependency directory not found: $prefixPath"
}

Write-Host "Configuring WaterTestSystem ($BuildType)..." -ForegroundColor Cyan
cmake -S $repoRoot -B $buildDir `
    -G "Visual Studio 17 2022" -A x64 `
    "-DCMAKE_PREFIX_PATH=$prefixPath" `
    -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed with exit code $LASTEXITCODE"
}

Write-Host "Building target(s): $($Target -join ', ')" -ForegroundColor Cyan
$buildArgs = @("--build", $buildDir, "--config", $BuildType)
if ($Target.Count -gt 0) {
    $buildArgs += "--target"
    $buildArgs += $Target
}
& cmake @buildArgs
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}

$exePath = Join-Path $buildDir "bin/$BuildType/WaterTestSystem.exe"
if ($Target -contains "WaterTestSystem") {
    Write-Host "Build succeeded: $exePath" -ForegroundColor Green
}
