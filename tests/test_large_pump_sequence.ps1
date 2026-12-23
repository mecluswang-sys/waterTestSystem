$ErrorActionPreference = 'Stop'
$source = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/SCL/WTS_LargePumpPressureSequence_TIA20.scl')
$patterns = @(
    'FUNCTION_BLOCK "FB_WTS_LargePumpPressureSequence"',
    '#ValveRequest\[2\] := USINT#2;',
    '#ValveRequest\[4\] := USINT#1;',
    '#ValveRequest\[5\] := USINT#1;',
    '#ValveRequest\[6\] := USINT#2;',
    '#ValveRequest\[9\] := USINT#2;',
    '#ValveRequest\[12\] := USINT#2;',
    '#ValveNotReady\[#Index\] := NOT #Feedback\.SR40Ready',
    '#T1PositionValid AND \(#T1Position_pct > 5\.0\)',
    'IF #AllValvesReady AND #T1PresetReady AND #FrequencyReady THEN\s*#Step := USINT#20;',
    '(?s)USINT#20:\s*#PumpRunRequest := TRUE;',
    '"FC_WTS_LargePumpMap"\(TargetPressure_kgf_cm2 := #TargetPressure, Valid => #MapValid\)',
    'NOT #AllValvesReady OR NOT #T1PathReady OR NOT #FrequencyReady',
    '#PIDActive AND #PIDOutputValid AND #PIDLocked',
    'IF \(#Step <> USINT#0\) AND \(#Step < USINT#40\) AND',
    '(?s)#Ready := \(#Step = USINT#40\);\s*#Busy := \(#Step <> USINT#0\) AND NOT #Ready AND NOT #Fault;'
)
foreach ($pattern in $patterns) {
    if ($source -notmatch $pattern) { throw "Missing source contract: $pattern" }
}
if ($source -match 'USINT#40:|IF \(#Step >= USINT#30\)') { throw 'Completed build must not control the pump' }
if ($source -match '\b(ExclusivePermit|SafetyPermit|OverpressureSafe|HandoffRequest|HandoffAccepted|HandoffOffer|HandoffComplete)\b') {
    throw 'Removed permit inputs must not appear in the sequence block'
}
$ob1 = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/SCL/OB1调用代码.txt')
$ob1Pattern = '(?s)"FB_WTS_SR40_ValveFeedback_DB"\(.*?\);\s*"FB_WTS_EngineeringData_DB"\(\);.*?"FC_WTS_DN100_AutoOB1"\(\);.*?"FB_WTS_LargePumpPressureSequence_DB"\(\s*Start := "DB_WTS_LargePumpPCRequest"\.Start,\s*Stop := "DB_WTS_LargePumpPCRequest"\.Stop OR NOT "DB_WTS_EmergencyStop"\.PumpPermit OR\s*\("FB_WTS_LargePumpPressureSequence_DB"\.Ready AND NOT "I0_1"\),\s*Reset := "DB_WTS_LargePumpPCRequest"\.Stop,\s*PressureValid := "DB_WTS_Engineering"\.Pressure\[3\]\.Valid,\s*TargetPressure := "DB_WTS_LargePumpPCRequest"\.TargetPressure,\s*PrepareTimeout := T#1m,\s*PumpStartTimeout := T#1m,.*?\);.*?"DB_WTS_LargePumpPCRequest"\.Start := FALSE;\s*"DB_WTS_LargePumpPCRequest"\.Stop := FALSE;'
if ($ob1 -notmatch $ob1Pattern) { throw 'OB1 must consume PC start and stop requests before the SR40 valve controller' }
if ($ob1 -notmatch '(?s)ELSIF "FB_WTS_LargePumpPressureSequence_DB"\.Ready AND NOT "DB_WTS_LargePumpPCRequest"\.Stop AND\s*"DB_WTS_EmergencyStop"\.PumpPermit AND "I0_1" THEN\s*#PumpStartRequest\[1\] := TRUE;') { throw 'OB1 must keep a running pump across completion without bypassing stop conditions' }
if (($source + $ob1) -match 'StabilizeTimeout|StabilizeTimer|FaultCode := USINT#8;') { throw 'Waiting for PID lock must not time out' }
if ([regex]::Matches($ob1, '"FB_WTS_EngineeringData_DB"\(\);').Count -ne 1) { throw 'OB1 must call engineering conversion exactly once' }
foreach ($output in @('ValveRequest\[#Index\]', 'T1PresetRequest', 'FrequencyRequest', 'PumpRunRequest', 'PIDEnable', 'PIDTarget')) {
    if ($ob1 -notmatch ('"FB_WTS_LargePumpPressureSequence_DB"\.' + $output)) { throw "OB1 must connect sequence output: $output" }
}
$bridge = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/SCL/WTS_PC_Overview_TIA20.scl')
if ($bridge -notmatch '(?s)#Operation = BYTE#11.*?"DB_WTS_LargePumpPCRequest"\.Start := TRUE;.*?#Operation = BYTE#12.*?"DB_WTS_LargePumpPCRequest"\.Stop := TRUE;') { throw 'PC bridge must forward start and stop requests' }
if ($bridge -notmatch '(?s)ELSIF \(#Operation = BYTE#11\) THEN\s*IF NOT #PumpInhibit AND #PumpMappingValid THEN\s*#PumpStartState\[1\] := FALSE;\s*#PumpAutoState := FALSE;\s*"DB_WTS_LargePumpPCRequest"\.TargetPressure := #Value;\s*"DB_WTS_LargePumpPCRequest"\.Stop := FALSE;\s*"DB_WTS_LargePumpPCRequest"\.Start := TRUE;') { throw 'PC start bridge must clear old pump state without duplicating sequence and recipe checks' }
$auto = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/SCL/FB_WTS_BranchAutoTest.scl')
$adapter = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot '../docs/PLC/SCL/WTS_DN100_AutoOB1_TIA20.scl')
if ($auto -notmatch 'ELSIF NOT \(#Field\.PIDActiveValidLocked AND #Field\.StabilityWindowOK\) THEN #StartBlockCode := 2014;') { throw 'DN100 startup must use existing pressure readiness fields' }
if ($adapter -notmatch '(?s)Field\.StabilityWindowOK :=\s*"DB_WTS_DN100_AutoOB1"\.Field\.PIDActiveValidLocked AND\s*"DB_WTS_Engineering"\.Pressure\[3\]\.Valid;') { throw 'DN100 stability check must use PID state and P3 validity' }
if (($auto + $adapter) -match 'HighPressureReady') { throw 'The extra HighPressureReady field must not be present' }
Write-Output 'PASS: large pump sequence source contracts'