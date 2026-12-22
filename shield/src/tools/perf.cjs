'use strict';
const fs = require('node:fs');
const os = require('node:os');
const { psJson, ps, q } = require('./ps.cjs');

// Processes that must never be ended from here.
const PROTECTED = new Set(['system', 'idle', 'registry', 'smss', 'csrss', 'wininit', 'winlogon', 'services', 'lsass', 'svchost', 'fontdrvhost', 'dwm', 'explorer', 'memcompression', 'memory compression', 'secure system', 'sihost', 'ctfmon', 'msmpeng', 'securityhealthservice', 'whitehats']);

let lastCpu = null;
function cpuSample() {
    const cpus = os.cpus();
    let idle = 0;
    let total = 0;
    for (const c of cpus) { for (const v of Object.values(c.times)) total += v; idle += c.times.idle; }
    return { idle, total };
}

function cpuUsage() {
    const now = cpuSample();
    const prev = lastCpu ?? { idle: 0, total: 0 };
    lastCpu = now;
    const dt = now.total - prev.total;
    return dt > 0 ? Math.round((1 - (now.idle - prev.idle) / dt) * 100) : 0;
}

async function drives() {
    const out = [];
    for (let c = 67; c <= 90; c++) { // C..Z
        const root = `${String.fromCharCode(c)}:\\`;
        try {
            const s = await fs.promises.statfs(root);
            const total = s.blocks * s.bsize;
            if (total > 0) out.push({ root, total, free: s.bavail * s.bsize });
        } catch {
            /* unidade inexistente */
        }
    }
    return out;
}

async function stats() {
    cpuUsage(); // 1ª leitura inicializa o delta
    await new Promise((r) => setTimeout(r, 400));
    const total = os.totalmem();
    const free = os.freemem();
    return { cpu: cpuUsage(), ramTotal: total, ramUsed: total - free, uptime: os.uptime(), cores: os.cpus().length, model: os.cpus()[0]?.model?.trim() ?? '', drives: await drives(), host: os.hostname() };
}

function createProcesses() {
    let known = new Map();
    return {
        async list() {
            const rows = await psJson("Get-Process|Where-Object{$_.Id -gt 4}|Sort-Object WorkingSet64 -Descending|Select-Object -First 40|ForEach-Object{[pscustomobject]@{id=$_.Id;name=$_.ProcessName;ws=$_.WorkingSet64;cpu=[math]::Round([double]$_.CPU,1);path=$_.Path;title=$_.MainWindowTitle}}|ConvertTo-Json -Compress", { asArray: true, timeoutMs: 30_000 });
            known = new Map(rows.map((r) => [r.id, r]));
            return rows.map((r) => ({ ...r, protected: PROTECTED.has(String(r.name).toLowerCase()) || r.id === process.pid }));
        },
        /** Ends only processes listed by `list()` and not protected; checks the PID is still the same program. */
        async kill(pid) {
            const r = known.get(pid);
            if (!r) return { error: 'unknown' };
            if (PROTECTED.has(String(r.name).toLowerCase()) || pid === process.pid) return { error: 'protected' };
            const out = await ps(`$p=Get-Process -Id ${Number(pid)} -ErrorAction Stop;if($p.ProcessName -ne ${q(r.name)}){'changed'}else{$p.Kill();'ok'}`, { timeoutMs: 15_000 }).catch(() => '');
            if (out.includes('ok')) return { ok: true };
            return { error: out.includes('changed') ? 'changed' : 'denied' };
        },
    };
}

/** Power plans (powercfg). Switching plans is reversible and does not need administrator. */
async function powerPlans() {
    const text = await ps('powercfg /list', { timeoutMs: 15_000 });
    const plans = [];
    for (const line of text.split(/\r?\n/)) {
        const m = line.match(/([0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})\s+\((.+?)\)(\s*\*)?/i);
        if (m) plans.push({ guid: m[1].toLowerCase(), name: m[2], active: Boolean(m[3]) });
    }
    return plans;
}

async function setPowerPlan(guid) {
    const plans = await powerPlans();
    if (!plans.some((p) => p.guid === String(guid).toLowerCase())) return { error: 'unknown' };
    await ps(`powercfg /setactive ${guid}`, { timeoutMs: 15_000 });
    return { ok: true };
}

module.exports = { stats, createProcesses, powerPlans, setPowerPlan, PROTECTED };
