$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$source = Get-Content -Raw (Join-Path $root 'FC_WTS_ProofCloseTarget.scl')
$rule = [regex]::Match($source, '(?s)#Target := #Outlet;\s*IF (#Phase > 1) THEN #Target := (#Inlet \+ #Phase - 2); END_IF;\s*#FC_WTS_ProofCloseTarget := ([^;]+);')
if (-not $rule.Success) { throw 'Missing proof closure selection or prerequisites' }
$condition = $rule.Groups[1].Value -replace '#(\w+)', '$$$1' -replace ' > ', ' -gt '
$target = $rule.Groups[2].Value -replace '#(\w+)', '$$$1'
$ready = $rule.Groups[3].Value -replace '#(\w+)', '$$$1' -replace ' = ', ' -eq ' -replace ' <= ', ' -le ' -replace '\bAND\b', '-and' -replace '\bOR\b', '-or'
$evaluate = [scriptblock]::Create('param($Phase, $Inlet, $Outlet, $OutletClosed, $InletClosed, $FirstIsolationClosed) if (' + $condition + ') { ' + $target + ' } else { $Outlet }; ' + $ready)
foreach ($line in @(
    @{ Inlet = 6; Outlet = 8; Order = @(8, 6, 7) }
    @{ Inlet = 9; Outlet = 11; Order = @(11, 9, 10) }
    @{ Inlet = 12; Outlet = 15; Order = @(15, 12, 13, 14) }
)) {
    for ($phase = 1; $phase -le $line.Order.Count; $phase++) {
        foreach ($outlet in @($false, $true)) {
            foreach ($inlet in @($false, $true)) {
                foreach ($isolation in @($false, $true)) {
                    $valve, $canClose = & $evaluate $phase $line.Inlet $line.Outlet $outlet $inlet $isolation
                    $expected = ($phase -lt 2 -or $outlet) -and ($phase -lt 3 -or $inlet) -and ($phase -lt 4 -or $isolation)
                    if ($valve -ne $line.Order[$phase - 1] -or $canClose -ne $expected) { throw "Incorrect proof closure for inlet $($line.Inlet), phase $phase" }
                }
            }
        }
    }
}
$checks = @{
    'WTS_DN25_DN50_ManualSequence_TIA20.scl' = '(?s)#ProofStartStep := SEL\(G := #IsDN100, IN0 := INT#23, IN1 := INT#24\);.*?20\.\.27:.*?IF #Step < #ProofStartStep THEN\s*#ProofCloseReady := "FC_WTS_ProofCloseTarget"\(Phase := #Step - 19, Inlet := #Inlet,.*?FirstIsolationClosed := #Closed\[#LeakIsolation\].*?IF #IsDN100 THEN #ValveRequest\[#Index\] := USINT#2; END_IF;\s*IF NOT #ProofCloseReady OR \(#IsDN100 AND \(#Step <> 20\) AND NOT #CoilOn\) THEN\s*#StepError := 5;\s*ELSE\s*#ValveRequest\[#Index\] := USINT#2;\s*IF #CoilOn AND #Closed\[#Index\] THEN #HmiStep := #Step \+ 1;'
    'FB_WTS_BranchAutoTest.scl' = '(?s)435,460,465,470:.*?435: #ProofClosePhase := 1;\s*460: #ProofClosePhase := 2;\s*465: #ProofClosePhase := 3;\s*470: #ProofClosePhase := SEL\(G := #IsDN100, IN0 := INT#3, IN1 := INT#4\);.*?"FC_WTS_ProofCloseTarget".*?IF NOT #Boundary\.CoilOn OR NOT #ProofCloseReady THEN #Fault := 2012;.*?435: #NextKey := 450;\s*460: #NextKey := SEL\(G := #IsDN100, IN0 := INT#470, IN1 := INT#465\);\s*465: #NextKey := 470;\s*470: #NextKey := 480;.*?ELSIF NOT #Field\.ValveBusy\[#Index\] THEN #Request\.Ball\[#Index\] := 2;.*?450:.*?#Elapsed >= T#15s THEN #NextKey := 460;'
}
foreach ($file in $checks.Keys) {
    if ((Get-Content -Raw (Join-Path $root $file)) -notmatch $checks[$file]) { throw "Incorrect proof closure routing in $file" }
}
Write-Output 'PASS: shared proof closure targets and prerequisite valve positions (source checks)'