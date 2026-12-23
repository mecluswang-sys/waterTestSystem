Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$plc = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$poll = Get-Content -Raw (Join-Path $plc 'WTS_RS485_GroupPolling_TIA20.scl')
$eng = Get-Content -Raw (Join-Path $plc 'WTS_EngineeringData_TIA20.scl')
$parts = $poll -split 'IF #MasterDone OR #MasterError THEN'
if ($parts.Count -ne 2 -or $parts[0] -match '\.(PollOk|SampleToggle|WordCount|Raw\[.*?\])\s*:=') { throw 'Read start must not invalidate or replace a published sample' }
$qualities = [regex]::Matches($parts[1], '(?m)^\s*("DB_WTS_RS485"\.[^\r\n]+?)\.PollOk := #MasterDone AND NOT #MasterError;')
$publish = [regex]::Match($parts[1], '(?s)END_FOR;\s*CASE #Job OF(.*?)END_CASE;').Groups[1].Value
if ($qualities.Count -ne 12 -or !$publish) { throw 'Incomplete instrument publish branches' }
foreach ($quality in $qualities) {
    $device = $quality.Groups[1].Value
    if (!$publish.Contains("$device.SampleToggle := NOT $device.SampleToggle;")) { throw "Missing successful publication: $device" }
}
$ob1 = Get-Content -Raw (Join-Path $plc 'OB1调用代码.txt')
foreach ($point in 1..3) {
    $count = '"DB_WTS_RS485".PressureSampleCount[{0}]' -f $point
    $toggle = '"DB_WTS_RS485".Pressure[{0}].SampleToggle' -f $point
    $increment = [regex]::Escape("$count :=") + '\s*' + [regex]::Escape("$count + UDINT#1;")
    if ($publish -notmatch ([regex]::Escape("$toggle := NOT $toggle;") + '\s*' + $increment)) { throw "Missing successful counter update: P$point" }
    if ($point -gt 1 -and !$ob1.Contains("P${point}_SampleCount := $count")) { throw "Incorrect OB1 counter source: P$point" }
}
$body = [regex]::Match($eng, '(?s)#NewSample :=.*?IF #Expired THEN.*?END_IF;').Value
$timer = '#AgeTimer[#Slot].TON(IN := #SeenSample[#Slot] AND NOT #NewSample, PT := T#30s, Q => #Expired);'
if (!$body.Contains($timer)) { throw 'Missing 30 second TON' }
if ($eng -notmatch '(?s)END_FOR;\s*#ToggleInitialized := TRUE;') { throw 'First-scan initialization must follow instrument processing' }
$body = $body.Replace($timer, 'Update-Timer $state $now') -replace '(?m)//[^\r\n]*', ''
$body = $body.Replace('[#Slot]', '').Replace('EXIT;', 'return;').Replace('#InputData.', '$state.').Replace('#Data.ErrorCode', '$state.ErrorCode')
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
    $state.ToggleInitialized = $true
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

$bridge = Get-Content -Raw (Join-Path $plc 'WTS_PC_Overview_TIA20.scl')
$devicesByJob = [ordered]@{
    '1' = 'Pressure[1]'; '2' = 'Pressure[3]'; '18' = 'Pressure[2]'
    '3..7' = 'Branch[1].Pressure[#Job - 2]'; '8..12' = 'Branch[2].Pressure[#Job - 7]'; '13..17' = 'Branch[3].Pressure[#Job - 12]'
    '19' = 'Branch[1].Temperature'; '20' = 'Branch[2].Temperature'; '21' = 'Branch[3].Temperature'
    '22' = 'Branch[1].Flow'; '23' = 'Branch[2].Flow'; '24' = 'Branch[3].Flow'
}
foreach ($job in $devicesByJob.Keys) {
    $branch = '(?m)^\s*' + [regex]::Escape($job) + ':\s*'
    $record = '"DB_WTS_RS485".' + $devicesByJob[$job]
    foreach ($field in @('LastStatus', 'Raw[#CopyIndex]', 'SampleToggle')) {
        if ($parts[1] -notmatch ($branch + [regex]::Escape("$record.$field :="))) { throw "Incorrect RS485 storage for job $job ($field)" }
    }
}
foreach ($member in @('Pressure[#Point]', 'Temperature', 'Flow')) {
    $path = "Branch[#Group].$member"
    if (!$eng.Contains(('"DB_WTS_RS485".' + $path + ';')) -or !$eng.Contains(('"DB_WTS_Engineering".' + $path + ' := #Data;'))) {
        throw "Engineering decode must use the same branch for $member"
    }
}
foreach ($publishLine in @(
    'Index := 2 + (#Group - 1) * 5 + #Index, Kind := 1,',
    'Data := "DB_WTS_Engineering".Branch[#Group].Pressure[#Index]',
    'Index := 17 + #Group, Kind := 2, Data := "DB_WTS_Engineering".Branch[#Group].Temperature',
    'Index := 20 + #Group, Kind := 3, Data := "DB_WTS_Engineering".Branch[#Group].Flow'
)) {
    if (!$bridge.Contains($publishLine)) { throw "Incorrect PC sensor publication: $publishLine" }
}
if ($eng -match 'BallValve' -or $bridge -match '#Pipeline') { throw 'Duplicate ball-valve state or temporary PC branch copy remains' }
if ($eng -notmatch 'ValveIndex := #Index \+ 2 \* #Group - 1,') { throw 'Incorrect branch regulator channel mapping' }
$tags = Import-Csv (Join-Path $plc '../DN25_HMI_素材/PLC变量参考.csv') -Header Device,Field,Symbol,Type,Unit,Access
foreach ($valve in 6..8) {
    $symbols = @($tags | Where-Object Device -eq "S$valve" | Select-Object -ExpandProperty Symbol)
    foreach ($name in @('ValveState','ValveDataValid')) {
        if ($symbols -notcontains "DB_WTS_SR40_ValveFeedback.Data.$name[$valve]") { throw "Missing direct SR40 binding for S$valve ($name)" }
    }
}
$activeScl = (Get-ChildItem $plc -File | Get-Content -Raw) -join "`n"
if ($activeScl -match 'DB_WTS_(RS485_(Total|DN25|DN50|DN100|SampleSequence)|Engineering_(Total|DN25|DN50|DN100))\b') { throw 'Retired data block referenced by active SCL' }
'PASS: shared DB routing, PC sensor indices and direct DN25 ball-valve bindings (offline)'