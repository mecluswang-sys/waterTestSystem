Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$plc = Join-Path $PSScriptRoot '../docs/PLC'
$poll = Get-Content -Raw (Join-Path $plc 'WTS_RS485_GroupPolling_TIA20.scl')
$eng = Get-Content -Raw (Join-Path $plc 'WTS_EngineeringData_TIA20.scl')
$parts = $poll -split 'IF #MasterDone OR #MasterError THEN'
if ($parts.Count -ne 2 -or $parts[0] -match '\.(PollOk|SampleToggle|WordCount|Raw\[.*?\])\s*:=') { throw 'Read start must not invalidate or replace a published sample' }
$qualities = [regex]::Matches($parts[1], '(?m)^\s*("DB_WTS_RS485_.*?"\.[^\r\n]+?)\.PollOk := #MasterDone AND NOT #MasterError;')
$publish = [regex]::Match($parts[1], '(?s)END_FOR;\s*CASE #Job OF(.*?)END_CASE;').Groups[1].Value
if ($qualities.Count -ne 12 -or !$publish) { throw 'Incomplete instrument publish branches' }
foreach ($quality in $qualities) {
    $device = $quality.Groups[1].Value
    if (!$publish.Contains("$device.SampleToggle := NOT $device.SampleToggle;")) { throw "Missing successful publication: $device" }
}
$body = [regex]::Match($eng, '(?s)#NewSample :=.*?IF #AgeTimer.Q THEN.*?END_IF;').Value
$timer = '#AgeTimer(IN := #SeenSample AND NOT #NewSample, PT := T#30s);'
if (!$body.Contains($timer)) { throw 'Missing 30 second TON' }
$body = $body.Replace($timer, 'Update-Timer $state $now') -replace '(?m)//[^\r\n]*', ''
$body = $body.Replace('#InputData.', '$state.').Replace('#Data.ErrorCode', '$state.ErrorCode').Replace('#AgeTimer.Q', '$state.Expired')
$body = $body -replace '#(\w+)', '$$state.$1' -replace '<>', '-ne' -replace ':=', '=' -replace '\bTRUE\b', '$$true' -replace '\bAND\b','-and' -replace '\bOR\b','-or' -replace '\bNOT\b','-not'
$body = $body -replace '\bIF (.*?) THEN','if ($1) {' -replace 'END_IF;', '}'
$scan = [scriptblock]::Create('param($state,$now)' + "`n" + $body)
$state = @{ ToggleInitialized=$false; SeenSample=$false; PreviousToggle=$false; Start=$null; Expired=$false }
function Update-Timer($state, $now) {
    if (!$state.SeenSample -or $state.NewSample) { $state.Start=$null }
    elseif ($null -eq $state.Start) { $state.Start=$now }
    $state.Expired = ($null -ne $state.Start) -and (($now-$state.Start) -ge 30000)
}
function Check($now, $pollOk, $toggle, $newSample, $errorCode) {
    $state.PollOk=$pollOk; $state.SampleToggle=$toggle; $state.ErrorCode=0
    & $scan $state $now
    if ($state.NewSample -ne $newSample -or $state.ErrorCode -ne $errorCode) { throw "Unexpected freshness at $now ms: new=$($state.NewSample), error=$($state.ErrorCode)" }
}
Check 0 $true $true $false 2
Check 10 $true $false $true 0
Check 20 $true $false $false 0
Check 1000 $true $false $false 0
Check 1010 $true $true $true 0
Check 1020 $true $true $false 0
Check 31019 $true $true $false 0
Check 31020 $true $true $false 3
Check 31030 $true $false $true 0
Check 31040 $false $false $false 2
Check 31050 $false $false $false 2
Check 31060 $true $true $true 0
'PASS: RS485 pending, consecutive success, failure, stale timeout, startup and recovery (offline)'