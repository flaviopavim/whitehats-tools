'use strict';
/**
 Looks inside ZIP, JAR and ISO files without extracting anything to disk: each entry is read into memory
 (only its beginning) and goes through the same rules as an ordinary file. Everything is bounded, so that a
 "zip bomb" or a damaged file cannot exhaust memory or time.
 * Not covered: RAR, 7z, UDF-only disc images and the content of password protected entries (their names are checked).
 */
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');
const { analyze, parsePE, EXEC_EXT, SCRIPT_EXT, SCANNABLE_EXT } = require('./av-rules.cjs');

const ARCHIVE_EXT = new Set(['.zip', '.jar', '.iso', '.img']);
const MAX_ENTRIES = 600;
const ENTRY_BYTES = 4 * 1024 * 1024;      // how much of each entry is analyzed
const BUDGET = 96 * 1024 * 1024;          // decompressed bytes per archive, nested ones included
const NESTED_BYTES = 24 * 1024 * 1024;    // a zip inside a zip is opened up to this size

const extOf = (name) => path.extname(name).toLowerCase();
const risky = (name) => EXEC_EXT.has(extOf(name)) || SCRIPT_EXT.has(extOf(name)) || extOf(name) === '.lnk';

/** Reader over an open file or a Buffer: read(offset, length) → Buffer (shorter at the end). */
const bufferReader = (buf) => ({ size: buf.length, read: async (off, len) => buf.subarray(off, off + len) });
const fileReader = (fh, size) => ({
    size,
    read: async (off, len) => {
        const b = Buffer.alloc(Math.max(0, Math.min(len, size - off)));
        const { bytesRead } = await fh.read(b, 0, b.length, off);
        return b.subarray(0, bytesRead);
    },
});

/** Inflates only the first `limit` bytes of a deflate stream. */
function inflateHead(data, limit) {
    return new Promise((resolve) => {
        const z = zlib.createInflateRaw({ finishFlush: zlib.constants.Z_SYNC_FLUSH });
        const out = [];
        let n = 0;
        const done = () => resolve(Buffer.concat(out).subarray(0, limit));
        z.on('data', (c) => { out.push(c); n += c.length; if (n >= limit) { z.destroy(); done(); } });
        z.on('end', done);
        z.on('error', done);
        z.end(data);
    });
}

async function zipEntries(r) {
    const tailLen = Math.min(r.size, 65557);
    const tail = await r.read(r.size - tailLen, tailLen);
    const eocd = tail.lastIndexOf(Buffer.from('PK\x05\x06', 'latin1'));
    if (eocd < 0 || eocd + 22 > tail.length) return [];
    const cdSize = tail.readUInt32LE(eocd + 12);
    const cd = await r.read(tail.readUInt32LE(eocd + 16), Math.min(cdSize, 4 * 1024 * 1024));
    const out = [];
    for (let p = 0; p + 46 <= cd.length && cd.readUInt32LE(p) === 0x02014b50 && out.length < MAX_ENTRIES;) {
        const flags = cd.readUInt16LE(p + 8);
        const method = cd.readUInt16LE(p + 10);
        const csize = cd.readUInt32LE(p + 20);
        const size = cd.readUInt32LE(p + 24);
        const nameLen = cd.readUInt16LE(p + 28);
        const local = cd.readUInt32LE(p + 42);
        const name = cd.toString(flags & 0x800 ? 'utf8' : 'latin1', p + 46, p + 46 + nameLen);
        p += 46 + nameLen + cd.readUInt16LE(p + 30) + cd.readUInt16LE(p + 32);
        if (name.endsWith('/')) continue;
        out.push({
            name, size, encrypted: Boolean(flags & 1),
            async head(limit) {
                const h = await r.read(local, 30);
                if (h.length < 30 || h.readUInt32LE(0) !== 0x04034b50) return Buffer.alloc(0);
                const at = local + 30 + h.readUInt16LE(26) + h.readUInt16LE(28);
                const data = await r.read(at, Math.min(csize, limit));
                if (method === 0) return data;
                return method === 8 ? inflateHead(data, limit) : Buffer.alloc(0);
            },
        });
    }
    return out;
}

