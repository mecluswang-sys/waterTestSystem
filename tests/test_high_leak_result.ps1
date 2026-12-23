$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$formula = Get-Content -Raw (Join-Path $root 'FC_WTS_HighLeakFail.scl')
$contract = [regex]::Match($formula, '#Drop := (#StartPressure - #EndPressure);\s*#FC_WTS_HighLeakFail := (#Drop > #Limit);')
if (-not $contract.Success) { throw 'Expected signed pressure drop and strict comparison with the limit' }
$dropExpression = $contract.Groups[1].Value -replace '#(StartPressure|EndPressure)', '$$$1'
$failExpression = $contract.Groups[2].Value -replace '#(Drop|Limit)', '$$$1' -replace ' > ', ' -gt '
$measure = [scriptblock]::Create('param($StartPressure, $EndPressure, $Limit) $Drop = ' + $dropExpression + '; $Drop; ' + $failExpression)
foreach ($case in @(
    @{ EndPressure = 95; Drop = 5; Fail = $false }
    @{ EndPressure = 94; Drop = 6; Fail = $true }
    @{ EndPressure = 106; Drop = -6; Fail = $false }
)) {
    $drop, $fail = & $measure 100 $case.EndPressure 5
    if ($drop -ne $case.Drop -or $fail -ne $case.Fail) { throw "Incorrect high leak result at end pressure $($case.EndPressure)" }
}
foreach ($file in @('FB_WTS_BranchMeasure.scl')) {
    $source = Get-Content -Raw (Join-Path $root $file)
    if ($source -notmatch '(?s)ELSIF #StepKey = 520 THEN\s*(?:#TimeoutMs := #Locked\.HighLeakMs;\s*)?#LeakWindow\(Capture := #Changed, NowMs := #NowMs, Pressure := #LastPressure,\s*DurationMs := #(?:Locked\.HighLeakMs|TimeoutMs), Limit := #Locked\.HighDropMax, Proof := FALSE\);\s*#High\.StartTimeMs := #LeakWindow\.StartMs;\s*#High\.StartPressure := #LeakWindow\.StartPressure;\s*#High\.EndPressure := #LeakWindow\.EndPressure;\s*#High\.Drop := #LeakWindow\.Drop;\s*#High\.Limit := #Locked\.HighDropMax;\s*#High\.Count := #Count;\s*IF #LeakWindow\.Done THEN\s*#Ready := TRUE;\s*#High\.EndTimeMs := #NowMs;\s*IF #LeakWindow\.Failed THEN #High\.Result := 2; #ProductFail := TRUE; ELSE #High\.Result := 1; END_IF;') {
        throw "Expected a cached endpoint and shared high leak result committed only at the deadline: $file"
    }
}
Write-Output 'PASS: signed high leak pressure drop, limit boundary, and automatic result routing (source checks)'