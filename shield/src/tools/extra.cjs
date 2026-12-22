'use strict';
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const os = require('node:os');
const { psJson, ps } = require('./ps.cjs');

/** Installed programs (registry, read only). Uninstalling opens the Windows screen. */
async function programs() {
    const rows = await psJson(
        "$k='HKLM:\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\*','HKLM:\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\*','HKCU:\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\*';"
        + "Get-ItemProperty $k|Where-Object{$_.DisplayName -and -not $_.SystemComponent -and -not $_.ParentKeyName}|ForEach-Object{[pscustomobject]@{name=[string]$_.DisplayName;version=[string]$_.DisplayVersion;publisher=[string]$_.Publisher;date=[string]$_.InstallDate;kb=[int64]($_.EstimatedSize)}}|ConvertTo-Json -Compress",
        { asArray: true, timeoutMs: 45_000 });
    const seen = new Set();
    const out = [];
    for (const r of rows) {
        const key = `${r.name}|${r.version}`.toLowerCase();
        if (seen.has(key)) continue;
        seen.add(key);
        const d = /^\d{8}$/.test(r.date ?? '') ? Date.UTC(+r.date.slice(0, 4), +r.date.slice(4, 6) - 1, +r.date.slice(6, 8)) : null;
        out.push({ name: r.name, version: r.version || '', publisher: r.publisher || '', installed: d, size: (Number(r.kb) || 0) * 1024, noPublisher: !r.publisher });
    }
    return out.sort((a, b) => b.size - a.size || a.name.localeCompare(b.name));
}

/** Physical disk health (SMART through Windows Storage). Some fields require administrator. */
async function diskHealth() {
    const rows = await psJson(
        "Get-PhysicalDisk|ForEach-Object{$r=$_|Get-StorageReliabilityCounter;[pscustomobject]@{name=[string]$_.FriendlyName;media=[string]$_.MediaType;bus=[string]$_.BusType;size=[int64]$_.Size;health=[string]$_.HealthStatus;op=[string]$_.OperationalStatus;temp=$r.Temperature;wear=$r.Wear;hours=$r.PowerOnHours;readErr=$r.ReadErrorsTotal;writeErr=$r.WriteErrorsTotal}}|ConvertTo-Json -Compress",
        { asArray: true, timeoutMs: 45_000 });
    return rows.map((d) => {
        const wear = d.wear == null ? null : Number(d.wear);
        const temp = d.temp == null ? null : Number(d.temp);
        const errs = (Number(d.readErr) || 0) + (Number(d.writeErr) || 0);
        let level = 'ok';
        if (d.health && d.health !== 'Healthy') level = 'bad';
        else if ((wear != null && wear >= 80) || (temp != null && temp >= 65) || errs > 0) level = 'warn';
        return { name: d.name, media: d.media, bus: d.bus, size: d.size, health: d.health, wear, temp, hours: d.hours == null ? null : Number(d.hours), errors: errs, level };
    });
}

/** Optimizes a drive: TRIM on SSD, defragment on HDD. Requires administrator. */
async function optimizeDrive(letter) {
    const l = String(letter ?? '').toUpperCase();
    if (!/^[A-Z]$/.test(l)) return { error: 'bad_drive' };
    const media = (await ps(`$p=Get-Partition -DriveLetter ${l}|Get-Disk|Get-PhysicalDisk;[string]$p.MediaType`, { timeoutMs: 20_000 }).catch(() => '')).trim();
    const ssd = /ssd|unspecified/i.test(media) || media === '';
    const out = await ps(`try{Optimize-Volume -DriveLetter ${l} ${ssd ? '-ReTrim' : '-Defrag'} -ErrorAction Stop;'ok'}catch{'err:'+$_.Exception.Message}`, { timeoutMs: 900_000 });
    return out.includes('ok') ? { ok: true, mode: ssd ? 'trim' : 'defrag' } : { error: out.includes('elevat') || out.includes('administr') || out.includes('Access') ? 'admin' : 'failed' };
}

/** Battery (laptops): current charge and wear (current / design capacity). */
async function battery() {
    const rows = await psJson(
        "$b=Get-CimInstance Win32_Battery;$s=Get-CimInstance -Namespace root\\wmi -ClassName BatteryStaticData;$f=Get-CimInstance -Namespace root\\wmi -ClassName BatteryFullChargedCapacity;"
        + "if($b){[pscustomobject]@{charge=[int]$b.EstimatedChargeRemaining;status=[int]$b.BatteryStatus;minutes=[int]$b.EstimatedRunTime;design=[int]($s|Select-Object -First 1).DesignedCapacity;full=[int]($f|Select-Object -First 1).FullChargedCapacity}|ConvertTo-Json -Compress}",
        { timeoutMs: 20_000 }).catch(() => null);
    if (!rows) return { present: false };
    const wear = rows.design > 0 && rows.full > 0 ? Math.max(0, Math.round((1 - rows.full / rows.design) * 100)) : null;
    return { present: true, charge: rows.charge, charging: rows.status === 2, minutes: rows.minutes > 0 && rows.minutes < 71_000 ? rows.minutes : null, wear };
}

