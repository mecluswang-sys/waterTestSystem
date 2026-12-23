const assert = require('node:assert/strict');
const { test } = require('node:test');
const fs = require('node:fs');
const path = require('node:path');
const v8 = require('node:v8');
const structuredClone = value => v8.deserialize(v8.serialize(value));

const file = 'docs/PLC/SCL/WTS_DN25_AutoTest_TIA20.scl';
const source = fs.readFileSync(path.resolve(__dirname, '..', file), 'utf8').replace(/\r/g, '');
const lines = source.split('\n');
const block = lines.indexOf('FUNCTION_BLOCK "FB_WTS_DN25_AutoTest"');
const begin = lines.indexOf('BEGIN', block);
const end = lines.indexOf('END_FUNCTION_BLOCK', begin);
assert.ok(block >= 0 && begin > block && end > begin);
const types = new Map(Array.from(source.matchAll(/^TYPE "(\w+)"\n[^]*?STRUCT\n([^]*?)END_STRUCT/gm),
    match => [match[1], match[2]]));
function fields(text) {
    return Object.fromEntries(Array.from(text.matchAll(/^\s*(\w+) : (.*?)(?: := (-?\d+))?;$/gm),
        ([, name, type, value]) => [name, value === undefined ? initial(type) : Number(value)]));
}
function initial(type) {
    const array = /^Array\[(\d+)\.\.(\d+)\] of (.+)$/.exec(type);
    if (array) return Array.from({ length: +array[2] + 1 }, () => initial(array[3]));
    if (types.has(type.slice(1, -1))) return fields(types.get(type.slice(1, -1)));
    if (/^"WTS_MRecord"$/.test(type)) return {};
    if (/^"(?:WTS_MRecipe|WTS_MBoundary|WTS_MSample|FB_WTS_DN25_Measure)"$/.test(type)) return {};
    if (/^String\[\d+\]$/.test(type)) return '';
    if (type === 'Bool') return false;
    assert.match(type, /^(?:Time|Real|Int|UDInt|USInt)$/);
    return 0;
}

