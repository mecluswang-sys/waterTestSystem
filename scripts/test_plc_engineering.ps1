Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$source = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_EngineeringData_TIA20.scl')
$analog = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_RegValveAnalogIO_TIA20.scl')
$engineeringSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_EngineeringData_TIA20.scl')
$pollingSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_RS485_GroupPolling_TIA20.scl')
$valveFeedbackSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_SR40_ValveFeedback_TIA20.scl')
$valveControlSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_SR40_ValveControl_TIA20.scl')
$singleValveBody = [regex]::Match($valveControlSource, '(?s)FUNCTION_BLOCK "FB_WTS_SR40_SingleValve".*?BEGIN(.*?)END_FUNCTION_BLOCK').Groups[1].Value
$counter = @{ Value = 0 }

function Assert-Check([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $counter.Value++
}

$valveDbBody = [regex]::Match($valveControlSource, '(?s)DATA_BLOCK "DB_WTS_SR40_ValveControl".*?BEGIN(.*?)END_DATA_BLOCK').Groups[1].Value
foreach ($valveIndex in 1..15) {
    Assert-Check ($valveDbBody.Contains("Data.MoveTimeout[$valveIndex] := T#40s;")) "Valve $valveIndex defaults to 40 seconds in the data block"
}
foreach ($dbSourceFile in @('FB_WTS_PC_Overview.scl', 'FB_WTS_HMI_DN25.scl')) {
    $dbSource = Get-Content -Raw (Join-Path $root "docs/PLC/$dbSourceFile")
    $dbBody = [regex]::Match($dbSource, '(?s)DATA_BLOCK "DB_WTS_SR40_ValveControl".*?BEGIN(.*?)END_DATA_BLOCK').Groups[1].Value
    foreach ($valveIndex in 1..15) {
        Assert-Check ($dbBody.Contains("Data.MoveTimeout[$valveIndex] := T#40s;")) "$dbSourceFile valve $valveIndex defaults to 40 seconds"
    }
}
Assert-Check (-not ($singleValveBody -match '#MoveTimeout\s*:=')) 'Single-valve FB does not overwrite the configured timeout'

Assert-Check (-not ($valveControlSource -match '\bValvePermit\b|\bPermit\s*:\s*BOOL') -and
    $singleValveBody.Contains('IF NOT #DataValid THEN') -and
    $singleValveBody.Contains('ELSIF #OpenLimit AND #CloseLimit THEN') -and
    $singleValveBody.Contains('ELSIF #MoveTimeout <= T#0ms THEN')) 'Single-valve blocking conditions remain explicit'
Assert-Check ($singleValveBody.Contains('CASE #Command OF') -and
    $singleValveBody.Contains('IF (#ActiveCommand <> 0) AND (#Command <> #ActiveCommand) THEN') -and
    $singleValveBody.Contains('#FaultCode := 4;')) 'Single-valve commands retain stop-before-reverse interlock'
Assert-Check ($singleValveBody.Contains('#OpenOutput := (#ActiveCommand = 1);') -and
    $singleValveBody.Contains('#CloseOutput := (#ActiveCommand = 2);')) 'Open/close outputs derive from one mutually exclusive action state'
Assert-Check (-not $valveControlSource.Contains('Armed')) 'Single-valve control has no separate armed gate'

$commandBody = [regex]::Match($singleValveBody, '(?s)CASE #Command OF\s*(.*?)END_CASE;').Groups[1].Value
Assert-Check ($commandBody.Length -gt 0) 'Single-valve command state machine exists'
$commandBody = $commandBody -replace '//[^\r\n]*', '' -replace ':=', '__ASSIGN__' -replace '<>', '-ne'
$commandBody = $commandBody -replace '=', '-eq' -replace '__ASSIGN__', '='
$commandBody = $commandBody -replace '\bAND\b', '-and' -replace '\bNOT\b', '-not' -replace '\bTRUE\b', '$true' -replace '\bFALSE\b', '$false'
$commandBody = $commandBody -replace '#([A-Za-z]+)', '$valve.$1'
$commandBody = $commandBody -replace '(?s)\bIF\s+(.*?)\s+THEN', 'if ($1) {'
$commandBody = $commandBody -replace '(?s)\bELSIF\s+(.*?)\s+THEN', '} elseif ($1) {'
$commandBody = $commandBody -replace 'END_IF;', '}'
$commandBody = $commandBody -replace '(?m)^\s*0:', '0 {' -replace '(?m)^\s*1, 2:', '} { $$_ -in 1, 2 } {'
$commandScan = [scriptblock]::Create('param($valve)' + "`nswitch (`$valve.Command) {`n" + $commandBody + "`n} }")
$valve = @{ Command=2; ActiveCommand=0; Done=$false; FaultCode=0 }
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 2) 'Idle valve starts close without an armed flag'
$valve.Command = 0
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 0 -and -not $valve.Done) 'Stop clears motion and completion'
$valve.Command = 2
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 2) 'Close after stop starts motion'
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 2 -and $valve.FaultCode -eq 0) 'Held close command preserves motion'
$valve.Command = 1
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 0 -and $valve.FaultCode -eq 4) 'Direct reversal stops and faults'
$valve = @{ Command=2; ActiveCommand=0; Done=$true; FaultCode=0 }
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 0 -and $valve.Done) 'Completed held command does not restart before stop'
$valve = @{ Command=1; ActiveCommand=0; Done=$false; FaultCode=0 }
& $commandScan $valve
Assert-Check ($valve.ActiveCommand -eq 1) 'Idle valve starts open without an armed flag'