/** ISO 9660, preferring the Joliet tree (long Unicode names). */
async function isoEntries(r) {
    const SECTOR = 2048;
    let root = null;
    let joliet = false;
    for (let i = 16; i < 32; i++) {
        const d = await r.read(i * SECTOR, SECTOR);
        if (d.length < SECTOR || d.toString('latin1', 1, 6) !== 'CD001' || d[0] === 255) break;
        const isJoliet = d[0] === 2 && d[88] === 0x25 && d[89] === 0x2f;
        if (d[0] === 1 || isJoliet) { root = d.subarray(156, 190); joliet = isJoliet; }
        if (isJoliet) break;
    }
    if (!root) return [];
    const out = [];
    const seen = new Set();
    const dirs = [{ lba: root.readUInt32LE(2), len: root.readUInt32LE(10), prefix: '', depth: 0 }];
    while (dirs.length && out.length < MAX_ENTRIES) {
        const dir = dirs.shift();
        if (seen.has(dir.lba) || dir.depth > 8) continue;
        seen.add(dir.lba);
        const data = await r.read(dir.lba * SECTOR, Math.min(dir.len, 1024 * 1024));
        for (let p = 0; p < data.length && out.length < MAX_ENTRIES;) {
            const len = data[p];
            if (!len) { p = (Math.floor(p / SECTOR) + 1) * SECTOR; continue; }
            if (len < 34 || p + len > data.length) break;
            const lba = data.readUInt32LE(p + 2);
            const size = data.readUInt32LE(p + 10);
            const flags = data[p + 25];
            const raw = data.subarray(p + 33, p + 33 + data[p + 32]);
            p += len;
            if (raw.length === 1 && raw[0] <= 1) continue; // "." and ".."
            const name = (joliet ? Buffer.from(raw.subarray(0, raw.length & ~1)).swap16().toString('utf16le') : raw.toString('latin1')).replace(/;\d+$/, '').replace(/\.$/, '');
            if (flags & 2) dirs.push({ lba, len: size, prefix: `${dir.prefix}${name}/`, depth: dir.depth + 1 });
            else out.push({ name: dir.prefix + name, size, encrypted: false, hidden: Boolean(flags & 1), head: (limit) => r.read(lba * SECTOR, Math.min(size, limit)) });
        }
    }
    return out;
}

/** A signature cannot be verified without extracting the file, so one that is present only softens the API heuristics. */
function softenSigned(result, buf) {
    if (!result.pe || !parsePE(buf)) return result;
    const pe = buf.readUInt32LE(0x3c);
    const dir = pe + 24 + (buf.readUInt16LE(pe + 24) === 0x20b ? 112 : 96) + 32;
    if (dir + 8 > buf.length || !buf.readUInt32LE(dir + 4)) return result;
    const findings = result.findings.map((f) => (f.id.startsWith('pe_') ? { ...f, score: Math.round(f.score / 2) } : f));
    return { ...result, findings, score: Math.min(100, findings.reduce((s, f) => s + f.score, 0)) };
}

async function inspectEntries(r, label, isDisc, depth, budget) {
    const entries = isDisc ? await isoEntries(r) : await zipEntries(r);
    let worst = { score: 0, findings: [] };
    const extra = new Map(); // archive level findings, once each
    for (const e of entries) {
        const shown = label ? `${label} › ${e.name}` : e.name;
        const lower = e.name.toLowerCase();
        if (e.encrypted && risky(lower)) extra.set('arc_encrypted', { id: 'arc_encrypted', score: 35, text: 'Password protected archive carrying a program or script (hides it from antivirus)', in: shown });
        if (isDisc && entries.length <= 12 && (extOf(lower) === '.lnk' || SCRIPT_EXT.has(extOf(lower)))) extra.set('iso_launcher', { id: 'iso_launcher', score: 30, text: 'Disc image carrying a shortcut or script (common way to deliver malware)', in: shown });
        const nested = depth < 1 && ARCHIVE_EXT.has(extOf(lower)) && !e.encrypted && e.size <= NESTED_BYTES;
        const worth = SCANNABLE_EXT.has(extOf(lower)) || e.size <= 256 || nested;
        const virtual = `C:\\Users\\_\\Downloads\\${e.name.replace(/\//g, '\\')}`; // archives arrive as downloads
        let buf = Buffer.alloc(0);
        if (worth && !e.encrypted && budget.left > 0) {
            buf = await e.head(Math.min(nested ? NESTED_BYTES : ENTRY_BYTES, budget.left)).catch(() => Buffer.alloc(0));
            budget.left -= buf.length;
        }
        let res;
        if (nested && buf.length) {
            const inner = await inspectEntries(bufferReader(buf), shown, /\.(?:iso|img)$/.test(lower), depth + 1, budget);
            res = { score: inner.score, findings: inner.findings };
        } else {
            const a = softenSigned(analyze(virtual, buf, e.size), buf);
            res = { score: a.score, findings: a.findings.map((f) => ({ ...f, in: shown })) };
        }
        if (res.score > worst.score) worst = res;
    }
    const findings = [...worst.findings, ...extra.values()];
    return { score: Math.min(100, findings.reduce((s, f) => s + f.score, 0)), findings, entries: entries.length };
}

/** Analyzes an archive on disk. Returns the same shape as av-rules analyze(), for the worst entry inside. */
async function analyzeArchive(file, size) {
    const fh = await fs.promises.open(file, 'r');
    try {
        const res = await inspectEntries(fileReader(fh, size), '', /\.(?:iso|img)$/i.test(file), 0, { left: BUDGET });
        const verdict = res.score >= 70 ? 'malicious' : res.score >= 30 ? 'suspicious' : 'clean';
        return { score: res.score, verdict, findings: res.findings, kind: 'archive', entries: res.entries };
    } finally {
        await fh.close();
    }
}

module.exports = { analyzeArchive, ARCHIVE_EXT, risky };
