'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { createTweaks } = require('../src/tools/tweaks.cjs');
const { createGameBoost, classify, pickPlan } = require('../src/tools/gameboost.cjs');
const { parseNvidia } = require('../src/tools/hardware.cjs');
const { createAgent, balance, pickTrim, allowed, coreMask } = require('../src/tools/agent.cjs');

const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'wh-opt-'));
/** A registry in memory, so the tests never touch the real one. */
function fakeRegistry(initial = {}, { readOnly = false } = {}) {
    const data = new Map(Object.entries(initial));
    const id = (s) => `${s.key}\\${s.name}`;
    return {
        data,
        async read(specs) { return specs.map((s) => (data.has(id(s)) ? { existed: true, ...data.get(id(s)) } : { existed: false })); },
        async write(changes) { if (!readOnly) for (const c of changes) { if (c.remove) data.delete(id(c)); else data.set(id(c), { kind: c.kind, value: c.value }); } },
    };
}

test('a tweak saves the original and puts it back, deleting values that did not exist', async () => {
    const dir = tmp();
    const key = 'Software\\Microsoft\\Windows\\CurrentVersion\\Explorer';
    const reg = fakeRegistry({ [`${key}\\ShowRecent`]: { kind: 'DWord', value: 1 } });
    const tweaks = createTweaks({ dir, reg });
    assert.deepStrictEqual(await tweaks.apply('no_recent'), { ok: true });
    assert.strictEqual(reg.data.size, 2);
    // a new instance still knows the original
    assert.deepStrictEqual(await createTweaks({ dir, reg }).restore('no_recent'), { ok: true });
    assert.deepStrictEqual([...reg.data], [[`${key}\\ShowRecent`, { kind: 'DWord', value: 1 }]]);
    fs.rmSync(dir, { recursive: true, force: true });
});

test('a tweak Windows refuses is reported as failed and leaves nothing to undo', async () => {
    const dir = tmp();
    const tweaks = createTweaks({ dir, reg: fakeRegistry({}, { readOnly: true }) });
    assert.deepStrictEqual(await tweaks.apply('ext'), { error: 'denied' });
    assert.strictEqual((await tweaks.list()).find((t) => t.id === 'ext').restorable, false);
    fs.rmSync(dir, { recursive: true, force: true });
});

test('game mode restores the power plan and priorities, and ignores processes it did not list', async () => {
    const dir = tmp();
    const HIGH = '8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c';
    let plan = 'balanced';
    const priority = new Map([[100, 0], [200, 0], [999, 0]]);
    const sys = {
        processes: async () => [{ id: 100, name: 'game', path: 'D:\\steamapps\\common\\x\\game.exe', ws: 5, start: '1' }, { id: 200, name: 'chat', path: 'C:\\Apps\\chat.exe', ws: 9, start: '2' }],
        plans: async () => [{ guid: 'balanced', name: 'Balanced', active: plan === 'balanced' }, { guid: HIGH, name: 'High performance', active: plan === HIGH }],
        setPlan: async (g) => { plan = g; },
        getPriority: (id) => priority.get(id),
        setPriority: (id, p) => priority.set(id, p),
        trim: async (ids) => ids.length,
        freeMemory: () => 1,
    };
    const boost = createGameBoost({ dir, sys, reg: fakeRegistry() });
    await boost.candidates();
    await boost.activate({ power: true, gameMode: true, gamePid: 100, background: [200, 999], lower: true });
    assert.strictEqual(plan, HIGH);
    assert.ok(priority.get(100) < 0 && priority.get(200) > 0);
    assert.strictEqual(priority.get(999), 0);
    assert.deepStrictEqual(await boost.restore(), { ok: true });
    assert.deepStrictEqual([plan, ...priority.values()], ['balanced', 0, 0, 0]);
    fs.rmSync(dir, { recursive: true, force: true });
});

test('Windows processes are never candidates, launchers are not games', () => {
    const rows = classify([
        { id: 10, name: 'svchost', path: 'C:\\Windows\\System32\\svchost.exe' },
        { id: 11, name: 'steam', path: 'C:\\x\\steamapps\\common\\steam.exe' },
        { id: 12, name: 'doom', path: 'C:\\x\\steamapps\\common\\doom\\doom.exe' },
    ], 'C:\\Windows', 1);
    assert.deepStrictEqual(rows.map((r) => [r.id, r.game]), [[11, false], [12, true]]);
    assert.strictEqual(pickPlan([{ guid: 'a', name: 'Balanced' }]), null);
});

