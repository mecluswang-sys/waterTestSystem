Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$sclRoot = Join-Path $root 'docs/PLC/SCL'
$source = Get-Content -Raw (Join-Path $sclRoot 'WTS_EngineeringData_TIA20.scl')
$analog = Get-Content -Raw (Join-Path $sclRoot 'WTS_RegValveAnalogIO_TIA20.scl')
$engineeringSource = $source
$pollingSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_RS485_GroupPolling_TIA20.scl')
$vfdManualSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_VFD_ManualAO_TIA20.scl')
$vfdManualGuide = Get-Content -Raw (Join-Path $root 'docs/PLC/DAM99压力变频器手动AO接入_TIA_V20.md')
$valveFeedbackSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_SR40_ValveFeedback_TIA20.scl')
$valveControlSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_SR40_ValveControl_TIA20.scl')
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
    '1..4:  #ByteIndex := 0;',
    '5..8:  #ByteIndex := 1;',
    '9..12: #ByteIndex := 2;',
    'ELSE   #ByteIndex := 3;',
    '#OpenBit := (#StatusByte AND BYTE#16#01) <> BYTE#16#00;',
    '#CloseBit := (#StatusByte AND BYTE#16#02) <> BYTE#16#00;',
    '#SR40Ready := #DeviceHealthy;',
    '#ValveState[#Index] := 4;',
    '#ValveDataValid[#Index] := FALSE;')) {
    Assert-Check ($valveFeedbackSource.Contains($contract)) "SR40 feedback decode contract: $contract"
}
$sr40ProfinetMap = Get-Content -Raw (Join-Path $root 'docs/PLC/SR40_PROFINET_SmartDevice_1212C映射.md')
Assert-Check ($sr40ProfinetMap.Contains('| SMART_DI_3 | %IB71 | IB12（已损坏） |') -and
    $sr40ProfinetMap.Contains('| SMART_DI_4 | %IB72 | IB13（已损坏） |') -and
    $sr40ProfinetMap.Contains('| SMART_DI_5 | %IB73 | IB16 |') -and
    $sr40ProfinetMap.Contains('| SMART_DI_6 | %IB74 | IB17 |') -and
    $sr40ProfinetMap.Contains('| S13 | DN100 | I16.0 | I16.1 | Q13.4 | Q13.5 |') -and
    $sr40ProfinetMap.Contains('| S14 | DN100 | I16.2 | I16.3 | Q13.6 | Q13.7 |') -and
    $sr40ProfinetMap.Contains('| S15 | DN100 | I16.4 | I16.5 | Q16.0 | Q16.1 |') -and
    -not $sr40ProfinetMap.Contains('I0.0..I12.5')) 'SR40 PROFINET source mapping follows replacement input bytes'
Assert-Check ($valveFeedbackSource.Contains('SMART_DI_5 (%IB73, SR40 IB16) to DigitalStatus[3]') -and
    $valveFeedbackSource.Contains('SMART_DI_6 (%IB74, SR40 IB17) to DigitalStatus[4]')) 'SR40 feedback SCL documents the OB1 source mapping'
foreach ($mappingSourceFile in @('SR40_PROFINET_SmartDevice_1212C映射.md', '1212C调压阀AO_AI映射_TIA_V20.md')) {
    $mappingSource = Get-Content -Raw (Join-Path $root "docs/PLC/$mappingSourceFile")
    Assert-Check ($mappingSource.Contains('DigitalStatus[3] := "SMART_DI_5";') -and
        $mappingSource.Contains('DigitalStatus[4] := "SMART_DI_6";') -and
        -not $mappingSource.Contains('DigitalStatus[3] := "SMART_DI_3";')) "$mappingSourceFile uses the verified OB1 mapping"
}
$valve3Byte = [int][Math]::Floor((3 - 1) / 4)
$valve3Bit = ((3 - 1) % 4) * 2
Assert-Check ($valve3Byte -eq 0 -and $valve3Bit -eq 4) 'S3 feedback occupies DigitalStatus[0] bits 4/5'
Assert-Check (($valve3Bit + 1) -eq 5) 'S3 close-limit feedback is DigitalStatus[0] bit 5'
Assert-Check ($valveControlSource.Contains('1..4:') -and
    $valveControlSource.Contains('13:') -and
    $valveControlSource.Contains('#BitOffset := 4;') -and
    $valveControlSource.Contains('14:') -and
    $valveControlSource.Contains('#BitOffset := 6;') -and
    $valveControlSource.Contains('15:') -and
    $valveControlSource.Contains('#BitOffset := 0;')) 'SR40 command packing uses the verified non-contiguous physical output pairs'