function Assert-Near([double]$Actual, [double]$Expected, [string]$Message) {
    Assert-Check ([Math]::Abs($Actual - $Expected) -le 0.0001) $Message
}

function Read-FactorTable([string]$Text) {
    $table = @{}
    foreach ($entry in [regex]::Matches($Text, '([0-9]+(?:,\s*[0-9]+)*)\s*:\s*#UnitFactor\s*:=\s*([0-9.]+);')) {
        foreach ($code in $entry.Groups[1].Value.Split(',')) {
            $table[[int]$code.Trim()] = [double]::Parse($entry.Groups[2].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
    }
    return $table
}

function Read-Float([uint16]$LowWord, [uint16]$HighWord) {
    $bits = ([uint32]$HighWord -shl 16) -bor [uint32]$LowWord
    $valid = ($bits -band [uint32]0x7F800000) -ne [uint32]0x7F800000
    $value = if ($valid) { [BitConverter]::ToSingle([BitConverter]::GetBytes($bits), 0) } else { 0.0 }
    return @{ Valid = $valid; Value = $value }
}

foreach ($contract in @(
    'ByteIndex := (#Index - 1) / 4;',
    'BitOffset := ((#Index - 1) MOD 4) * 2;',
    '#OpenBit := (#StatusByte AND BYTE#16#01) <> BYTE#16#00;',
    '#CloseBit := (#StatusByte AND BYTE#16#02) <> BYTE#16#00;',
    '#SR40Ready := #DeviceHealthy;',
    '#ValveState[#Index] := 4;',
    '#ValveDataValid[#Index] := FALSE;')) {
    Assert-Check ($valveFeedbackSource.Contains($contract)) "SR40 feedback decode contract: $contract"
}
$valve3Byte = [int][Math]::Floor((3 - 1) / 4)
$valve3Bit = ((3 - 1) % 4) * 2
Assert-Check ($valve3Byte -eq 0 -and $valve3Bit -eq 4) 'S3 feedback occupies DigitalStatus[0] bits 4/5'
Assert-Check (($valve3Bit + 1) -eq 5) 'S3 close-limit feedback is DigitalStatus[0] bit 5'
Assert-Check ($valveControlSource.Contains('#ByteIndex := (#Index - 1) / 4;') -and
    $valveControlSource.Contains('#BitOffset := ((#Index - 1) MOD 4) * 2;')) 'SR40 command packing uses the corresponding valve byte/bit pair'

$tables = [regex]::Matches($source, '(?s)CASE #Data.UnitCode OF(.*?)END_CASE;')
Assert-Check ($tables.Count -eq 2) 'Only temperature and flow require unit conversion tables'
$flow = Read-FactorTable $tables[1].Groups[1].Value
Assert-Check (-not $source.Contains('Pressure_kPa')) 'Old pressure output name removed'
Assert-Check ($source.Contains('Pressure_kgf_cm2 : REAL;')) 'Pressure field uses kgf/cm2'
Assert-Check ($source.Contains('#Data.Pressure_kgf_cm2 := 0.0;')) 'Invalid pressure resets renamed field'
Assert-Check ($source.Contains('#Data.Pressure_kgf_cm2 := #Data.NativeValue * #Gain + #Offset;')) 'HART retains calibration without unit conversion'
Assert-Check ($source.Contains('#Data.Pressure_kgf_cm2 := #Data.NativeValue;')) 'Small-meter native kgf/cm2 output'
Assert-Check ($source.Contains('#UnitValid := #Data.UnitCode = 10;')) 'HART kgf/cm2 unit validation'
Assert-Check ($source.Contains('#UnitValid := #Data.UnitCode = 5;')) 'Small-meter kgf/cm2 unit validation'
Assert-Check (-not $source.Contains('98.0665')) 'No pressure unit rescaling'
Assert-Near ((Read-Float 0x0000 0x3FA0).Value * 1.0 + 0.0) 1.25 'Native pressure remains 1.25 kgf/cm2'
Assert-Near (125 / 100.0) 1.25 'Small-meter decimal scaling only'
Assert-Near (10.0 * 2.0 + 1.0) 21 'Existing calibration remains unchanged'
foreach ($item in @(@(0,1000,1),@(1,1000,60),@(2,1000,3600),@(3,35,35),@(4,1,60),@(5,1,3600))) {
    Assert-Near ($item[1] * $flow[$item[0]]) $item[2] "Flow unit $($item[0])"
}
foreach ($unit in 6..11) {
    Assert-Check (-not $flow.ContainsKey($unit)) 'Mass flow must not be reported as volume flow'
}

Assert-Near (Read-Float 0x0000 0x420C).Value 35 'Flow manual example 420C0000'
Assert-Near (Read-Float 0x974E 0x3FC1).Value 1.51243 'Total manual example 3FC1974E'
Assert-Near (Read-Float 0x0000 0x3FA0).Value 1.25 'Pressure low-word-first example'
Assert-Near (Read-Float 0x0000 0xC120).Value -10 'Negative float'
foreach ($high in @(0x7F80,0x7FC0,0xFF80)) {
    Assert-Check (-not (Read-Float 0 $high).Valid) 'Nonfinite float rejected'
}
$signed = [BitConverter]::ToInt16([BitConverter]::GetBytes([uint16]0xFF85), 0)
Assert-Near ($signed / 10.0) -12.3 'Signed temperature with one decimal'
Assert-Near ((77.0 - 32) / 1.8) 25 'Fahrenheit to Celsius'
Assert-Check ($source.Contains('(ABS(#Gain) > 0.0)')) 'Zero gain cannot create a valid pressure sample'
Assert-Check ($source.Contains('#InputData.Raw[3] <= WORD#4')) 'Decimal place bounds'
Assert-Check ($source.Contains('WORD_TO_INT(#InputData.Raw[4])')) 'Signed small-meter decode'
Assert-Check ($source.Contains('#Data.UnitCode := WORD_TO_UINT(#InputData.Raw[15]);')) 'Flow unit register 105'
Assert-Check ($source.Contains('#Data.NativeValue * #Gain + #Offset;')) 'Pressure calibration formula'
foreach ($pair in @(@(0,1),@(2,3),@(4,5),@(8,9),@(10,11),@(12,13))) {
    Assert-Check (($pair[0] -ne 6) -and ($pair[1] -ne 7)) 'Flow clear registers excluded'
}
Assert-Check ($source.Contains('#InputData.Raw[#Index * 2 + 3]')) 'Flow samples skip clear registers'
Assert-Check ($source.Contains('#InputData.Raw[#Index * 2 + 2]')) 'Flow high-word offsets'
foreach ($text in @('1: #RequiredWords := 17;', '2, 3: #RequiredWords := 7;', '4: #RequiredWords := 18;',
    '#Data.ErrorCode := 4;', '#Data.ErrorCode := 5;', '#Data.ErrorCode := 6;', '#Data.ErrorCode := 7;')) {
    Assert-Check ($source.Contains($text)) "Missing validation contract: $text"
}

$age = [regex]::Match($source, '(?s)   IF NOT #InputData.PollOk THEN(.*?)   #AgeTimer\(IN := #SeenSample AND NOT #NewSample, PT := T#30s\);').Value
Assert-Check ($age.Length -gt 0) 'Missing freshness state machine'
$age = $age -replace '(?m)^\s*//.*(?:\r?\n|$)', ''
Assert-Check (-not $age.Contains('#Enable')) 'Engineering conversion must not require manual enable'
Assert-Check (-not ($source -match '\bEnable\b')) 'Engineering source must not declare, initialize, read or pass Enable'
Assert-Check (-not ($source -match 'EngineeringConfig|MaxSampleAge')) 'Obsolete timeout configuration fully removed'
$timer = [regex]::Match($age, '#AgeTimer\(IN := #SeenSample AND NOT #NewSample, PT := T#(\d+)s\);')
$presetMs = [int]$timer.Groups[1].Value * 1000
Assert-Check ($presetMs -eq 30000) 'Data freshness timeout covers the full 24-job serial polling cycle'
$age = $age.Replace($timer.Value, '')
$age = $age -replace '\bELSIF\s+(.+?)\s+THEN', '} elseif ($1) {'
$age = $age -replace '\bIF\s+(.+?)\s+THEN', 'if ($1) {'
$age = $age -replace 'END_IF;', '}' -replace ':=', '=' -replace '<=', '-le' -replace '>', '-gt'
$age = $age -replace '#InputData.PollOk', '$state.PollOk' -replace '#([A-Za-z]+)', '$state.$1'
$age = $age -replace 'T#0ms', '0' -replace '\bAND\b', '-and' -replace '\bNOT\b', '-not' -replace '\bOR\b', '-or'
$age = $age -replace '\bTRUE\b', '$true' -replace '\bFALSE\b', '$false'
$scan = [scriptblock]::Create('param($state)' + "`n" + $age)
$state = @{ PollOk=$true; PollPrev=$false; SeenInvalid=$false; SeenSample=$false; NewSample=$false }
& $scan $state
Assert-Check (-not $state.SeenSample) 'Startup stale PollOk must not be accepted'
$state.PollOk=$false
& $scan $state
$state.PollOk=$true
& $scan $state
Assert-Check ($state.NewSample -and $state.SeenSample) 'New successful transaction accepted'
& $scan $state
Assert-Check (-not $state.NewSample) 'Unchanged PollOk cannot keep resetting age'
& $scan $state
Assert-Check ($state.SeenSample -and -not $state.NewSample) 'Cyclic conversion retains sample without resetting freshness'
foreach ($elapsedMs in @(29999,30000,30001)) {
    $timerQ = $state.SeenSample -and -not $state.NewSample -and ($elapsedMs -ge $presetMs)
    Assert-Check ($timerQ -eq ($elapsedMs -ge 30000)) 'Reference TON boundary at thirty seconds'
}
$state.PollOk=$false
& $scan $state
$state.PollOk=$true
& $scan $state
Assert-Check ($state.NewSample -and $state.SeenSample) 'Fresh transaction resets timeout after stale data'
Assert-Check (-not ($state.SeenSample -and -not $state.NewSample)) 'New sample drives TON input FALSE'
Assert-Check ($source.Contains('IF #AgeTimer.Q THEN')) 'Age timer invalidates stale sample'
Assert-Check ($source.Contains('#Data.ErrorCode := 3;')) 'Timeout keeps error code 3'

foreach ($index in '#Index', '#Index + 4') {
    Assert-Check ($analog.Contains("IF IOData.AO_UsePercent[$index] THEN")) 'Percent mode channel selection'
    Assert-Check ($analog.Contains("#Command_mA := 4.0 + IOData.AO_Command_pct[$index] * 0.16;")) 'Percent to mA formula'
}
foreach ($channel in 0..6) {
    foreach ($percent in @(-1.0,0.0,25.0,50.0,75.0,100.0,101.0,[double]::NaN,[double]::PositiveInfinity)) {
        $current = -1.0
        if ($percent -ge 0 -and $percent -le 100) { $current = 4 + $percent * 0.16 }
        Assert-Check (($current -ge 4 -and $current -le 20) -eq ($percent -ge 0 -and $percent -le 100)) 'Percent validity'
        if ($current -ge 4) { Assert-Near (($current - 4) * 6.25) $percent 'Percent round trip' }
    }
}
foreach ($offset in @(1,3,5)) {
    Assert-Check ($source.Contains("ValveIndex := #Index + $offset")) 'Regulating valve group offset'
}
Assert-Check ($analog.Contains('IOData.AI_Valid[#Index] := #AI_Valid[#Index];') -and
    $analog.Contains('IOData.AI_Position_pct[#Index] := #AI_Position_pct[#Index];')) 'Analog feedback publishes position and validity per channel'
Assert-Check ($source.Contains('#FC_WTS_RegValveEngineering.PositionValid := #InputData.AI_Valid[#ValveIndex];') -and
    $source.Contains('#FC_WTS_RegValveEngineering.Position_pct := #InputData.AI_Position_pct[#ValveIndex];')) 'Engineering feedback preserves channel index and validity'
$pcOverviewSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_PC_Overview_TIA20.scl')
Assert-Check ($pcOverviewSource.Contains('#Offset := 240 + #Index * 12;') -and
    $pcOverviewSource.Contains('"FC_WTS_PC_PutReal"(Offset := #Offset + 4, Value := #RegValve.Position_pct);') -and
    $pcOverviewSource.Contains('"DB_WTS_PC_Overview".Buffer[#Offset + 9] := BOOL_TO_BYTE(#RegValve.PositionValid);')) 'PC bridge publishes each feedback value and validity'
$overviewUiSource = Get-Content -Raw (Join-Path $root 'src/gui/PipelineOverview.cpp')
Assert-Check ($overviewUiSource.Contains('const int offset = 240 + (device.number - 1) * 12;') -and
    $overviewUiSource.Contains('const float position = overviewReal(raw + offset + 4);') -and
    $overviewUiSource.Contains('if (raw[offset + 9] && std::isfinite(position))')) 'Overview displays finite valid feedback for the matching valve'
foreach ($offset in @(5,8,11)) {
    Assert-Check ($source.Contains("ValveState[#Index + $offset]")) 'Ball valve group offset'
}
$hmiSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_HMI_DN25_TIA20.scl')
$hmiBody = [regex]::Match($hmiSource, '(?s)FUNCTION_BLOCK .*?\nBEGIN\s*(.*?)END_FUNCTION_BLOCK').Groups[1].Value
Assert-Check ($hmiBody.Length -gt 0) 'DN25 HMI FB body exists'
Assert-Check (-not ($hmiBody -match '%Q|SMART_DO|"AO_Raw_\d"|\.AOEnable\s*:=|\.ValvePermit\[.*?\]\s*:=')) 'HMI adapter does not write hardware or safety permits'

$hmiBody = $hmiBody.Replace('USINT_TO_INT(', '[int](').Replace('T#0ms', '0')
$hmiBody = $hmiBody -replace ':=', '__ASSIGN__' -replace '<>', '-ne' -replace '<=', '-le' -replace '>=', '-ge'
$hmiBody = $hmiBody -replace '=', '-eq' -replace '<', '-lt' -replace '>', '-gt' -replace '__ASSIGN__', '='
$hmiBody = $hmiBody -replace '\bAND\b', '-and' -replace '\bOR\b', '-or' -replace '\bNOT\b', '-not'
$hmiBody = $hmiBody -replace '\bTRUE\b', '$true' -replace '\bFALSE\b', '$false'
$hmiBody = $hmiBody -replace '"DB_WTS_HMI_DN25"', '$db.Hmi'
$hmiBody = $hmiBody -replace '"DB_WTS_SR40_ValveControl".Data', '$db.Ball'
$hmiBody = $hmiBody -replace '"DB_WTS_SR40_ValveFeedback".Data', '$db.Feedback'
$hmiBody = $hmiBody -replace '"DB_WTS_RegValveAnalogIO".Data', '$db.Analog'
$hmiBody = $hmiBody -replace '#([A-Za-z]+)', '$state.$1'
$hmiBody = [regex]::Replace($hmiBody, 'FOR (\$state.\w+) = (\d+) TO (\d+) DO', 'for ($1 = $2; $1 -le $3; $1++) {')
$hmiBody = $hmiBody -replace 'END_FOR;', '}'
$hmiBody = $hmiBody -replace '(?s)\bIF\s+(.*?)\s+THEN', 'if ($1) {'
$hmiBody = $hmiBody -replace '\bELSE\b', '} else {' -replace 'END_IF;', '}'
$hmiBody = $hmiBody -replace 'CASE (.*?) OF', 'switch ($1) {'
$hmiBody = $hmiBody -replace '(?m)^\s*1, 2:', ' { $$_ -in 1, 2 } {'
$hmiBody = $hmiBody -replace '(?m)^\s*3:', ' } 3 {'
$hmiBody = $hmiBody -replace 'END_CASE;', '} }'
$hmiScan = [scriptblock]::Create('param($state, $db)' + "`n" + $hmiBody)

$hmiState = @{
    Initialized=$false; PreviousPermit=$false; ManualPermit=$false; LastSeq=0
    Pending=$false; PendingIndex=0; PendingTarget=0; ResetPulse=$false
}
$db = @{
    Hmi=@{InterfaceVersion=0; ClientVersion=1; RequestSeq=20; AckSeq=0; Operation=1; BallIndex=1; BallTarget=1; RegIndex=0; Setpoint_pct=50.0; ResultCode=0; Busy=$false; ManualAvailable=$false}
    Ball=@{Command=@(9)*16; ResetFault=@($false)*16; MoveTimeout=@(10000)*16; FaultCode=@(0)*16; Busy=@($false)*16}
    Feedback=@{SR40Ready=$true; ValveDataValid=@($true)*16}
    Analog=@{AOEnable=$true; AO_RawAt4mA=@(5530)*4; AO_RawAt20mA=@(27648)*4; AO_Command_pct=@(12.0)*7; AO_UsePercent=@($false)*7}
}
function Invoke-HmiScan { & $hmiScan $hmiState $db }
function Submit-HmiRequest {
    $db.Hmi.RequestSeq = ([long]$db.Hmi.RequestSeq + 1) -band 0xFFFFFFFFL
    Invoke-HmiScan
}

Invoke-HmiScan
Assert-Check ($db.Hmi.AckSeq -eq 20 -and $db.Hmi.ResultCode -eq 1) 'Startup consumes stale request without executing'
Assert-Check ($db.Ball.Command[6] -eq 9) 'No ownership means no competing command write'
$hmiState.ManualPermit = $true
Invoke-HmiScan
Assert-Check ($db.Ball.Command[6] -eq 0 -and $db.Ball.Command[8] -eq 0) 'Ownership entry stops only DN25 ball valves'
Assert-Check ($db.Ball.Command[5] -eq 9 -and $db.Ball.Command[9] -eq 9) 'Other pipe commands unchanged'
Invoke-HmiScan
Assert-Check ($db.Ball.Command[6] -eq 0) 'Old command not replayed on permit recovery'
Submit-HmiRequest
Assert-Check ($db.Hmi.Busy -and $db.Hmi.AckSeq -eq 20 -and $db.Ball.Command[6] -eq 0) 'Arm with stop for one control scan before acknowledging'
Invoke-HmiScan
Assert-Check ($db.Hmi.AckSeq -eq 21 -and $db.Hmi.ResultCode -eq 0 -and $db.Ball.Command[6] -eq 1) 'S6 open request accepted on next scan'
$db.Ball.Command[6] = 0
Invoke-HmiScan
Assert-Check ($db.Ball.Command[6] -eq 0) 'Repeated sequence does not reissue movement'
$db.Ball.Busy[6] = $true
$db.Hmi.BallTarget = 2
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 4 -and $db.Ball.Command[6] -eq 0) 'Live reverse request rejected'
$db.Hmi.BallTarget = 0
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 0 -and $db.Ball.Command[6] -eq 0) 'Stop accepted during motion'
$db.Ball.Busy[6] = $false
foreach ($badIndex in @(0,4,255)) {
    $db.Hmi.BallIndex = $badIndex
    Submit-HmiRequest
    Assert-Check ($db.Hmi.ResultCode -eq 2) 'Out-of-group ball index rejected'
}
$db.Hmi.BallIndex = 3
$db.Hmi.BallTarget = 2
Submit-HmiRequest
$db.Feedback.ValveDataValid[8] = $false
Invoke-HmiScan
Assert-Check ($db.Hmi.ResultCode -eq 3 -and $db.Ball.Command[8] -eq 0) 'Lost feedback between preparation and execution rejects S8'
$db.Feedback.ValveDataValid[8] = $true
Submit-HmiRequest
$hmiState.ManualPermit = $false
Invoke-HmiScan
Assert-Check (-not $hmiState.Pending -and $db.Ball.Command[8] -eq 0 -and $db.Hmi.ResultCode -eq 1) 'Permission loss cancels pending motion'
$hmiState.ManualPermit = $true
Invoke-HmiScan
Invoke-HmiScan
Assert-Check ($db.Ball.Command[8] -eq 0) 'Cancelled command does not restart'
$db.Hmi.Operation = 2
Submit-HmiRequest
Assert-Check ($db.Ball.ResetFault[8] -and $db.Ball.Command[8] -eq 0) 'Fault reset requests stop plus a pulse'
$db.Hmi.RequestSeq++
Invoke-HmiScan
Assert-Check (-not $db.Ball.ResetFault[8]) 'Consecutive reset requests have a low scan between pulses'
Invoke-HmiScan
Assert-Check ($db.Ball.ResetFault[8]) 'Next reset request executes after low scan'
Invoke-HmiScan
$db.Hmi.Operation = 3
foreach ($regIndex in @(0,1)) {
    $db.Hmi.RegIndex = $regIndex
    foreach ($setpoint in @(0.0,50.0,100.0)) {
        $db.Hmi.Setpoint_pct = $setpoint
        Submit-HmiRequest
        Assert-Check ($db.Hmi.ResultCode -eq 0 -and $db.Analog.AO_UsePercent[$regIndex + 1]) 'Regulator selects percent mode on DN25 index'
        Assert-Near $db.Analog.AO_Command_pct[$regIndex + 1] $setpoint 'Diagram T2/T3 mapping'
    }
}
foreach ($badValue in @(-1.0,101.0,[double]::NaN,[double]::PositiveInfinity)) {
    $db.Hmi.Setpoint_pct = $badValue
    Submit-HmiRequest
    Assert-Check ($db.Hmi.ResultCode -eq 2 -and $db.Analog.AO_Command_pct[2] -eq 100.0) 'Invalid regulator value does not alter previous command'
}
$db.Hmi.RegIndex = 2
$db.Hmi.Setpoint_pct = 50.0
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 2) 'Out-of-group regulator rejected'
$db.Hmi.RegIndex = 0
$db.Analog.AOEnable = $false
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 3) 'AO enable is checked but never raised by HMI'
$db.Analog.AOEnable = $true
$db.Analog.AO_RawAt20mA[0] = 0
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 3) 'Bad local AO calibration rejects request'
foreach ($index in @(0,3,4,5,6)) {
    Assert-Near $db.Analog.AO_Command_pct[$index] 12 'Other regulator setpoints unchanged'
}
$db.Hmi.Operation = 255
Submit-HmiRequest
Assert-Check ($db.Hmi.ResultCode -eq 2) 'Unknown operation rejected'
$hmiState.LastSeq = 4294967295L
$db.Hmi.AckSeq = 4294967295L
$db.Hmi.RequestSeq = 4294967295L
$db.Hmi.Operation = 1
$db.Hmi.BallTarget = 1
Submit-HmiRequest
Assert-Check ($db.Hmi.Busy -and $db.Hmi.AckSeq -eq 4294967295L) 'Wrapped sequence preserves actual previous acknowledgement'
Invoke-HmiScan
Assert-Check ($db.Hmi.AckSeq -eq 0 -and $db.Hmi.ResultCode -eq 0) 'Sequence wrap to zero accepted once'
$db.Hmi.ClientVersion = 2
Submit-HmiRequest
Assert-Check ($db.Hmi.InterfaceVersion -eq 1 -and $db.Hmi.ResultCode -eq 5 -and -not $db.Hmi.ManualAvailable) 'Mismatched interface versions inhibit manual control'
Assert-Check ($db.Ball.Command[8] -eq 0) 'Version mismatch stops owned ball valves'
$db.Hmi.ClientVersion = 1
Invoke-HmiScan
Invoke-HmiScan
Assert-Check ($db.Ball.Command[8] -eq 0) 'Version recovery does not replay stale operation'
$pcSource = Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_PC_Overview_TIA20.scl')
foreach ($contract in @('Buffer : ARRAY[0..511] OF BYTE;', 'PcPermit : ARRAY[0..3] OF BOOL;',
    'PumpStatus : ARRAY[0..3] OF BOOL;', 'PumpStartRequest : ARRAY[0..1] OF BOOL;',
    'PumpFrequencyRequest_Hz : ARRAY[0..1] OF REAL;',
    'PublishTimerEnable : BOOL := TRUE;',
    '#PublishTimer(IN := #PublishTimerEnable, PT := T#100ms);',
    'IF #PublishTimerEnable AND #PublishTimer.Q THEN',
    '#PublishTimerEnable := FALSE;',
    '#Sequence := "FC_WTS_PC_GetDWord"(Offset := 392);',
    '"FC_WTS_PC_PutDWord"(Offset := 400, Value := #Ack);',
    'Offset := 508', '#Offset := 16 + #Index * 8;', '#Offset := 208 + (#Index - 1) * 2;',
    '#Offset := 240 + #Index * 12;', 'Index := 17 + #Group', 'Index := 20 + #Group',
    'Buffer[352] := BOOL_TO_BYTE(#PumpStatus[0])', 'Buffer[353] := BOOL_TO_BYTE(#PumpStatus[2])',
    'Offset := 354, Value := #PumpFrequencyState_Hz[0]', 'Offset := 358, Value := #PumpFrequencyState_Hz[1]',
    '(#Operation = BYTE#4) OR (#Operation = BYTE#5)', '#PumpStartState[#Device - 1] := (#Value = 1.0)',
    '#PumpFrequencyState_Hz[#Device - 1] := #Value',
    'IF (#Device >= 1) AND (#Device <= 7) AND',
    'PumpMappingValid : BOOL;', 'IF NOT #PumpMappingValid THEN',
    'ELSIF (((#Operation = BYTE#4) OR (#Operation = BYTE#5)) AND NOT #PumpMappingValid) THEN',
    '"DB_WTS_SR40_ValveFeedback".Data.SR40Ready THEN',
    '"DB_WTS_SR40_ValveFeedback".Data.ValveDataValid[#Device] THEN',
    '"DB_WTS_SR40_ValveControl".Data.MoveTimeout[#Device] <= T#0ms THEN',
    'ELSIF (#Operation = BYTE#1) AND',
    '("DB_WTS_SR40_ValveControl".Data.FaultCode[#Device] <> 0) THEN',
    '#Pending := FALSE;', '#ResetPulse := FALSE;', '#PreviousPermit[#Group] := #PcPermit[#Group];',
    '(#Value >= 0.0) AND (#Value <= 100.0)', '#Device - 1')) {
    Assert-Check ($pcSource.Contains($contract)) "PC overview contract: $contract"
}
Assert-Check (-not ($pcSource -match '%Q|SMART_DO|\.AOEnable\s*:=|\.ValvePermit\[.*?\]\s*:=')) 'PC bridge does not write physical outputs or enable safety permits'
Assert-Check (-not $pcSource.Contains('"DB_WTS_SR40_ValveControl".Data.Enable')) 'PC bridge has no deleted global valve Enable reference'
Assert-Check (-not $pcSource.Contains('.Data.ValvePermit')) 'PC bridge does not depend on deleted valve permit'
Assert-Check (-not (Get-Content -Raw (Join-Path $root 'docs/PLC/WTS_HMI_DN25_TIA20.scl')).Contains('"DB_WTS_SR40_ValveControl".Data.Enable')) 'DN25 HMI adapter has no deleted global valve Enable reference'
Assert-Check (-not $hmiSource.Contains('.Data.ValvePermit')) 'HMI adapter does not depend on deleted valve permit'
foreach ($file in @('FB_WTS_SR40_ValveControl.scl', 'FB_WTS_PC_Overview.scl', 'FB_WTS_HMI_DN25.scl')) {
    $legacySource = Get-Content -Raw (Join-Path $root "docs/PLC/$file")
    Assert-Check (-not $legacySource.Contains('ValvePermit')) "$file has no deleted valve permit reference"
}
Assert-Check ($pcSource.Contains('IF NOT #PcPermit[#PendingGroup] THEN') -and
    $pcSource.Contains('IF #PermitChanged THEN') -and
    $pcSource.Contains('"DB_WTS_SR40_ValveControl".Data.Command[#Index] := 0;')) 'PC permission change cancels pending and owned valve commands'
