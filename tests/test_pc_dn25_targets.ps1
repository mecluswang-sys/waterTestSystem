$ErrorActionPreference = 'Stop'
$source = Get-Content -Raw -Encoding utf8 (Join-Path $PSScriptRoot '../docs/PLC/SCL/WTS_PC_Overview_TIA20.scl')
$branch = [regex]::Match($source, '(?s)ELSIF #Operation = BYTE#9 THEN(.*?)ELSIF #Operation = BYTE#7 THEN').Groups[1].Value
function Require([bool]$condition, [string]$name) { if (!$condition) { throw $name } }
Require ($source.Contains('(#Operation = BYTE#9) AND (#Device = 25) THEN')) 'DN25 routing'
Require ($source.Contains('Offset := 416, Value := DWORD#16#44323502')) 'Capability'
Require ($source.Contains('Offset := 420, Value := UDINT_TO_DWORD(#DN25TargetVersion)')) 'Version echo'
$guard = [regex]::Match($branch, '(?s)IF \(\(#Bits = DWORD#0\).*? THEN').Value
Require ($guard.Contains('Offset := 464) = #Sequence')) 'Payload sequence'
$index = 0
foreach ($name in 'High','Low','Hold','Leak') {
    Require ($branch.Contains("#${name}Bits := `"FC_WTS_PC_GetDWord`"(Offset := $(448 + 4*$index))")) "Read $name"
    if ($name -eq 'Leak') {
        Require ($guard.Contains('(#LeakTarget >= 0.0) AND (#LeakTarget <= 25.0)')) 'Bounds Leak'
        Require ($branch.Contains('#LeakLimit := #LeakTarget;')) 'Stage Leak'
        Require ($source.Contains('Offset := 436, Value := #LeakLimit')) 'Echo Leak'
    }
    else {
        if ($name -ne 'Hold') {
            Require ($guard.Contains("(#${name}Target >= 0.5) AND (#${name}Target <= 25.0)")) "Bounds $name"
        }
        Require ($branch.Contains("#${name}PressureTarget := #${name}Target;")) "Stage $name"
        Require ($source.Contains("Offset := $(424 + 4*$index), Value := #${name}PressureTarget")) "Echo $name"
    }
    $index++
}
Require ($branch -notmatch 'OutputCommand|PumpStart|AirCommand|AO_Command|\.Command\[') 'Staging cannot actuate devices'
Require ($branch.Contains('#AcceptedRecipeLine := #Device;')) 'Successful staging selects the requested line'
$lineGate = [regex]::Match($source, '(?s)IF \(#Operation = BYTE#9\) AND \(#Bits = DWORD#0\) AND(.*?)ELSIF NOT #ManualControlAllowed').Groups[1].Value
foreach ($line in 'DN25','DN50','DN100') {
    $auto = '"DB_WTS_' + $line + '_AutoTest"'
    foreach ($check in '.State <> 0', '.State >= 14', '.State <= 17', '.SubStep = 90', '.SubStep = 20') {
        Require ($lineGate.Contains($auto + $check)) "$line blocks switching during execution or initialization, not at terminal confirmation"
    }
}
Require ($source -match '(?s)ELSIF NOT #ManualControlAllowed AND \(#Operation <> BYTE#12\) AND \(#Operation <> BYTE#13\) AND\s+NOT \(\(#Operation = BYTE#9\) AND \(#Bits = DWORD#0\)\) THEN') 'Only ordinary recipe staging bypasses the actuator permission gate'
Require ($branch.IndexOf('#DN25TargetVersion :=') -gt $branch.IndexOf('#HoldPressureTarget :=')) 'Commit after all fields'
Require ($branch.IndexOf('#ResultCode := BYTE#0') -gt $branch.IndexOf('#DN25TargetVersion := ')) 'Ack after commit'
'PASS: DN25 PC SCL source contract (not TIA compilation)'