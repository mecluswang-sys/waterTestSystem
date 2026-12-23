$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$state = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchAutoTest.scl')
$measure = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchMeasure.scl')
$adapter = Get-Content -Raw (Join-Path $root 'WTS_DN100_AutoOB1_TIA20.scl')

foreach ($contract in @(
    '(?s)#IsDN100 := #Line = USINT#100;.*?IF #IsDN100 THEN #Inlet := 12; END_IF;\s*#Isolation := #Inlet \+ 1;\s*#PurgeIsolation := SEL\(G := #IsDN100, IN0 := #Isolation, IN1 := INT#14\);\s*#Outlet := #PurgeIsolation \+ 1;',
    '(?s)#MeasureField\.LeakInletClosed := #Closed\[#Inlet\];\s*#MeasureField\.LeakIsolationClosed := #Closed\[#Isolation\];.*?#Meter\(Line := #Line,.*?Recipe := #Candidate\.Measure, Field := #MeasureField.*?#Meter\(Line := #Line,.*?Recipe := #Recipe\.Measure, Field := #MeasureField',
    '(?s)310,810:.*?IF #Field\.StabilityWindowOK THEN\s*#NextKey := #Key \+ 10;',
    '(?s)320,820:\s*IF NOT #Field\.SetpointAccepted THEN #Fault := 2014;\s*ELSIF #MeterReady THEN #NextKey := #Key \+ 90;',
    '(?s)430,930:\s*IF \(#Key = 930\) AND #MeterReady THEN #NextKey := 1010;\s*ELSIF \(#Key = 430\) AND #MeterReady THEN\s*IF #LifetimeRun THEN #NextKey := 433; ELSE #NextKey := 435;',
    '(?s)480:.*?#Closed\[#Inlet\].*?#Closed\[#Isolation\].*?#Closed\[#PurgeIsolation\].*?#Closed\[#Outlet\].*?#Boundary\.CoilOn.*?#MeterReady THEN #NextKey := 490;',
    '(?s)490:\s*IF #Enter THEN #CoilOffConfirmed := FALSE; END_IF;\s*#Request\.Coil := 2;\s*IF #Boundary\.CoilOn THEN #CoilOffConfirmed := FALSE;.*?#AirMs := #NowMs;.*?#NowMs - #AirMs\) >= UDINT#10000 THEN #NextKey := 495;',
    '(?s)495:.*?ELSIF #IsDN100 THEN\s*IF NOT #Opened\[#PurgeIsolation\] AND NOT #Field\.ValveBusy\[#PurgeIsolation\] THEN #Request\.Ball\[#PurgeIsolation\] := 1; END_IF;\s*IF NOT #Opened\[#Outlet\] AND NOT #Field\.ValveBusy\[#Outlet\] THEN #Request\.Ball\[#Outlet\] := 1; END_IF;\s*IF #Opened\[#PurgeIsolation\] AND #Opened\[#Outlet\] THEN #NextKey := 515;',
    '(?s)IF #IsDN100 AND \(#Key >= 1315\) AND \(#Key <= 1330\) THEN\s*FOR #Index := #Inlet TO #Isolation DO.*?#Request\.Ball\[#Index\] := 2;',
    '(?s)1315:.*?ELSIF #IsDN100 THEN\s*IF #Closed\[#PurgeIsolation\] THEN\s*IF NOT #LifetimeRun OR #Closed\[#Inlet\] THEN #NextKey := 1320;.*?1320:.*?ELSIF #IsDN100 THEN\s*IF #Closed\[#PurgeIsolation\] AND #Opened\[#Outlet\] AND #Field\.AirPermit THEN #NextKey := 1325;',
    '(?s)1340:.*?#Field\.FinalResidualVerified AND #MeterReady THEN',
    '(?s)1520,1620,1720:.*?IF #IsDN100 THEN.*?#Request\.Ball\[#PurgeIsolation\] := 2;.*?#Request\.Ball\[#Outlet\] := 1;'
)) {
    if ($state -notmatch $contract) { throw "Missing DN100 route: $contract" }
}
if ($state -match '\b(1110|1120|1210)\b' -or
    $state -notmatch '1020: #NextKey := 1310;') { throw 'DN100 must purge after low-pressure leakage without a separate hold sequence' }
