'use strict';
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { locale, catalogs } = require('../i18n.cjs');
const { Transform } = require('node:stream');
const { pipeline } = require('node:stream/promises');
const { analyze, analyzeName, SCANNABLE_EXT } = require('./av-rules.cjs');
const { analyzeArchive, ARCHIVE_EXT } = require('./archive.cjs');
const { isSystemPath } = require('./syscheck.cjs');
const { psJson, ps, q } = require('./ps.cjs');
const { jsonStore } = require('../store.cjs');

const HEAD_BYTES = 6 * 1024 * 1024;
const MAX_SCAN_SIZE = 512 * 1024 * 1024;
const MAX_ARCHIVE_SIZE = 8 * 1024 * 1024 * 1024; // only the parts needed are read
const SKIP_DIRS = new Set(['node_modules', '.git', '$recycle.bin', 'system volume information', 'windowsapps', 'winsxs', '.vs']);
const QUAR_KEY = 0x5a;
const verdictOf = (score) => (score >= 70 ? 'malicious' : score >= 30 ? 'suspicious' : 'clean');

/** "Quick scan" folders: where user-level malware usually lands. */
function quickTargets() {
    const home = os.homedir();
    const e = (n) => process.env[n] ?? '';
    return [
        path.join(home, 'Downloads'), path.join(home, 'Desktop'), os.tmpdir(),
        path.join(e('APPDATA'), 'Microsoft', 'Windows', 'Start Menu', 'Programs', 'Startup'),
        path.join(e('ProgramData'), 'Microsoft', 'Windows', 'Start Menu', 'Programs', 'Startup'),
        e('APPDATA'), e('PUBLIC') || 'C:\\Users\\Public',
    ].filter((p, i, a) => p && a.indexOf(p) === i && fs.existsSync(p));
}

/** "Full scan" folders: user profile + ProgramData + Public. */
function fullTargets() {
    const e = (n) => process.env[n] ?? '';
    return [os.homedir(), e('ProgramData'), e('PUBLIC')].filter((p, i, a) => p && a.indexOf(p) === i && fs.existsSync(p));
}

const xor = () => new Transform({ transform(chunk, _enc, cb) { for (let i = 0; i < chunk.length; i++) chunk[i] ^= QUAR_KEY; cb(null, chunk); } });

async function* walk(root, isCancelled) {
    const stack = [root];
    while (stack.length) {
        if (isCancelled()) return;
        const dir = stack.pop();
        let entries;
        try {
            entries = await fs.promises.readdir(dir, { withFileTypes: true });
        } catch {
            continue;
        }
        for (const ent of entries) {
            const full = path.join(dir, ent.name);
            if (ent.isSymbolicLink()) continue;
            if (ent.isDirectory()) {
                if (!SKIP_DIRS.has(ent.name.toLowerCase())) stack.push(full);
            } else if (ent.isFile()) {
                yield full;
            }
        }
    }
}

async function readHead(file, size) {
    const fh = await fs.promises.open(file, 'r');
    try {
        const len = Math.min(size, HEAD_BYTES);
        const buf = Buffer.alloc(len);
        const { bytesRead } = await fh.read(buf, 0, len, 0);
        return buf.subarray(0, bytesRead);
    } finally {
        await fh.close();
    }
}

function sha256File(file) {
    return new Promise((resolve, reject) => {
        const h = crypto.createHash('sha256');
        fs.createReadStream(file).on('data', (c) => h.update(c)).on('error', reject).on('end', () => resolve(h.digest('hex')));
    });
}

