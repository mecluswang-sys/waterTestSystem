$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$meter = Get-Content -Raw (Join-Path $root 'FB_WTS_ManualHighLeak.scl')
$ob1 = Get-Content -Raw (Join-Path $root 'OB1调用代码.txt')
$autoMeasure = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchMeasure.scl')
$isolationRules = @(
    '#InletLost := #ClosingIsolation AND NOT #InletClosed;'
    '#CloseInlet := NOT #ClosingIsolation AND NOT #InletClosed;'
    '#CloseIsolation := #ClosingIsolation AND #InletClosed AND NOT #IsolationClosed;'
    '#FC_WTS_HighLeakIsolate := #InletClosed AND (NOT #ClosingIsolation OR #IsolationClosed);'
)
foreach ($rule in $isolationRules) {
    if (-not $meter.Contains($rule)) { throw "Incorrect shared isolation rule: $rule" }
}
foreach ($branch in @(
    @{ File = 'FB_WTS_BranchAutoTest.scl'; Inlet = '#Inlet'; Isolation = '#Isolation'; Fault = '2300 + #Inlet' }
)) {
    $auto = Get-Content -Raw (Join-Path $root $branch.File)
    $route = '(?s)515,516:\s*#LeakIsolationReady := "FC_WTS_HighLeakIsolate"\(ClosingIsolation := #Key = 516,\s*InletClosed := #Closed\[{0}\], IsolationClosed := #Closed\[{1}\], InletLost => #LeakInletLost,\s*CloseInlet => #LeakCloseInlet, CloseIsolation => #LeakCloseIsolation\);\s*IF #LeakInletLost THEN #Fault := {2};\s*ELSIF #LeakIsolationReady THEN\s*IF #Key = 515 THEN #NextKey := 516; ELSE #NextKey := 518; END_IF;\s*ELSIF #LeakCloseInlet AND NOT #Field\.ValveBusy\[{0}\] THEN #Request\.Ball\[{0}\] := 2;\s*ELSIF #LeakCloseIsolation AND NOT #Field\.ValveBusy\[{1}\] THEN #Request\.Ball\[{1}\] := 2;' -f [regex]::Escape($branch.Inlet), [regex]::Escape($branch.Isolation), [regex]::Escape($branch.Fault)
    if ($auto -notmatch $route) { throw "Missing shared automatic isolation, valve-busy handling or fault code: $($branch.File)" }
    $afterProof = [regex]::Match($auto, '(?ms)^\s*495:(.*?)^\s*130:').Groups[1].Value
    if ($afterProof -notmatch 'ELSIF #Opened\[#Outlet\] THEN #NextKey := 515;' -or
        $afterProof -match '#NextKey := 610;' -or
        $auto -notmatch '(?s)518,520,1020:\s*IF #MeterReady THEN.*?518: #NextKey := 520;\s*520: #NextKey := 610;' -or
        $auto -notmatch '(?s)#MeasureField\.LeakInletClosed := #Closed\[#Inlet\];\s*#MeasureField\.LeakIsolationClosed := #Closed\[#Isolation\];.*?#MeasureField\.PathOK := \(#Key = 515\) OR \(#Key = 516\) OR\s*\(#MeasureField\.LeakInletClosed AND #MeasureField\.LeakIsolationClosed\);') {
        throw 'All lines must measure high-pressure leakage after proof and before low-pressure reconnection'
    }
}
if ($autoMeasure -notmatch '(?s)IF \(\(#StepKey = 518\) OR \(#StepKey = 520\)\) AND NOT \(#Field\.LeakInletClosed AND #Field\.LeakIsolationClosed\) THEN\s*#Invalid := TRUE; #ErrorCode := 3; RETURN;.*?ELSIF #StepKey = 518 THEN\s*#Ready := #NewSample;') {
    throw 'High-pressure leakage requires valid isolation throughout and a fresh sample before timing'
}
if ($meter -notmatch '(?s)50:.*?NOT #CoilOn AND NOT #AirOn.*?51,52:\s*IF #CoilOn OR #AirOn THEN #ErrorCode := 5;\s*ELSE\s*#IsolationReady := "FC_WTS_HighLeakIsolate"\(ClosingIsolation := #Step = 52,.*?IF #InletLost THEN #ErrorCode := 5;\s*ELSIF #IsolationReady THEN\s*IF #Step = 52 THEN #LastSeq := #SampleSeq; END_IF;\s*#NextStep := #Step \+ 1;.*?53,54:.*?NOT #InletClosed OR NOT #IsolationClosed') { throw 'Isolation and command checks are out of sequence' }
if ($meter -notmatch '(?s)ELSIF NOT #SampleGood.*?\(#NowMs - #SampleMs\) > #GapMs.*?ELSIF #Step = 53 THEN\s*IF .*?SampleSeq <> #LastSeq.*?#Window\(Capture := TRUE, NowMs := #NowMs, Pressure := #Pressure,\s*DurationMs := #DurationMs, Limit := #Result\.Limit, Proof := FALSE\);.*?#NextStep := 54;\s*END_IF;\s*ELSIF \(#SampleMs < #StartSampleMs\) OR \(#NowMs < #Window\.StartMs\) THEN\s*#ErrorCode := 4;\s*ELSE\s*#Window\(Capture := FALSE, NowMs := #NowMs, Pressure := #Pressure,\s*DurationMs := #DurationMs, Limit := #Result\.Limit, Proof := FALSE\);\s*IF #Window\.Done THEN\s*#Result\.EndPressure := #Window\.EndPressure;\s*#Result\.Drop := #Window\.Drop;\s*#Result\.Status := SEL\(G := #Window\.Failed, IN0 := USINT#1, IN1 := USINT#2\);') { throw 'Expected a fresh start and a valid cached endpoint at the PLC deadline' }
foreach ($line in @('DN25', 'DN50')) {
    $device = 'DB_WTS_' + $line + '_AutoOB1'
    if ($ob1 -notmatch ('(?s)LeakSample := "' + $device + '"\.Sensor\[7\],.*?HighLeakMs := "' + $device + '"\.Candidate\.Measure\.HighLeakMs,\s*LeakSampleGapMs := "' + $device + '"\.Candidate\.Measure\.SampleGapMs')) { throw "Missing automatic measurement bindings for $line" }
}
if ($ob1 -notmatch '(?s)LeakSample := "DB_WTS_DN100_AutoOB1"\.Sensor\[7\],.*?HighLeakMs := "DB_WTS_DN100_AutoOB1"\.Candidate\.Measure\.HighLeakMs,\s*LeakSampleGapMs := "DB_WTS_DN100_AutoOB1"\.Candidate\.Measure\.SampleGapMs') { throw 'Missing DN100 leak sample or timing bindings' }
$source = Get-Content -Raw (Join-Path $root 'WTS_DN25_DN50_ManualSequence_TIA20.scl')
if ($source -notmatch '(?s)#LeakIsolation := #Inlet \+ 1;.*?50\.\.54:\s*#CoilRequest := USINT#2;\s*#AirRequest := USINT#2;\s*#HighLeak\(Step := #Step, InletClosed := #Closed\[#Inlet\], IsolationClosed := #Closed\[#LeakIsolation\],.*?IF #HighLeak.CloseIsolation THEN #ValveRequest\[#LeakIsolation\] := USINT#2;') { throw 'All lines must use the first isolation valve for high leak' }
foreach ($line in @('DN25', 'DN50', 'DN100')) {
    if (-not $source.Contains(('"DB_WTS_{0}_ManualHMI".HighLeakResult := #HighLeak.Result;' -f $line))) { throw "Missing high leak result for $line" }
}
Write-Output 'PASS: shared high leak isolation, automatic routing, manual sample window and three-line bindings (source checks)'