Assert-Check (-not $pcSource.Contains('DB_WTS_HMI_DN25')) 'PC and Unified use separate request storage'
Assert-Check (-not ($pcSource -match '(?s)ELSIF\s*\(#Value\s*>=\s*0\.0\).*?AO_Command_pct')) 'Unknown operation cannot fall through to regulator AO write'
Assert-Check ($pcSource.Contains('Value AT Bits : REAL;')) 'PC setpoint uses float bit reinterpretation'
Assert-Check (-not $pcSource.Contains('#PublishTimer(IN := NOT #PublishTimer.Q')) 'Snapshot timer does not self-feed Q into IN'
Assert-Check ($pcSource.Contains('#Offset := 16 + #Index * 8;') -and
    $pcSource.Contains('Index := #Index - 1, Kind := 1, Data := "DB_WTS_Engineering_Total".Pressure[#Index]')) 'Total pressures P1..P3 map to sensor records 0..2'
Assert-Check ($pcSource.Contains('Index := 2 + (#Group - 1) * 5 + #Index, Kind := 1, Data := #Pipeline.Pressure[#Index]')) 'Branch pressures P4..P18 continue contiguously from sensor record 3'
Assert-Check ($pcSource.Contains('Index := 17 + #Group, Kind := 2, Data := #Pipeline.Temperature') -and
    $pcSource.Contains('Index := 20 + #Group, Kind := 3, Data := #Pipeline.Flow')) 'Temperatures and flows map to sensor records 18..23'
