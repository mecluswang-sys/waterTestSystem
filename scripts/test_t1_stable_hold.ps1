Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$source = Get-Content -Raw (Join-Path $PSScriptRoot '../docs/PLC/WTS_T1_PressurePID_TIA20.scl')
$body = [regex]::Match($source, '(?s)#TargetChanged :=.*?(?=\s+IF Data.ReverseActing THEN)').Value
if (!$body) { throw 'T1 hold logic missing' }
$body = $body -replace '(?m)//[^\r\n]*', '' -replace 'UINT#(\d+)', '$1' -replace 'ABS\(', '[Math]::Abs('
$body = $body -replace '#StableTimer\(IN := (.*?), PT := Data.StableTime\);', 'Update-Timer ($1)' -replace '#StableTimer.Q', '$state.TimerQ'
$body = $body -replace '#(\w+)', '$$state.$1' -replace '\bData\.', '$$data.' -replace '\b(Enable|PressureValid|Target_kgf_cm2|Pressure_kgf_cm2|PressureSampleCount|PressureSensor)\b', '$$signals.$1'
$body = $body -replace ':=', '=' -replace ' >= ', ' -ge ' -replace ' <= ', ' -le ' -replace ' > ', ' -gt ' -replace ' < ', ' -lt ' -replace '\bAND\b','-and' -replace '\bNOT\b','-not' -replace '\bTRUE\b','$$true' -replace '\bFALSE\b','$$false'
$body = $body -replace '\bELSIF (.*?) THEN','} elseif ($1) {' -replace '\bIF (.*?) THEN','if ($1) {' -replace '\bELSE\b','} else {' -replace 'END_IF;', '}'
$scan = [scriptblock]::Create($body + "`n" + '$state.ReachedPID = $true')
$signals = @{Enable=$true; PressureValid=$true; Target_kgf_cm2=8.0; Pressure_kgf_cm2=8.0; PressureSampleCount=100; PressureSensor=3}
$data = @{Locked=$false; Output_pct=43.0; OutputMin_pct=10.0; OutputMax_pct=100.0; StableTolerance=0.1; StableTime=30; MinStableSamples=2}
$state = @{TargetInitialized=$true; LastTarget_kgf_cm2=8.0; ControllerInitialized=$true; ParametersValid=$true; StableSampleCount=0; TimerStart=$null; TimerQ=$false}
function Update-Timer([bool]$running) {
    if (!$running) { $state.TimerStart=$null } elseif ($null -eq $state.TimerStart) { $state.TimerStart=$now }
    $state.TimerQ=($null -ne $state.TimerStart) -and (($now-$state.TimerStart) -ge $data.StableTime)
}
function Check-Scan($now, $fresh, $locked, $reachedPID, $valid) {
    $state.NewSample=$fresh; $state.ReachedPID=$false; $data.OutputValid=$false
    & $scan
    if ($data.Locked -ne $locked -or $state.ReachedPID -ne $reachedPID -or $data.OutputValid -ne $valid -or $data.Output_pct -ne 43.0) { throw "Unexpected T1 hold transition at $now" }
}
Check-Scan 0 $true $false $true $false
Check-Scan 29 $false $false $true $false
Check-Scan 30 $false $false $true $false
$signals.PressureSampleCount++
Check-Scan 31 $true $true $false $true
$signals.Pressure_kgf_cm2=3.0
foreach ($now in 32..40) { $signals.PressureSampleCount++; Check-Scan $now $true $true $false $true }
$signals.PressureValid=$false
Check-Scan 41 $false $true $false $false
$signals.PressureValid=$true; $signals.PressureSensor=2
Check-Scan 42 $true $true $false $true
$state.ParametersValid=$false
Check-Scan 43 $false $true $false $false
$state.ParametersValid=$true
Check-Scan 44 $false $true $false $true
$signals.Target_kgf_cm2=9.0
Check-Scan 45 $true $false $true $false
$data.Locked=$true; $signals.Enable=$false
Check-Scan 46 $false $false $false $false
$signals.Enable=$true
Check-Scan 47 $true $false $true $false
'PASS: stable time and sample count, held 43% during pressure drop and recovery, explicit rearm only'

$pidBody = [regex]::Match($source, '(?s)IF Data.ReverseActing THEN.*?(?=END_FUNCTION_BLOCK)').Value
if (!$pidBody) { throw 'T1 calculation missing' }
$pidBody = $pidBody -replace '(?m)//[^\r\n]*', '' -replace '\s+', ' '
$pidBody = $pidBody -replace 'LIMIT\(MN := (.*?), IN := (.*?), MX := (.*?)\)', '[Math]::Max([double]($1), [Math]::Min([double]($2), [double]($3)))'
$pidBody = $pidBody -replace '#(\w+)', '$$state.$1' -replace '\bData\.', '$$data.' -replace ':=', '='
$pidBody = $pidBody -replace ' >= ', ' -ge ' -replace ' <= ', ' -le ' -replace ' > ', ' -gt ' -replace ' < ', ' -lt '
$pidBody = $pidBody -replace '\bAND\b','-and' -replace '\bOR\b','-or' -replace '\bNOT\b','-not' -replace '\bTRUE\b','$$true'
$pidBody = $pidBody -replace '\bELSIF (.*?) THEN','} elseif ($1) {' -replace '\bIF (.*?) THEN','if ($1) {' -replace 'END_IF;', '}'
$closedLoop = [scriptblock]::Create($body + "`n" + $pidBody)
$data += @{ReverseActing=$true; Feedforward_pct=30.0; Kp=1.0; Ki=0.5; Kd=0.0; SamplePeriod_s=2.5; MaxStep_pct=3.0}
function Invoke-PressureScan($now, $target, $pressure, $fresh) {
    $signals.Target_kgf_cm2=$target; $signals.Pressure_kgf_cm2=$pressure
    $state.NewSample=$fresh; $data.OutputValid=$false
    if ($fresh) { $signals.PressureSampleCount++ }
    & $closedLoop
    if (!$data.OutputValid) { throw "Missing T1 output at $now" }
}
Invoke-PressureScan 50 16 15.79 $true
if ($data.Output_pct -ne 30) { throw '16 must start at 30%' }
Invoke-PressureScan 53 16 15.79 $true
if ($data.Output_pct -ge 30 -or $data.Output_pct -lt 27) { throw '16 must close T1 within step limit' }
Invoke-PressureScan 56 16 16 $true
Invoke-PressureScan 86 16 16 $true
if (!$data.Locked) { throw '16 did not lock' }
Invoke-PressureScan 87 18 16 $false
if ($data.Locked -or $data.Output_pct -ne 30 -or $data.Error_kgf_cm2 -ne 2) { throw '18 did not rearm with original target' }
Invoke-PressureScan 88 18 16 $false
if ($data.Output_pct -ne 30) { throw 'Repeated sample moved T1' }
Invoke-PressureScan 89 18 16 $true
if ($data.Output_pct -ge 30 -or $data.Output_pct -lt 27) { throw '18 must close T1 within step limit' }
'PASS: 16 to 18 target transition, 30% restart, fresh sample reverse control and step limit'