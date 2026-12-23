$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$helper = Get-Content -Raw (Join-Path $root 'FC_WTS_ManualPrepareValves.scl')
$branch = Get-Content -Raw (Join-Path $root 'WTS_DN25_DN50_ManualSequence_TIA20.scl')
$ob1 = Get-Content -Raw (Join-Path $root 'OB1调用代码.txt')

$instances = @{ DB_WTS_DN25_ManualSequence = 25; DB_WTS_DN50_ManualSequence = 50; FB_WTS_DN100_ManualSequence_DB = 100 }
if ([regex]::Matches($branch, '(?m)^FUNCTION_BLOCK ').Count -ne 1 -or
    (Test-Path -LiteralPath (Join-Path $root 'WTS_DN100_ManualSequence_TIA20.scl'))) { throw 'Only one manual sequence FB may remain' }
foreach ($instance in $instances.Keys) {
    if ($branch -notmatch ('(?ms)^DATA_BLOCK "{0}"\s*[^\r\n]*\s*VERSION : [^\r\n]+\s*"FB_WTS_BranchManualSequence"\s*BEGIN' -f $instance) -or
        $ob1 -notmatch ('"{0}"\(\s*Line := USINT#{1},' -f $instance, $instances[$instance])) { throw "Incorrect shared FB binding for $instance" }
}
if ($branch -notmatch '(?s)#Inlet := SEL\(G := #Line = USINT#50, IN0 := INT#6, IN1 := INT#9\);.*?IF #IsDN100 THEN\s*#Inlet := 12;\s*#ProofId := 18;\s*END_IF;\s*#LeakIsolation := #Inlet \+ 1;\s*#PurgeIsolation := SEL\(G := #IsDN100, IN0 := #LeakIsolation, IN1 := INT#14\);\s*#Outlet := #PurgeIsolation \+ 1;') { throw 'Incorrect valve topology for the three line instances' }
if (($branch + $ob1) -match 'AdmitPressureOK') { throw 'Manual preparation must not depend on the previous pressure permit' }
if ($helper -notmatch '(?s)FOR #Index := 6 TO 12 BY 3 DO.*?IF #Index <> #Inlet.*?ValveDataValid.*?ValveState\[#Index\] <> USINT#2.*?ValveRequest\[#Index\] := USINT#2;.*?IF NOT #Isolated THEN RETURN; END_IF;\s*#FC_WTS_ManualPrepareValves := "FC_WTS_PrepareBranchValves"\(' -or
    $helper -notmatch '(?s)#LastValve := SEL\(G := #Inlet = 12, IN0 := #Inlet \+ 2, IN1 := INT#15\);.*?FOR #Index := #Inlet TO #LastValve DO.*?ValveState\[#Index\] <> USINT#3.*?ValveRequest\[#Index\] := USINT#1;') { throw 'Close and confirm other inlets before opening own valves through S15 for DN100; skip valves already in position' }
if ($branch -notmatch '(?s)IN0 := INT#1, IN1 := INT#3\);\s*IF #IsDN100 THEN #Index := 5; END_IF;\s*.*?AO_Command_pct\[#Index\] := 100\.0;.*?AO_Command_pct\[#Index \+ 1\] := 100\.0;.*?FC_WTS_ManualPrepareValves"\(Inlet := #Inlet,.*?IF #IsDN100 AND NOT #WasBusy THEN #Done := FALSE; END_IF;') { throw 'All branches must set both regulators and DN100 must not finish preparation on the acceptance scan' }
if ($ob1 -notmatch '(?s)FOR #Index := 6 TO 12 BY 3 DO.*?CASE #PrepareInlet OF.*?ValveRequest\[#Index\].*?Data\.Command\[#Index\] := #PrepareValveTarget;.*?"FB_WTS_SR40_ValveControl_DB"\(') { throw 'OB1 must forward cross-branch requests before the valve controller' }
Write-Output 'PASS: manual prepare isolates other branches without a P3 gate (source checks)'