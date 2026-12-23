$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$window = Get-Content -Raw (Join-Path $root 'FC_WTS_MeasureWindowElapsed.scl')
$contract = [regex]::Match($window, '(?s)#FC_WTS_MeasureWindowElapsed := FALSE;\s*IF (#NowMs >= #StartMs) THEN\s*#FC_WTS_MeasureWindowElapsed := (\(#NowMs - #StartMs\) >= #DurationMs);\s*END_IF;')
if (-not $contract.Success) { throw 'Expected a guarded sample-window calculation' }
$condition = $contract.Groups[1].Value -replace '#(NowMs|StartMs)', '$$$1' -replace ' >= ', ' -ge '
$comparison = $contract.Groups[2].Value -replace '#(NowMs|StartMs|DurationMs)', '$$$1' -replace ' >= ', ' -ge '
$elapsed = [scriptblock]::Create('param($StartMs, $NowMs, $DurationMs) if (' + $condition + ') { ' + $comparison + ' } else { $false }')
if ((& $elapsed 1000 999 60000) -or (& $elapsed 1000 60999 60000) -or -not (& $elapsed 1000 61000 60000) -or -not (& $elapsed 1000 61001 60000) -or
    (& $elapsed 1000 12999 12000) -or -not (& $elapsed 1000 13000 12000)) {
    throw 'Expected elapsed PLC time to respect the selected duration and reject backwards time'
}
$proofCall = '#ProofWindow\(Capture := (?:TRUE|FALSE|#Proof\.Count = 0), NowMs := #NowMs, Pressure := [^,]+,\s*DurationMs := UDINT#60000, Limit := [^,]+, Proof := TRUE\)'
$shared = Get-Content -Raw (Join-Path $root 'FB_WTS_PressureWindow.scl')
if ($shared -notmatch '(?s)IF #Capture THEN\s*#StartMs := #NowMs;\s*#StartPressure := #Pressure;\s*END_IF;\s*#EndPressure := #Pressure;\s*IF #Proof THEN\s*#SignedDrop := #StartPressure - #EndPressure;\s*#Failed := "FC_WTS_ProofFail"\(SignedDrop := #SignedDrop, Limit := #Limit, DropMagnitude => #Drop\);\s*ELSE\s*#Failed := "FC_WTS_HighLeakFail"\(StartPressure := #StartPressure, EndPressure := #EndPressure, Limit := #Limit, Drop => #Drop\);\s*#SignedDrop := #Drop;\s*END_IF;\s*#Done := "FC_WTS_MeasureWindowElapsed"\(StartMs := #StartMs, NowMs := #NowMs, DurationMs := #DurationMs\);') {
    throw 'Expected independent start capture, mode-specific verdict and shared timer'
}
$proofResult = Get-Content -Raw (Join-Path $root 'FC_WTS_ProofFail.scl')
$resultContract = [regex]::Match($proofResult, '#DropMagnitude := ABS\(#SignedDrop\);\s*#FC_WTS_ProofFail := (#DropMagnitude > #Limit);')
if (-not $resultContract.Success) { throw 'Expected absolute pressure difference and strict comparison with the proof limit' }
$comparison = $resultContract.Groups[1].Value -replace '#(DropMagnitude|Limit)', '$$$1' -replace ' > ', ' -gt '
$proofFails = [scriptblock]::Create('param($SignedDrop, $Limit) $DropMagnitude = [math]::Abs($SignedDrop); ' + $comparison)
if ((& $proofFails 5 5) -or (& $proofFails -5 5) -or -not (& $proofFails 6 5) -or -not (& $proofFails -6 5)) {
    throw 'Proof must pass at the limit and fail beyond it for either sign of pressure change'
}
foreach ($file in @('FB_WTS_BranchMeasure.scl', 'WTS_DN25_DN50_ManualSequence_TIA20.scl')) {
    $source = Get-Content -Raw (Join-Path $root $file)
    if ($source -notmatch 'ProofWindow : "FB_WTS_PressureWindow";' -or $source -notmatch $proofCall -or $source -notmatch 'IF #ProofWindow\.Done THEN') { throw "Missing shared PLC proof window in $file" }
}
$branchAuto = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchMeasure.scl')
if ($branchAuto -notmatch '(?s)IF #StepKey = 480 THEN(?<proof>.*?)\bRETURN;' -or
    $Matches['proof'] -match '#EntryMs|#ErrorCode\s*:=\s*6\b|#NowMs\s*-\s*#Sensor\[8\]\.Ms') {
    throw 'Automatic proof must not enforce sample age or a separate first-sample timeout'
}
if ($branchAuto -notmatch '(?s)IF #StepKey = 480 THEN.*?ELSIF \(#Sensor\[8\]\.Seq <> UDINT#0\) AND \(#Sensor\[8\]\.Seq <> #LastP8Seq\) THEN\s*IF \(#Proof\.Count <> 0\) AND \(#Sensor\[8\]\.Ms < #Proof\.StartTimeMs\) THEN.*?#ProofWindow\(Capture := #Proof\.Count = 0,.*?IF #ProofWindow\.Done THEN') {
    throw 'Automatic proof must submit only a new, non-backwards endpoint on every line'
}
$manual = Get-Content -Raw (Join-Path $root 'WTS_DN25_DN50_ManualSequence_TIA20.scl')
if ([regex]::Matches($manual, '#ResultCode := 8;').Count -ne 2 -or
    $manual -notmatch '(?s)ELSIF #Step = #ProofStartStep \+ 3 THEN(?:(?!ELSE\s+#CoilRequest).)*?ELSIF #Opened\[#Outlet\] THEN\s*#ResultCode := 8;\s*#Done := TRUE;' -or
    $manual -notmatch '(?s)IF #HighLeak\.Done AND \(#StepError = 0\) THEN(?:(?!ELSE #StepError).)*?IF #HighLeak\.Result\.Status = USINT#1 THEN #ResultCode := 8; END_IF;\s*#Done := TRUE;') {
    throw 'Only completed, passing manual proof and high-leak operations may publish result code 8'
}
if ($manual -match '#ProofTimer|P18SampleToggle' -or
    $manual -notmatch '#NewSample := \(#ProofSample\.Seq <> UDINT#0\) AND \(#ProofSample\.Seq <> #LastSeq\)' -or
    $manual -notmatch ('ELSIF NOT #PressureOK THEN\s*#StepError := 4;\s*ELSIF #NewSample THEN\s*IF #Step = #ProofStartStep THEN\s*' + $proofCall + ';\s*#ProofStart := #ProofWindow\.StartPressure;\s*#HmiStep := #Step \+ 1;\s*ELSE\s*' + $proofCall + ';\s*IF #ProofWindow\.Done THEN\s*#ProofEnd := #ProofWindow\.EndPressure;') -or
    $manual -notmatch '#PressureOK := #ProofSample\.Good AND \(#ProofSample\.Id = #ProofId\) AND \(#ProofSample\.Unit = 1\);\s*IF NOT' -or
    $manual -match '#ProofSample\.Ms\b' -or
    $manual -match 'ProofSampleTimer') {
    throw 'Expected new, non-backwards endpoints with the same sample validation on all lines'
}
$ob1 = Get-Content -Raw (Join-Path $root 'OB1调用代码.txt')
if ($manual -notmatch '(?s)#PressureDrop := #ProofWindow\.Drop;.*?IF #ProofWindow\.Failed THEN #StepError := 6;.*?ELSIF #Step = #ProofStartStep \+ 2 THEN\s*#CoilRequest := USINT#2;\s*IF NOT #CoilOn THEN #HmiStep := #Step \+ 1; END_IF;.*?ELSIF #Step = #ProofStartStep \+ 3 THEN\s*#CoilRequest := USINT#2;\s*IF NOT #CoilOn THEN\s*#ValveRequest\[#Outlet\] := USINT#1;') {
    throw 'Every line must use result 6 for proof failure and wait for coil off before normal outlet opening'
}
if ($ob1 -notmatch '(?s)"FC_WTS_DN100_AutoOB1"\(\);.*?"FB_WTS_DN100_ManualSequence_DB"\(\s*Line := USINT#100,\s*ExclusivePermit := "DB_WTS_EmergencyStop"\.PumpPermit AND .*?ProofSample := "DB_WTS_DN100_AutoOB1"\.Sensor\[8\],.*?NowMs := "DB_WTS_DN100_AutoOB1"\.NowMs,') {
    throw 'DN100 manual proof must use the P18 sample and clock from the automatic adapter'
}
$auto = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchAutoTest.scl')
if ($auto -notmatch 'THEN\s*IF \(\(#Key = 410\) OR \(#Key = 910\)\) AND NOT #LifetimeRun THEN #Fault := 2020; ELSE #Fault := 2010; END_IF;\s*END_IF;' -or
    $auto -notmatch '(?s)410,910:\s*IF NOT #LifetimeRun THEN.*?#Sensor\[1\]\.Good.*?#Sensor\[1\]\.Seq <> #ProofFlowSequence.*?#Sensor\[1\]\.Value > 5\.0\) THEN\s*#ProofCycleCount := USINT#1;\s*#Request.Coil := 2;\s*#NextKey := #Key \+ 21;' -or
    $auto -notmatch '(?s)431,432,931,932:\s*#CycleCoilOn := \(#Key = 432\) OR \(#Key = 932\);\s*#ProofCyclePhase\(Enter := #Enter, StateMatched := \(#Boundary\.CoilOn = #CycleCoilOn\).*?UDINT#1000, IN1 := UDINT#2000.*?IF NOT #CycleCoilOn THEN\s*#Request.Coil := 2;\s*IF #ProofCyclePhase.Done THEN\s*IF #ProofCycleCount = USINT#3 THEN\s*#NextKey := SEL\(G := #Key = 931, IN0 := INT#437, IN1 := INT#1015\);\s*ELSE #NextKey := #Key \+ 1;.*?#ProofCycleCount := #ProofCycleCount \+ USINT#1;\s*#Request.Coil := 2;\s*#NextKey := #Key - 1;.*?437:\s*#Request.Coil := 1;\s*IF #Boundary.CoilOn THEN #NextKey := 435;') {
    throw 'Normal automatic high and low pressure must complete three coil cycles before proof or low leakage'
}
foreach ($dn in 25,50,100) {
    $adapter = Get-Content -Raw (Join-Path $root "WTS_DN${dn}_AutoOB1_TIA20.scl")
    if ($adapter -notmatch ('"DB_WTS_DN{0}_AutoOB1"\.Field\.StabilityWindowOK :=\s*"DB_WTS_DN{0}_AutoOB1"\.Field\.SetpointAccepted AND\s*"DB_WTS_T1_PressurePID"\.Data\.Locked AND\s*"DB_WTS_Engineering"\.Pressure\[3\]\.Valid;' -f $dn)) {
        throw "DN${dn}: pressure stability requires T1 PID lock before leaving 310/810"
    }
}
if ($auto -notmatch '(?s)310,810:(?:(?!320,820:).)*IF #Field\.StabilityWindowOK THEN\s*#NextKey := #Key \+ 10;') {
    throw 'High and low pressure stabilization must wait for the stability signal before advancing'
}
$branchMeasure = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchMeasure.scl')
if ($auto -notmatch 'IF \(#Key = 510\) OR \(#Key = 1010\) THEN #NextKey := #Key \+ 5;' -or
    $auto -notmatch '(?s)515,516,1015,1016:.*?ClosingIsolation := \(#Key = 516\) OR \(#Key = 1016\).*?1018: #NextKey := 1020;' -or
    $branchMeasure -notmatch '\(#StepKey = 1020\)\) AND\s*NOT \(#Field.LeakInletClosed AND #Field.LeakIsolationClosed\)' -or
    $branchMeasure -notmatch '\(#StepKey = 1018\) THEN\s*#Ready := #NewSample;') {
    throw 'Low-pressure leakage must isolate inlet and isolation valves and wait for a fresh sample before measuring'
}
if ($branchMeasure -notmatch 'IF #StepKey = 1020 THEN #CurrentReady := #Field\.LeakInletClosed AND #Field\.LeakIsolationClosed; END_IF;\s*IF #CurrentReady AND #NewSample AND \(#NowMs - #EntryMs >= #Locked\.SettleMs\) THEN #Count :=' -or
    $branchMeasure -notmatch '(?s)ELSIF #StepKey = 1020 THEN.*?IF \(#NowMs - #EntryMs\) >= #Locked\.LowLeakMs THEN\s*IF #Count < #Locked\.SampleCount THEN\s*#Invalid := TRUE; #ErrorCode := 6; RETURN;\s*END_IF;\s*#Ready := TRUE;' -or
    $auto -notmatch 'IF \(\(#Elapsed >= #Deadline\) AND NOT \(\(#Key = 1020\) AND #MeterReady\) AND') {
    throw 'Low-pressure leakage must count isolated samples and preserve results at the step deadline'
}
Write-Output 'PASS: PID lock, low-pressure isolation and timeout, proof timing and manual result (source checks)'