const dateOf = (v) => {
    if (typeof v === 'string') {
        const m = v.match(/\/Date\((\d+)\)\//);
        return m ? Number(m[1]) : Date.parse(v) || null;
    }
    return null;
};

/** Authenticode signature of several files at once. Returns Map(path → { status, publisher }). */
async function signatures(files) {
    const map = new Map();
    if (!files.length) return map;
    try {
        const rows = await psJson(`@(${files.map(q).join(',')})|%{$s=Get-AuthenticodeSignature -LiteralPath $_;[pscustomobject]@{p=$_;s=[string]$s.Status;n=$s.SignerCertificate.Subject}}|ConvertTo-Json -Compress`, { timeoutMs: 120_000, asArray: true });
        for (const r of rows) map.set(r.p, { status: r.s, publisher: (String(r.n ?? '').match(/CN=("[^"]+"|[^,]+)/)?.[1] ?? '').replace(/"/g, '') });
    } catch {
        /* no verifiable signature */
    }
    return map;
}

function createAv({ dir, getVtKey, onEvent }) {
    const quarStore = jsonStore(path.join(dir, 'quarantine.json'));
    const quarDir = path.join(dir, 'quarantine');
    let quarantine = quarStore.load() ?? [];
    let current = null;
    let lastResults = new Map(); // id → item (the UI only sends ids back, never paths)
    let seq = 0;
    const saveQuar = () => quarStore.save(quarantine);
    // Files the user marked as trusted, by content (SHA-256): a changed file is analyzed and reported again.
    const trustStore = jsonStore(path.join(dir, 'trusted.json'));
    let trusted = trustStore.load() ?? [];
    const isTrusted = (sha) => Boolean(sha) && trusted.some((t) => t.sha256 === sha);

    async function inspect(file) {
        let st;
        try {
            st = await fs.promises.stat(file);
        } catch {
            return null;
        }
        const ext = path.extname(file).toLowerCase();
        if (ARCHIVE_EXT.has(ext) && ext !== '.jar') {
            if (st.size === 0 || st.size > MAX_ARCHIVE_SIZE) return null;
            try {
                const r = await analyzeArchive(file, st.size);
                const named = analyzeName(file).findings;
                const score = Math.min(100, r.score + named.reduce((s, f) => s + f.score, 0));
                return { ...r, findings: [...named, ...r.findings], score, verdict: verdictOf(score), size: st.size, mtime: st.mtimeMs };
            } catch {
                return null; // unreadable or damaged archive
            }
        }
        const worth = SCANNABLE_EXT.has(ext) || st.size <= 256 || analyzeName(file).findings.length > 0;
        if (!worth || st.size > MAX_SCAN_SIZE || st.size === 0) return null;
        let buf;
        try {
            buf = await readHead(file, st.size);
        } catch {
            return null;
        }
        return { ...analyze(file, buf, st.size), size: st.size, mtime: st.mtimeMs };
    }

    /** Suspicious executable + valid digital signature = lowers the verdict; tampered signature = raises it. */
    async function refine(items) {
        const exe = items.filter((i) => ['exe', 'dll'].includes(i.kind) && i.score >= 15).map((i) => i.file);
        if (!exe.length) return;
        const sigs = await signatures(exe.slice(0, 200));
        for (const it of items) {
            const sig = sigs.get(it.file);
            if (!sig) continue;
            it.signature = sig;
            if (sig.status === 'Valid') {
                it.findings.push({ id: 'signed', score: -60, text: `Valid digital signature${sig.publisher ? ` (${sig.publisher})` : ''}` });
                it.score = Math.max(0, it.findings.reduce((s, f) => s + f.score, 0));
            } else if (sig.status === 'HashMismatch') {
                it.findings.push({ id: 'sig_tampered', score: 50, text: 'Invalid digital signature: the file was changed after signing' });
                it.score = Math.min(100, it.findings.reduce((s, f) => s + f.score, 0));
            }
            it.verdict = verdictOf(it.score);
        }
    }

    const findingText = (f) => {
        let text = (locale() === 'pt' && catalogs.pt[`finding.${f.id}`]) || f.text;
        if (locale() === 'pt' && f.detail) text += `: ${f.detail}`;
        return f.in ? `${f.in} — ${text}` : text;
    };
    const publicItem = (id, it) => ({ id, name: path.basename(it.file), dir: path.dirname(it.file), score: it.score, verdict: it.verdict, kind: it.kind, size: it.size, locked: Boolean(it.locked), findings: it.findings.map((f) => ({ ...f, text: findingText(f) })), signature: it.signature ?? null, sha256: it.sha256 ?? null });

    async function scan({ targets, files }) {
        if (current) throw new Error('already_running');
        const state = { cancelled: false };
        current = state;
        const started = Date.now();
        const found = [];
        let scanned = 0;
        let lastEmit = 0;
        const emit = (extra = {}, force = false) => {
            if (!force && Date.now() - lastEmit < 150) return;
            lastEmit = Date.now();
            onEvent({ type: 'progress', scanned, threats: found.length, ...extra });
        };
        try {
            const sources = (targets ?? []).map((t) => walk(t, () => state.cancelled));
            if (files?.length) sources.push((async function* () { yield* files; })());
            for (const src of sources) {
                for await (const file of src) {
                    if (state.cancelled) break;
                    scanned += 1;
                    emit({ current: file });
                    const r = await inspect(file);
                    if (r && r.score >= 30) found.push({ file, ...r });
                }
            }
            emit({ current: '', phase: 'verify' }, true);
            await refine(found);
            for (const f of found) f.sha256 = await sha256File(f.file).catch(() => null);
            const threats = found.filter((f) => f.score >= 30 && !isTrusted(f.sha256)).sort((a, b) => b.score - a.score);
            lastResults = new Map();
            const out = threats.map((it) => {
                const id = `t${++seq}`;
                lastResults.set(id, it);
                return publicItem(id, it);
            });
            return { cancelled: state.cancelled, scanned, ms: Date.now() - started, threats: out, trusted: found.filter((f) => isTrusted(f.sha256)).length };
        } finally {
            current = null;
        }
    }

    async function vtLookup(sha256) {
        const key = getVtKey();
        if (!key) return { error: 'no_key' };
        if (!/^[0-9a-f]{64}$/i.test(sha256)) return { error: 'bad_hash' };
        const res = await fetch(`https://www.virustotal.com/api/v3/files/${sha256}`, { headers: { 'x-apikey': key }, signal: AbortSignal.timeout(15_000) });
        if (res.status === 404) return { known: false };
        if (res.status === 401 || res.status === 403) return { error: 'bad_key' };
        if (res.status === 429) return { error: 'rate_limit' };
        if (!res.ok) return { error: `http_${res.status}` };
        const attr = (await res.json())?.data?.attributes ?? {};
        const s = attr.last_analysis_stats ?? {};
        return { known: true, malicious: s.malicious ?? 0, suspicious: s.suspicious ?? 0, harmless: s.harmless ?? 0, undetected: s.undetected ?? 0, name: attr.meaningful_name ?? null, link: `https://www.virustotal.com/gui/file/${sha256}` };
    }

    async function quarantineFile(it) {
        await fs.promises.mkdir(quarDir, { recursive: true });
        const id = crypto.randomUUID();
        const dest = path.join(quarDir, `${id}.whq`);
        await pipeline(fs.createReadStream(it.file), xor(), fs.createWriteStream(dest, { mode: 0o600 }));
        try {
            await fs.promises.unlink(it.file);
        } catch (e) {
            await fs.promises.unlink(dest).catch(() => undefined);
            throw e; // could not remove the original (in use?): do not pretend it was isolated
        }
        const entry = { id, original: it.file, size: it.size, sha256: it.sha256 ?? null, reason: it.findings.map((f) => f.id).join(','), at: Date.now() };
        quarantine.push(entry);
        saveQuar();
        return entry;
    }

    return {
        quickTargets, fullTargets, scan, inspect, vtLookup, sha256File, quarantineFile,
        cancel() { if (current) current.cancelled = true; },
        /** Quarantines a file the app already knows (finished download) even without a local finding, e.g. when moderation flagged it as malicious. */
        async quarantinePath(file, reason = 'community') {
            const st = await fs.promises.stat(file);
            const entry = await quarantineFile({ file, size: st.size, sha256: await sha256File(file).catch(() => null), findings: [{ id: reason }] });
            return { ok: true, id: entry.id };
        },
        isRunning: () => Boolean(current),
        /** Analyzes a single file (with signature) and records it for later actions by id. */
        async scanOne(file) {
            const r = await inspect(file);
            if (!r) return null;
            const it = { file, ...r };
            await refine([it]);
            it.sha256 = await sha256File(file).catch(() => null);
            if (isTrusted(it.sha256)) return null;
            const id = `t${++seq}`;
            lastResults.set(id, it);
            return publicItem(id, it);
        },
        /** Quarantines items (by id from the last result). Acts only on files the scan itself found. */
        async quarantineIds(ids) {
            const done = [];
            const failed = [];
            for (const id of ids) {
                const it = lastResults.get(id);
                if (!it) { failed.push({ id, error: 'unknown' }); continue; }
                if (it.locked) { failed.push({ id, error: 'system_file' }); continue; }
                try {
                    await quarantineFile(it);
                    lastResults.delete(id);
                    done.push(id);
                } catch (e) {
                    failed.push({ id, error: e?.code === 'EBUSY' || e?.code === 'EPERM' ? 'in_use' : 'failed' });
                }
            }
            return { done, failed };
        },
        itemById: (id) => lastResults.get(id) ?? null,
        /** Records what the system check found, so the same buttons (by id) work on it. Trusted files are left out. */
        async register(found) {
            const out = [];
            for (const f of found) {
                const st = await fs.promises.stat(f.path).catch(() => null);
                const sha = st ? await sha256File(f.path).catch(() => null) : null;
                if (isTrusted(sha)) continue;
                const system = isSystemPath(f.path);
                // Windows' own programs (PowerShell running a bad script) are shown, but never quarantined or trusted
                const it = { file: f.path, score: f.score, verdict: 'suspicious', kind: 'process', size: st?.size ?? 0, sha256: sha, locked: system || !st, findings: f.findings };
                const id = `t${++seq}`;
                lastResults.set(id, it);
                out.push({ ...publicItem(id, it), running: f.running });
            }
            return out;
        },
        async trust(id) {
            const it = lastResults.get(id);
            if (!it || it.locked) return false;
            const sha = it.sha256 ?? await sha256File(it.file).catch(() => null);
            if (!sha) return false;
            if (!isTrusted(sha)) { trusted.push({ sha256: sha, path: it.file, at: Date.now() }); trustStore.save(trusted); }
            return true;
        },
        trustedList: () => trusted.map((t) => ({ ...t })),
        untrust(sha) {
            const before = trusted.length;
            trusted = trusted.filter((t) => t.sha256 !== sha);
            if (trusted.length !== before) trustStore.save(trusted);
            return trusted.length !== before;
        },
        quarantineList: () => quarantine.map(({ id, original, size, reason, at, sha256 }) => ({ id, original, size, reason, at, sha256 })),
        async restore(id) {
            const e = quarantine.find((x) => x.id === id);
            if (!e) return { error: 'unknown' };
            let dest = e.original;
            if (fs.existsSync(dest)) dest = path.join(path.dirname(dest), `${path.basename(dest, path.extname(dest))} (restaurado)${path.extname(dest)}`);
            await fs.promises.mkdir(path.dirname(dest), { recursive: true });
            await pipeline(fs.createReadStream(path.join(quarDir, `${id}.whq`)), xor(), fs.createWriteStream(dest));
            await fs.promises.unlink(path.join(quarDir, `${id}.whq`)).catch(() => undefined);
            quarantine = quarantine.filter((x) => x.id !== id);
            saveQuar();
            return { path: dest };
        },
        async deleteQuarantined(id) {
            if (!quarantine.some((x) => x.id === id)) return false;
            await fs.promises.unlink(path.join(quarDir, `${id}.whq`)).catch(() => undefined);
            quarantine = quarantine.filter((x) => x.id !== id);
            saveQuar();
            return true;
        },

        // ── Microsoft Defender (real signature engine) ───────────────────────────────────────────
        async defenderStatus() {
            try {
                const s = await psJson('Get-MpComputerStatus|Select AMServiceEnabled,AntivirusEnabled,RealTimeProtectionEnabled,BehaviorMonitorEnabled,IoavProtectionEnabled,NISEnabled,IsTamperProtected,AntivirusSignatureAge,AntivirusSignatureLastUpdated,AntivirusSignatureVersion,QuickScanEndTime,FullScanEndTime,AMProductVersion|ConvertTo-Json -Compress -Depth 2');
                if (!s) return { available: false };
                return {
                    available: true, enabled: Boolean(s.AntivirusEnabled && s.AMServiceEnabled), realtime: Boolean(s.RealTimeProtectionEnabled), behavior: Boolean(s.BehaviorMonitorEnabled),
                    downloads: Boolean(s.IoavProtectionEnabled), network: Boolean(s.NISEnabled), tamper: Boolean(s.IsTamperProtected), signatureAgeDays: Number(s.AntivirusSignatureAge),
                    signatureVersion: s.AntivirusSignatureVersion, signatureUpdated: dateOf(s.AntivirusSignatureLastUpdated), lastQuick: dateOf(s.QuickScanEndTime), lastFull: dateOf(s.FullScanEndTime), engine: s.AMProductVersion,
                };
            } catch {
                return { available: false };
            }
        },
        async defenderUpdate() {
            await ps('Update-MpSignature', { timeoutMs: 180_000 });
            return true;
        },
        /** Scans paths with the Defender engine and returns what was detected since the start. */
        async defenderScan(paths) {
            const started = new Date(Date.now() - 2000).toISOString();
            await ps(`@(${paths.map(q).join(',')})|%{Start-MpScan -ScanType CustomScan -ScanPath $_}`, { timeoutMs: 20 * 60_000 });
            const rows = await psJson(`$t=[datetime]${q(started)};Get-MpThreatDetection|?{$_.InitialDetectionTime -ge $t}|%{[pscustomobject]@{name=(Get-MpThreat -ThreatID $_.ThreatID).ThreatName;resources=@($_.Resources)}}|ConvertTo-Json -Compress -Depth 3`, { asArray: true, timeoutMs: 60_000 });
            return rows.filter((r) => r && r.name).map((r) => ({ name: r.name, resources: (Array.isArray(r.resources) ? r.resources : [r.resources]).map((x) => String(x).replace(/^file:_/i, '')) }));
        },
        async defenderHistory() {
            const rows = await psJson('Get-MpThreatDetection|Sort InitialDetectionTime -Desc|Select -First 30|%{[pscustomobject]@{name=(Get-MpThreat -ThreatID $_.ThreatID).ThreatName;at=$_.InitialDetectionTime.ToString("o");resources=@($_.Resources)}}|ConvertTo-Json -Compress -Depth 3', { asArray: true, timeoutMs: 60_000 }).catch(() => []);
            return rows.filter((r) => r && r.name).map((r) => ({ name: r.name, at: Date.parse(r.at) || null, resources: (Array.isArray(r.resources) ? r.resources : [r.resources]).map((x) => String(x).replace(/^file:_/i, '')) }));
        },
    };
}

/** "Downloads guard": watches a folder and analyzes each new file as soon as the download ends. */
function createGuard({ folder, av, onThreat }) {
    let watcher = null;
    const pending = new Map();
    const TEMP_EXT = /\.(?:crdownload|part|tmp|download|partial|opdownload)$/i;

    async function settle(file) {
        let last = -1;
        for (let i = 0; i < 40; i++) { // waits for the size to stop changing (up to ~20 s)
            let st;
            try {
                st = await fs.promises.stat(file);
            } catch {
                return false;
            }
            if (st.size === last && st.size > 0) return true;
            last = st.size;
            await new Promise((r) => setTimeout(r, 500));
        }
        return false;
    }

    async function check(file) {
        if (TEMP_EXT.test(file) || !(await settle(file))) return;
        const item = await av.scanOne(file);
        if (item && item.score >= 30) onThreat(item);
    }

    return {
        start() {
            if (watcher || !fs.existsSync(folder)) return false;
            watcher = fs.watch(folder, { persistent: false }, (_ev, name) => {
                if (!name) return;
                const file = path.join(folder, name);
                clearTimeout(pending.get(file));
                pending.set(file, setTimeout(() => { pending.delete(file); void check(file).catch(() => undefined); }, 700));
            });
            watcher.on('error', () => this.stop());
            return true;
        },
        stop() {
            watcher?.close();
            watcher = null;
            for (const t of pending.values()) clearTimeout(t);
            pending.clear();
        },
        isOn: () => Boolean(watcher),
    };
}

module.exports = { createAv, createGuard, walk, sha256File, quickTargets, fullTargets };