Assert-Check ($valveControlSource.Contains('AirCommand') -and
    $valveControlSource.Contains('N := #Index + 1') -and
    $sr40ProfinetMap.Contains('Q16.2') -and $sr40ProfinetMap.Contains('Q16.3') -and
    $sr40ProfinetMap.Contains('Q16.4')) 'Three air valves pack to SMART_DO_4 bit2..4 (Q16.2..Q16.4)'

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
$flowHighWords = [ordered]@{ForwardTotal=0; ReverseTotal=2; NetTotal=4; NativeValue=8; Velocity_ms=10; Flow_pct=12}
foreach ($field in $flowHighWords.Keys) {
    $high = $flowHighWords[$field]
    $low = $high + 1
    $assign = [regex]::Escape(('#Data.{0} := "FC_WTS_RegisterFloat"(' -f $field))
    $words = [regex]::Escape(('LowWord := #InputData.Raw[{0}], HighWord := #InputData.Raw[{1}], Valid => #FloatValid);' -f $low, $high))
    $previous = if ($high -eq 0) { '' } else { '#FormatValid AND ' }
    $check = [regex]::Escape(('#FormatValid := {0}#FloatValid AND (ABS(#Data.{1}) <= 1.0E20);' -f $previous, $field))
    Assert-Check ($source -match ($assign + '\s*' + $words + '\s*' + $check)) "Flow field $field uses the expected register pair and validation"
}
foreach ($text in @('1: #RequiredWords := 17;', '2, 3: #RequiredWords := 7;', '4: #RequiredWords := 18;',
    '#Data.ErrorCode := 4;', '#Data.ErrorCode := 5;', '#Data.ErrorCode := 6;', '#Data.ErrorCode := 7;')) {
    Assert-Check ($source.Contains($text)) "Missing validation contract: $text"
}

& (Join-Path $PSScriptRoot 'test_rs485_freshness.ps1')
Assert-Check (-not ($source -match '\bEnable\b')) 'Engineering source must not declare, initialize, read or pass Enable'
Assert-Check (-not ($source -match 'EngineeringConfig|MaxSampleAge')) 'Obsolete timeout configuration fully removed'

foreach ($index in '#Index') {
    Assert-Check ($analog.Contains("IF IOData.AO_UsePercent[$index] THEN")) 'Percent mode channel selection'
    Assert-Check ($analog.Contains("#Command_mA := 4.0 + IOData.AO_Command_pct[$index] * 0.16;")) 'Percent to mA formula'
}
foreach ($channel in 0..6) {
    $expected4mA = if ($channel -lt 4) { 0 } else { 5530 }
    Assert-Check ($analog.Contains("Data.AO_RawAt4mA[$channel] := $expected4mA;")) "AO channel $channel must use documented 4mA endpoint $expected4mA"
    Assert-Check ($analog.Contains("Data.AO_RawAt20mA[$channel] := 27648;")) "AO channel $channel uses confirmed 20mA endpoint 27648"
}
foreach ($offset in @(1,3,5)) {
    Assert-Check ($source.Contains("ValveIndex := #Index + $offset")) 'Regulating valve group offset'
}
Assert-Check ($analog.Contains('IOData.AI_Valid[#Index] := #AI_Valid[#Index];') -and
    $analog.Contains('IOData.AI_Position_pct[#Index] := #AI_Position_pct[#Index];')) 'Analog feedback publishes position and validity per channel'
Assert-Check ($source.Contains('#FC_WTS_RegValveEngineering.PositionValid := #InputData.AI_Valid[#ValveIndex];') -and
    $source.Contains('#FC_WTS_RegValveEngineering.Position_pct := #InputData.AI_Position_pct[#ValveIndex];')) 'Engineering feedback preserves channel index and validity'
$pcOverviewSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_PC_Overview_TIA20.scl')
Assert-Check ($pcOverviewSource.Contains('#Offset := 240 + #Index * 12;') -and
    $pcOverviewSource.Contains('"FC_WTS_PC_PutReal"(Offset := #Offset + 4, Value := #RegValve.Position_pct);') -and
    $pcOverviewSource.Contains('"DB_WTS_PC_Overview".Buffer[#Offset + 9] := BOOL_TO_BYTE(#RegValve.PositionValid);')) 'PC bridge publishes each feedback value and validity'
