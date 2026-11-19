param([switch]$CheckOnly)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dependencyRoot = Join-Path $root 'build/vcpkg_installed/x64-windows'
$executable = Join-Path $root 'build-overview/bin/Debug/WaterTestSystem.exe'
if (-not (Test-Path $executable)) { throw 'Build WaterTestSystem with the workspace CMake configuration first.' }
$env:PATH = "$(Join-Path $dependencyRoot 'debug/bin');$(Join-Path $dependencyRoot 'bin');$env:PATH"
$env:QT_PLUGIN_PATH = Join-Path $dependencyRoot 'debug/Qt6/plugins'
if (-not (Test-Path (Join-Path $env:QT_PLUGIN_PATH 'platforms/qwindowsd.dll'))) {
    throw 'Qt Windows debug platform plugin not found.'
}
if ($CheckOnly) {
    Write-Output "READY: $executable (no automatic PLC connection)"
    return
}
$process = Start-Process -FilePath $executable -WorkingDirectory $root -PassThru
$initialized = $process.WaitForInputIdle(10000)
$process.Refresh()
if ($process.HasExited) { throw "Overview exited with code $($process.ExitCode)." }
Write-Output "STARTED: PID $($process.Id), window initialized: $initialized"