$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$helper = Get-Content -Raw (Join-Path $root 'FC_WTS_ExitValveTargetsReached.scl')
if ($helper -notmatch '#FC_WTS_ExitValveTargetsReached := #InletClosed AND #IsolationClosed AND #OutletOpen;') {
    throw 'All three valve targets must be reached'
}
foreach ($branch in @(
    @{ Name = 'DN25'; Inlet = 6; Isolation = 7; Outlet = 8 }
    @{ Name = 'DN50'; Inlet = 9; Isolation = 10; Outlet = 11 }
    @{ Name = 'DN100'; Inlet = 12; Isolation = 14; Outlet = 15 }
)) {
    $source = Get-Content -Raw (Join-Path $root ('WTS_{0}_AutoOB1_TIA20.scl' -f $branch.Name))
    $matrix = [regex]::Match($source, '(?s)\.Field\.ExitMatrixComplete :=\s*([^;]+);').Groups[1].Value
    $targets = '"FC_WTS_ExitValveTargetsReached"\(InletClosed := \("DB_WTS_SR40_ValveFeedback"\.Data\.ValveState\[{0}\] = USINT#2\),\s*IsolationClosed := \("DB_WTS_SR40_ValveFeedback"\.Data\.ValveState\[{1}\] = USINT#2\),\s*OutletOpen := \("DB_WTS_SR40_ValveFeedback"\.Data\.ValveState\[{2}\] = USINT#3\)\)' -f $branch.Inlet, $branch.Isolation, $branch.Outlet
    if ($matrix -notmatch '^"[^"]+"\.Field\.FinalResidualVerified\s+AND\s+') { throw "Missing automatic residual check: $($branch.Name)" }
    if ($matrix -notmatch $targets) { throw "Incorrect automatic valve targets: $($branch.Name)" }
    if ($branch.Name -eq 'DN100' -and $matrix -notmatch '(?s)NOT "DB_WTS_HMI_DN100"\.OutputCommand AND\s*NOT "DB_WTS_SR40_ValveControl"\.Data\.AirCommand\[3\] AND') {
        throw 'DN100 automatic exit matrix must retain both command-off checks'
    }
}
$source = Get-Content -Raw (Join-Path $root 'WTS_DN25_DN50_ManualSequence_TIA20.scl')
$step = [regex]::Match($source, '(?ms)^\s*40:\s*(.*?)^\s*50\.\.54:').Groups[1].Value
if ($step -notmatch '(?s)#ValveRequest\[#PurgeIsolation\] := USINT#2;.*?"FC_WTS_ExitValveTargetsReached"\(InletClosed := #Closed\[#Inlet\],\s*IsolationClosed := #Closed\[#PurgeIsolation\], OutletOpen := #Opened\[#Outlet\]\) AND\s*NOT #CoilOn AND NOT #AirOn;\s*IF #Done THEN #ResultCode := 7;' -or $step -match 'FinalResidualVerified|#IsDN100') {
    throw 'Manual exit must check valves and command-off and retain line-specific result codes'
}
$auto = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchAutoTest.scl')
if ($auto -notmatch '(?s)ELSIF #ExitTargetsRequested AND\s*"FC_WTS_ExitValveTargetsReached"\(InletClosed := #Closed\[#Inlet\], IsolationClosed := #Closed\[#PurgeIsolation\], OutletOpen := #Opened\[#Outlet\]\) AND\s*#Field\.FinalResidualVerified AND #MeterReady THEN') {
    throw 'DN100 normal completion requires the valve targets, residual evidence and meter readiness'
}
Write-Output 'PASS: shared exit valve targets and distinct manual/automatic completion checks (source checks)'