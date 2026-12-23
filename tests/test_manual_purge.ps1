$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$purge = Get-Content -Raw (Join-Path $root 'FB_WTS_ManualPurge.scl')
$patterns = @(
    '(?s)31:\s*#AirRequest := USINT#1;\s*#CoilRequest := USINT#2;\s*#Timing := #AirOn AND NOT #CoilOn;\s*#Duration := T#3s;',
    '(?s)32, 34, 36:\s*#AirRequest := USINT#1;\s*#CoilRequest := USINT#1;\s*#Timing := #CoilOn;\s*#Duration := SEL\(G := #Step = 36, IN0 := T#5s, IN1 := T#3s\);',
    '(?s)33, 35:\s*#AirRequest := USINT#1;\s*#CoilRequest := USINT#2;\s*#Timing := NOT #CoilOn;\s*#Duration := T#3s;',
    '(?s)37:\s*#AirRequest := USINT#2;\s*#CoilRequest := USINT#1;.*?#Timing := NOT #Fault AND NOT #AirOn;\s*#Duration := T#5s;',
    '(?s)38:\s*#AirRequest := USINT#2;\s*#CoilRequest := USINT#2;.*?#Done := NOT #Fault AND NOT #CoilOn;',
    '(?s)#PhaseTimer\(IN := #Timing AND \(#Step = #PreviousStep\).*?IF #PhaseTimer.Q THEN #NextStep := #Step \+ 1;'
)
foreach ($pattern in $patterns) {
    if ($purge -notmatch $pattern) { throw "Missing purge step contract: $pattern" }
}
$source = Get-Content -Raw (Join-Path $root 'WTS_DN25_DN50_ManualSequence_TIA20.scl')
if ($source -notmatch '(?s)Purge : "FB_WTS_ManualPurge";.*?#PurgeIsolation := SEL\(G := #IsDN100, IN0 := #LeakIsolation, IN1 := INT#14\);.*?#Purge\(.*?PathReady := #Closed\[#PurgeIsolation\] AND #Opened\[#Outlet\].*?30:\s*#ValveRequest\[#PurgeIsolation\] := USINT#2;\s*#ValveRequest\[#Outlet\] := USINT#1;.*?31;.*?31\.\.38:.*?#Purge\.Fault.*?#Purge\.CoilRequest.*?#Purge\.AirRequest.*?#Purge\.NextStep.*?#Purge\.Done') { throw 'Missing shared purge routing or S14 isolation for DN100' }
Write-Output 'PASS: shared manual purge order and timing (source checks)'