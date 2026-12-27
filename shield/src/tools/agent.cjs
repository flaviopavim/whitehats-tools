'use strict';
/**
 Background agent (off by default): fixed rules per program (priority, number of cores, CPU limit), a balancer that
 lowers busy background programs only while the processor is overloaded, and an optional, rare release of memory.
 Every original value is saved before it changes and put back. It never touches Windows processes, never uses the
 realtime priority and never ends a program.
 */
const os = require('node:os');
const path = require('node:path');
const { jsonStore } = require('../store.cjs');
const perf = require('./perf.cjs');
const { createHost } = require('./agent-host.cjs');

const PRIORITIES = ['Idle', 'BelowNormal', 'Normal', 'AboveNormal', 'High'];
const MODES = {
    off: null,
    conservative: { on: 85, off: 60, cores: 1.5, calm: 0.5, sustain: 10_000, hold: 20_000 },
    balanced: { on: 75, off: 50, cores: 1.0, calm: 0.4, sustain: 6000, hold: 15_000 },
    aggressive: { on: 65, off: 45, cores: 0.5, calm: 0.25, sustain: 4000, hold: 10_000 },
};
const AGAIN_AFTER = 30_000;
const MEMORY = { free: 0.15, sustain: 30_000, every: 600_000, same: 1_800_000, min: 300 * 1048576, max: 3 };

const keyOf = (p) => `${p.id}:${p.start}`;
const nameOf = (p) => String(p.name).toLowerCase();

/** Programs the agent may act on. Pure (tested). */
function allowed(p, windir, ownPath) {
    const file = String(p.path || '').toLowerCase();
    return p.id > 4 && file !== '' && !file.startsWith(`${windir.toLowerCase()}\\`) && file !== ownPath.toLowerCase()
        && !perf.PROTECTED.has(nameOf(p)) && !/whitehats|^audiodg$/i.test(p.name);
}

/**
 The balancer, without any I/O. memo keeps what it saw before. rows: {id,start,name,cores (processors in use),
 priority, front, fixed (a rule already sets its priority)}. Returns [{kind:'lower'|'restore', row}].
 */
function balance(memo, mode, now, cpu, rows) {
    const m = MODES[mode];
    memo.busy ??= new Map();
    memo.lowered ??= new Map();
    memo.rest ??= new Map();
    const actions = [];
    if (cpu >= (m?.on ?? 101)) memo.stress ??= now;
    else if (!m || cpu <= m.off) memo.stress = null;
    const stressed = memo.stress != null && now - memo.stress >= m?.sustain;
    const alive = new Set(rows.map(keyOf));
    for (const map of [memo.busy, memo.lowered, memo.rest]) for (const k of map.keys()) if (!alive.has(k)) map.delete(k);
    for (const row of rows) {
        const k = keyOf(row);
        const low = memo.lowered.get(k);
        if (low) {
            const quiet = !m || row.cores <= m.calm || cpu <= m.off;
            low.quiet = quiet ? (low.quiet ?? now) : null;
            if (!m || row.front || row.fixed || (now - low.since >= m.hold && low.quiet !== null && now - low.quiet >= m.sustain)) {
                memo.lowered.delete(k);
                memo.rest.set(k, now + AGAIN_AFTER);
                actions.push({ kind: 'restore', row });
            }
            continue;
        }
        if (!m || row.front || row.fixed || row.cores < m.cores || !['Normal', 'AboveNormal'].includes(row.priority)) {
            memo.busy.delete(k);
            continue;
        }
        if (!memo.busy.has(k)) memo.busy.set(k, now);
        if (stressed && now - memo.busy.get(k) >= m.sustain && now >= (memo.rest.get(k) ?? 0)) {
            memo.lowered.set(k, { since: now, quiet: null });
            memo.busy.delete(k);
            actions.push({ kind: 'lower', row });
        }
    }
    return actions;
}

