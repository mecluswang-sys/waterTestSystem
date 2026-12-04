Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$plc = Join-Path $PSScriptRoot '../docs/PLC'
$source = Get-Content -Raw (Join-Path $plc 'WTS_EmergencyStop_TIA20.scl')
$bridge = Get-Content -Raw (Join-Path $plc 'WTS_PC_Overview_TIA20.scl')
$ob1 = Get-Content -Raw (Join-Path $plc 'OB1调用代码.txt')
if (!$ob1.Contains('"FC_WTS_EmergencyStop"(ChainHealthy := %I0.2);')) { throw 'Emergency chain must use the 1212C local input %I0.2' }
function Convert-Scan($text) {
    $text = $text.Replace('"DB_WTS_EmergencyStop".', '$db.').Replace('<>','-ne').Replace(':=','=') -replace '#(\w+)', '$$$1'
    $text = $text -replace '\bELSIF (.*?) THEN','} elseif ($1) {' -replace '\bIF (.*?) THEN','if ($1) {' -replace 'END_IF;', '}'
    $text = $text -replace '\bNOT\b','-not' -replace '\bAND\b','-and' -replace '\bOR\b','-or' -replace '\bTRUE\b','$$true' -replace '\bFALSE\b','$$false'
    [scriptblock]::Create($text)
}
$scan = Convert-Scan ([regex]::Match($source,'(?s)FUNCTION .*?BEGIN\s*(.*?)END_FUNCTION').Groups[1].Value)
$db = @{StopLatched=$true; PumpPermit=$false}
foreach ($ChainHealthy in $false,$true,$true,$false,$false,$true) {
    & $scan
    if ($db.PumpPermit -ne $ChainHealthy -or $db.StopLatched -ne (!$ChainHealthy)) { throw 'Emergency permit must follow the NC input' }
}
if ($bridge -notmatch '(?s)IF NOT #PumpMappingValid OR #PumpInhibit THEN(?:(?!END_IF;).)*FOR #Index := 0 TO 1 DO\s*#PumpStartState\[#Index\] := FALSE;') { throw 'Trip must clear both stored start commands' }
$observe = Convert-Scan ([regex]::Match($bridge,'(?s)IF #Sequence <> #InhibitedSequence THEN.*?(?=\s+IF #Sequence <> #BlockedSequence)').Value)
$InhibitedSequence=0; $PumpWasInhibited=$false; $InhibitedRequest=$false
foreach ($row in @(@(42,1,1),@(43,1,1),@(44,0,1),@(44,0,1),@(45,0,0))) {
    $Sequence=$row[0]; $PumpInhibit=[bool]$row[1]
    . $observe
    if ($InhibitedRequest -ne [bool]$row[2]) { throw 'Unexpected request rejection/replay' }
    $PumpWasInhibited=$PumpInhibit
}
foreach ($index in 0,1) {
    if (!$ob1.Contains(('"Q0_{0}" := #PumpRunDO[{0}] AND "DB_WTS_EmergencyStop".PumpPermit;' -f $index))) { throw "Missing final RUN gate on pump $index" }
}
'PASS: NC input permit, cleared start commands, release-scan rejection and both final RUN gates (offline)'