const labels = new Map();
const cases = [];
function translate(line, index) {
    let code = line.trim();
    if (!code) return '';
    if (/^CASE #Key OF$/.test(code)) {
        cases.push(false);
        return 'switch (Key) {';
    }
    if (code === 'END_CASE;') { cases.pop(); return '}'; }
    const label = /^([\d,]+):\s*(.*)$/.exec(code);
    let prefix = '';
    if (label || /^ELSE #Fault := 2018;/.test(code)) {
        prefix = cases.at(-1) ? 'break; ' : '';
        cases[cases.length - 1] = true;
        if (label) {
            for (const key of label[1].split(',')) {
                prefix += `case ${key}: `;
                if (cases.length === 1) labels.set(+key, index + 1);
            }
            code = label[2];
        } else { prefix += 'default: '; code = code.slice(5); }
    }
    code = code.replace(/"DB_WTS_DN25_TestCounter"/g, 'TestCounter')
        .replace(/UDINT#(\d+)/gi, '$1')
        .replace(/#Meter\((.*?)\);/g, (_, args) => 'meter({' + args.split(', ').map(arg => {
            const [, param, value] = /^(\w+) := (#\w+(?:\.\w+)*)$/.exec(arg);
            return `${param}: ${value}`;
        }).join(', ') + '});')
        .replace(/"FC_WTS_LargePumpMap"\(TargetPressure_kgf_cm2 := (#\w+), Valid => (#\w+)\)/g, 'map($1, valid => $2 := valid)')
        .replace(/T#0ms/g, '0').replace(/#(\w+)/g, '$1')
        .replace(/(?<![:<>])=(?!=|>)/g, '===').replace(/<>/g, '!==').replace(/:=/g, '=')
        .replace(/\b(TRUE|FALSE)\b/g, value => value.toLowerCase())
        .replace(/\bAND\b/g, '&&').replace(/\bOR\b/g, '||').replace(/\bNOT\b/g, '!')
        .replace(/\bELSIF\b/g, '} else if (').replace(/\bIF\b/g, 'if (').replace(/\bTHEN\b/g, ') {')
        .replace(/\bELSE\b/g, '} else {').replace(/END_(?:IF|FOR);/g, '}')
        .replace(/FOR (\w+) = (\d+) TO (\d+) DO/g, 'for ($1=$2; $1<=$3; $1++) {')
        .replace(/\b(\w+) \/ (\d+)\b/g, 'Math.trunc($1 / $2)').replace(/\bMOD\b/g, '%')
        .replace(/\b(?:DINT_TO_TIME|TIME_TO_UDINT)\(/g, 'Number(').replace(/UDINT_TO_DINT\(/g, 'signed(')
        .replace(/= (EmptyRequest|Boundary|Candidate);/g, '= structuredClone($1);');
    return prefix + code;
}
const machine = new Function('ctx', 'with(ctx){\n' + lines.slice(begin + 1, end)
    .map((line, offset) => translate(line, begin + 1 + offset)).join('\n') + '\n}');
assert.equal(cases.length, 0);

function bench(staleRequests = false, measure = null) {
    const ctx = fields(lines.slice(block, begin).join('\n'));
    const field = ctx.Field;
    ctx.Start = ctx.Abort = ctx.Confirm = staleRequests;
    Object.assign(ctx.Candidate, {
        HighPressureTarget: 30, LowPressureTarget: 10, HoldPressureTarget: 20,
        MinPressure: [0, 1, 1, 1], MaxPressure: [0, 40, 40, 40], MinHz: 5, MaxHz: 50,
        TargetVersion: 1, PurgeDuration: 10,
        StepTimeout: 100, BuildTimeout: 50
    });
    for (const name of Object.keys(field)) if (typeof field[name] === 'boolean') field[name] = true;
    Object.assign(field, { RunToken: 42, AirCommand: false });
    field.ValveValid.fill(true); field.ValveState.fill(2);
    ctx.Boundary.CoilOn = false;
    if (measure) {
        ctx.Meter = measure.ctx;
        ctx.Candidate.Measure = structuredClone(measure.ctx.Recipe);
        ctx.Boundary = structuredClone(measure.ctx.Field);
        ctx.Sensor = structuredClone(measure.ctx.Sensor);
    } else Object.assign(ctx.Meter, { Ready: true, RecipeValid: true, Invalid: false, ProductFail: false, ErrorCode: 0 });
    ctx.Sensor[3].Good = true;
    const stub = { hz: 25, valid: true, pressures: [], measurement: null };
    Object.assign(ctx, {
        TestCounter: { StartedCount: 0 },
        structuredClone, signed: value => value | 0,
        meter: measure ? measure.run : input => { stub.measurement = structuredClone(input); },
        map: (pressure, valid) => { stub.pressures.push(pressure); valid(stub.valid); return stub.hz; }
    });
    const key = () => ctx.State * 100 + ctx.SubStep;
    let last = key();
    function scan(dt = 1) { last = key(); ctx.NowMs += dt; machine(ctx); return key(); }
    function check(actual, expected, advice, anchor) {
        const loc = anchor ? lines.findIndex((line, index) => index > begin && index < end && line.includes(anchor)) + 1 : labels.get(last);
        assert.ok(loc, `Unknown SCL anchor: ${anchor || last}`);
        assert.deepEqual(actual, expected, `${file}:${loc} 扫描 ${last} -> ${key()}，首故障 ${ctx.FirstFault}；建议：${advice}；实际 ${JSON.stringify(actual)}，期望 ${JSON.stringify(expected)}`);
    }
    function advance() {
        switch (key()) {
            case 10: ctx.Start = true; break;
            case 110: field.ValveState[5] = 3; break;
            case 130: field.ValveState.fill(3, 6); break;
            case 515: field.ValveState[6] = 2; break;
            case 516: field.ValveState[7] = 2; break;
            case 620: field.ValveState[6] = field.ValveState[7] = 3; break;
            case 1315: field.ValveState[7] = 2; break;
            case 1325: ctx.Boundary.CoilOn = true; break;
            case 1330: scan(); field.AirCommand = true; scan(); return scan(ctx.Recipe.PurgeDuration);
            case 1340: field.AirCommand = false; scan(); ctx.Boundary.CoilOn = false; break;
        }
        const next = scan();
        if (ctx.Request.Coil) ctx.Boundary.CoilOn = ctx.Request.Coil === 1;
        return next;
    }
    scan();
    function reach(target) {
        for (const next of route.slice(route.indexOf(key()) + 1)) {
            if (key() === target) break;
            check(advance(), next, '核对本步反馈门槛和 NextKey。');
        }
        check(key(), target, '核对测试目标是否在正常路径上。');
    }
    return { ctx, field, stub, scan, check, reach, key };
}
const route = [10, 20, 110, 120, 130, 140, 210, 220, 310, 320, 410, 420, 430, 510, 515, 516, 518, 520,
    610, 620, 710, 720, 810, 820, 910, 920, 930, 1010, 1020, 1110, 1120, 1210, 1310, 1315, 1320, 1325, 1330, 1340, 1490];

function integratedBench() {
    const { measureBench } = require('./test_dn25_measure.cjs');
    const { ctx, field, scan, key } = bench(false, measureBench());
    const visited = [key()];
    function tick({ fresh = true, delayAir = false } = {}) {
        if (fresh) for (const sample of ctx.Sensor.slice(1)) {
            sample.Ms = ctx.NowMs + 1;
            sample.Seq++;
        }
        const next = scan();
        if (next !== visited.at(-1)) visited.push(next);
        const request = ctx.Request;
        for (let valve = 5; valve <= 8; valve++) {
            if (request.Ball[valve]) field.ValveState[valve] = request.Ball[valve] === 1 ? 3 : 2;
        }
        if (request.Coil) ctx.Boundary.CoilOn = request.Coil === 1;
        if (request.Air && !delayAir) field.AirCommand = request.Air === 1;
        if (request.Profile === 620) field.ValveState[6] = field.ValveState[7] = 3;
        if (request.Profile === 1110) field.ValveState[6] = field.ValveState[7] = 2;
        return next;
    }
    function reach(target, options) {
        for (let scans = 0; scans < 300 && key() !== target && key() % 100 !== 90; scans++) tick(options);
        assert.equal(key(), target, `route ${visited.join('>')}; fault ${ctx.FirstFault} at ${ctx.FailedStep}`);
    }
    ctx.Start = true;
    return { ctx, field, visited, tick, reach };
}

test('integrated: complete route with eleven measurements and one skipped optional stage', () => {
    const { ctx, reach, visited } = integratedBench();
    reach(1490);
    assert.deepEqual(visited, route);
    assert.deepEqual([ctx.Result, ctx.FirstFault], [1, 0]);
    for (const row of ctx.Meter.Evidence.slice(1, 12)) {
        assert.deepEqual([row.Verdict, row.RunID, row.RecipeVersion], [1, 42, 7]);
        assert.ok(row.N > 0);
    }
    assert.deepEqual([ctx.Meter.Evidence[12].Verdict, ctx.Meter.Evidence[12].RunID,
    ctx.Meter.Evidence[12].RecipeVersion], [4, 42, 7]);
});

test('integrated: frozen baseline samples end in equipment fault, never PASS', () => {
    const { ctx, reach, visited } = integratedBench();
    reach(320); reach(1790, { fresh: false });
    assert.equal(visited.includes(1490), false);
    assert.deepEqual([ctx.Result, ctx.FailedStep, ctx.Meter.Invalid, ctx.FirstFault], [4, 320, true, 2106]);
});

test('0/20: P4 validity gates initialization, not its pressure value', () => {
    const adapter = fs.readFileSync(path.resolve(__dirname, '../docs/PLC/SCL/WTS_DN25_AutoOB1_TIA20.scl'), 'utf8');
    assert.match(adapter, /\.Field\.StartPressureOK\s*:=\s*"DB_WTS_Engineering"\.Branch\[1\]\.Pressure\[1\]\.Valid;/);
    const { ctx, field, scan } = bench();
    field.StartPressureOK = false;
    ctx.Start = true;
    assert.equal(scan(), 20);
    assert.equal(scan(), 20);
    field.StartPressureOK = true;
    assert.equal(scan(), 110);
});

test('integrated: 0/20 commands A1 off and waits for delayed readback', () => {
    const { ctx, field, tick } = integratedBench();
    field.AirCommand = true;
    assert.equal(tick(), 20);
    assert.deepEqual([tick({ delayAir: true }), ctx.Request.Air, ctx.FirstFault], [20, 2, 0]);
    assert.deepEqual([tick(), ctx.Request.Air, ctx.FirstFault], [20, 0, 0]);
    field.AirCommand = false;
    assert.equal(tick(), 110);
});

for (const [valve, unsafeState, fault] of [[7, 1, 2007], [8, 2, 2008]]) test(`integrated: S${valve} state ${unsafeState} during purge withdraws air on same scan`, () => {
    const { ctx, field, reach, tick } = integratedBench();
    reach(1330); tick(); tick();
    assert.deepEqual([ctx.AirSeen, field.AirCommand, field.ValveState[valve]], [true, true, valve === 7 ? 2 : 3]);
    field.ValveState[valve] = unsafeState;
    assert.deepEqual([tick(), ctx.Request.WithdrawAir, ctx.Request.Air, ctx.FirstFault, ctx.FailedStep], [1710, true, 2, fault, 1330]);
});

test('输出：启动锁存 StartedAtMs，进入终态一次锁存 EndedAtMs', () => {
    const { ctx, reach, key, scan } = bench();
    reach(20);
    assert.ok(ctx.StartedAtMs > 0);
    assert.equal(ctx.EndedAtMs, 0);
    reach(1490);
    assert.ok(ctx.EndedAtMs >= ctx.StartedAtMs);
    const ended = ctx.EndedAtMs;
    scan();
    assert.equal(ctx.EndedAtMs, ended);
});

test('正常 0..14：经过全部子步；配方锁存，高低压分别映射', () => {
    const { ctx, stub, reach, check } = bench();
    reach(20); ctx.Candidate.LowPressureTarget = 19;
    reach(1490);
    check([ctx.Result, ctx.FirstFault, ctx.RunID, stub.pressures], [1, 0, 42, [30, 10]], '检查锁存配方、映射入参和合格终态。');
});

for (const [name, change, fault, anchor] of [
    ['高压越界', ctx => ctx.Candidate.HighPressureTarget = 41, 1001, '#StartBlockCode := 1001'],
    ['低压越界', ctx => ctx.Candidate.LowPressureTarget = 0, 1002, '#StartBlockCode := 1002'],
    ['保压越界', ctx => ctx.Candidate.HoldPressureTarget = 0, 1003, '#StartBlockCode := 1003'],
    ['吹扫时限无余量', ctx => ctx.Candidate.StepTimeout = 10, 1004, '#StartBlockCode := 1004'],
    ['测量配方未批准', ctx => ctx.Meter.RecipeValid = false, 1005, '#StartBlockCode := 1005'],
    ['大泵未提前运行', ctx => ctx.Field.PumpRunning = false, 2003, '#StartBlockCode := 2003'],
    ['未取得独占控制权', ctx => ctx.Field.Exclusive = false, 2002, '#StartBlockCode := 2002'],
]) test(`拒测：${name}`, () => {
    const { ctx, scan, key, check } = bench();
    change(ctx); scan(); assert.equal(ctx.StartBlockCode, fault); ctx.Start = true; scan();
    check([key(), ctx.FirstFault, ctx.RunID, ctx.Request], [10, fault, 0, ctx.EmptyRequest], '核对启动校验；拒测不得锁存批次或发动作。', anchor);
});

test('S5 不重发；S6/S7/S8 部分到位或忙时不推进', () => {
    const { ctx, reach, scan, field, check } = bench();
    reach(110); scan(); check(ctx.Request.Ball[5], 1, '应在总管关闭且有许可时发开请求。');
    scan(); check(ctx.Request.Ball[5], 0, '检查 HeaderRequested 是否跨扫锁存。');
    reach(130); scan(); check(ctx.Request.Ball.slice(6), [1, 1, 1], '初始通路应并行请求尚未打开的三阀。');
    field.ValveState.fill(3, 6); field.ValveBusy[7] = true;
    check(scan(), 130, '忙状态不得视为到位。');
    check([ctx.WaitReason, ctx.Request], [3007, ctx.EmptyRequest], '等待 S7 时不得重发开阀请求。');
    field.ValveBusy[7] = false; check(scan(), 140, '全部有效开到位后才应推进。');
});

test('高压隔离：S6 未关不得发 S7；S7 未关不得进入测量', () => {
    const { ctx, reach, scan, field, check, stub } = bench(); reach(515);
    scan(); check(ctx.Request.Ball.slice(6, 8), [2, 0], '应先单独请求关闭 S6。');
    check(scan(), 515, '不得用扫描延时代替 S6 反馈。'); check(ctx.Request, ctx.EmptyRequest, '等待隔离时不得重发。');
    field.ValveState[6] = 2; check(scan(), 516, '确认 S6 后应切换至 S7。');
    check(scan(), 516, 'S7 未关不得开始测漏。'); check(ctx.Request.Ball.slice(6, 8), [0, 2], '只请求关闭 S7。');
    field.ValveState[7] = 2; check(scan(), 518, '双阀隔离后应进入起压采集。');
    check([stub.measurement.Field.S6Closed, stub.measurement.Field.S7Closed], [true, true], '向测量块传递有效关到位反馈。');
});

test('吹扫隔离：等待 S7、不等待 S6；S7 反馈丢失即撤气', () => {
    const { ctx, reach, scan, field, check } = bench(); reach(1315);
    check(scan(), 1315, '未证实 S7 关闭前不得推进。'); check(ctx.Request.Ball.slice(6, 8), [2, 2], '两只已开阀均应请求关闭。');
    check(scan(), 1315, 'S7 未隔离应保持。'); check(ctx.Request, ctx.EmptyRequest, '隔离请求不得重复发出。');
    field.ValveState[7] = 2; check(scan(), 1320, '仅 S7 关到位即可进入泄压准备。');
    field.ValveBusy[7] = true;
    check([scan(), ctx.FirstFault, ctx.Request.WithdrawAir], [1710, 2007, true], '吹扫期间必须持续确认 S7 隔离。', 'THEN #Fault := 2007');
});

test('吹扫延迟：以 AirCommand 计时，关气命令回读后才断电', () => {
    const { ctx, reach, scan, field, check } = bench(); reach(1330);
    check(scan(), 1330, '进入吹扫不应直接计时完成。'); check(ctx.Request.Air, 1, '应发一次开气请求。');
    check(scan(15), 1330, '反馈未到，即使超过吹扫时长也不得结束。'); check(ctx.Request, ctx.EmptyRequest, '等待反馈期间不得重发。');
    field.AirCommand = true; scan(); check(scan(9), 1330, '从实际开气反馈起应计满配方时长。');
    check([scan(), ctx.Request.Air], [1340, 2], '达到配方时长应关气。');
    scan(); check(ctx.Request.Coil, 0, '开气命令仍有效时不得断电。');
    field.AirCommand = false; scan(); check(ctx.Request.Coil, 2, '关气命令回读后应断电。');
    scan(); check(ctx.Request, ctx.EmptyRequest, '断电请求不得重发。');
});

test('S8 在首次计满扫描关闭，撤气优先于正常退出', () => {
    const { ctx, reach, scan, field } = bench();
    reach(1330); scan(); field.AirCommand = true; scan();
    field.ValveState[8] = 2;
    assert.deepEqual([scan(ctx.Recipe.PurgeDuration), ctx.Request.WithdrawAir, ctx.Request.Air, ctx.FirstFault], [1710, true, 2, 2008]);
});

test('S8 有效未到位不是已关，也不是排水通路证明', () => {
    const { ctx, reach, scan, field } = bench();
    reach(1330); scan(); field.AirCommand = true; scan();
    field.ValveState[8] = 1;
    assert.equal(scan(), 1330);
    field.DrainReady = false;
    assert.deepEqual([scan(), ctx.Request.WithdrawAir, ctx.Request.Air], [1710, true, 2]);
});

for (const [name, valid, hz] of [['无效', false, 25], ['越界', true, 51]]) test(`映射${name}：不下发建压请求`, () => {
    const { ctx, reach, scan, check, stub } = bench(); reach(210); Object.assign(stub, { valid, hz });
    check([scan(), ctx.FirstFault, ctx.Request.Profile], [1710, 2013, 0], '检查映射有效位和频率上下限。', 'IF NOT #MapOK');
});

for (const [name, inject, expected, fault, anchor] of [
    ['动作与通路故障', ctx => ctx.Field.PathVerified = false, 1710, 2012, 'IF NOT #Opened[6] OR NOT #Field.PathVerified'],
    ['测量无效、中止与不合格', ctx => Object.assign(ctx.Meter, { Invalid: true, ErrorCode: 7 }), 1710, 2107, 'ELSIF #Meter.Invalid'],
    ['中止与不合格', () => { }, 1610, 2019, 'ELSIF #Active AND #AbortEdge'],
    ['就绪与不合格', () => { }, 1510, 2109, 'ELSIF #Active AND #Meter.ProductFail'],
]) test(`同扫仲裁：${name}`, () => {
    const { ctx, reach, scan, check } = bench(); reach(220);
    ctx.Meter.ProductFail = fault !== 2012; ctx.Abort = [2019, 2107].includes(fault); inject(ctx);
    check([scan(), ctx.FirstFault, ctx.FailedStep, ctx.Result], [expected, fault, 220, Math.trunc(expected / 100) - 13], '检查故障、中止、不合格和正常推进的优先顺序。', anchor);
    assert.equal(ctx.Abort, false);
    check(ctx.Request, { ...ctx.EmptyRequest, WithdrawAir: true, Air: 2 }, '异常跳转必须清除本扫建压、调频及阀动作。', '#Request.WithdrawAir := TRUE;');
    check(scan(), expected + 10, '检查异常出口矩阵入口。');
    ctx.Field.ExitMatrixComplete = false; check(scan(), expected + 10, '矩阵未完成不得提示取件。');
    check(ctx.SafeToRemove, false, '退出期间禁止取件。');
    ctx.Field.ExitMatrixComplete = true; check(scan(), expected + 80, '矩阵结束后转入对应终态。');
});

test('中止退出超时升级设备异常，保留首故障与最初失败步', () => {
    const { ctx, reach, scan, check, field } = bench(); reach(410);
    ctx.Abort = true; scan(); scan(); field.ExitMatrixComplete = false; scan();
    check([scan(ctx.Recipe.StepTimeout), ctx.FirstFault, ctx.FailedStep, ctx.Result], [1710, 2019, 410, 4], '退出超时应升级但不得覆盖首因。', 'THEN #Fault := 2017');
});

test('终态确认后回待机，重启须新令牌和新按压', () => {
    const { ctx, reach, scan, check, field } = bench(); reach(1490);
    for (const [owner, name, unsafe] of [[field, 'SafetyOK', false], [field, 'DevicesOK', false],
    [field, 'FinalResidualVerified', false], [field, 'AirCommand', true], [ctx.Boundary, 'CoilOn', true]]) {
        owner[name] = unsafe; scan(); check(ctx.SafeToRemove, false, `检查取件联锁 ${name}。`, '#SafeToRemove := #Field.SafetyOK'); owner[name] = !unsafe;
    }
    ctx.Confirm = true; check([scan(), ctx.SafeToRemove, ctx.Confirm], [10, false, false], '确认后退出终态并消费按钮。');
    check(scan(), 10, '不能自动重启。'); ctx.Start = true;
    check([scan(), ctx.FirstFault], [10, 1006], '相同 RunToken 不得再次启动。');
    field.RunToken++; check(scan(), 10, '新令牌不能重放旧启动。'); ctx.Start = true;
    check([scan(), ctx.RunID, ctx.Result, ctx.FirstFault, ctx.FailedStep], [20, 43, 0, 0, 0], '新运行须清除上次结果和故障。');
});

test('首扫丢弃三个旧请求；第二次按压无需释放扫', () => {
    const { ctx, key, scan } = bench(true);
    assert.deepEqual([key(), ctx.RunID, ctx.Request], [10, 0, ctx.EmptyRequest]);
    assert.deepEqual([ctx.Start, ctx.Abort, ctx.Confirm, ctx.StartEdge, ctx.AbortEdge, ctx.ConfirmEdge], Array(6).fill(false));
    ctx.Start = ctx.Abort = true;
    assert.deepEqual([scan(), ctx.Start, ctx.Abort, ctx.RunID], [10, false, false, 0]);
    ctx.Start = true;
    assert.deepEqual([scan(), ctx.Start, ctx.RunID], [20, false, 42]);
});

for (const name of ['Start', 'Abort', 'Confirm']) test(`${name}: read-false does not clear a later press`, () => {
    const { ctx, scan } = bench();
    let pending = false;
    Object.defineProperty(ctx, name, {
        get() { const sampled = pending; pending = true; return sampled; },
        set(value) { pending = value; }
    });
    assert.equal(scan(), 10);
    assert.equal(pending, true);
    assert.equal(scan(), name === 'Start' ? 20 : 10);
    assert.equal(pending, false);
});

test('高低压仅下发一次锁存设定；测量未就绪时不推进、不重复通电', () => {
    const { ctx, field, stub, reach, check, scan } = bench();
    for (const [profile, pressure, hz] of [[220, 30, 36], [720, 10, 18]]) {
        stub.hz = hz; reach(profile); field.SetpointAccepted = false;
        check(scan(), profile, '未确认设定前应等待。');
        check([ctx.Request.Profile, ctx.Request.Pressure, ctx.Request.FrequencyHz], [profile, pressure, hz], '检查锁存压力与映射频率的传递。');
        scan(); check(ctx.Request, ctx.EmptyRequest, '等待设定确认期间不得重发。');
        field.SetpointAccepted = true;
        const onStep = profile === 220 ? 410 : 910;
        reach(onStep); ctx.Meter.Ready = false;
        check([scan(), ctx.Request.Coil, stub.measurement.Enter], [onStep, 1, true], '仅在进入通电步时请求通电。');
        ctx.Boundary.CoilOn = true;
        check([scan(), ctx.Request.Coil, stub.measurement.Enter, stub.measurement.Field.CoilOn], [onStep, 0, false, true], '等待测量就绪，不能把通电反馈当作完成。');
        ctx.Meter.Ready = true; check(scan(), onStep + 10, '测量就绪后才进入下一步。');
    }
});

test('测试次数：仅接受启动时累计一次，不因运行或终态重复扫描而增加', () => {
    const { ctx, reach, scan } = bench();
    ctx.Field.PumpRunning = false;
    ctx.Start = true;
    scan();
    assert.equal(ctx.TestCounter.StartedCount, 0);
    ctx.Field.PumpRunning = true;
    reach(20);
    assert.equal(ctx.TestCounter.StartedCount, 1);
    scan();
    assert.equal(ctx.TestCounter.StartedCount, 1);
    reach(1490);
    scan();
    assert.equal(ctx.TestCounter.StartedCount, 1);
    ctx.Confirm = true;
    scan();
    ctx.Field.RunToken = 43;
    ctx.Start = true;
    scan();
    assert.equal(ctx.TestCounter.StartedCount, 2);
});

test('测试次数：达到 UDInt 上限时保持最大值', () => {
    const { ctx, reach } = bench();
    ctx.TestCounter.StartedCount = 4294967295;
    reach(20);
    assert.equal(ctx.TestCounter.StartedCount, 4294967295);
});

for (const outcome of ['abort', 'fault']) test(`测试次数：${outcome} 不重复计数`, () => {
    const { ctx, reach, scan } = bench();
    reach(110);
    if (outcome === 'abort') ctx.Abort = true;
    else ctx.Field.SafetyOK = false;
    assert.equal(scan(), outcome === 'abort' ? 1610 : 1710);
    scan();
    assert.equal(ctx.TestCounter.StartedCount, 1);
});