$ErrorActionPreference = 'Stop'
$plc = Join-Path $PSScriptRoot '../docs/PLC'
$source = Get-Content -Raw (Join-Path $plc 'WTS_RegValveAnalogIO_TIA20.scl')
$body = [regex]::Match($source, '(?s)FUNCTION_BLOCK .*?\nBEGIN\s*(.*?)END_FUNCTION_BLOCK').Groups[1].Value
if (!$body -or $body -match 'IOData\.(AOEnable|SR40_AO_Available)') { throw 'Unexpected FB body or operation permit' }
$body = $body -replace 'FOR #Index := 0 TO 6 DO','foreach ($Index in 0..6) {' -replace 'END_FOR;|END_IF;', '}'
$body = $body -replace 'IF (.*?) THEN','if ($1) {' -replace '\bAND\b','-and' -replace ' >= ',' -ge ' -replace ' <= ',' -le ' -replace ' > ',' -gt '
$body = $body -replace ':=', '=' -replace 'INT_TO_REAL\(', '[double](' -replace 'REAL_TO_INT\(', '[int](' -replace '#(\w+)', '$$$1' -replace '\bIOData\.', '$$data.'
$body = $body -replace '(?<![.$\w])(Local_AO_UpdatePermit|SR40_AO_UpdatePermit|AO_UpdatePermit)\b','$$$1'
$scan = [scriptblock]::Create($body)
$data = @{}
foreach ($key in 'AO_Command_pct','AO_Command_mA','AO_UsePercent','AO_RawAt4mA','AO_RawAt20mA','AO_RawOut','AO_Valid','AI_RawAt4mA','AI_RawAt20mA','AI_RawIn','AI_Current_mA','AI_Position_pct','AI_Valid') {
    $data[$key] = @(0) * 7
}
foreach ($key in 'AO_RawOut','AO_Valid','AI_Current_mA','AI_Position_pct','AI_Valid') { Set-Variable $key (@(0) * 7) }
foreach ($index in 0..6) {
    $data.AO_RawAt20mA[$index] = $data.AI_RawAt20mA[$index] = 27648
    $data.AO_Command_mA[$index] = 12
    $data.AI_RawIn[$index] = 13824
}
& $scan
if ($data.AO_RawOut[4] -ne 13824 -or !$data.AO_AllUpdatePermit -or $data.AI_Position_pct[3] -ne 50) { throw 'Nominal scan' }
$data.AO_UsePercent[4] = $true
$data.AO_Command_pct[4] = 101
$data.AO_Command_mA[5] = 20
$data.AO_Command_mA[2] = 3
$data.AI_RawAt20mA[4] = 0
$data.AI_RawIn[2] = -1
& $scan
if ($data.AO_Valid[4] -or $data.AO_Valid[2] -or $data.AO_RawOut[4] -ne 13824 -or $data.AO_RawOut[5] -ne 27648 -or $data.SR40_AO_UpdatePermit) { throw 'Invalid AO and independent adjacent output' }
if ($data.AI_Valid[4] -or $data.AI_Valid[2] -or !$data.AI_Valid[3]) { throw 'AI zero span and underrange' }
$data.AO_Command_pct[4] = 0
$data.AO_Command_mA[2] = 4
& $scan
if (!$data.AO_AllUpdatePermit -or $data.AO_RawOut[4] -ne 0) { throw 'AO recovery' }
$ob1 = Get-Content -Raw (Join-Path $plc 'OB1调用代码.txt')
foreach ($channel in 0..6) {
    $tag = if ($channel -lt 4) { "AO_Raw_$channel" } else { 'AO_' + ($channel - 4) }
    $db = '"DB_WTS_RegValveAnalogIO"\.Data\.'
    if ($ob1 -notmatch "IF ${db}AO_Valid\[$channel\] THEN\s*`"$tag`" := ${db}AO_RawOut\[$channel\];\s*END_IF;") { throw "OB1 channel $channel" }
}
'PASS: analog channel quality, independent outputs, recovery and OB1 mapping (offline)'