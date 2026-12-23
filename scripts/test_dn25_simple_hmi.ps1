$ErrorActionPreference = 'Stop'
$source = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../docs/PLC/WTS_HMI_DN25_TIA20.scl')
$pcOverview = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../docs/PLC/WTS_PC_Overview_TIA20.scl')
$hmi50 = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../docs/PLC/WTS_HMI_DN50_TIA20.scl')
$hmi100 = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../docs/PLC/WTS_HMI_DN100_TIA20.scl')
$ob1 = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot '../docs/PLC/OB1调用代码.txt')
$required = @(
    'Command : USINT;',
    'Setpoint_pct : REAL;',
    'ResultCode : USINT;',
    'ValveBusy : ARRAY[1..3] OF BOOL;',
    'ValveFaultCode : ARRAY[1..3] OF USINT;',
    '#Request := "DB_WTS_HMI_DN25".Command;',
    'IF NOT #Initialized THEN',
    '"DB_WTS_HMI_DN25".Command := 0;',
    'IF #Pending THEN',
    '"DB_WTS_SR40_ValveControl".Data.Command[#PendingIndex] := #PendingTarget;',
    '#Pending := TRUE;',
    '"DB_WTS_SR40_ValveControl".Data.ResetFault[#ValveIndex] := TRUE;',
    '"DB_WTS_RegValveAnalogIO".Data.AO_Command_pct[#RegIndex] := #Setpoint;'
)
foreach ($text in $required) {
    if (-not $source.Contains($text)) { throw "Missing HMI contract: $text" }
}
foreach ($contract in @(
    @($source, 'OutputCommand : BOOL;', 'DN25 bench output belongs to HMI DB'),
    @($source, 'DATA_BLOCK "DB_WTS_DN25_Bench"', 'Separate DN25 bench DB must not exist', $false),
    @($pcOverview, 'DATA_BLOCK "DB_WTS_DN25_Bench"', 'DN25 bench DB removed from PC overview source', $false),
    @($source, 'Engineering : "UDT_WTS_PipelineEngineering";', 'DN25 redundant engineering mirror', $false),
    @($hmi50, 'Engineering : "UDT_WTS_PipelineEngineering";', 'DN50 redundant engineering mirror', $false),
    @($hmi50, 'ValveBusy : ARRAY[1..3] OF BOOL;', 'DN50 valve busy mirror'),
    @($hmi50, 'ValveFaultCode : ARRAY[1..3] OF USINT;', 'DN50 valve fault mirror'),
    @($hmi50, 'OutputCommand : BOOL;', 'DN50 bench output belongs to HMI DB'),
    @($hmi50, 'DATA_BLOCK "DB_WTS_DN50_Bench"', 'Separate DN50 bench DB must not exist', $false),
    @($hmi100, 'Engineering : "UDT_WTS_PipelineEngineering";', 'DN100 redundant engineering mirror', $false),
    @($hmi100, 'ValveBusy : ARRAY[1..4] OF BOOL;', 'DN100 valve busy mirror'),
    @($hmi100, 'ValveFaultCode : ARRAY[1..4] OF USINT;', 'DN100 valve fault mirror'),
    @($hmi100, 'OutputCommand : BOOL;', 'DN100 bench output belongs to HMI DB'),
    @($hmi100, 'DATA_BLOCK "DB_WTS_DN100_Bench"', 'Separate DN100 bench DB must not exist', $false),
    @($source, '"DB_WTS_HMI_DN25".OutputCommand :=', 'DN25 HMI output mapping'),
    @($hmi50, '"DB_WTS_HMI_DN50".OutputCommand :=', 'DN50 HMI output mapping'),
    @($hmi100, '"DB_WTS_HMI_DN100".OutputCommand :=', 'DN100 HMI output mapping'),
    @($ob1, '"DB_WTS_HMI_DN50".OutputCommand THEN', 'DN50 OB1 output mapping'),
    @($ob1, '"DB_WTS_HMI_DN100".OutputCommand THEN', 'DN100 OB1 output mapping')
)) {
    if ($contract.Count -eq 4) {
        if ($contract[0].Contains($contract[1])) { throw $contract[2] }
    } elseif (-not $contract[0].Contains($contract[1])) { throw "Missing $($contract[2])" }
}
foreach ($contract in @(
    @($ob1, '"DB_WTS_HMI_DN25".ValveBusy[#Index] := "DB_WTS_SR40_ValveControl".Data.Busy[#Index + 5];', 'DN25 local to global busy mapping'),
    @($ob1, '"DB_WTS_HMI_DN25".ValveFaultCode[#Index] := "DB_WTS_SR40_ValveControl".Data.FaultCode[#Index + 5];', 'DN25 local to global fault mapping'),
    @($ob1, '"DB_WTS_HMI_DN50".ValveBusy[#Index] := "DB_WTS_SR40_ValveControl".Data.Busy[#Index + 8];', 'DN50 local to global valve mapping'),
    @($ob1, '"DB_WTS_HMI_DN100".ValveBusy[#Index] := "DB_WTS_SR40_ValveControl".Data.Busy[#Index + 11];', 'DN100 local to global valve mapping')
)) {
    if (-not $contract[0].Contains($contract[1])) { throw "Missing $($contract[2])" }
}
if ($source -match '\b(RequestSeq|AckSeq|InterfaceVersion|ClientVersion|ManualPermit)\b') {
    throw 'Legacy HMI request protocol remains'
}
$body = [regex]::Match($source, '(?s)FUNCTION_BLOCK .*?\nBEGIN\s*(.*?)END_FUNCTION_BLOCK').Groups[1].Value
$body = $body -replace '(?m)//[^\r\n]*', ''
$body = $body.Replace('USINT_TO_INT(', '[int](').Replace('INT_TO_USINT(', '[int](').Replace('T#0ms', '0')
$body = $body -replace ':=', '__ASSIGN__' -replace '<>', '-ne' -replace '<=', '-le' -replace '>=', '-ge'
$body = $body -replace '=', '-eq' -replace '<', '-lt' -replace '>', '-gt' -replace '__ASSIGN__', '='
$body = $body -replace '\bAND\b', '-and' -replace '\bOR\b', '-or' -replace '\bNOT\b', '-not' -replace '\bMOD\b', '%'
$body = $body -replace '\bTRUE\b', '$true' -replace '\bFALSE\b', '$false'
$body = $body -replace '"DB_WTS_HMI_DN25"', '$db.Hmi'
$body = $body -replace '"DB_WTS_SR40_ValveControl".Data', '$db.Ball'
$body = $body -replace '"DB_WTS_SR40_ValveFeedback".Data', '$db.Feedback'
$body = $body -replace '"DB_WTS_RegValveAnalogIO".Data', '$db.Analog'
$body = $body -replace '#([A-Za-z]+)', '$state.$1'
$body = $body.Replace('6 + ([int]($state.Request) - 1) / 4', '6 + [math]::Floor(([int]($state.Request) - 1) / 4)')
$body = [regex]::Replace($body, 'FOR (\$state.\w+) = (\d+) TO (\d+) DO', 'for ($1 = $2; $1 -le $3; $1++) {')
$body = $body -replace 'END_FOR;', '}'
$body = $body -replace '(?s)\bELSIF\s+(.*?)\s+THEN', '} elseif ($1) {'
$body = $body -replace '(?s)\bIF\s+(.*?)\s+THEN', 'if ($1) {'
$body = $body -replace '\bELSE\b', '} else {' -replace 'END_IF;', '}'
$scan = [scriptblock]::Create('param($state, $db)' + "`n" + $body)
$state = @{ Initialized=$false; Pending=$false; PendingIndex=0; PendingTarget=0; ResetIndex=0; Request=0; ValveIndex=0; Action=0; RegIndex=0; Index=0; Setpoint=0 }
$db = @{
    Hmi=@{ Command=5; Setpoint_pct=50.0; ResultCode=0; OutputCommand=$false }
    Ball=@{ Command=@(0)*16; ResetFault=@($false)*16; MoveTimeout=@(10000)*16; FaultCode=@(0)*16; Busy=@($false)*16; AirCommand=@($false,$false,$true,$false) }
    Feedback=@{ SR40Ready=$true; ValveDataValid=@($true)*16 }
    Analog=@{ AO_RawAt4mA=@(5530)*4; AO_RawAt20mA=@(27648)*4; AO_Command_pct=@(12.0)*7; AO_UsePercent=@($false)*7 }
    Hmi50=@{ OutputCommand=$false }
    Hmi100=@{ OutputCommand=$false }
}
function Invoke-Scan { & $scan $state $db }
function Check([bool]$condition, [string]$message) { if (-not $condition) { throw $message } }
Invoke-Scan
Check ($db.Hmi.Command -eq 0 -and $db.Ball.Command[7] -eq 0) 'Startup must discard old command'
foreach ($valve in 6..8) {
    $base = 1 + ($valve - 6) * 4
    foreach ($action in 0..1) {
        $db.Hmi.Command = $base + $action
        Invoke-Scan
        $db.Hmi.Command = $base + 2
        Invoke-Scan
        Check ($state.StoppedValve -eq $valve -and !$state.Pending -and $db.Ball.Command[$valve] -eq 0) 'Stop must cancel pending HMI movement'
        Invoke-Scan
        Check ($state.StoppedValve -eq 0 -and $db.Ball.Command[$valve] -eq 0) 'Stopped movement must not replay'
        $db.Hmi.Command = $base + $action
        Invoke-Scan
        Check ($state.Pending -and $db.Ball.Command[$valve] -eq 0 -and $db.Hmi.Command -ne 0) 'Movement requires a stop scan'
        Invoke-Scan
        Check (-not $state.Pending -and $db.Ball.Command[$valve] -eq ($action + 1) -and $db.Hmi.Command -eq 0 -and $db.Hmi.ResultCode -eq 0) 'Movement command targets wrong valve'
    }
    $db.Ball.Busy[$valve] = $true
    $db.Hmi.Command = $base
    Invoke-Scan
    Check ($db.Hmi.ResultCode -eq 4 -and $db.Hmi.Command -eq 0) 'Motion must reject open'
    $db.Hmi.Command = $base + 2
    Invoke-Scan
    Check ($db.Ball.Command[$valve] -eq 0 -and $db.Hmi.ResultCode -eq 0) 'Stop must work during motion'
    $db.Ball.Busy[$valve] = $false
    $db.Hmi.Command = $base + 3
    Invoke-Scan
    Check ($db.Ball.ResetFault[$valve] -and $db.Ball.Command[$valve] -eq 0) 'Reset must produce a pulse'
    $db.Hmi.Command = $base + 3
    Invoke-Scan
    Check (-not $db.Ball.ResetFault[$valve] -and $db.Hmi.Command -ne 0) 'Consecutive resets need a low scan'
    Invoke-Scan
    Check ($db.Ball.ResetFault[$valve] -and $db.Hmi.Command -eq 0) 'Second reset must wait for the low scan'
    Invoke-Scan
}
$db.Hmi.Command = 9
Invoke-Scan
$db.Feedback.ValveDataValid[8] = $false
Invoke-Scan
Check ($db.Hmi.ResultCode -eq 3 -and $db.Ball.Command[8] -eq 0) 'Feedback loss must cancel pending movement'
foreach ($request in 13..14) {
    $db.Hmi.Command = $request
    Invoke-Scan
    Check ($db.Hmi.ResultCode -eq 0 -and $db.Analog.AO_Command_pct[$request - 12] -eq 50) 'Regulator mapping failed'
}
$db.Hmi.Command = 13
$db.Hmi.Setpoint_pct = 101
Invoke-Scan
Check ($db.Hmi.ResultCode -eq 2 -and $db.Analog.AO_Command_pct[1] -eq 50) 'Invalid setpoint must be rejected'
$db.Hmi.Command = 15
Invoke-Scan
Check ($db.Hmi.OutputCommand -and -not $db.Hmi50.OutputCommand -and -not $db.Hmi100.OutputCommand -and $db.Hmi.ResultCode -eq 0 -and $db.Hmi.Command -eq 0) 'Bench open must only change DN25 command'
$db.Hmi.Command = 16
Invoke-Scan
Check (-not $db.Hmi.OutputCommand -and -not $db.Hmi50.OutputCommand -and -not $db.Hmi100.OutputCommand -and $db.Hmi.ResultCode -eq 0 -and $db.Hmi.Command -eq 0) 'Bench close must only change DN25 command'
$db.Hmi.Command = 17
Invoke-Scan
Check ($db.Ball.AirCommand[1] -and $db.Ball.AirCommand[2] -and -not $db.Ball.AirCommand[3] -and -not $db.Hmi.OutputCommand -and $db.Hmi.ResultCode -eq 0 -and $db.Hmi.Command -eq 0) 'Air open must only change DN25 air command'
$db.Hmi.Command = 18
Invoke-Scan
Check (-not $db.Ball.AirCommand[1] -and $db.Ball.AirCommand[2] -and -not $db.Ball.AirCommand[3] -and -not $db.Hmi.OutputCommand -and $db.Hmi.ResultCode -eq 0 -and $db.Hmi.Command -eq 0) 'Air close must only change DN25 air command'
$db.Hmi.Command = 255
Invoke-Scan
Check ($db.Hmi.ResultCode -eq 2 -and $db.Hmi.Command -eq 0 -and -not $db.Hmi.OutputCommand -and -not $db.Ball.AirCommand[1]) 'Unknown command must not change bench or air command'
Write-Output 'DN25 simple HMI source and translated scan tests passed.'