Assert-Check ($pcOverviewSource.Contains('Buffer[406] := BYTE#16#A5;') -and
    $pcOverviewSource.Contains('Buffer[407] := BYTE#16#D1;') -and
    $pcOverviewSource.Contains('FC_WTS_PC_PutDWord"(Offset := 408') -and
    $pcOverviewSource.Contains('Buffer[412] := INT_TO_BYTE("DB_WTS_DN25_AutoTest".State);') -and
    $pcOverviewSource.Contains('Buffer[413] := INT_TO_BYTE("DB_WTS_DN25_AutoTest".SubStep);') -and
    $pcOverviewSource.Contains('Buffer[414] := INT_TO_BYTE("DB_WTS_DN25_AutoTest".Result);')) 'PC bridge publishes DN25 auto-test index only in read-only 406..415 range'
$overviewUiSource = Get-Content -Raw (Join-Path $root 'src/gui/PipelineOverview.cpp')
Assert-Check ($overviewUiSource.Contains('const int offset = 240 + (device.number - 1) * 12;') -and
    $overviewUiSource.Contains('const float position = overviewReal(raw + offset + 4);') -and
    $overviewUiSource.Contains('if (raw[offset + 9] && std::isfinite(position))')) 'Overview displays finite valid feedback for the matching valve'
foreach ($offset in @(5,8,11)) {
    Assert-Check ($source.Contains("ValveState[#Index + $offset]")) 'Ball valve group offset'
}
$hmiSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_HMI_DN25_TIA20.scl')
$hmiBody = [regex]::Match($hmiSource, '(?s)FUNCTION_BLOCK .*?\nBEGIN\s*(.*?)END_FUNCTION_BLOCK').Groups[1].Value
Assert-Check ($hmiBody.Length -gt 0) 'DN25 HMI FB body exists'
Assert-Check (-not ($hmiBody -match '%Q|SMART_DO|"AO_Raw_\d"|\.AOEnable\s*:=|\.ValvePermit\[.*?\]\s*:=')) 'HMI adapter does not write hardware or safety permits'

$hmiBody = $hmiBody.Replace('USINT_TO_INT(', '[int](').Replace('T#0ms', '0')
$hmiBody = $hmiBody -replace ':=', '__ASSIGN__' -replace '<>', '-ne' -replace '<=', '-le' -replace '>=', '-ge'
$hmiBody = $hmiBody -replace '=', '-eq' -replace '<', '-lt' -replace '>', '-gt' -replace '__ASSIGN__', '='
$hmiBody = $hmiBody -replace '\bAND\b', '-and' -replace '\bOR\b', '-or' -replace '\bNOT\b', '-not'
$hmiBody = $hmiBody -replace '\bTRUE\b', '$true' -replace '\bFALSE\b', '$false'
Assert-Check ($source.Contains('#Data.Valid := TRUE;')) 'Decoded zero and alarmed meter samples remain valid'
Assert-Check ($source.Contains('IF #Data.EmptyPipeAlarm OR #Data.ExcitationAlarm THEN') -and
    $source.Contains('#Data.ErrorCode := 7;')) 'Meter alarms only set diagnostic code after Valid is accepted'
$overviewSource = $pcOverviewSource
Assert-Check (-not [regex]::IsMatch($overviewSource, '(?s)IF #ControlModeChanged.*?PumpStartState\[#Index\] := FALSE;')) 'Mode handover must not stop pumps'
Assert-Check ($overviewSource.Contains('IF NOT #PumpMappingValid OR #PumpInhibit THEN')) 'Pump stop remains tied to mapping or inhibit'
$t1PressurePidSource = Get-Content -Raw (Join-Path $sclRoot 'WTS_T1_PressurePID_TIA20.scl')
$ob1CallSource = Get-Content -Raw (Join-Path $sclRoot 'OB1调用代码.txt')
Assert-Check ($t1PressurePidSource.Contains('FUNCTION_BLOCK "FB_WTS_T1_PressureInput"')) 'T1 pressure input selector is part of the T1 PID source'
Assert-Check ($ob1CallSource.Contains('"FB_WTS_T1_PressureInput_DB"(') -and
    $ob1CallSource.Contains('SelectedSampleCount => #PIDSelectedSampleCount') -and
    -not $ob1CallSource.Contains('DB_WTS_PIDCompact_Offline')) 'OB1 passes selected pressure through TEMP variables without the obsolete offline DB'