module.exports = { programs, diskHealth, optimizeDrive, battery };

// ── Remote assistance ─────────────────────────────────────────────────────────────────────────
/** Known remote access tools (lowercase process name → label). */
const REMOTE_TOOLS = new Map([
    ['quickassist', 'Quick Assist'], ['msra', 'Windows Remote Assistance'], ['teamviewer', 'TeamViewer'], ['teamviewer_service', 'TeamViewer'], ['anydesk', 'AnyDesk'], ['rustdesk', 'RustDesk'],
    ['ultraviewer_desktop', 'UltraViewer'], ['ultraviewer_service', 'UltraViewer'], ['remoting_host', 'Chrome Remote Desktop'], ['logmein', 'LogMeIn'], ['lmiguardiansvc', 'LogMeIn'],
    ['vncserver', 'VNC'], ['winvnc', 'VNC'], ['tvnserver', 'TightVNC'], ['screenconnect.clientservice', 'ScreenConnect'], ['splashtopstreamer', 'Splashtop'], ['mstsc', 'Área de Trabalho Remota (cliente)'],
]);

/** Which remote access tools are running now and whether Windows accepts assistance/RDP. */
async function remoteState() {
    const rows = await psJson("Get-Process|ForEach-Object{[pscustomobject]@{id=$_.Id;name=$_.ProcessName}}|ConvertTo-Json -Compress", { asArray: true, timeoutMs: 30_000 });
    const active = rows.filter((r) => REMOTE_TOOLS.has(String(r.name).toLowerCase())).map((r) => ({ pid: r.id, name: r.name, label: REMOTE_TOOLS.get(String(r.name).toLowerCase()) }));
    const reg = await psJson(
        "$ra=(Get-ItemProperty 'HKLM:\\SYSTEM\\CurrentControlSet\\Control\\Remote Assistance' -Name fAllowToGetHelp).fAllowToGetHelp;$rdp=(Get-ItemProperty 'HKLM:\\SYSTEM\\CurrentControlSet\\Control\\Terminal Server' -Name fDenyTSConnections).fDenyTSConnections;[pscustomobject]@{ra=[int]$ra;rdpDenied=[int]$rdp}|ConvertTo-Json -Compress",
        { timeoutMs: 15_000 }).catch(() => null);
    return { active, remoteAssistanceOn: reg ? reg.ra === 1 : null, rdpOn: reg ? reg.rdpDenied === 0 : null };
}

/** Opens only native Windows assistance tools (fixed list, no arguments coming from the UI). */
function openRemote(kind) {
    const { spawn } = require('node:child_process');
    const win = process.env.SystemRoot ?? 'C:\\Windows';
    // msra.exe requires elevation (manifest): CreateProcess refuses with EACCES, so it goes through ShellExecute (Start-Process), which shows UAC.
    const viaShell = (args) => ['powershell.exe', ['-NoProfile', '-NonInteractive', '-WindowStyle', 'Hidden', '-Command', `Start-Process -FilePath '${path.join(win, 'System32', 'msra.exe')}'${args ? ` -ArgumentList '${args}'` : ''}`]];
    const map = {
        quickassist: [path.join(win, 'explorer.exe'), ['shell:AppsFolder' + String.fromCharCode(92) + 'MicrosoftCorporationII.QuickAssist_8wekyb3d8bbwe!App']],
        msra_get: viaShell(''),
        msra_offer: viaShell('/offerra'),
    };
    const cmd = map[kind];
    if (!cmd) return Promise.resolve(false);
    return new Promise((resolve) => {
        const child = spawn(cmd[0], cmd[1], { detached: true, stdio: 'ignore', windowsHide: true });
        child.once('error', () => resolve(false));
        child.once('spawn', () => { child.unref(); resolve(true); });
    });
}

/** Ends an active remote access: only PIDs the scan has just listed and that still have the same name. */
async function stopRemote(pid) {
    const st = await remoteState();
    const hit = st.active.find((a) => a.pid === Number(pid));
    if (!hit) return { error: 'unknown' };
    const out = await ps(`$p=Get-Process -Id ${Number(pid)} -ErrorAction Stop;if($p.ProcessName -ne '${String(hit.name).replace(/'/g, "''")}'){'changed'}else{$p.Kill();'ok'}`, { timeoutMs: 15_000 }).catch(() => '');
    return out.includes('ok') ? { ok: true } : { error: out.includes('changed') ? 'changed' : 'denied' };
}

module.exports.remoteState = remoteState;
module.exports.openRemote = openRemote;
module.exports.stopRemote = stopRemote;