test('nvidia-smi output, with unavailable fields left empty', () => {
    assert.deepStrictEqual(parseNvidia('RTX, 10, 100, 8192, [N/A]\r\n'), [{ name: 'RTX', util: 10, used: 104857600, total: 8589934592, temp: null }]);
});


test('the agent never touches Windows, protected programs or itself', () => {
    const can = (name, file) => allowed({ id: 50, name, path: file }, 'C:\\Windows', 'C:\\Shield\\shield.exe');
    assert.strictEqual(can('chrome', 'C:\\Apps\\chrome.exe'), true);
    assert.strictEqual(can('svchost', 'C:\\Windows\\System32\\svchost.exe'), false);
    assert.strictEqual(can('shield', 'C:\\Shield\\shield.exe'), false);
    assert.strictEqual(can('WhiteHatsDiskRepair', 'C:\\x\\WhiteHatsDiskRepair.exe'), false);
    assert.strictEqual(can('unknown', ''), false);
    assert.deepStrictEqual([coreMask(2, 16), coreMask(16, 16), coreMask(0, 8)], [3, 0, 0]);
});

test('the balancer lowers a hog only under sustained load and gives the priority back', () => {
    const memo = {};
    const hog = { id: 7, start: '1', name: 'render', cores: 3, priority: 'Normal', front: false, fixed: false };
    const at = (s, cpu, row = {}) => balance(memo, 'balanced', s * 1000, cpu, [{ ...hog, ...row }]).map((a) => a.kind);
    assert.deepStrictEqual(at(0, 90), []);
    assert.deepStrictEqual(at(3, 90), []);
    assert.deepStrictEqual(at(7, 90), ['lower']);
    assert.deepStrictEqual(at(10, 30, { cores: 0.1 }), []);
    assert.deepStrictEqual(at(25, 30, { cores: 0.1 }), ['restore']);
    // never the program in front, and coming to the front restores at once
    assert.deepStrictEqual(at(100, 90, { front: true }), []);
    at(200, 90); assert.deepStrictEqual(at(207, 90), ['lower']);
    assert.deepStrictEqual(at(208, 90, { front: true }), ['restore']);
    assert.deepStrictEqual(balance({}, 'off', 0, 100, [hog]), []);
});

test('memory is freed rarely and only when almost full', () => {
    const memo = {};
    const rows = [{ id: 1, start: 'a', ws: 900 * 1048576, front: false }, { id: 2, start: 'b', ws: 900 * 1048576, front: true }];
    assert.deepStrictEqual(pickTrim(memo, 0, 0.5, rows), []);
    assert.deepStrictEqual(pickTrim(memo, 1000, 0.1, rows), []);
    assert.deepStrictEqual(pickTrim(memo, 40_000, 0.1, rows).map((r) => r.id), [1]);
    assert.deepStrictEqual(pickTrim(memo, 90_000, 0.1, rows), []);
});

test('a rule is applied once, undone when removed, and only for listed programs', async () => {
    const dir = tmp();
    const sent = [];
    const host = {
        stop() {},
        async send(cmd, args) {
            if (cmd === 'sample') return { ok: true, front: 0, list: [{ id: 9, name: 'Tool', path: 'C:\\Apps\\tool.exe', start: '5', cpuMs: 0, ws: 1, priority: 'Normal' }] };
            sent.push([cmd, args.id, args.priority]);
            return { ok: true, priority: 'Normal' };
        },
    };
    const agent = createAgent({ dir, host, windir: 'C:\\Windows', ownPath: 'x', ncpu: 8 });
    assert.deepStrictEqual(await agent.setRule({ id: 9, priority: 'High' }), { error: 'unknown' });
    await agent.programs();
    assert.deepStrictEqual(await agent.setRule({ id: 9, priority: 'Realtime' }), { error: 'empty' });
    assert.deepStrictEqual(await agent.setRule({ id: 9, priority: 'Idle' }), { ok: true });
    await agent.step();
    await agent.step();
    await agent.removeRule('tool');
    assert.deepStrictEqual(sent, [['apply', 9, 'Idle'], ['restore', 9, 'Normal']]);
    assert.strictEqual(agent.state().changed, 0);
    fs.rmSync(dir, { recursive: true, force: true });
});
