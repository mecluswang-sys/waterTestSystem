Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$scl = Join-Path $root 'docs/PLC/SCL'
$bridge = Get-Content -Raw (Join-Path $scl 'WTS_PC_Overview_TIA20.scl')
$auto = Get-Content -Raw (Join-Path $scl 'WTS_DN100_AutoOB1_TIA20.scl')
$hmi = Get-Content -Raw (Join-Path $scl 'WTS_HMI_DN100_TIA20.scl')
$pc = Get-Content -Raw (Join-Path $root 'src/gui/PipelineOverview.cpp')
$checks = 0
function Assert-Check([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $script:checks++
}
Assert-Check ($bridge.Contains('Offset := 440, Value := DWORD#16#4C463033') -and $bridge.Contains('Offset := 444')) 'PC snapshot publishes LF03 and DN100 count'
Assert-Check ($bridge -notmatch 'LifeSelect|#Operation = BYTE#10' -and $pc.Contains('readLifetimeHistory') -and $pc.Contains('previousCount < lifetime[3]')) 'PC owns the unfinished-history decision'
Assert-Check ($auto.Contains('LifeTestStartRequest') -and $hmi.Contains('USINT#23')) 'DN100 HMI provides the actual start command'
Assert-Check ($pc.Contains('lifetimeRecipe') -and $pc.Contains('lifetimeHighPressure') -and $pc.Contains('继续计数')) 'PC provides recipe, editable high pressure and continue/reset prompt'
$overviewData = Get-Content -Raw (Join-Path $root 'include/OverviewData.h')
Assert-Check ($overviewData.Contains('overviewUInt(raw + 444, 4)') -and $pc.Contains('overviewLifetimeStatus(image, lifetimeDevice)') -and $pc.Contains('.arg(lifetimeState.count)')) 'PC decodes and displays synchronized PLC count'
$phase = Get-Content -Raw (Join-Path $scl 'FB_WTS_LifetimePhaseTimer.scl')
Assert-Check ($phase -match '(?s)#Done := FALSE;\s*IF #Enter THEN #Started := FALSE; END_IF;\s*IF NOT #StateMatched THEN\s*#Started := FALSE;\s*ELSIF NOT #Started THEN\s*#Started := TRUE;\s*#StartMs := #NowMs;\s*ELSE\s*#Done := "FC_WTS_MeasureWindowElapsed"\(StartMs := #StartMs, NowMs := #NowMs, DurationMs := #DurationMs\);') 'Time starts at the first matching scan and restarts after state loss or stage change'
$branch = Get-Content -Raw (Join-Path $scl 'FB_WTS_BranchAutoTest.scl')
$dn100 = $branch
Assert-Check ($branch -match '(?ms)^\s*433,434:.*?IF #IsDN100 THEN #LifetimeCount := "DB_WTS_DN100_Lifetime"\.SelectedCount; END_IF;\s*#LifetimePhase\(Enter := #Enter, StateMatched := \(#Boundary\.CoilOn = \(#Key = 434\)\), NowMs := #NowMs,\s*DurationMs := SEL\(G := #Key = 434, IN0 := #LifetimeCycleIntervalMs, IN1 := #LifetimeEnergizedMs\)\);.*?>= #LifetimeTargetOpenCount\) THEN\s*#NextKey := 1310;\s*ELSIF #LifetimePhase\.Done AND \(#Key = 433\) THEN #NextKey := 434;\s*ELSIF #LifetimePhase\.Done THEN.*?MOD #LifetimeFlowCheckEvery.*?#NextKey := 436;') 'All three lines preserve cycling, flow checks and guarded purge at target count'
Assert-Check ($branch -match '(?ms)^\s*130:\s*IF NOT #Sensor\[3\]\.Good.*?ELSIF #LifetimeRun THEN\s*FOR .*?"FC_WTS_PrepareBranchValves"\(Inlet := #Inlet,') 'All lifetime lines share the manual local valve preparation'
foreach ($line in 'DN25', 'DN50', 'DN100') {
    $life = Get-Content -Raw (Join-Path $scl "WTS_${line}_Lifetime_TIA20.scl")
    Assert-Check ($life.Contains('StartedJob : UDINT') -and $life -notmatch 'Array\[1\.\.16\]|LifeSelect') "$line keeps one started job rather than model slots"
    $lifeDb = '"DB_WTS_' + $line + '_Lifetime"\.'
    Assert-Check ($life -match ('#CountEnable AND #OutputCommand AND\s+NOT ' + $lifeDb + 'LastOutputCommand') -and
        $life -match ($lifeDb + 'SelectedCount := ' + $lifeDb + 'SelectedCount \+ UDINT#1')) "$line counts only output rising edges in the enabled phase"
    Assert-Check ($bridge -match ($lifeDb + 'PendingJob := #LifetimeJob;\s*' + $lifeDb + 'StartingCount := #LifetimeStart;\s*' + $lifeDb + 'EnergizedMs := DWORD_TO_UDINT\(#Bits\);\s*' + $lifeDb + 'CycleIntervalMs := #LifetimeInterval;')) "$line stages start count and both timings"
    Assert-Check ($bridge -match ('#LifetimeJob := ' + $lifeDb + 'StartedJob;') -and $bridge -notmatch ($lifeDb + '(StartedJob|SelectedCount)\s*:=')) "$line snapshot publishes the started job and submitting does not change it"
    $lineAuto = Get-Content -Raw (Join-Path $scl "WTS_${line}_AutoOB1_TIA20.scl")
    $start = if ($line -eq 'DN100') { $dn100 } else { $branch }
    $start = [regex]::Match($start, '(?s)IF #StartBlockCode = 0 THEN(.*?)#NextKey := 20;').Groups[1].Value
    Assert-Check ($lineAuto -notmatch ($lifeDb + '(StartedJob|SelectedCount)\s*:=') -and
        $start -match ('StartedJob <> ' + $lifeDb + 'PendingJob THEN\s*' + $lifeDb + 'SelectedCount := ' + $lifeDb + 'StartingCount;\s*' + $lifeDb + 'StartedJob := ' + $lifeDb + 'PendingJob;')) "$line applies starting count only after the state machine accepts a different job"
}
$recipe = [regex]::Match($bridge, '(?s)ELSIF #Operation = BYTE#9 THEN(.*?)ELSIF #Operation = BYTE#7 THEN').Groups[1].Value
Assert-Check ($recipe -and $recipe -notmatch '\.Start\s*:=\s*TRUE|\.Active\s*:=\s*TRUE') 'PC recipe submission does not start the test'
Write-Host "PASS: $checks lifetime source-contract checks"
