'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { psJson, ps } = require('./ps.cjs');

const SCRIPT = String.raw`
$procs=@{}; Get-Process | ForEach-Object { $procs[[int]$_.Id]=@{name=$_.ProcessName;path=$_.Path} }
$listen=@(Get-NetTCPConnection -State Listen | ForEach-Object { @{port=[int]$_.LocalPort;addr=[string]$_.LocalAddress;pid=[int]$_.OwningProcess} })
$est=@(Get-NetTCPConnection -State Established | Where-Object { $_.RemoteAddress -notmatch '^(127\.|::1|0\.0\.0\.0)' } | ForEach-Object { @{lport=[int]$_.LocalPort;raddr=[string]$_.RemoteAddress;rport=[int]$_.RemotePort;pid=[int]$_.OwningProcess} })
$out=@{ procs=@{}; listen=$listen; est=$est }
foreach($k in $procs.Keys){ $out.procs[[string]$k]=$procs[$k] }
$dns=@(Get-DnsClientServerAddress -AddressFamily IPv4 | Where-Object { $_.ServerAddresses } | ForEach-Object { @{iface=[string]$_.InterfaceAlias;servers=@($_.ServerAddresses)} })
$out.dns=$dns
$out | ConvertTo-Json -Compress -Depth 5
`;

const PRIVATE = /^(?:10\.|192\.168\.|172\.(?:1[6-9]|2\d|3[01])\.|169\.254\.|fe80:|fc|fd)/i;
const KNOWN_DNS = { '1.1.1.1': 'Cloudflare', '1.0.0.1': 'Cloudflare', '8.8.8.8': 'Google', '8.8.4.4': 'Google', '9.9.9.9': 'Quad9', '149.112.112.112': 'Quad9', '208.67.222.222': 'OpenDNS', '208.67.220.220': 'OpenDNS', '94.140.14.14': 'AdGuard' };
// System services that legitimately listen on all interfaces.
const SYSTEM_LISTENERS = new Set(['system', 'svchost', 'lsass', 'services', 'wininit', 'spoolsv', 'dns']);
// Administration/legacy ports that deserve attention when exposed.
const RISKY_PORTS = new Map([[21, 'FTP'], [23, 'Telnet'], [135, 'RPC'], [139, 'NetBIOS'], [445, 'SMB'], [1433, 'SQL Server'], [3306, 'MySQL'], [3389, 'RDP'], [5432, 'PostgreSQL'], [5900, 'VNC'], [6379, 'Redis'], [27017, 'MongoDB'], [5985, 'WinRM'], [9200, 'Elasticsearch']]);

const exposed = (addr) => addr === '0.0.0.0' || addr === '::' || addr === '*';

/** Parses the Windows hosts file. Returns active entries and those redirecting important domains. */
function parseHosts(text) {
    const entries = [];
    for (const raw of String(text).split(/\r?\n/)) {
        const line = raw.replace(/#.*$/, '').trim();
        if (!line) continue;
        const [ip, ...names] = line.split(/\s+/);
        for (const name of names) entries.push({ ip, name: name.toLowerCase() });
    }
    const sensitive = /(?:^|\.)(?:google|microsoft|windowsupdate|live|bing|facebook|instagram|whatsapp|paypal|amazon|apple|youtube|whitehats\.com\.br|github|gmail|outlook|itau|bradesco|santander|caixa|nubank|bb\.com\.br|mercadopago|mercadolibre|binance|kaspersky|avast|eset|malwarebytes|symantec|norton|mcafee|defender|virustotal)(?:\.|$)/i;
    const flagged = entries.filter((e) => !/^(?:127\.0\.0\.1|0\.0\.0\.0|::1)$/.test(e.ip) && sensitive.test(e.name));
    const blocked = entries.filter((e) => /^(?:0\.0\.0\.0|127\.0\.0\.1)$/.test(e.ip) && sensitive.test(e.name) && !/^localhost$/.test(e.name));
    return { entries: entries.filter((e) => e.name !== 'localhost'), redirects: flagged, blocksSecurity: blocked.filter((e) => /(?:kaspersky|avast|eset|malwarebytes|symantec|norton|mcafee|defender|virustotal|windowsupdate|microsoft)/.test(e.name)) };
}

function readHosts() {
    const file = path.join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'drivers', 'etc', 'hosts');
    try {
        return parseHosts(fs.readFileSync(file, 'utf8'));
    } catch {
        return { entries: [], redirects: [], blocksSecurity: [], error: true };
    }
}

/** Network summary: listening ports (with owner), active external connections, DNS and hosts. */
async function snapshot() {
    const data = await psJson(SCRIPT, { timeoutMs: 60_000 });
    const procs = data?.procs ?? {};
    const who = (pid) => procs[String(pid)] ?? { name: pid === 0 ? 'System Idle' : `pid ${pid}`, path: null };

    const listenMap = new Map();
    for (const l of data?.listen ?? []) {
        const key = `${l.port}|${l.pid}`;
        const cur = listenMap.get(key) ?? { port: l.port, pid: l.pid, addrs: [] };
        cur.addrs.push(l.addr);
        listenMap.set(key, cur);
    }
    const listening = [...listenMap.values()].map((l) => {
        const p = who(l.pid);
        const open = l.addrs.some(exposed);
        const sys = SYSTEM_LISTENERS.has(String(p.name).toLowerCase());
        const service = RISKY_PORTS.get(l.port) ?? null;
        let level = 'low';
        if (open && service) level = sys ? 'medium' : 'high';
        else if (open && !sys) level = 'medium';
        return { port: l.port, pid: l.pid, process: p.name, path: p.path, exposed: open, service, level };
    }).sort((a, b) => ({ high: 0, medium: 1, low: 2 }[a.level] - { high: 0, medium: 1, low: 2 }[b.level]) || a.port - b.port);

    const conns = new Map();
    for (const c of data?.est ?? []) {
        const p = who(c.pid);
        const key = `${p.name}|${c.raddr}|${c.rport}`;
        if (!conns.has(key)) conns.set(key, { process: p.name, path: p.path, remote: c.raddr, port: c.rport, local: PRIVATE.test(c.raddr) });
    }
    const connections = [...conns.values()].sort((a, b) => Number(a.local) - Number(b.local) || a.process.localeCompare(b.process));

    const dns = (data?.dns ?? []).map((d) => ({ iface: d.iface, servers: (Array.isArray(d.servers) ? d.servers : [d.servers]).map((s) => ({ ip: s, provider: KNOWN_DNS[s] ?? (PRIVATE.test(s) ? 'local' : null) })) }));
    return { listening, connections, dns, hosts: readHosts() };
}

async function flushDns() {
    await ps('Clear-DnsClientCache', { timeoutMs: 15_000 });
    return true;
}

module.exports = { snapshot, parseHosts, flushDns, KNOWN_DNS };
