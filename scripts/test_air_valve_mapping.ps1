Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot -Parent
$bridge = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_PC_Overview_TIA20.scl')
$controller = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_SR40_ValveControl_TIA20.scl')
$ob = Get-Content -Raw (Join-Path $root 'docs/PLC/OB1调用代码.txt')

if ($bridge -notmatch '(?s)ELSIF\s*\(#Operation\s*=\s*BYTE#6\).*?#Device\s*>=\s*1.*?#Device\s*<=\s*3.*?#Group\s*:=\s*#Device;') {
    throw 'Air-valve device and group mapping is missing.'
}
if ($bridge -notmatch '(?s)ELSIF\s+#Operation\s*=\s*BYTE#6\s+THEN\s+IF\s*\(#Value\s*=\s*0\.0\)\s+OR\s*\(#Value\s*=\s*1\.0\)\s+THEN\s+"DB_WTS_SR40_ValveControl"\.Data\.AirCommand\[#Device\]\s*:=\s*\(#Value\s*=\s*1\.0\);\s+#ResultCode\s*:=\s*BYTE#0;') {
    throw 'Air-valve operation 6 does not apply valid on/off commands.'
}
if (-not $controller.Contains('SHL(IN := BYTE#16#01, N := #Index + 1)')) {
    throw 'Air-valve command packing is missing.'
}
if ($ob -notmatch '(?s)"SMART_DO_4"\s*:=\s*\("SMART_DO_4"\s+AND\s+BYTE#16#E0\)\s+OR\s*\("DB_WTS_SR40_ValveControl"\.Data\.DigitalCommand\[4\]\s+AND\s+BYTE#16#1F\);') {
    throw 'OB1 does not copy SMART_DO_4 bits 0..4 while preserving bits 5..7.'
}
foreach ($previous in 0..255) {
    foreach ($command in 0..31) {
        $result = ($previous -band 0xE0) -bor ($command -band 0x1F)
        if (($result -band 0xE0) -ne ($previous -band 0xE0) -or
            ($result -band 0x1F) -ne $command) {
            throw 'SMART_DO_4 bit preservation failed.'
        }
    }
}
$expectedBits = @(4, 8, 16)
foreach ($device in 1..3) {
    $bit = 1 -shl ($device + 1)
    if ($bit -ne $expectedBits[$device - 1]) {
        throw "Air-valve bit mapping failed for device $device."
    }
}
Write-Output 'PASS: air-valve request handling and SMART_DO_4 bit mapping.'