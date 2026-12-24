'use strict';
// Everyday network tools: ping/trace/DNS, devices on the local network, service ports of one device, Wake on LAN and
// the computer inventory. Scans are limited to private addresses on purpose.
const net = require('node:net');
const dns = require('node:dns').promises;
const dgram = require('node:dgram');
const os = require('node:os');
const { spawn, execFile } = require('node:child_process');
const { ps, psJson } = require('./ps.cjs');

const PORTS = [[21, 'FTP'], [22, 'SSH'], [23, 'Telnet'], [25, 'SMTP'], [53, 'DNS'], [80, 'HTTP'], [110, 'POP3'], [135, 'RPC'], [139, 'NetBIOS'], [143, 'IMAP'], [443, 'HTTPS'], [445, 'SMB'], [515, 'Printer'], [554, 'RTSP (cameras)'], [631, 'IPP printer'], [993, 'IMAPS'], [995, 'POP3S'], [1433, 'SQL Server'], [1883, 'MQTT'], [3306, 'MySQL'], [3389, 'Remote Desktop'], [5000, 'UPnP / web'], [5432, 'PostgreSQL'], [5900, 'VNC'], [6379, 'Redis'], [8000, 'Web'], [8080, 'Web / proxy'], [8443, 'HTTPS alt'], [9100, 'Printer raw'], [27017, 'MongoDB']];

/** Loopback, private and link-local IPv4. */
function isLocal(ip) {
    if (net.isIP(ip) !== 4) return false;
    const [a, b] = ip.split('.').map(Number);
    return a === 127 || a === 10 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168) || (a === 169 && b === 254);
}
/** A host name or address that is safe to put on the command line of ping/tracert/nslookup. */
const validTarget = (t) => typeof t === 'string' && t.length <= 253 && /^[A-Za-z0-9_:][A-Za-z0-9_.:-]*$/.test(t);

/** "AA:BB:CC:DD:EE:FF" (or with '-') to the 102-byte magic packet, or null. */
function magicPacket(mac) {
    const hex = String(mac ?? '').replace(/[:\- ]/g, '');
    if (!/^[0-9a-f]{12}$/i.test(hex)) return null;
    return Buffer.concat([Buffer.alloc(6, 0xff), ...Array(16).fill(Buffer.from(hex, 'hex'))]);
}

const DIAG = { ping: (t) => `PING.EXE -n 5 ${t}`, trace: (t) => `TRACERT.EXE -w 1500 ${t}`, dns: (t) => `nslookup.exe ${t}`, config: () => 'ipconfig.exe /all' };

function portOpen(ip, port) {
    return new Promise((resolve) => {
        const s = net.connect({ host: ip, port });
        const end = (open) => { s.destroy(); resolve(open); };
        s.setTimeout(600, () => end(false));
        s.once('connect', () => end(true));
        s.once('error', () => end(false));
    });
}

/** Sends one datagram from a given local address (all of them when not broadcasting). */
function send(packet, port, to, from) {
    return new Promise((resolve) => {
        const s = dgram.createSocket('udp4');
        const end = (ok) => { s.close(); resolve(ok); };
        s.once('error', () => end(false));
        s.bind(0, from, () => { s.setBroadcast(true); s.send(packet, port, to, (err) => end(!err)); });
    });
}

const localAddresses = () => Object.values(os.networkInterfaces()).flat().filter((i) => i.family === 'IPv4' && !i.internal && isLocal(i.address));

