Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot -Parent
$buildDir = Join-Path $root 'build-overview'
$dependencyRoot = Join-Path $root 'build/vcpkg_installed/x64-windows'
$dependencyBin = Join-Path $dependencyRoot 'bin'
$pluginRoot = Join-Path $dependencyRoot 'Qt6/plugins'
$executable = Join-Path $buildDir 'bin/Release/WaterTestSystem.exe'

if (-not (Test-Path (Join-Path $dependencyBin 'snap7.dll'))) {
    throw "Release Snap7 DLL not found: $dependencyBin"
}
if (-not (Test-Path (Join-Path $pluginRoot 'platforms/qwindows.dll')) -or
    -not (Test-Path (Join-Path $pluginRoot 'sqldrivers/qsqlite.dll'))) {
    throw "Release Qt Windows or SQLite plugin not found: $pluginRoot"
}

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw 'CMake not found on PATH.'
}
& cmake -S $root -B $buildDir -G 'Visual Studio 17 2022' -A x64 `
    "-DCMAKE_PREFIX_PATH=$dependencyRoot" -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed: $LASTEXITCODE" }
& cmake --build $buildDir --config Release --target WaterTestSystem
if ($LASTEXITCODE -ne 0) { throw "Release build failed: $LASTEXITCODE" }

if (-not (Test-Path $executable)) { throw "Release executable not found: $executable" }

$cachePath = Join-Path $buildDir 'CMakeCache.txt'
if (-not (Test-Path $cachePath)) { throw 'CMake cache not found.' }
$cache = Get-Content -Raw $cachePath
if ($cache -notmatch '(?m)^snap7_DIR:PATH=(?!.*NOTFOUND).+') {
    throw 'The CMake build does not use the vcpkg Snap7 package; refusing to package a possible PLC stub.'
}
if ($cache -notmatch '(?m)^CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+\.\d+)\s*$') {
    throw 'Project version not found in CMake cache.'
}
$version = 'V' + $Matches[1]

$packageName = 'WaterTestSystem-{0}-{1}-{2}' -f $version, (Get-Date -Format 'yyyyMMdd-HHmmss'), ([guid]::NewGuid().ToString('N').Substring(0, 8))
$packageDir = Join-Path (Join-Path $root 'release') $packageName
New-Item -ItemType Directory -Path $packageDir -ErrorAction Stop | Out-Null
Copy-Item $executable -Destination $packageDir
Copy-Item (Join-Path $dependencyBin '*.dll') -Destination $packageDir
foreach ($plugin in @('platforms', 'sqldrivers', 'imageformats', 'styles', 'iconengines', 'generic', 'networkinformation', 'tls')) {
    $source = Join-Path $pluginRoot $plugin
    if (Test-Path $source) { Copy-Item $source -Destination $packageDir -Recurse }
}
Copy-Item (Join-Path $root 'config') -Destination $packageDir -Recurse
Copy-Item (Join-Path $root 'gpl.txt'), (Join-Path $root 'lgpl.txt') -Destination $packageDir
New-Item -ItemType Directory -Path (Join-Path $packageDir 'data') | Out-Null

$launcher = @'
@echo off
cd /d "%~dp0"
start "" "%~dp0WaterTestSystem.exe"
'@
Set-Content -Path (Join-Path $packageDir 'start.bat') -Value $launcher -Encoding ASCII
$readme = @"
Water Test System $version

Copy this entire folder to a 64-bit Windows PC. Install the Microsoft Visual C++
2015-2022 x64 Redistributable if needed. Run start.bat from this folder.
Check config/system.conf for the PLC IP and actual overview DB number.
The PC must reach the PLC on TCP port 102. Historical data is saved in data/.
Test connectivity and controls on the target PC before operational use.
"@
Set-Content -Path (Join-Path $packageDir 'README.txt') -Value $readme -Encoding ASCII
Write-Output "Release package: $packageDir"