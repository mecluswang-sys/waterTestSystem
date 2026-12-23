$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../docs/PLC/SCL'
$state = Get-Content -Raw (Join-Path $root 'FB_WTS_BranchAutoTest.scl')
$adapter = Get-Content -Raw (Join-Path $root 'WTS_DN100_AutoOB1_TIA20.scl')
$ob1 = Get-Content -Raw (Join-Path $root 'OB1调用代码.txt')
$vfd = Get-Content -Raw (Join-Path $root 'WTS_VFD_ManualAO_TIA20.scl')
$pidSource = Get-Content -Raw (Join-Path $root 'WTS_T1_PressurePID_TIA20.scl')
$bridge = Get-Content -Raw (Join-Path $root 'WTS_PC_Overview_TIA20.scl')
if ($state -notmatch '(?s)120:\s*IF NOT #Closed\[#Inlet\] OR NOT #Field\.RegulatorPermit.*?IF #Field\.RegulatorsInPosition THEN #NextKey := 130;.*?130:.*?140:\s*IF NOT \(.*?#Field\.PathVerified\) THEN #Fault := 2012;\s*ELSE #NextKey := 210;.*?220,720:.*?IF NOT #Opened\[#Inlet\] OR NOT #Field\.PathVerified THEN #Fault := 2012;.*?ELSIF #Field\.SetpointAccepted') { throw 'High pressure must be applied only after the common branch opening and verification' }
if (($adapter + $state) -match 'T1PresetInPosition|FrequencyPresetApplied|BranchFullOpen|(?:Ball|Command|Closed|Opened)\[[24]\]') { throw 'Automatic test must not repeat the DN100 pump-start procedure' }
if ($bridge -notmatch '#DN100AutoPressureStage := \("DB_WTS_DN100_AutoTest"\.State >= 2\)') { throw 'PC bridge must not apply DN100 high pressure before the branch is open' }
if ($vfd -notmatch '(?s)ELSIF Data\.AOWriteDone THEN.*?Data\.AOWriteStart = 16#0050.*?Data\.LargeApplied_mA :=.*?Data\.LargeAppliedValid := TRUE') { throw 'Applied value must be recorded on write completion' }
if ($ob1 -notmatch '(?s)"FB_WTS_T1_PressurePID_DB"\(\s*Enable :=.*?State = 6.*?SubStep = 20.*?Request\.T1Preset') { throw 'T1 PID must be disabled throughout low-pressure preset handoff' }
if ($pidSource -notmatch '(?s)IF NOT Enable THEN.*?Data\.Locked := FALSE;.*?#ControllerInitialized := FALSE;') { throw 'PID disable must reset lock and controller' }
'PASS: shared automatic high-pressure entry without repeating pump start (source checks)'