function createNetTools() {
    // ── Diagnostics: the window polls the output while the Windows command runs ──
    let job = null;
    let output = '';
    function start(kind, target) {
        const t = String(target ?? '').trim();
        if (!DIAG[kind] || (kind !== 'config' && !validTarget(t))) return { error: 'target' };
        stop();
        output = '';
        const child = spawn('cmd.exe', ['/d', '/c', `chcp 65001>nul & ${DIAG[kind](t)}`], { windowsHide: true });
        const add = (chunk) => { if (job === child) output = (output + chunk).slice(-200_000); };
        for (const stream of [child.stdout, child.stderr]) { stream.setEncoding('utf8'); stream.on('data', add); }
        child.on('close', () => { if (job === child) job = null; });
        child.on('error', () => { if (job === child) job = null; });
        job = child;
        return { ok: true };
    }
    function stop() {
        if (job?.pid) execFile('taskkill.exe', ['/T', '/F', '/PID', String(job.pid)], { windowsHide: true }, () => {});
        job = null;
        return true;
    }
    const read = () => ({ text: output, running: job !== null });

    // ── Devices: a datagram to every address of the /24 makes Windows resolve its MAC, even if it ignores ping ──
    async function devices() {
        const mine = localAddresses();
        const sends = [];
        for (const { address } of mine) {
            const base = address.slice(0, address.lastIndexOf('.') + 1);
            for (let i = 1; i < 255; i++) sends.push(send(Buffer.alloc(1), 9, base + i, address));
        }
        await Promise.all(sends);
        await new Promise((r) => setTimeout(r, 3500));
        const rows = await psJson("Get-NetNeighbor -AddressFamily IPv4 | Where-Object { $_.State -in 'Reachable','Stale','Delay','Probe','Permanent' } | ForEach-Object { @{ip=[string]$_.IPAddress;mac=[string]$_.LinkLayerAddress} } | ConvertTo-Json -Compress", { asArray: true });
        const found = new Map();
        for (const r of rows) {
            const mac = String(r.mac).toUpperCase().replace(/-/g, ':');
            // neither empty, broadcast nor multicast
            if (!isLocal(r.ip) || mac === '00:00:00:00:00:00' || mac === 'FF:FF:FF:FF:FF:FF' || parseInt(mac.slice(0, 2), 16) & 1) continue;
            if (mine.some((m) => r.ip.startsWith(m.address.slice(0, m.address.lastIndexOf('.') + 1)))) found.set(r.ip, mac);
        }
        for (const m of mine) found.set(m.address, m.mac.toUpperCase());
        const list = await Promise.all([...found].map(async ([ip, mac]) => {
            const name = await Promise.race([dns.lookupService(ip, 0).then((x) => (x.hostname === ip ? '' : x.hostname)).catch(() => ''), new Promise((r) => setTimeout(() => r(''), 3000))]);
            return { ip, mac, name };
        }));
        return list.sort((a, b) => a.ip.localeCompare(b.ip, undefined, { numeric: true }));
    }

    async function openPorts(host) {
        const t = String(host ?? '').trim();
        if (!validTarget(t)) return { error: 'target' };
        const ip = await dns.lookup(t, 4).then((x) => x.address).catch(() => null);
        if (!ip) return { error: 'target' };
        if (!isLocal(ip)) return { error: 'public' };
        const open = await Promise.all(PORTS.map(([port]) => portOpen(ip, port)));
        return { ports: PORTS.filter((_, i) => open[i]).map(([port, service]) => ({ port, service })) };
    }

    async function wake(mac) {
        const packet = magicPacket(mac);
        if (!packet) return false;
        const sends = localAddresses().map(({ address }) => send(packet, 9, address.replace(/\d+$/, '255'), address));
        sends.push(send(packet, 9, '255.255.255.255'));
        return (await Promise.all(sends)).some(Boolean);
    }

    const inventory = () => ps("$o=Get-CimInstance Win32_OperatingSystem;$c=Get-CimInstance Win32_ComputerSystem;$b=Get-CimInstance Win32_BIOS;"
        + "'Computer: '+$env:COMPUTERNAME;'Maker / model: '+$c.Manufacturer+' '+$c.Model;'Serial number: '+$b.SerialNumber;'BIOS: '+$b.SMBIOSBIOSVersion;"
        + "'Windows: '+$o.Caption+' '+$o.Version+' '+$o.OSArchitecture;'Installed on: '+$o.InstallDate;'Running since: '+$o.LastBootUpTime;"
        + "'Processor: '+(Get-CimInstance Win32_Processor).Name;'Memory: '+[math]::Round($c.TotalPhysicalMemory/1GB,1)+' GB';"
        + "'';'Video:';Get-CimInstance Win32_VideoController|%{'  '+$_.Name};"
        + "'';'Disks:';Get-CimInstance Win32_DiskDrive|%{'  '+$_.Model+' - '+[math]::Round($_.Size/1GB)+' GB'};"
        + "'';'Drives:';Get-CimInstance Win32_LogicalDisk|%{'  '+$_.DeviceID+' '+$_.FileSystem+' '+[math]::Round($_.FreeSpace/1GB)+' GB free of '+[math]::Round($_.Size/1GB)+' GB'};"
        + "'';'Network adapters:';Get-CimInstance Win32_NetworkAdapterConfiguration -Filter 'IPEnabled=true'|%{'  '+$_.Description+' | '+($_.IPAddress -join ', ')+' | '+$_.MACAddress}", { timeoutMs: 90_000 });

    return { start, stop, read, devices, openPorts, wake, inventory };
}

module.exports = { createNetTools, isLocal, validTarget, magicPacket };
