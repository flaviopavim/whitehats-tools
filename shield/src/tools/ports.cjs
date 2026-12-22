'use strict';
// Every open port of this PC, who owns it, and Windows Firewall rules to block or unblock incoming connections.
const net = require('node:net');
const { execFile } = require('node:child_process');
const { psJson } = require('./ps.cjs');

const PREFIX = 'WhiteHats Shield';
const SCRIPT = String.raw`
$p=@{}; Get-Process | ForEach-Object { $p[[int]$_.Id]=$_ }
$s=@{}; Get-CimInstance Win32_Service -Filter "State='Running'" | ForEach-Object { $s[[int]$_.ProcessId]+=,[string]$_.DisplayName }
$rows=@(Get-NetTCPConnection -State Listen | ForEach-Object { @{proto='TCP';port=[int]$_.LocalPort;addr=[string]$_.LocalAddress;pid=[int]$_.OwningProcess} })
$rows+=@(Get-NetUDPEndpoint | ForEach-Object { @{proto='UDP';port=[int]$_.LocalPort;addr=[string]$_.LocalAddress;pid=[int]$_.OwningProcess} })
foreach($r in $rows){ $r.process=[string]$p[$r.pid].ProcessName; $r.path=[string]$p[$r.pid].Path; $r.services=@($s[$r.pid] | Select-Object -First 4) }
$rules=@(Get-NetFirewallRule -DisplayName 'WhiteHats Shield *' -ErrorAction SilentlyContinue | ForEach-Object { [string]$_.DisplayName })
@{rows=$rows;rules=$rules} | ConvertTo-Json -Compress -Depth 4
`;

// port -> [usual service, what can go wrong when it is blocked]
const KNOWN = {
    21: ['FTP'], 22: ['SSH'], 23: ['Telnet'], 25: ['SMTP'], 53: ['DNS'], 67: ['DHCP'], 68: ['DHCP', 'network'], 80: ['HTTP'], 123: ['Time sync'], 135: ['Windows RPC'], 137: ['NetBIOS'], 138: ['NetBIOS'], 139: ['NetBIOS'],
    443: ['HTTPS'], 445: ['File sharing (SMB)'], 500: ['VPN (IKE)'], 631: ['Printing'], 1433: ['SQL Server'], 1900: ['Device discovery (SSDP)'], 3306: ['MySQL'], 3389: ['Remote Desktop'], 4500: ['VPN'], 5040: ['Windows'],
    5353: ['mDNS discovery'], 5355: ['LLMNR'], 5357: ['Network discovery'], 5432: ['PostgreSQL'], 5900: ['VNC'], 5985: ['Remote management'], 6379: ['Redis'], 7680: ['Windows Update sharing'], 8080: ['Web / proxy'], 27017: ['MongoDB'],
};

const valid = (proto, port) => (proto === 'TCP' || proto === 'UDP') && Number.isInteger(port) && port >= 1 && port <= 65535;
const ruleName = (proto, port) => `${PREFIX} ${proto} ${port}`;
function parseRule(name) {
    const m = /^WhiteHats Shield (TCP|UDP) (\d{1,5})$/.exec(String(name));
    return m ? { proto: m[1], port: Number(m[2]) } : null;
}

/** An address or a range ("10.0.0.5", "10.0.0.0/24"). Loopback and huge ranges are refused. */
function validAddress(value) {
    const [ip, bits, extra] = String(value ?? '').trim().toLowerCase().split('/');
    const family = net.isIP(ip);
    if (!family || extra !== undefined || ip.includes('%')) return null;
    if (/^(127\.|0\.|::1$|::$)/.test(ip)) return null;
    if (bits === undefined) return ip;
    const n = Number(bits);
    return /^\d{1,3}$/.test(bits) && n >= (family === 4 ? 8 : 16) && n <= (family === 4 ? 32 : 128) ? `${ip}/${n}` : null;
}
const addressRule = (address) => `${PREFIX} IP ${address}`;

/** One line per protocol and port. reachable = listening beyond this computer. */
function group(rows, rules) {
    const blocked = new Set(rules.filter(Boolean));
    const map = new Map();
    for (const r of rows) {
        const key = `${r.proto} ${r.port}`;
        const cur = map.get(key) ?? { proto: r.proto, port: r.port, pid: r.pid, process: r.process || (r.pid === 4 ? 'System' : `pid ${r.pid}`), path: r.path || null, services: (r.services ?? []).filter(Boolean), reachable: false };
        cur.reachable = cur.reachable || !/^(127\.|::1$)/.test(r.addr);
        map.set(key, cur);
    }
    for (const name of blocked) {
        const rule = parseRule(name);
        if (rule && !map.has(`${rule.proto} ${rule.port}`)) map.set(`${rule.proto} ${rule.port}`, { ...rule, pid: 0, process: null, path: null, services: [], reachable: false });
    }
    return [...map.values()]
        .map((p) => ({ ...p, usual: KNOWN[p.port]?.[0] ?? null, blocked: blocked.has(ruleName(p.proto, p.port)) }))
        .sort((a, b) => Number(b.blocked) - Number(a.blocked) || Number(b.reachable) - Number(a.reachable) || a.port - b.port);
}

const netsh = (args) => new Promise((resolve) => execFile('netsh.exe', ['advfirewall', 'firewall', ...args], { windowsHide: true }, (err) => resolve(!err)));

function createPorts({ isAdmin }) {
    const list = async () => {
        const data = await psJson(SCRIPT, { timeoutMs: 90_000 });
        const arr = (v) => (Array.isArray(v) ? v : v ? [v] : []);
        return group(arr(data?.rows), arr(data?.rules));
    };
    async function change(proto, port, block) {
        const p = String(proto).toUpperCase();
        const n = Number(port);
        if (!valid(p, n)) return { error: 'invalid' };
        if (!(await isAdmin())) return { error: 'admin' };
        const name = `name=${ruleName(p, n)}`;
        await netsh(['delete', 'rule', name]); // never two rules for the same port
        if (!block) return { ok: true };
        return (await netsh(['add', 'rule', name, 'dir=in', 'action=block', `protocol=${p}`, `localport=${n}`])) ? { ok: true } : { error: 'firewall' };
    }
    const blockedAddresses = async () => {
        const data = await psJson("@{rules=@(Get-NetFirewallRule -DisplayName 'WhiteHats Shield IP *' -ErrorAction SilentlyContinue|%{[string]$_.DisplayName})}|ConvertTo-Json -Compress", { timeoutMs: 60_000 });
        return [...new Set([data?.rules ?? []].flat().map((n) => String(n).slice(addressRule('').length)).filter(Boolean))].sort();
    };
    async function changeAddress(value, block) {
        const address = validAddress(value);
        if (!address) return { error: 'invalid' };
        if (!(await isAdmin())) return { error: 'admin' };
        const name = `name=${addressRule(address)}`;
        await netsh(['delete', 'rule', name]);
        if (!block) return { ok: true };
        let ok = true;
        for (const dir of ['in', 'out']) ok = (await netsh(['add', 'rule', name, `dir=${dir}`, 'action=block', `remoteip=${address}`])) && ok;
        return ok ? { ok: true } : { error: 'firewall' };
    }
    return { blockedAddresses, blockAddress: (a) => changeAddress(a, true), unblockAddress: (a) => changeAddress(a, false), list, block: (proto, port) => change(proto, port, true), unblock: (proto, port) => change(proto, port, false) };
}

module.exports = { createPorts, group, parseRule, valid, validAddress };
