$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$source = Get-Content -Raw (Join-Path $PSScriptRoot '../docs/PLC/WTS_PC_Overview_TIA20.scl')
$body = [regex]::Match($source, '(?s)FUNCTION "FC_WTS_LargePumpMap".*?\nBEGIN\s*(.*?)END_FUNCTION').Groups[1].Value
if (!$body) { throw 'Missing lookup function' }
$body = $body.Replace('"DB_WTS_LargePumpMap30".', '$map.').Replace('#FC_WTS_LargePumpMap', '$output.Hz').Replace('#Valid', '$output.Valid')
$body = $body -replace '#(\w+)', '$$$1' -replace ':=', '=' -replace ' >= ', ' -ge ' -replace ' <= ', ' -le ' -replace ' > ', ' -gt ' -replace ' < ', ' -lt '
$body = $body -replace '\bAND\b','-and' -replace '\bOR\b','-or' -replace '\bNOT\b','-not' -replace '\bFALSE\b','$$false' -replace '\bTRUE\b','$$true'
$body = $body -replace 'FOR \$Index = 0 TO \$Count - 1 DO', 'for ($$Index = 0; $$Index -lt $$Count; $$Index++) {' -replace '(?s)\bIF\s+(.*?)\s+THEN', 'if ($1) {' -replace 'END_IF;|END_FOR;', '}'
$lookup = [scriptblock]::Create($body)
$map = @{ CalibrationConfirmed=$false; PointCount=3; Pressure_kgf_cm2=@(1.0,3.0,7.0); Frequency_Hz=@(8.0,12.0,18.0) }
function Check([double]$TargetPressure_kgf_cm2, [bool]$expectedValid, [double]$expectedHz) {
    $output = @{ Valid=$null; Hz=-1 }
    & $lookup
    if ($output.Valid -ne $expectedValid -or $output.Hz -ne $expectedHz) { throw "Unexpected lookup at ${TargetPressure_kgf_cm2}: $($output.Valid), $($output.Hz)" }
}
Check 3 $false 0
$map.CalibrationConfirmed = $true
Check 1 $true 8
Check 3 $true 12
Check 5 $true 15
Check 7 $true 18
Check 0.5 $false 0
Check 8 $true 18
foreach ($invalidCount in 0,1,50) { $map.PointCount = $invalidCount; Check 2 $false 0 }
$map.PointCount = 3
$map.Pressure_kgf_cm2[2] = 3.0
Check 2 $false 0
$map.Pressure_kgf_cm2[2] = 7.0
$map.Frequency_Hz[2] = 11.0
Check 2 $false 0
$map.Frequency_Hz[2] = 51.0
Check 2 $false 0
$records = @(Import-Csv -Encoding UTF8 -Delimiter "`t" -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/T1开度_pct 大泵频率 P3压力.csv') | Where-Object { $_.'T1开度_pct' -eq '30' })
$db = [regex]::Match($source, '(?s)DATA_BLOCK "DB_WTS_LargePumpMap30".*?BEGIN(.*?)END_DATA_BLOCK').Groups[1].Value
$count = [int]([regex]::Match($db, 'PointCount := (\d+);').Groups[1].Value)
if ($count -ne $records.Count -or $count -lt 2 -or !$db.Contains('CalibrationConfirmed := FALSE;')) { throw 'Measured curve count or commissioning default differs' }
$map = @{ CalibrationConfirmed=$true; PointCount=$count; Pressure_kgf_cm2=@(); Frequency_Hz=@() }
foreach ($index in 0..($count-1)) {
    foreach ($field in 'Pressure_kgf_cm2','Frequency_Hz') {
        $node = [regex]::Match($db, "${field}\[$index\] := ([0-9.]+);")
        $column = if ($field -eq 'Frequency_Hz') { '大泵频率' } else { 'P3压力' }
        if (!$node.Success -or [double]$node.Groups[1].Value -ne [double]$records[$index].$column) { throw "Measured node $index differs: $field" }
        $map[$field] += [double]$node.Groups[1].Value
    }
}
Check 0.15 $false 0
$map.CalibrationConfirmed = $false
Check 5.5 $false 0
$map.CalibrationConfirmed = $true
Check 5.5 $true (20 + (5.5 - 3.88) / (6.19 - 3.88) * 5)
Check 0.5 $true (5 + (0.5 - 0.15) / (0.90 - 0.15) * 5)
Check 8 $true (25 + (8 - 6.19) / (8.76 - 6.19) * 5)
Check 15.79 $true 40
Check 15.80 $true 40
Check 16 $true 40
Check 18 $true 40
Check 25 $true 40
Check 25.01 $false 0
'PASS: translated 30% map lookup: confirmation, exact nodes, interpolation, range and invalid tables'