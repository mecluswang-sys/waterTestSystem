$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$bridge = Get-Content -Raw (Join-Path $root 'WTS_PC_Overview_TIA20.scl')
$sequence = Get-Content -Raw (Join-Path $root 'WTS_LargePumpPressureSequence_TIA20.scl')
$vfd = Get-Content -Raw (Join-Path $root 'WTS_VFD_ManualAO_TIA20.scl')
$ob1 = Get-Content -Raw -LiteralPath (Join-Path $root 'OB1调用代码.txt')

if ($bridge -notmatch '(?s)DATA_BLOCK "DB_WTS_SmallPumpMap30".*?CalibrationConfirmed := FALSE;\s*PointCount := 0;\s*Frequency_Hz\[0\] := 0\.0;') { throw 'Small pump must ship with zero, unconfirmed calibration' }
if ($bridge -notmatch '(?s)#Operation = BYTE#11.*?SmallPump := TRUE, Valid => #LargePumpMapValid.*?IF NOT #LargePumpMapValid THEN\s*#ResultCode := BYTE#2;.*?\.PumpIndex := 0;') { throw 'Small pump build must reject invalid mapping before taking ownership' }
if ($sequence -notmatch '"FC_WTS_PumpMap"\(TargetPressure_kgf_cm2 := #TargetPressure, SmallPump := #SmallPump, Valid => #MapValid\)') { throw 'Shared sequence must map the selected pump' }
if ($vfd -notmatch '(?s)AOWriteLength = 2 THEN\s*Data\.SmallApplied_mA := .*?AOWriteData\[1\].*?AOWriteStart = 16#0051 THEN\s*Data\.SmallApplied_mA := .*?AOWriteData\[0\]') { throw 'Small pump AO must track single and dual writes' }
if ($ob1 -notmatch '(?s)IF #BuildPumpIndex = 0 THEN\s*#BuildPumpRunning := "I0_0";.*?SmallAppliedValid.*?SmallApplied_mA.*?SmallPump := #BuildPumpIndex = 0' -or
    $ob1 -notmatch 'PumpFrequencyApplyRequest\[#BuildPumpIndex\] := TRUE;' -or
    $ob1 -notmatch 'PumpStartRequest\[#BuildPumpIndex\] := FALSE;') { throw 'OB1 must use the selected pump for feedback, frequency and stop' }
foreach ($branch in @('DN25', 'DN50', 'DN100')) {
    $adapter = Get-Content -Raw (Join-Path $root "WTS_${branch}_AutoOB1_TIA20.scl")
    if ($adapter -notmatch 'Field\.PumpRunning := SEL\(G := "DB_WTS_LargePumpPCRequest"\.PumpIndex = 0, IN0 := "I0_1", IN1 := "I0_0"\)') { throw "$branch must use selected pump feedback" }
}
foreach ($file in @('FB_WTS_BranchAutoTest.scl')) {
    $auto = Get-Content -Raw (Join-Path $root $file)
    if ($auto -match '"FC_WTS_LargePumpMap"' -or $auto -notmatch 'SmallPump := "DB_WTS_LargePumpPCRequest"\.PumpIndex = 0') { throw "$file must map the selected pump" }
}
if ($bridge -notmatch '(?s)#AutoPumpIndex := "DB_WTS_LargePumpPCRequest"\.PumpIndex;.*?SmallPump := #AutoPumpIndex = 0.*?PumpFrequencyRequest_Hz\[#AutoPumpIndex\] :=') { throw 'Automatic pressure changes must write the selected pump' }
if ($ob1 -notmatch '(?s)#BuildStop := "DB_WTS_LargePumpPCRequest"\.Stop;.*?PumpStartRequest\[#BuildPumpIndex\] := FALSE;.*?IF #BuildStop THEN\s*"DB_WTS_LargePumpPCRequest"\.PumpIndex := 1;') { throw 'Explicit stop must clear the old pump output before returning to the default pump' }
Write-Output 'PASS: pump selection, automatic pressure routing, AO feedback and stop reset (source checks)'