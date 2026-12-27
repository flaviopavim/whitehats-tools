'use strict';
/**
 "System check": what is running and what starts by itself, judged by several signals together. One signal
 alone is normal (plenty of good programs are unsigned, or live in AppData, or talk to the internet); the
 combination is what deserves a look. Only reads the system.
 */
const { psJson } = require('./ps.cjs');

const SCRIPT = String.raw`
$procs=@(Get-CimInstance Win32_Process | Where-Object { $_.ProcessId -gt 4 } | ForEach-Object { @{pid=[int]$_.ProcessId;ppid=[int]$_.ParentProcessId;name=[string]$_.Name;path=[string]$_.ExecutablePath;cmd=[string]$_.CommandLine} })
$est=@(Get-NetTCPConnection -State Established | ForEach-Object { @{pid=[int]$_.OwningProcess;addr=[string]$_.RemoteAddress} })
$lst=@(Get-NetTCPConnection -State Listen | ForEach-Object { @{pid=[int]$_.OwningProcess;addr=[string]$_.LocalAddress} })
$sig=@{}
foreach($p in ($procs | ForEach-Object { $_.path } | Where-Object { $_ } | Select-Object -Unique)){ if(Test-Path -LiteralPath $p){ $s=Get-AuthenticodeSignature -LiteralPath $p; $sig[$p]=[string]$s.Status } else { $sig[$p]='Missing' } }
@{procs=$procs;est=$est;listen=$lst;sig=$sig} | ConvertTo-Json -Compress -Depth 4
`;

const USER_WRITABLE = /\\(?:appdata|temp|downloads|users\\public|programdata|\$recycle\.bin)\\/i;
const SYSTEM_NAMES = new Set(['svchost.exe', 'lsass.exe', 'csrss.exe', 'explorer.exe', 'winlogon.exe', 'services.exe', 'smss.exe', 'wininit.exe', 'dllhost.exe', 'conhost.exe', 'taskhostw.exe', 'runtimebroker.exe', 'spoolsv.exe', 'ctfmon.exe', 'sihost.exe']);
const LAUNCHER = /(?:^|\\|"|\s)(?:powershell|pwsh|wscript|cscript|mshta|cmd)(?:\.exe)?(?:"|\s|$)/i;
const HIDDEN_SCRIPT = /\s-(?:e|en|enc|encodedcommand)\s+[A-Za-z0-9+/=]{40,}|-w(?:indowstyle)?\s+hidden[\s\S]*(?:https?:|downloadstring|iex)|(?:https?:\/\/)[\s\S]*\|\s*iex|mshta(?:\.exe)?"?\s+(?:https?|javascript|vbscript):/i;
const LOCAL_ADDR = /^(?:127\.|10\.|192\.168\.|172\.(?:1[6-9]|2\d|3[01])\.|169\.254\.|0\.0\.0\.0|::1?$|fe80:|f[cd][0-9a-f]{2}:)/i;

const isSystemPath = (p, windir = 'C:\\Windows') => p.toLowerCase().startsWith(`${windir.toLowerCase()}\\`);

/** Shows what an encoded PowerShell command actually says. */
function readable(command) {
    const m = /\s-(?:e|en|enc|encodedcommand)\s+([A-Za-z0-9+/=]{40,})/i.exec(command);
    return m ? `-enc → ${Buffer.from(m[1], 'base64').toString('utf16le').replace(/\s+/g, ' ')}` : command;
}

/**
 Pure (tested). data = { procs, est, listen, sig: {path: status} }, persistence = [{ exe, command, name, signature }].
 * Returns one entry per executable worth a look, worst first: { path, score, findings, running, system }.
 */
function correlate(data, persistence = [], windir = process.env.SystemRoot || 'C:\\Windows') {
    const byPath = new Map();
    const entry = (p) => {
        const key = p.toLowerCase();
        if (!byPath.has(key)) byPath.set(key, { path: p, pids: [], commands: [], starts: [], status: null });
        return byPath.get(key);
    };
    const sigs = new Map(Object.entries(data.sig ?? {}).map(([k, v]) => [k.toLowerCase(), v]));
    for (const p of data.procs ?? []) {
        if (!p.path) continue;
        const e = entry(p.path);
        e.pids.push(p.pid);
        if (p.cmd) e.commands.push(p.cmd);
    }
    for (const it of persistence) {
        if (!it.exe || !/[\\/]/.test(it.exe)) continue;
        const e = entry(it.exe);
        e.starts.push(it.name);
        if (it.command) e.commands.push(it.command);
        e.status ??= it.signature ?? null;
    }
    const pidSet = (rows, keep) => new Set((rows ?? []).filter(keep).map((r) => r.pid));
    const online = pidSet(data.est, (c) => !LOCAL_ADDR.test(c.addr));
    const exposed = pidSet(data.listen, (c) => c.addr === '0.0.0.0' || c.addr === '::');

    const out = [];
    for (const e of byPath.values()) {
        const status = sigs.get(e.path.toLowerCase()) ?? e.status;
        const trusted = status === 'Valid';
        const system = isSystemPath(e.path, windir);
        const findings = [];
        // `detail` is the variable part, kept apart so the translated sentence can carry it too
        const add = (id, score, text, detail) => findings.push({ id, score, text: detail ? `${text}: ${detail}` : text, detail });
        const name = e.path.split('\\').pop().toLowerCase();

        if (!trusted && !system && SYSTEM_NAMES.has(name)) add('sys_disguise', 60, 'Uses the name of a Windows process but is not in the Windows folder');
        const hidden = e.commands.find((c) => LAUNCHER.test(c) && HIDDEN_SCRIPT.test(c));
        if (hidden) add('sys_hidden_script', 60, 'Runs a hidden or encoded script', readable(hidden).slice(0, 160));
        if (!trusted && status) {
            if (status === 'NotSigned') add('sys_unsigned', 15, 'No digital signature');
            else if (status === 'Missing') add('sys_missing', 20, 'The program file no longer exists on disk');
            else if (status !== 'UnknownError') add('sys_bad_signature', 40, 'Invalid or untrusted digital signature');
            if (!system && USER_WRITABLE.test(e.path)) add('sys_location', 20, 'Runs from a folder any program can write to (AppData, Temp, ProgramData…)');
            if (e.starts.length) add('sys_autostart', 15, 'Starts by itself', [...new Set(e.starts)].slice(0, 3).join(', '));
            if (e.pids.some((p) => online.has(p))) add('sys_online', 15, 'Is connected to an address on the internet');
            else if (e.pids.some((p) => exposed.has(p))) add('sys_listening', 10, 'Accepts connections from the network');
        }
        const score = Math.min(100, findings.reduce((s, f) => s + f.score, 0));
        if (score >= 45) out.push({ path: e.path, score, findings, running: e.pids.length > 0, system });
    }
    return out.sort((a, b) => b.score - a.score);
}

/** Collects the facts and correlates them. `startup` is the persistence inventory already used by the Startup page. */
async function collect(startup) {
    const [data, persistence] = await Promise.all([psJson(SCRIPT, { timeoutMs: 180_000 }), startup.list()]);
    // Shield's own helpers (these very queries are encoded PowerShell) are not a finding
    const procs = (data?.procs ?? []).filter((p) => p.ppid !== process.pid);
    return { found: correlate({ ...data, procs }, persistence), processes: procs.length, hidden: procs.filter((p) => !p.path).length, startup: persistence.length };
}

module.exports = { correlate, collect, isSystemPath };
