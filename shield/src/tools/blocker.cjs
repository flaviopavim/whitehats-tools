'use strict';
// Blocks sites in the hosts file (every program, whole domain) and in the Chrome, Edge and Firefox block lists
// (needed for a specific address, and still valid when the browser uses its own DNS).
const fs = require('node:fs');
const path = require('node:path');
const { execFile } = require('node:child_process');

const BEGIN = '# >>> WhiteHats Shield blocked sites';
const END = '# <<< WhiteHats Shield blocked sites';
const CHROMIUM = ['HKLM\\SOFTWARE\\Policies\\Google\\Chrome\\URLBlocklist', 'HKLM\\SOFTWARE\\Policies\\Microsoft\\Edge\\URLBlocklist'];
const FIREFOX = 'HKLM\\SOFTWARE\\Policies\\Mozilla\\Firefox\\WebsiteFilter\\Block';

/** "https://www.Example.com/a/b" -> { host: 'example.com', path: '/a/b' }; null when it is not a site address. */
function normalize(input) {
    let text = String(input ?? '').trim();
    if (!text || /\s/.test(text)) return null;
    if (!/^[a-z][a-z0-9+.-]*:\/\//i.test(text)) text = `http://${text}`;
    let url;
    try { url = new URL(text); } catch { return null; }
    if (!/^https?:$/.test(url.protocol)) return null;
    const host = url.hostname.toLowerCase().replace(/^www\./, '').replace(/\.$/, '');
    if (!/^(?:[a-z0-9_](?:[a-z0-9_-]*[a-z0-9_])?\.)+[a-z][a-z0-9-]*$/.test(host)) return null;
    const rest = (url.pathname + url.search).replace(/\/+$/, '');
    return { host, path: rest };
}
const keyOf = (e) => e.host + e.path;

/** The hosts file text with our block replaced; everything else is kept as it was. */
function hostsWith(text, list) {
    const lines = String(text).split(/\r?\n/);
    const from = lines.indexOf(BEGIN);
    const to = lines.indexOf(END);
    if (from >= 0 && to > from) lines.splice(from, to - from + 1);
    while (lines.length && !lines[lines.length - 1].trim()) lines.pop();
    const hosts = [...new Set(list.filter((e) => !e.path).map((e) => e.host))];
    if (hosts.length) lines.push('', BEGIN, ...hosts.flatMap((h) => [h, `www.${h}`].flatMap((n) => [`0.0.0.0 ${n}`, `:: ${n}`])), END);
    return `${lines.join('\r\n')}\r\n`;
}
const chromiumPattern = (e) => e.host + e.path;
const firefoxPattern = (e) => `*://*.${e.host}${e.path || '/'}*`;

const reg = (args) => new Promise((resolve) => execFile('reg.exe', args, { windowsHide: true }, (err, out) => resolve(err ? null : String(out))));

/** Writes our patterns into a numbered policy list without touching values that other people put there. */
async function writePolicy(key, previous, next) {
    const out = (await reg(['query', key])) ?? '';
    const values = [...out.matchAll(/^\s+(\d+)\s+REG_SZ\s+(.*?)\s*$/gm)].map((m) => ({ name: m[1], data: m[2] }));
    for (const v of values) if (previous.includes(v.data)) await reg(['delete', key, '/v', v.name, '/f']);
    const taken = new Set(values.filter((v) => !previous.includes(v.data)).map((v) => Number(v.name)));
    let n = 1;
    let ok = true;
    for (const data of next) {
        while (taken.has(n)) n += 1;
        taken.add(n);
        ok = (await reg(['add', key, '/v', String(n), '/t', 'REG_SZ', '/d', data, '/f'])) !== null && ok;
    }
    return ok;
}

function createBlocker({ dir, isAdmin }) {
    const store = path.join(dir, 'blocked-sites.json');
    const hostsFile = path.join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'drivers', 'etc', 'hosts');
    const list = () => {
        try { return JSON.parse(fs.readFileSync(store, 'utf8')).filter((e) => e && typeof e.host === 'string'); } catch { return []; }
    };
    async function apply(before, after) {
        if (!(await isAdmin())) return { error: 'admin' };
        try {
            const text = fs.existsSync(hostsFile) ? fs.readFileSync(hostsFile, 'utf8') : '';
            fs.writeFileSync(hostsFile, hostsWith(text, after));
        } catch {
            return { error: 'hosts' }; // antivirus programs often protect this file
        }
        let ok = true;
        for (const key of CHROMIUM) ok = (await writePolicy(key, before.map(chromiumPattern), after.map(chromiumPattern))) && ok;
        ok = (await writePolicy(FIREFOX, before.map(firefoxPattern), after.map(firefoxPattern))) && ok;
        fs.mkdirSync(dir, { recursive: true });
        fs.writeFileSync(store, JSON.stringify(after));
        execFile('ipconfig.exe', ['/flushdns'], { windowsHide: true }, () => undefined);
        return ok ? { list: after } : { error: 'browsers', list: after };
    }
    return {
        list,
        async add(input) {
            const entry = normalize(input);
            if (!entry) return { error: 'invalid' };
            const before = list();
            return apply(before, [...before.filter((e) => keyOf(e) !== keyOf(entry)), entry]);
        },
        async remove(key) {
            const before = list();
            return apply(before, before.filter((e) => keyOf(e) !== String(key)));
        },
    };
}

module.exports = { createBlocker, normalize, hostsWith, chromiumPattern, firefoxPattern };