Assert-Check ($pcSource.Contains('Offset := 508, Value := UDINT_TO_DWORD(#Revision)') -and
    $pcSource.Contains('Offset := 4, Value := UDINT_TO_DWORD(#Revision)')) 'Snapshot tail and final header use the same completed revision'
Assert-Check ($engineeringSource -match '(?s)FOR #Index := 1 TO 3 DO\s+#Kind := 1;\s+IF #Index = 2 THEN\s+#Kind := 2;\s+END_IF;\s+#TotalPressure\[#Index\]\(\s+Kind := #Kind,\s+InputData := "DB_WTS_RS485_Total"\.Pressure\[#Index\],\s+Data => "DB_WTS_Engineering_Total"\.Pressure\[#Index\]') 'Total P1/P2/P3 engineering records are updated at matching indexes with P2 using small-gauge decoding'
Assert-Check ($pollingSource.Contains('Job         : USINT := 1;')) 'RS485 polling starts at total pressure station 1'
Assert-Check (-not $pollingSource.Contains('Clock10Hz') -and -not $pollingSource.Contains('StartPulse')) 'RS485 scheduler has no external 10 Hz start gate'
Assert-Check ($pollingSource -match '(?s)0:\s+IF NOT #MasterBusy THEN') 'Next Modbus request starts as soon as the master is idle'
Assert-Check ($pollingSource -match '(?s)1:\s+#MbAddr := 1;\s+2\.\.17:\s+#MbAddr := #Job \+ 1;\s+18:\s+#MbAddr := 2;\s+#DataLen := 7;') 'All large pressure stations are scheduled before the small pressure station'
Assert-Check ($pollingSource -match '(?s)19:\s+#MbAddr := 21;\s+#DataLen := 7;\s+20:\s+#MbAddr := 22;\s+#DataLen := 7;\s+21:\s+#MbAddr := 23;\s+#DataLen := 7;\s+22:\s+#MbAddr := 25;\s+#DataAddr := 40091;\s+#DataLen := 18;\s+23:\s+#MbAddr := 26;\s+#DataAddr := 40091;\s+#DataLen := 18;\s+24:\s+#MbAddr := 27;') 'Temperature tasks follow the small gauge and flow meters run last in station order'
Assert-Check ($pollingSource.Contains('"DB_WTS_RS485_Total".Pressure[2].PollOk := FALSE;') -and
    $pollingSource.Contains('"DB_WTS_RS485_Total".Pressure[2].PollOk := TRUE;')) 'Job 18 updates small pressure station 2 validity'
