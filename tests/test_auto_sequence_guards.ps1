$ErrorActionPreference = 'Stop'
$scl = Join-Path $PSScriptRoot '../docs/PLC/SCL'

foreach ($name in @('FB_WTS_BranchAutoTest')) {
    $source = Get-Content -Raw (Join-Path $scl "$name.scl")
    $exit = [regex]::Match($source, '(?s)1520,1620,1720:(.*?)1490,1590,1690:').Groups[1].Value
    if (!$exit -or $exit -match '#ConfirmEdge' -or $exit -notmatch '#Field\.ExitMatrixComplete AND NOT #Field\.AirCommand') {
        throw "${name}: an exit must not advance on acknowledgement alone"
    }
    $terminalConfirm = [regex]::Match($source, '(?s)1490,1590,1690:[^\r\n]*\r?\n.*?IF #ConfirmEdge THEN((?:(?!END_IF;).)*)END_IF;').Groups[1].Value
    if ($terminalConfirm -notmatch '^\s*#NextKey := 10;' -or $terminalConfirm -notmatch '#Result := 0;') {
        throw "${name}: acknowledging a non-fault terminal state must return to idle and clear the result"
    }
    if ($source -match '\b(1110|1120|1210)\b|#StartBlockCode := 1003' -or
        $source -notmatch '(?s)420,920,510,1010:.*?IF #MeterReady THEN\s*IF #Key = 510 THEN #NextKey := 515;\s*ELSE #NextKey := #Key \+ 10;' -or
        $source -notmatch '(?s)518,520,1020:\s*IF #MeterReady THEN.*?1020: #NextKey := 1310;') {
        throw "${name}: all lines must measure low-pressure leakage then purge, without hold steps"
    }
    $reset = [regex]::Match($source, '(?s)IF #Fault <> 0 THEN #NextKey := 1710;\s*ELSIF \(#State = 17\) AND #ConfirmEdge THEN(.*?)ELSIF #Active AND #AbortEdge THEN #NextKey := 1610;').Groups[1].Value
    foreach ($line in '#NextKey := 10;', '#RunID := UDINT#0;', '#FirstFault := 0;', '#Request.WithdrawAir := TRUE;', '#Request.Air := 2;', '#Request.Coil := 2;') {
        if (!$reset.Contains($line) -or $reset -match 'ExitMatrixComplete|#Request\.Ball') {
            throw "${name}: reset must return directly to idle and withdraw automatic outputs"
        }
    }
}

$auto = Get-Content -Raw (Join-Path $scl 'FB_WTS_BranchAutoTest.scl')
if ($auto -notmatch '(?s)VAR_OUTPUT\b(?:(?!END_VAR).)*\bPressureDrop\s*:\s*Real;' -or
    $auto -notmatch '(?m)^   IF \(#Key = 10\) OR \(#NextKey = 10\) THEN\s*#PressureDrop := 0\.0;\s*ELSIF \(#Key = 480\) AND #MeterReady THEN\s*#PressureDrop := #Meter\.Proof\.Drop;\s*END_IF;\s*#State :=') {
    throw 'All lines must expose the completed proof pressure drop and clear it on return to idle'
}
$dn100Adapter = Get-Content -Raw (Join-Path $scl 'WTS_DN100_AutoOB1_TIA20.scl')
$bridge = Get-Content -Raw (Join-Path $scl 'WTS_PC_Overview_TIA20.scl')
if ($dn100Adapter -notmatch 'Candidate\.Measure\.LowLimit := "FB_WTS_PC_Overview_DB"\.DN100LeakLimit;' -or
    $bridge -match 'Recipe\.HoldPressureTarget|#HoldTarget\s*[<>]' -or
    !$bridge.Contains('Offset := 496, Value := 0.0')) {
    throw 'DN100 must evaluate the low-pressure window and the PC bridge must not require hold pressure'
}

foreach ($dn in 25,50,100) {
    $adapter = Get-Content -Raw (Join-Path $scl "WTS_DN${dn}_AutoOB1_TIA20.scl")
    if ($auto -notmatch ('(?ms)^DATA_BLOCK "DB_WTS_DN{0}_AutoTest"\s*[^\r\n]*\s*VERSION : [^\r\n]+\s*"FB_WTS_BranchAutoTest"\s*BEGIN' -f $dn) -or
        $adapter -notmatch ('"DB_WTS_DN{0}_AutoTest"\(\s*Line := USINT#{0},' -f $dn)) { throw "DN${dn}: incorrect shared auto FB binding" }
    $begin = [regex]::Escape(('IF "DB_WTS_DN{0}_AutoTest".Request.WithdrawAir AND ("DB_WTS_DN{0}_AutoTest".State = 0) THEN' -f $dn))
    $cleanup = [regex]::Match($adapter, ('(?s)' + $begin + '(.*?)ELSIF')).Groups[1].Value
    if ($cleanup -notmatch 'OwnsOutputs' -or $cleanup -notmatch 'Command\[#Index\] := 0;' -or
        $cleanup -notmatch 'OutputCommand := FALSE;' -or $cleanup -notmatch 'AirCommand\[\d\] := FALSE;') {
        throw "DN${dn}: reset must cancel automatic outputs in the idle transition without overriding manual ownership"
    }
}
if (Select-String -Path (Join-Path $scl '*.scl') -Pattern '^FUNCTION_BLOCK "FB_WTS_DN100_AutoTest"' -Quiet) { throw 'Independent FB22 still exists in the source set' }
if (Select-String -Path (Join-Path $scl '*.scl') -Pattern 'FB_WTS_DN100_Measure|DB_WTS_DN100_AutoMeasure' -Quiet) { throw 'Independent FB21 or its instance still exists in the source set' }

$measure = Get-Content -Raw (Join-Path $scl 'FB_WTS_BranchMeasure.scl')
$requiredSamples = 'IF #Count < #Locked.SampleCount THEN' + '\s*#Invalid := TRUE; #ErrorCode := 6; RETURN;\s*END_IF;'
foreach ($duration in 'LowLeakMs') {
    if ($measure -notmatch (([regex]::Escape("#Locked.$duration THEN")) + '\s*' + $requiredSamples.Replace('.', '\.') + '\s*#Ready := TRUE;')) {
        throw "${duration}: the measurement must reject insufficient samples before reporting ready"
    }
}
if ($measure -match 'HoldMs|HoldDropMax|#Hold\.' -or
    $measure -notmatch '(?s)ELSIF #StepKey = 1020 THEN.*?#Low\.Drop := #StartPressure - #LastPressure;.*?IF #Low\.Drop > #Low\.Limit THEN') { throw 'Expected signed low-pressure drop and no independent hold measurement' }
'PASS: auto fault reset, output cleanup and three-line low-pressure leakage without hold (source checks)'