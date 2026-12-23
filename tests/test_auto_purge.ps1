$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
foreach ($file in @('FB_WTS_BranchAutoTest.scl')) {
    $source = Get-Content -Raw (Join-Path $root $file)
    $prepare = [regex]::Match($source, '(?ms)^\s*1325:\s*(.*?)^\s*1330:').Groups[1].Value
    $purge = [regex]::Match($source, '(?ms)^\s*1330:\s*(.*?)^\s*1340:').Groups[1].Value
    $exit = [regex]::Match($source, '(?ms)^\s*1340:\s*(.*?)^\s*1510,1610,1710:').Groups[1].Value
    if ($source -notmatch 'Purge : "FB_WTS_ManualPurge";' -or
        $source -notmatch '(?s)IF #Key <> 1330 THEN\s*#PurgeStep := 31;\s*#Purge\(Step := 0,' -or
        $prepare -notmatch '(?s)#Field\.AirPermit.*?OR #Field\.AirCommand THEN #Fault := 2016;.*?#Request\.Coil := 2;\s*IF NOT #Boundary\.CoilOn THEN #NextKey := 1330;') {
        throw "Expected an independently reset sequence and confirmation of coil-off before starting: $file"
    }
    if ($purge -match 'PurgeDuration' -or
        $purge -notmatch '(?s)#Field\.AirPermit AND #Field\.DrainReady.*?\(#Enter AND \(#Field\.AirCommand OR #Boundary\.CoilOn\)\) OR\s*\(#PurgeStep <= 36 AND #AirSeen AND NOT #Field\.AirCommand\) THEN #Fault := 2016;' -or
        $purge -notmatch '(?s)#Purge\(Step := #PurgeStep, PathReady := TRUE, CoilOn := #Boundary\.CoilOn, AirOn := #Field\.AirCommand\);\s*IF #Purge\.Fault THEN #Fault := 2016;\s*ELSE\s*#Request\.Air := #Purge\.AirRequest;\s*#Request\.Coil := #Purge\.CoilRequest;.*?#PurgeStep := #Purge\.NextStep;.*?IF #Purge\.Done THEN #NextKey := 1340;') {
        throw "Expected the shared pulse sequence under the automatic interlocks: $file"
    }
    if ($purge -notmatch 'IF NOT #IsDN100 OR \(#PurgeStep <> 37\) OR #Field\.AirIsolated THEN #PurgeStep := #Purge\.NextStep;') {
        throw 'DN100 must confirm air isolation before entering the final coil-off phase'
    }
    if ($exit -notmatch 'ELSIF (?:#Field\.AirIsolated AND )?NOT #Field\.AirCommand THEN\s*IF NOT #OffRequested THEN #Request\.Coil := 2; #OffRequested := TRUE;') {
        throw "Expected air withdrawal before coil-off request: $file"
    }
}
Write-Output 'PASS: automatic purge shared pulses, interlocks and shutdown order (source checks)'