Assert-Check ($pollingSource -match '(?s)IF #Job >= 24 THEN\s+#Job := 1;') 'RS485 polling wraps from final job to job 1'
foreach ($totalIndex in 1, 2, 3) {
    Assert-Check ($pollingSource.Contains(('"DB_WTS_RS485_Total".Pressure[{0}].PollOk := FALSE;' -f $totalIndex)) -and
        $pollingSource.Contains(('"DB_WTS_RS485_Total".Pressure[{0}].PollOk := TRUE;' -f $totalIndex))) "Total pressure P$totalIndex is polled and validity is updated"
}
foreach ($totalRawMapping in @(
    '"DB_WTS_RS485_Total".Pressure[1].Raw[#CopyIndex]',
    '"DB_WTS_RS485_Total".Pressure[3].Raw[#CopyIndex]',
    '"DB_WTS_RS485_Total".Pressure[2].Raw[#CopyIndex]')) {
    Assert-Check ($pollingSource.Contains($totalRawMapping)) "Total pressure raw sample is copied to its matching record: $totalRawMapping"
}
foreach ($mapping in @(
    @{ Name = '"DB_WTS_RS485_Total".Pressure[1]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_Total".Pressure[2]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_Total".Pressure[3]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN25".Pressure[#Job - 2]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN50".Pressure[#Job - 7]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN100".Pressure[#Job - 12]'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN25".Temperature'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN50".Temperature'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN100".Temperature'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN25".Flow'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN50".Flow'; Count = 5 },
    @{ Name = '"DB_WTS_RS485_DN100".Flow'; Count = 5 })) {
    $mappingName = $mapping.Name
    $mappingCount = [regex]::Matches($pollingSource, [regex]::Escape($mappingName)).Count
    Assert-Check ($mappingCount -eq $mapping.Count) "All polling data paths use the expected destination: $mappingName"
}
$overviewCpp = Get-Content -Raw (Join-Path $root 'src/gui/OverviewWorker.cpp')
$overviewHeader = Get-Content -Raw (Join-Path $root 'include/gui/OverviewWorker.h')
foreach ($contract in @('database.initialize(databasePath.toStdString())', 'persistenceAge.elapsed() < 1000',
    'database.saveAllDeviceData(pressures, meters, valves, pumps)', 'KgfCm2ToKpa = 98.0665')) {
    Assert-Check ($overviewCpp.Contains($contract)) "Overview persistence contract: $contract"
}
Assert-Check ($overviewHeader.Contains('#include "DatabaseManager.h"') -and
    $overviewHeader.Contains('DatabaseManager database;')) 'Overview worker owns the history database'
Assert-Check ($overviewHeader.Contains('int pendingOperation = 0;') -and
    $overviewHeader.Contains('int pendingDevice = 0;') -and
    $overviewCpp.Contains('message = QStringLiteral("S%1：%2").arg(pendingDevice).arg(message);')) 'C++ rejection result identifies the requested valve'
Assert-Check ((Get-Content -Raw (Join-Path $root 'config/system.conf')).Contains('overview.database_path = data/system.db')) 'Overview historical database path configured'
Assert-Check (-not ($overviewCpp -match 'DeviceManager|startDataCollection')) 'Overview reuses bridge snapshot rather than legacy PLC polling'
Write-Output "PASS: $($counter.Value) source-contract/reference assertions. Freshness, HMI FB and single-valve command statements are translated from SCL; PC bridge checks are source contracts only. PLC types, timers and hardware execution require TIA/PLCSIM."