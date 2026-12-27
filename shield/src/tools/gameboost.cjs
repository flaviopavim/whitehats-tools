'use strict';
/**
 Game mode: temporary changes, each one optional and all reversible. The original state goes to disk before every
 change, so it can be undone even if Shield closes in the middle. Never ends a process, never raises anything to
 realtime, never touches Windows processes, and promises no frame rate.
 */
const os = require('node:os');
const path = require('node:path');
const { psJson, ps } = require('./ps.cjs');
const { jsonStore } = require('../store.cjs');
const perf = require('./perf.cjs');
const { registry: realRegistry } = require('./tweaks.cjs');

const ULTIMATE = 'e9a42b02-d5df-448d-aa00-03f14749eb61';
const HIGH = '8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c';
const GAME_MODE = { key: 'Software\\Microsoft\\GameBar', name: 'AutoGameModeEnabled', kind: 'DWord', value: 1 };
const GAME_DIR = /\\(?:steamapps\\common|epic games|gog galaxy\\games|gog games|riot games|ubisoft game launcher\\games|ea games|origin games|xboxgames|rockstar games|battle\.net\\games|blizzard entertainment)\\/i;
const NOT_A_GAME = /^(?:steam|steamwebhelper|steamservice|epicgameslauncher|epicwebhelper|galaxyclient|riotclientservices|riotclientux|battle\.net|origin|eadesktop|upc|ubisoftconnect|easyanticheat|beservice|unitycrashhandler64|crashreportclient|crashpad_handler)$/i;

/** The high performance plan to use among the existing ones, or null. */
function pickPlan(plans) {
    return plans.find((p) => p.guid === ULTIMATE) ?? plans.find((p) => p.guid === HIGH) ?? plans.find((p) => /desempenho|performance/i.test(p.name)) ?? null;
}

/** Which processes may give up CPU and memory, and which look like games. Pure (tested). */
function classify(rows, windir = process.env.SystemRoot || 'C:\\Windows', self = process.pid) {
    const win = `${windir.toLowerCase()}\\`;
    return rows.filter((r) => r.path && r.id > 4 && r.id !== self && r.parent !== self && !r.path.toLowerCase().startsWith(win) && !perf.PROTECTED.has(String(r.name).toLowerCase()) && !/whitehats/i.test(r.name))
        .map((r) => ({ id: r.id, name: r.name, ws: r.ws, start: r.start, game: GAME_DIR.test(r.path) && !NOT_A_GAME.test(r.name) }));
}

const LIST = "Get-CimInstance Win32_Process|Where-Object{$_.ExecutablePath -and $_.SessionId -eq (Get-Process -Id $PID).SessionId}|ForEach-Object{[pscustomobject]@{id=[int]$_.ProcessId;parent=[int]$_.ParentProcessId;name=[IO.Path]::GetFileNameWithoutExtension($_.Name);path=$_.ExecutablePath;ws=[int64]$_.WorkingSetSize;start=[string]$_.CreationDate.ToFileTimeUtc()}}|ConvertTo-Json -Compress";

/** Asks Windows to move the idle pages of these processes out of RAM. Nothing is closed; pages come back when needed. */
const trimScript = (pids) => `Add-Type -Namespace WH -Name Mem -MemberDefinition '[DllImport("psapi.dll")] public static extern bool EmptyWorkingSet(System.IntPtr h);';$n=0;foreach($id in @(${pids.join(',')})){$p=Get-Process -Id $id;if($p -and [WH.Mem]::EmptyWorkingSet($p.Handle)){$n++}};$n`;

const system = {
    processes: () => psJson(LIST, { asArray: true, timeoutMs: 45_000 }),
    plans: () => perf.powerPlans(),
    setPlan: (guid) => ps(`powercfg /setactive ${guid}`, { timeoutMs: 15_000 }),
    getPriority: (pid) => os.getPriority(pid),
    setPriority: (pid, p) => os.setPriority(pid, p),
    trim: async (pids) => Number((await ps(trimScript(pids), { timeoutMs: 60_000 })).trim()) || 0,
    freeMemory: () => os.freemem(),
};

