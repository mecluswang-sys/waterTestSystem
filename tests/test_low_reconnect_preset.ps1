$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$preset = Get-Content -Raw (Join-Path $root 'FC_WTS_LowReconnectPreset.scl')
foreach ($required in @(
    'NOT #MapOK OR NOT ((#Frequency >= #MinHz) AND (#Frequency <= #MaxHz))'
    'RegValve.PositionValid AND'
    'RegValve.Position_pct - 30.0) <= 3.0'
    'LargeAppliedValid', 'SmallAppliedValid', 'LargeApplied_mA', 'SmallApplied_mA'
    'NOT "DB_WTS_VFD_ManualAO".Data.WritePending'
    'NOT "DB_WTS_VFD_ManualAO".Data.WriteFault'
    'NOT "DB_WTS_VFD_ManualAO".Data.WriteBlocked'
    '#SignalSpan := #Frequency * 16.0 / 50.0;'
    '<= #SignalSpan * 0.01)'
)) {
    if (-not $preset.Contains($required)) { throw "Missing shared preset condition: $required" }
}
foreach ($file in @('FB_WTS_BranchAutoTest.scl')) {
    $auto = Get-Content -Raw (Join-Path $root $file)
    $step = [regex]::Match($auto, '(?ms)^\s*620:(.*?)(?=^\s*\d+:)').Groups[1].Value
    if ($step -notmatch '(?s)"FC_WTS_LowReconnectPreset"\(TargetPressure := #Recipe\.LowPressureTarget,\s*MinHz := #Recipe\.MinHz, MaxHz := #Recipe\.MaxHz\);.*?IF #LowPreset = 2013 THEN #Fault := #LowPreset;.*?#Request.T1Preset := TRUE;.*?IF NOT #Enter AND \(#LowPreset = 1\) AND #Opened\[[^]]+\] AND #Opened\[[^]]+\] AND #Field.PathVerified THEN\s*#NextKey := 710;') { throw "Wrong 620 handoff in $file" }
}
$bridge = Get-Content -Raw (Join-Path $root 'WTS_PC_Overview_TIA20.scl')
$ob1 = Get-Content -Raw (Join-Path $root 'OB1调用代码.txt')
$pidCall = [regex]::Match($ob1, '(?s)"FB_WTS_T1_PressurePID_DB"\((.*?)\s*Target_kgf_cm2 :=').Groups[1].Value
foreach ($line in @('DN25', 'DN50', 'DN100')) {
    $db = '"DB_WTS_{0}_AutoTest"' -f $line
    $stage = '(({0}.State = 6) AND ({0}.SubStep = 20))' -f $db
    if (-not $bridge.Contains(('#LowPresetStage := ({0}.State = 6) AND ({0}.SubStep = 20);' -f $db)) -or
        -not $pidCall.Contains($stage)) { throw "Missing retry or PID hold for $line" }
    $adapter = Get-Content -Raw (Join-Path $root "WTS_${line}_AutoOB1_TIA20.scl")
    if ($adapter -notmatch ('(?s)IF ' + [regex]::Escape($db) + '\.Request\.T1Preset.*?AO_Command_pct\[0\] := 30\.0;')) { throw "Missing T1 preset output for $line" }
}
if ($bridge -notmatch '(?s)IF #PresetStage AND.*?NOT #DN100PresetRetryPulse THEN.*?#PresetSignalSpan := #LargePumpMappedFrequency_Hz \* 16\.0 / 50\.0;.*?SEL\(G := #LowPresetStage, IN0 := 0\.001, IN1 := #PresetSignalSpan \* 0\.01\).*?#PumpFrequencyApplyRequest\[#AutoPumpIndex\] := TRUE;') { throw 'Retry must use the same low-pressure tolerance and retain the high-pressure tolerance' }
'PASS: three-line low-pressure preset, valve-path handoff, frequency retry and PID hold (source checks)'