/** Which programs should give memory back now (usually none). Pure (tested). */
function pickTrim(memo, now, freeRatio, rows) {
    memo.done ??= new Map();
    if (freeRatio >= MEMORY.free) { memo.low = null; return []; }
    memo.low ??= now;
    if (now - memo.low < MEMORY.sustain || now - (memo.last ?? -Infinity) < MEMORY.every) return [];
    const picks = rows.filter((r) => !r.front && r.ws >= MEMORY.min && now - (memo.done.get(keyOf(r)) ?? -Infinity) >= MEMORY.same)
        .sort((a, b) => b.ws - a.ws).slice(0, MEMORY.max);
    if (picks.length) { memo.last = now; for (const p of picks) memo.done.set(keyOf(p), now); }
    return picks;
}

const coreMask = (n, total) => (n >= 1 && n < Math.min(total, 53) ? 2 ** n - 1 : 0);

function createAgent({ dir, host = createHost(), windir = process.env.SystemRoot || 'C:\\Windows', ownPath = process.execPath, ncpu = os.cpus().length, clock = Date.now, memory = () => os.freemem() / os.totalmem(), onChange = () => undefined, intervalMs = 2500 }) {
    const store = jsonStore(path.join(dir, 'agent.json'));
    const saved = store.load() ?? {};
    const config = { enabled: false, mode: 'conservative', memory: false, rules: {}, ...saved.config };
    let changed = saved.changed ?? {}; // key → original values, on disk so a crash can be undone
    let memo = {};
    let memMemo = {};
    let cpuSeen = new Map();
    let timesSeen = null;
    let known = new Map();
    const ruled = new Set();
    const log = [];
    let timer = null;
    let working = Promise.resolve();

    const save = () => store.save({ config, changed });
    const note = (kind, name, extra = {}) => { log.unshift({ at: clock(), kind, name, ...extra }); log.length = Math.min(log.length, 60); onChange(); };

    function systemLoad() {
        const t = os.cpus().reduce((a, c) => ({ idle: a.idle + c.times.idle, all: a.all + Object.values(c.times).reduce((x, y) => x + y, 0) }), { idle: 0, all: 0 });
        const prev = timesSeen;
        timesSeen = t;
        return prev && t.all > prev.all ? Math.round((1 - (t.idle - prev.idle) / (t.all - prev.all)) * 100) : 0;
    }

    async function read() {
        const r = await host.send('sample');
        if (!r.ok) return null;
        const now = clock();
        const front = r.list.find((p) => p.id === r.front);
        const next = new Map();
        const rows = r.list.filter((p) => allowed(p, windir, ownPath)).map((p) => {
            const k = keyOf(p);
            const before = cpuSeen.get(k);
            next.set(k, { ms: p.cpuMs, at: now });
            const cores = before && now > before.at ? (p.cpuMs - before.ms) / (now - before.at) : 0;
            // every process of the program in front counts as in front (browsers have many)
            return { ...p, cores, front: Boolean(front) && nameOf(p) === nameOf(front) };
        });
        cpuSeen = next;
        known = new Map(rows.map((p) => [p.id, p]));
        return { now, rows };
    }

    async function change(row, wanted) {
        const k = keyOf(row);
        const r = await host.send('apply', { id: row.id, start: row.start, ...wanted });
        if (r.priority || r.cores) {
            changed[k] = { id: row.id, start: row.start, priority: changed[k]?.priority ?? r.priority ?? null, cores: changed[k]?.cores ?? r.cores ?? null };
            save();
        }
        return r.ok;
    }

    async function undo(k) {
        const o = changed[k];
        await host.send('restore', o ?? { id: Number(k.split(':')[0]) });
        delete changed[k];
        ruled.delete(k);
        save();
    }

    async function step() {
        const data = await read();
        if (!data) return;
        const { now, rows } = data;
        for (const k of Object.keys(changed)) if (!rows.some((r) => keyOf(r) === k)) delete changed[k];
        for (const k of [...ruled]) if (!rows.some((r) => keyOf(r) === k)) ruled.delete(k);
        for (const row of rows) {
            const rule = config.rules[nameOf(row)];
            row.fixed = Boolean(rule?.priority);
            if (!rule || ruled.has(keyOf(row))) continue;
            ruled.add(keyOf(row)); // one try per process: a refusal is not repeated every few seconds
            const ok = await change(row, { priority: rule.priority || null, cores: coreMask(rule.cores, ncpu) || null, limit: rule.limit || null });
            note(ok ? 'rule' : 'refused', row.name);
        }
        const cpu = systemLoad();
        for (const a of balance(memo, config.mode, now, cpu, rows)) {
            if (a.kind === 'lower') {
                if (await change(a.row, { priority: 'BelowNormal' })) note('lower', a.row.name, { cpu });
            } else if (!a.row.fixed && changed[keyOf(a.row)]) {
                await undo(keyOf(a.row));
                note('restore', a.row.name);
            }
        }
        if (config.memory) {
            const picks = pickTrim(memMemo, now, memory(), rows);
            if (picks.length) {
                const r = await host.send('trim', { ids: picks.map((p) => p.id) });
                if (r.ok) note('trim', picks.map((p) => p.name).join(', '));
            }
        }
    }

    /** One step at a time, never two in parallel. */
    const run = (fn) => (working = working.then(fn, fn).catch(() => undefined));

    async function restoreAll() {
        for (const k of new Set([...Object.keys(changed), ...ruled])) await undo(k);
        memo = {};
        memMemo = {};
    }

    function schedule() {
        clearTimeout(timer);
        if (!config.enabled) return;
        timer = setTimeout(() => run(step).then(schedule), intervalMs);
        timer.unref?.();
    }

    return {
        step: () => run(step),
        state: () => ({ ...config, rules: Object.entries(config.rules).map(([name, r]) => ({ name, ...r })), changed: Object.keys(changed).length, log: [...log], ncpu }),
        async programs() {
            await run(async () => { await read(); });
            const byName = new Map();
            for (const p of [...known.values()].sort((a, b) => b.ws - a.ws)) if (!byName.has(nameOf(p))) byName.set(nameOf(p), { id: p.id, name: p.name, ws: p.ws });
            if (!config.enabled) host.stop();
            return [...byName.values()].slice(0, 80);
        },
        async start() {
            if (!config.enabled) return;
            // leftovers of a previous session that ended without restoring
            await run(async () => { for (const k of Object.keys(changed)) await undo(k); });
            schedule();
        },
        async configure({ enabled, mode, memory: trim }) {
            if (typeof enabled === 'boolean') config.enabled = enabled;
            if (Object.hasOwn(MODES, mode)) config.mode = mode;
            if (typeof trim === 'boolean') config.memory = trim;
            save();
            if (config.enabled) schedule();
            else {
                clearTimeout(timer);
                await run(restoreAll);
                host.stop();
            }
            onChange();
        },
        /** The window only sends the id of a listed process; the name comes from here. */
        async setRule({ id, priority, cores, limit }) {
            const p = known.get(Number(id));
            if (!p) return { error: 'unknown' };
            const rule = {
                priority: PRIORITIES.includes(priority) ? priority : null,
                cores: Number.isInteger(cores) && cores >= 1 && cores < ncpu ? cores : null,
                limit: Number.isInteger(limit) && limit >= 5 && limit <= 95 ? limit : null,
            };
            if (!rule.priority && !rule.cores && !rule.limit) return { error: 'empty' };
            await run(async () => {
                for (const row of known.values()) if (nameOf(row) === nameOf(p) && (ruled.has(keyOf(row)) || changed[keyOf(row)])) await undo(keyOf(row));
                config.rules[nameOf(p)] = rule;
                save();
            });
            return { ok: true };
        },
        async removeRule(name) {
            const n = String(name);
            if (!Object.hasOwn(config.rules, n)) return;
            await run(async () => {
                delete config.rules[n];
                save();
                for (const row of known.values()) if (nameOf(row) === n && (ruled.has(keyOf(row)) || changed[keyOf(row)])) await undo(keyOf(row));
            });
        },
        /** Closing the helper restores everything it changed. */
        stop() { clearTimeout(timer); host.stop(); },
    };
}

module.exports = { createAgent, balance, pickTrim, allowed, coreMask };
