const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const read = name => fs.readFileSync(path.join(__dirname, '../docs/PLC', name), 'utf8');
const sim = read('WTS_DN25_AutoSim_TIA20.scl');
const main = read('WTS_DN25_AutoTest_TIA20.scl');
const ob1 = read('OB1调用代码.txt');
const compact = text => text.replace(/\s+/g, '').toLowerCase();
const c = compact(sim);

function requireAll(haystack, needles, label) {
    for (const needle of needles) assert.ok(compact(haystack).includes(compact(needle)), `${label}: ${needle}`);
}

requireAll(sim, [
    'DATA_BLOCK "DB_WTS_DN25_AutoSim_PC"',
    'DATA_BLOCK "DB_WTS_DN25_AutoSim"',
    'FUNCTION "FC_WTS_DN25_AutoSim" : Void',
    'ProductionOutputTouched : Bool',
    'SafetyEvidenceSimulated : Bool',
    'ProductionConclusionValid : Bool',
    "SafetyEvidenceSimulated := TRUE",
    "ProductionOutputTouched := FALSE",
    "ProductionConclusionValid := FALSE",
    "EvidenceClass := 'SIMULATION_ONLY'",
], 'simulation boundary');

requireAll(sim, [
    'ValveState : Array[5..8] of USInt', 'ValveTarget : Array[5..8] of USInt',
    'ValveBusy : Array[5..8] of Bool', 'ValveDueMs : Array[5..8] of UDInt',
    'ValveRequestCount : Array[5..8] of UDInt', 'CoilRequestCount : UDInt',
    'AirRequestCount : UDInt', 'RegulatorPresetCount : UDInt', 'PIDCorrectCount : UDInt',
    '"DB_WTS_DN25_AutoSim".ValveState[#Index] := "DB_WTS_DN25_AutoSim".ValveTarget[#Index];',
    '"DB_WTS_DN25_AutoSim".CoilOn := "DB_WTS_DN25_AutoSim".CoilCommand;',
    '"DB_WTS_DN25_AutoSim".AirOn := "DB_WTS_DN25_AutoSim".AirCommand;',
], 'delayed actual feedback');

requireAll(sim, [
    'Field.StartPressureOK', 'Field.HeaderOpenPermit', 'Field.RegulatorPermit',
    'Field.RegulatorsInPosition', 'Field.AdmitPressureOK', 'Field.PathVerified',
    'Field.SetpointAccepted', 'Field.PIDActiveValidLocked', 'Field.StabilityWindowOK',
    'Field.SwitchPermit', 'Field.LowReconnectOK', 'Field.HoldBoundaryReady',
    'Field.ExitIsolationPermit', 'Field.PurgePressureOK', 'Field.DrainReady',
    'Field.AirPermit', 'Field.AirCommand',
    'Field.FinalResidualVerified', 'Field.ExitMatrixComplete',
], 'phase process feedback');

requireAll(sim, [
    'Request.Ball[#Index]', 'Request.Coil', 'Request.Air', 'Request.T1Preset',
    'Request.Profile', 'Request.Pressure',
    'Request.FrequencyHz', 'Request.PIDCorrect', 'Request.WithdrawAir',
    'Request.Profile = 220', 'Request.Profile = 720', 'Request.Profile = 610',
    'Request.Profile = 620', 'Request.Profile = 1110',
], 'request closure');

requireAll(sim, [
    'Sensor[1].Id := 25', 'Sensor[2].Id := 21', 'Sensor[3].Id := 3',
    'Sensor[#Index].Id := #Index', 'Sensor[9].Id := 26',
    'Sensor[8].Value :=', 'Sensor[1].Value := "DB_WTS_DN25_AutoSim".Flow_m3h',
    'Sensor[#Index].Seq := "DB_WTS_DN25_AutoSim".SampleSequence',
    'Sensor[#Index].Ms := "DB_WTS_DN25_AutoSim".NowMs',
], 'engineering samples');

// AutoSim must remain a pure consumer. It may name the production-independent main
// test DB only, never the production actuator, PID, VFD, SR40 or physical I/O DBs.
assert.doesNotMatch(sim, /DB_WTS_SR40_ValveControl|DB_WTS_RegValveAnalogIO|DB_WTS_T1_PressurePID|DB_WTS_VFD_ManualAO|\%[QqIW]|\bOB1\b/i,
    'AutoSim must not back-connect production DB/Q/I/OB1');
assert.doesNotMatch(ob1, /WTS_DN25_AutoSim/i, 'production OB1 must not call AutoSim');
assert.doesNotMatch(sim, /"DB_WTS_DN25_AutoSim"\.(?:State|SubStep|Result)\s*:=/i,
    'simulator must not skip steps or write test verdict');

// Main block still owns all 0-14 sequencing and only emits entry requests.
for (const key of [10, 20, 110, 120, 130, 140, 210, 220, 310, 320, 410, 420, 430,
    510, 515, 516, 518, 520, 610, 620, 710, 720, 810, 820, 910, 920, 930,
    1010, 1020, 1110, 1120, 1210, 1310, 1315, 1320, 1325, 1330, 1340, 1490]) {
    assert.match(main, new RegExp(`(?:^|[ ,])${key}(?:[,:]|,)`, 'm'), `normal route key ${key}`);
}
assert.match(main, /#Request := #EmptyRequest;/, 'main clears requests before each scan');
assert.match(main, /IF #Enter THEN #Request\.Coil := 1; END_IF;/, 'coil request is entry-only');
assert.match(main, /IF #Enter THEN #Request\.Air := 1; END_IF;/, 'air request is entry-only');
assert.match(main, /FinalResidualVerified/, 'safe-to-remove still requires residual evidence');

console.log('PASS: isolated AutoSim request closure, delayed feedback, P3/P4-P8 samples, full 0-14 route contract, simulation-only safety evidence');
