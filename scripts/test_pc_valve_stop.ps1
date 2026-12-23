$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$plc = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$bridge = Get-Content -Raw (Join-Path $plc 'WTS_PC_Overview_TIA20.scl')
$ob1 = Get-Content -Raw (Join-Path $plc 'OB1调用代码.txt')
function Slice($source, $start, $end) {
    $first = $source.IndexOf($start)
    if ($first -lt 0) { throw "Missing $start" }
    $last = $source.IndexOf($end, $first + $start.Length)
    if ($last -lt 0) { throw "Missing $end" }
    $source.Substring($first, $last - $first)
}
function Convert-Branch($source) {
    $source = $source.Replace('"DB_WTS_PC_Overview".Buffer', '$buffer').Replace('"DB_WTS_SR40_ValveControl".Data.', '$ball.').Replace('"DB_WTS_SR40_ValveFeedback".Data.', '$feedback.')
    $source = $source -replace 'BYTE_TO_INT\(', '[int](' -replace 'T#0ms','0' -replace 'BYTE#','' -replace '#(\w+)','$$$1'
    $source = $source -replace ':=','ASSIGN' -replace '<>','-ne' -replace '<=','-le' -replace '=','-eq' -replace '>','-gt' -replace 'ASSIGN','='
    $source = $source -replace '\bAND\b','-and' -replace '\bOR\b','-or' -replace '\bNOT\b','-not' -replace '\bTRUE\b','$$true' -replace '\bFALSE\b','$$false'
    $source = $source -replace '(?s)\bELSIF\s+(.*?)\s+THEN','} elseif ($1) {' -replace '(?s)\bIF\s+(.*?)\s+THEN','if ($1) {' -replace '\bELSE\b','} else {' -replace 'END_IF;','}'
    [scriptblock]::Create($source)
}
$observe = Convert-Branch (Slice $bridge 'IF #Sequence <> #BlockedSequence' 'IF #ControlModeChanged THEN')
$pendingBranch = Slice $bridge 'ELSIF #Pending THEN' 'ELSIF #Sequence <> #LastRequest THEN'
$dispatch = Convert-Branch $pendingBranch.Substring('ELSIF #Pending THEN'.Length)
$intake = Slice $bridge 'IF (#Operation = BYTE#1) AND (#Value = 0.0) THEN' 'ELSIF ((#Operation = BYTE#1) AND ((#Value = 1.0)'
$accept = Convert-Branch ($intake + 'ELSE #Pending := TRUE; END_IF;')
$buffer = @(0) * 512
$buffer[386] = 1
$ball = @{ Command=@(0)*16; MoveTimeout=@(1000)*16; FaultCode=@(0)*16 }
$feedback = @{ SR40Ready=$true; ValveDataValid=@($true)*16 }
$manualControlAllowed = $true
$previousManualControlAllowed = $true
$controlModeChanged = $false
$operation = 1
$value = 1
foreach ($zone in 25,50) {
    $startValve = if ($zone -eq 25) { 6 } else { 9 }
    $hmi = Get-Content -Raw (Join-Path $plc "WTS_HMI_DN${zone}_TIA20.scl")
    if (!$hmi.Contains("#StoppedValve := $startValve + (USINT_TO_INT(#Request) - 3) / 4;") -or !$ob1.Contains("DN${zone}StoppedValve := `"FB_WTS_HMI_DN${zone}_DB`".StoppedValve")) { throw "Stop routing DN$zone" }
    foreach ($valve in $startValve..($startValve+2)) {
        $dn25StoppedValve = if ($zone -eq 25) { $valve } else { 0 }
        $dn50StoppedValve = if ($zone -eq 50) { $valve } else { 0 }
        $buffer[387] = $valve
        $pendingValve = $valve
        $pendingTarget = 1
        $blockedSequence = 0
        $blockedMove = $false
        $lastRequest = 40
        $sequence = 41
        $pending = $true
        $ball.Command[$valve] = 0
        . $observe
        . $dispatch
        if ($pending -or $ack -ne 40 -or $resultCode -ne 3 -or $ball.Command[$valve] -ne 0) { throw "Old request replayed S$valve" }
        $pendingValve = $valve + 1
        . $dispatch
        if ($resultCode -ne 0 -or $ball.Command[$pendingValve] -ne 1) { throw 'Unrelated valve cancelled' }
        $dn25StoppedValve = $dn50StoppedValve = 0
        . $observe
        . $accept
        if ($pending -or $resultCode -ne 3) { throw 'Deferred same-scan request accepted' }
        $lastRequest = $sequence
        $sequence++
        . $observe
        . $accept
        if (!$pending -or $blockedMove) { throw 'New sequence blocked' }
    }
}
'PASS: stopped pending request, independent valve, deferred mailbox and fresh sequence for S6..S11'