function createGameBoost({ dir, sys = system, reg }) {
    const store = jsonStore(path.join(dir, 'gameboost.json'));
    let state = store.load();
    let known = new Map(); // only processes we listed can be changed
    const save = () => store.save(state);
    const registry = reg ?? realRegistry; // the same registry access used by the tweaks page

    async function candidates() {
        const rows = classify(await sys.processes()).sort((a, b) => b.game - a.game || b.ws - a.ws).slice(0, 60);
        known = new Map(rows.map((r) => [r.id, r]));
        return rows;
    }

    const status = () => (state?.active ? { active: true, since: state.since, freeBefore: state.freeBefore, freeAfter: state.freeAfter } : { active: false });

    async function activate({ power, gameMode, gamePid, background = [], lower, trim } = {}) {
        if (state?.active) return { error: 'active' };
        state = { active: true, since: Date.now(), power: null, gameMode: null, priorities: [], freeBefore: sys.freeMemory(), freeAfter: null };
        save();
        const done = [];
        if (power) {
            const plans = await sys.plans();
            const target = pickPlan(plans);
            const active = plans.find((p) => p.active);
            if (!target || !active) done.push({ id: 'power', result: 'unavailable' });
            else if (target.guid === active.guid) done.push({ id: 'power', result: 'already' });
            else {
                state.power = active.guid;
                save();
                await sys.setPlan(target.guid);
                done.push({ id: 'power', result: 'ok' });
            }
        }
        if (gameMode) {
            const [cur] = await registry.read([GAME_MODE]);
            if (cur.existed && Number(cur.value) === 1) done.push({ id: 'gamemode', result: 'already' });
            else {
                state.gameMode = { existed: cur.existed, value: cur.value ?? null };
                save();
                await registry.write([GAME_MODE]);
                done.push({ id: 'gamemode', result: 'ok' });
            }
        }
        const game = known.get(Number(gamePid));
        const others = [...new Set(background.map(Number))].filter((id) => known.has(id) && id !== game?.id);
        const changePriority = (p, priority) => {
            try {
                const before = sys.getPriority(p.id);
                if (before === priority) return false;
                state.priorities.push({ id: p.id, start: p.start, priority: before });
                save();
                sys.setPriority(p.id, priority);
                return true;
            } catch {
                return false; // ended meanwhile, or no permission
            }
        };
        if (game) done.push({ id: 'game', result: changePriority(game, os.constants.priority.PRIORITY_HIGH) ? 'ok' : 'failed' });
        if (lower && others.length) done.push({ id: 'lower', result: 'ok', count: others.filter((id) => changePriority(known.get(id), os.constants.priority.PRIORITY_BELOW_NORMAL)).length });
        if (trim && others.length) done.push({ id: 'trim', result: 'ok', count: await sys.trim(others).catch(() => 0) });
        state.freeAfter = sys.freeMemory();
        save();
        return { ok: true, done };
    }

    async function restore() {
        if (!state?.active) return { error: 'inactive' };
        let failed = 0;
        if (state.priorities.length) {
            const alive = new Map((await sys.processes()).map((p) => [p.id, p.start]));
            state.priorities = state.priorities.filter((p) => {
                if (alive.get(p.id) !== p.start) return false; // ended (or the number was reused): nothing to undo
                try {
                    sys.setPriority(p.id, p.priority);
                    return false;
                } catch {
                    failed++;
                    return true;
                }
            });
        }
        if (state.gameMode) {
            const g = state.gameMode;
            await registry.write([g.existed ? { ...GAME_MODE, value: g.value } : { ...GAME_MODE, remove: true }]).then(() => { state.gameMode = null; }, () => { failed++; });
        }
        if (state.power) await sys.setPlan(state.power).then(() => { state.power = null; }, () => { failed++; });
        state.active = failed > 0;
        save();
        return failed ? { error: 'partial', failed } : { ok: true };
    }

    return { candidates, status, activate, restore };
}

module.exports = { createGameBoost, classify, pickPlan };
