const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../docs/PLC/WTS_DN25_Measure_TIA20.scl'), 'utf8');
const types = {};
function initial(type) {
    const array = /^Array\[(\d+)\.\.(\d+)\] of (.+)$/.exec(type);
    if (array) return Array.from({ length: +array[2] + 1 }, () => initial(array[3]));
    if (type.startsWith('"')) return fields(types[type.slice(1, -1)]);
    assert.match(type, /^(Int|DInt|UDInt|Bool|Real|LReal)$/);
    return type === 'Bool' ? false : 0;
}
function fields(text) {
    const result = {};
    for (const [, name, type, value] of text.matchAll(/^\s*(\w+) : (.*?)(?: := (-?\d+))?;$/gm)) {
        result[name] = value === undefined ? initial(type) : Number(value);
    }
    return result;
}
for (const [, name, body] of source.matchAll(/TYPE "(\w+)"[^]*?STRUCT\s+([^]*?)END_STRUCT/g)) types[name] = body;
function compile(name) {
    const block = source.split(`"${name}"`)[1].split(/\bEND_FUNCTION(?:_BLOCK)?\b/)[0];
    const [vars, body] = block.split(/\bBEGIN\b/);
    const code = body.replace(/"WTS_MRecipeOK"\(R := (#\w+), CapabilityOK := (#\w+\.\w+)\)/g, 'validate($1, $2)')
        .replace(/(?:IN1|IN2) := /g, '').replace(/#/g, '').replace(/(?<![:<>])=/g, '===').replace(/<>/g, '!==')
        .replace(/:=/g, '=').replace(/\bTRUE\b/g, 'true').replace(/\bFALSE\b/g, 'false')
        .replace(/\bAND\b/g, '&&').replace(/\bOR\b/g, '||').replace(/\bNOT\b/g, '!')
        .replace(/\bELSIF\b/g, '} else if (').replace(/\bIF\b/g, 'if (').replace(/\bTHEN\b/g, ') {')
        .replace(/\bELSE\b/g, '} else {').replace(/\bEND_IF;/g, '}').replace(/\bEND_FOR;/g, '}')
        .replace(/FOR (\w+) = (\d+) TO (\d+) DO/g, 'for ($1=$2; $1<=$3; $1++) {')
        .replace(/\bRETURN;/g, 'return;').replace(/\bSQRT\(/g, 'Math.sqrt(').replace(/\bMIN\(/g, 'Math.min(')
        .replace(/\bMAX\(/g, 'Math.max(').replace(/\b(?:UDINT_TO_LREAL|LREAL_TO_REAL|DINT_TO_REAL|UDINT_TO_REAL)\(/g, 'Number(')
        .replace(/= (Recipe|Field|Blank|Sensor\[idx\]);/g, '= structuredClone($1);');
    return { vars: () => fields(vars.replace(/\r/g, '')), run: new Function('ctx', `with(ctx){${code}}`) };
}
const check = compile('WTS_MRecipeOK');
const fb = compile('FB_WTS_DN25_Measure');
const validate = (R, CapabilityOK) => {
    const ctx = { ...check.vars(), R, CapabilityOK, WTS_MRecipeOK: false };
    check.run(ctx);
    return ctx.WTS_MRecipeOK;
};
function bench() {
    const v8 = require('node:v8');
    const ctx = { ...fb.vars(), validate, structuredClone: value => v8.deserialize(v8.serialize(value)) };
    Object.assign(ctx.Recipe, {
        Approved: true, RecipeVersion: 7, HighMetric: 2, HighDropMax: 2,
        LowMode: 1, LowPoint: 7, LowLimit: 10, HoldMode: 1, HoldPoint: 7, HoldDropMax: 1, MakeupMax: 10,
        MaxPairSkew: 2, LowOffDelayMs: 2
    });
    for (const win of ctx.Recipe.Win) Object.assign(win, { DurationMs: 6, TimeoutMs: 25, GapMs: 8, MinN: 1, MaxSpan: Array(10).fill(20) });
    for (const idx of [4, 10, 12]) ctx.Recipe.Win[idx].DurationMs = 0;
    for (const idx of [1, 2]) {
        ctx.Recipe.ResponseMode[idx] = 1; ctx.Recipe.ResponseFlowMin[idx] = 3;
        ctx.Recipe.OpenFlowMin[idx] = 2; ctx.Recipe.ResponseDpMin[idx] = 1;
    }
    for (const key of ['CapabilityOK', 'PathOK', 'SourceAndSetpointsUnchanged', 'EnvelopeOK', 'StableOK', 'StartConditionsOK', 'NoMakeup', 'TrendHealthy', 'S6Closed', 'S7Closed', 'MakeupRouteOK']) ctx.Field[key] = true;
    ctx.RunID = 42;
    const ids = [0, 25, 21, 3, 4, 5, 6, 7, 8, 25];
    for (let idx = 1; idx <= 9; idx++) Object.assign(ctx.Sensor[idx], { Id: ids[idx], Good: true, Unit: idx === 1 || idx === 9 ? 2 : idx === 2 ? 3 : 1, Value: idx === 8 ? 1 : 5 });
    function scan(state, sub, dt = 1, update = 'all') {
        ctx.NowMs += dt;
        ctx.Enter = ctx.State !== state || ctx.SubStep !== sub;
        ctx.State = state; ctx.SubStep = sub;
        for (let idx = 1; idx <= 9; idx++) if (update === 'all' || update.includes(idx)) {
            ctx.Sensor[idx].Seq++; ctx.Sensor[idx].Ms = ctx.NowMs;
        }
        fb.run(ctx);
    }
    function step(state, sub) {
        scan(state, sub);
        for (let count = 0; count < 30 && !ctx.Ready && !ctx.Invalid && !ctx.ProductFail; count++) scan(state, sub);
        assert.deepEqual([ctx.Ready, ctx.Invalid, ctx.ProductFail], [true, false, false], `${state}/${sub} reason ${ctx.ErrorCode}`);
    }
    function start() { scan(0, 10); assert.ok(ctx.RecipeValid); scan(0, 20); }
    function on(state) { ctx.Field.CoilOn = true; step(state, 10); }
    function off(state) { ctx.Field.CoilOn = false; step(state, 10); }
    function high() { start(); step(3, 20); on(4); step(4, 20); step(4, 30); off(5); step(5, 18); }
    function low() { high(); step(5, 20); step(8, 20); on(9); step(9, 20); step(9, 30); off(10); step(10, 20); }
    return {
        ctx, scan, step, start, on, off, high, low, run: input => {
            Object.assign(ctx, input);
            fb.run(ctx);
        }
    };
}
module.exports = { measureBench: bench };
if (require.main === module) registerTests();
function registerTests() {
    const { test } = require('node:test');
    test('response thresholds only apply to the selected measurements', () => {
        const { Recipe } = bench().ctx;
        for (const [mode, flow, dp, expected] of [[1, 1, -1, true], [2, -1, 1, true], [3, 1, -1, false], [3, -1, 1, false], [1, -1, 1, false], [2, 1, -1, false]]) {
            Recipe.ResponseMode[1] = mode; Recipe.ResponseFlowMin[1] = flow; Recipe.ResponseDpMin[1] = dp;
            assert.equal(validate(Recipe, true), expected);
        }
    });
    test('optional CV stage is recorded as skipped without extra recipe fields', () => {
        const { ctx, low, step } = bench();
        low(); step(11, 10); step(11, 20); step(12, 10);
        assert.equal(ctx.Evidence[12].Verdict, 4);
        ctx.Recipe.Win[11].TimeoutMs = 0;
        assert.equal(validate(ctx.Recipe, true), false);
    });
    test('unapproved or unsupported measurement recipe is rejected', () => {
        for (const patch of [{ Approved: false }, { LowMode: 0 }, { HighMetric: 0 }, { HoldMode: 0 }]) {
            const { ctx } = bench(); assert.equal(validate(Object.assign(ctx.Recipe, patch), true), false);
        }
        assert.equal(validate(bench().ctx.Recipe, false), false);
    });
    test('full run records all measured stages and marks optional CV skipped', () => {
        const { ctx, low, step, scan } = bench(); low(); ctx.Sensor[1].Value = 0;
        step(11, 10); step(11, 20); step(12, 10); scan(13, 40);
        assert.ok(ctx.Ready);
        for (const row of ctx.Evidence.slice(1, 12)) { assert.equal(row.RunID, 42); assert.equal(row.RecipeVersion, 7); assert.equal(row.Verdict, 1); assert.ok(row.N > 0); }
        assert.equal(ctx.Evidence[12].Verdict, 4);
        assert.equal(ctx.Evidence[12].RunID, 42);
    });
    test('P4 and P7 drops use independent starts and immutable limit; no FLOW25', () => {
        const { ctx, high, scan } = bench(); high(); ctx.Recipe.HighDropMax = 100;
        ctx.Sensor[4].Value = 4; ctx.Sensor[7].Value = 2; ctx.Sensor[1].Good = false;
        for (let count = 0; count < 7; count++) scan(5, 20);
        assert.deepEqual([ctx.ProductFail, ctx.Invalid, ctx.Evidence[5].Drop4, ctx.Evidence[5].Drop7, ctx.Evidence[5].RelativeDrop], [true, false, 1, 3, 2]);
        assert.equal(ctx.Evidence[5].Limit, 2);
    });
    test('isolation lost at deadline overrides completion; repeated scans never add evidence', () => {
        const { ctx, high, scan } = bench(); high(); scan(5, 20); scan(5, 20, 3, []); assert.equal(ctx.Evidence[5].N, 0);
        ctx.Field.S6Closed = false; scan(5, 20, 3); assert.ok(ctx.Invalid); assert.equal(ctx.ProductFail, false);
        ctx.Field.S6Closed = true; scan(5, 20); assert.equal(ctx.Ready, false);
    });
    test('stale, wrong unit, excessive pair skew, missing deadline samples are invalid', () => {
        for (const fault of ['stale', 'unit', 'skew', 'timeout']) {
            const { ctx, start, scan } = bench(); start(); scan(3, 20);
            if (fault === 'stale') scan(3, 20, 9, []);
            if (fault === 'unit') { ctx.Sensor[7].Unit = 3; scan(3, 20); }
            if (fault === 'skew') { scan(3, 20, 1, [7]); scan(3, 20, 3, [1, 2, 3, 8]); }
            if (fault === 'timeout') scan(3, 20, 26);
            assert.ok(ctx.Invalid, fault); assert.equal(ctx.ProductFail, false);
        }
    });
    test('first threshold from post-command sample; timely negative vs insufficient resolution', () => {
        for (const mode of ['hit', 'negative', 'gap', 'count']) {
            const { ctx, start, step, scan, on } = bench(); if (mode === 'count') ctx.Recipe.Win[2].MinN = 3;
            start(); step(3, 20); on(4); scan(4, 20, 1, []); assert.equal(ctx.Ready, false);
            if (mode === 'hit') { scan(4, 20, 2); assert.equal(ctx.ObservedMs[1], 3); }
            else { ctx.Sensor[1].Value = 0; scan(4, 20, mode === 'gap' ? 9 : 5); assert.equal(ctx.Invalid, mode !== 'negative'); assert.equal(ctx.ProductFail, mode === 'negative'); }
        }
    });
    test('approved low pressure drop and hold B compensation are independent limits', () => {
        const { ctx, low, step, scan } = bench(); ctx.Recipe.LowMode = 2; ctx.Recipe.HoldMode = 2; ctx.Recipe.MakeupMax = 3;
        low(); assert.equal(ctx.Evidence[9].Unit, 1); step(11, 10); scan(11, 20); scan(11, 20); scan(11, 20, 5);
        assert.equal(ctx.Evidence[11].HoldDrop, 0); assert.equal(ctx.Evidence[11].FlowMean, 5); assert.ok(ctx.ProductFail);
        assert.deepEqual([ctx.Evidence[11].Measured, ctx.Evidence[11].Unit, ctx.Evidence[11].Limit], [5, 2, 3]);
    });
    test('uneven flow samples are time weighted; stable span violation invalidates window', () => {
        for (const unstable of [false, true]) {
            const { ctx, start, step, scan, on } = bench(); ctx.Recipe.Win[3].MaxSpan[1] = unstable ? 1 : 10;
            start(); step(3, 20); on(4); step(4, 20); scan(4, 30); ctx.Sensor[1].Value = 2; scan(4, 30);
            ctx.Sensor[1].Value = 8; scan(4, 30, 2); scan(4, 30, 4);
            if (unstable) assert.ok(ctx.Invalid); else { assert.ok(ctx.Ready); assert.equal(ctx.Evidence[3].FlowMean, 6); assert.equal(ctx.Evidence[3].FlowPeak, 8); }
        }
    });
    test('optional final stage explicitly marked skipped; no final ready with missing stages', () => {
        const { ctx, low, step } = bench(); low(); step(11, 10); step(11, 20); step(12, 10);
        assert.equal(ctx.Evidence[12].Verdict, 4);
        const other = bench(); other.start(); other.scan(13, 40); assert.ok(other.ctx.Invalid);
    });
    test('paired DP and combined response respect selected rule and actual receive times', () => {
        for (const mode of [2, 3]) {
            const { ctx, start, step, scan, on } = bench(); ctx.Recipe.ResponseMode[1] = mode;
            start(); step(3, 20); on(4); ctx.Sensor[1].Value = 0;
            scan(4, 20, 1, [7]); scan(4, 20, 1, [8, 1]); assert.equal(ctx.Ready, mode === 2);
            if (mode === 3) { ctx.Sensor[1].Value = 5; scan(4, 20); assert.ok(ctx.Ready); }
            assert.equal(ctx.ObservedMs[1], mode === 2 ? 2 : 3);
        }
    });
    test('missing low off edge never borrows high off or low on edge', () => {
        const { ctx, high, step, on, scan } = bench(); high(); step(5, 20); step(8, 20); on(9); step(9, 20); step(9, 30);
        ctx.Field.CoilOn = false; scan(10, 20); assert.ok(ctx.Invalid); assert.equal(ctx.ErrorCode, 2);
    });
    test('hold preparation waits for isolation; loss during counting invalidates the stage', () => {
        const { ctx, low, scan } = bench(); low(); ctx.Field.S6Closed = false; scan(11, 10); scan(11, 10);
        assert.equal(ctx.Evidence[10].N, 0); assert.equal(ctx.Invalid, false);
        ctx.Field.S6Closed = true; scan(11, 10); assert.ok(ctx.Ready); scan(11, 20);
        ctx.Field.S6Closed = false; scan(11, 20, 6); assert.ok(ctx.Invalid); assert.equal(ctx.ProductFail, false);
    });
}