if ($adapter -notmatch '(?s)Field\.PurgePathVerified :=.*?ValveDataValid\[14\].*?ValveState\[14\] = USINT#2.*?Busy\[14\].*?FaultCode\[14\].*?Busy\[15\].*?FaultCode\[15\]') { throw 'DN100 purge must verify S14 and S15' }
if (($state + $adapter) -match 'ProofRecoveryPermit|ProofProcedureApproved|ProofIsolationActive|\b(431|440|931|932)\b') { throw 'Obsolete DN100-only proof or coil timing remains' }
foreach ($contract in @(
    '(?s)IF #IsDN100 THEN\s*IF #StepKey = 1330 THEN RETURN; END_IF;.*?IF #StepKey = 1340 THEN\s*#Ready := TRUE;\s*#LastCoil := #Field\.CoilOn;\s*RETURN;',
    '(?s)#StepKey = 320.*?#StepKey = 820.*?#StepKey = 930\) THEN\s*#Ready := \(#Count >= #Locked\.SampleCount\);',
    '#Recipe\.SampleGapMs := UDINT#10000;',
    '(?s)#Point := USINT_TO_INT\(#Locked\.PressurePoint\).*?#Sensor\[#Point\]\.Good.*?\(NOT #IsDN100 AND \(#Sensor\[#Point\]\.Ms > #NowMs\)\).*?#ErrorCode := 5;',
    '(?s)#SampleAgeBaseMs := SEL\(G := #IsDN100, IN0 := #Sensor\[#Point\]\.Ms, IN1 := #LastSampleMs\);\s*IF #LastSampleMs > #NowMs THEN\s*#Invalid := TRUE; #ErrorCode := 6; RETURN;\s*END_IF;\s*IF \(#NowMs - #SampleAgeBaseMs\) > #Locked\.SampleGapMs THEN\s*#Invalid := TRUE; #ErrorCode := 6; RETURN;',
    '(?s)#StepKey = 480 THEN.*?IF #IsDN100 THEN #ProofPointId := 18; END_IF;.*?#LastP8Seq := #Sensor\[8\]\.Seq;.*?#Sensor\[8\]\.Id <> #ProofPointId.*?#Sensor\[8\]\.Unit <> 1.*?#ErrorCode := 5;',
    '(?s)ELSIF \(#Sensor\[8\]\.Seq <> UDINT#0\) AND \(#Sensor\[8\]\.Seq <> #LastP8Seq\) THEN\s*IF \(#Proof\.Count <> 0\) AND \(#Sensor\[8\]\.Ms < #Proof\.StartTimeMs\) THEN',
    '(?s)#ProofWindow\(Capture := #Proof\.Count = 0, NowMs := #NowMs, Pressure := #Sensor\[8\]\.Value,\s*DurationMs := UDINT#60000, Limit := #Locked\.HighDropMax, Proof := TRUE\);.*?#Proof\.StartTimeMs := #Sensor\[8\]\.Ms;',
    '(?s)IF #ProofWindow\.Done THEN\s*#Proof\.EndTimeMs := #Sensor\[8\]\.Ms;.*?#Proof\.Drop := #ProofWindow\.Drop;\s*#ProductFail := #ProofWindow\.Failed;.*?#Ready := TRUE;',
    'ELSIF #StepKey = 518 THEN\s*#Ready := #NewSample;'
)) {
    if ($measure -notmatch $contract) { throw "Missing DN100 measurement rule: $contract" }
}
if ($measure -match '#ErrorCode\s*:=\s*2102|#WTS_DN100_MRecipeOK\s*:=\s*#CapabilityOK') { throw 'Obsolete aggregate measurement gate remains' }
'PASS: DN100 automatic routing and P18 pressure proof (source checks)'