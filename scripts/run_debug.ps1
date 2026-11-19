param(
    [switch]$Rebuild,
    [switch]$CheckOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildScript = Join-Path $scriptDir "build.ps1"
$launcher = Join-Path $scriptDir "launch_overview.ps1"

if ($Rebuild) {
    & $buildScript -BuildType Debug -Target WaterTestSystem
}

if ($CheckOnly) {
    & $launcher -CheckOnly
} else {
    & $launcher
}
