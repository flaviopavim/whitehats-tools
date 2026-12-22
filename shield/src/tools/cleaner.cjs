'use strict';
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { psJson, ps } = require('./ps.cjs');

const DAY = 24 * 3600 * 1000;
const env = (n) => process.env[n] ?? '';
const local = () => env('LOCALAPPDATA');
const roaming = () => env('APPDATA');
const sysRoot = () => env('SystemRoot') || 'C:\\Windows';
const progData = () => env('ProgramData') || 'C:\\ProgramData';

function subdirs(dir, filter) {
    try {
        return fs.readdirSync(dir, { withFileTypes: true }).filter((d) => d.isDirectory() && (!filter || filter(d.name))).map((d) => path.join(dir, d.name));
    } catch {
        return [];
    }
}

function chromiumCaches(userData) {
    const out = [];
    for (const profile of [path.join(userData, 'Default'), ...subdirs(userData, (n) => /^Profile \d+$/.test(n))]) {
        for (const sub of ['Cache', 'Code Cache', 'GPUCache', path.join('Service Worker', 'CacheStorage')]) out.push(path.join(profile, sub));
    }
    out.push(path.join(userData, 'ShaderCache'), path.join(userData, 'GrShaderCache'));
    return out;
}

/**
 Cleanup categories. `paths()` returns roots (folders or files); the content is deleted, the root stays.
 * `minAgeMs`: leaves files modified more recently than this (avoids breaking running installers).
 * `admin`: needs elevation to take effect. `safe`: checked by default.
 */
function categories() {
    const L = local();
    const R = roaming();
    const electronApp = (dir) => [path.join(dir, 'Cache'), path.join(dir, 'Code Cache'), path.join(dir, 'GPUCache'), path.join(dir, 'DawnCache')];
    return [
        { id: 'user_temp', group: 'system', safe: true, minAgeMs: DAY, paths: () => [os.tmpdir()] },
        { id: 'win_temp', group: 'system', safe: true, admin: true, minAgeMs: DAY, paths: () => [path.join(sysRoot(), 'Temp')] },
        { id: 'thumbnails', group: 'system', safe: true, paths: () => {
            const dir = path.join(L, 'Microsoft', 'Windows', 'Explorer');
            try {
                return fs.readdirSync(dir).filter((f) => /^(thumbcache|iconcache).*\.db$/i.test(f)).map((f) => path.join(dir, f));
            } catch {
                return [];
            }
        } },
        { id: 'crash_reports', group: 'system', safe: true, paths: () => [path.join(L, 'CrashDumps'), path.join(L, 'Microsoft', 'Windows', 'WER'), path.join(progData(), 'Microsoft', 'Windows', 'WER'), path.join(sysRoot(), 'Minidump'), path.join(sysRoot(), 'MEMORY.DMP')] },
        { id: 'win_update', group: 'system', safe: true, admin: true, paths: () => [path.join(sysRoot(), 'SoftwareDistribution', 'Download')] },
        { id: 'delivery_opt', group: 'system', safe: true, admin: true, paths: () => [path.join(sysRoot(), 'ServiceProfiles', 'NetworkService', 'AppData', 'Local', 'Microsoft', 'Windows', 'DeliveryOptimization', 'Cache')] },
        { id: 'shader_cache', group: 'system', safe: true, paths: () => [path.join(L, 'D3DSCache'), path.join(L, 'NVIDIA', 'DXCache'), path.join(L, 'NVIDIA', 'GLCache'), path.join(L, 'AMD', 'DxCache')] },
        { id: 'inet_cache', group: 'system', safe: true, paths: () => [path.join(L, 'Microsoft', 'Windows', 'INetCache')] },
        { id: 'win_logs', group: 'system', safe: true, admin: true, minAgeMs: 7 * DAY, paths: () => [path.join(sysRoot(), 'Logs'), path.join(sysRoot(), 'Temp', 'CBS'), path.join(sysRoot(), 'Panther'), path.join(progData(), 'Microsoft', 'Diagnosis', 'ETLLogs'), path.join(progData(), 'Microsoft', 'Windows Defender', 'Scans', 'History', 'Results', 'Quick'), path.join(progData(), 'Microsoft', 'Windows', 'Power Efficiency Diagnostics')] },
        { id: 'prefetch', group: 'system', safe: true, admin: true, minAgeMs: 14 * DAY, paths: () => [path.join(sysRoot(), 'Prefetch')] },
        { id: 'windows_old', group: 'system', safe: false, admin: true, paths: () => [path.join(path.parse(sysRoot()).root, 'Windows.old'), path.join(path.parse(sysRoot()).root, '$Windows.~BT')] },
        { id: 'recycle', group: 'system', safe: false, special: 'recycle', paths: () => [] },
        { id: 'chrome', group: 'browsers', safe: true, paths: () => chromiumCaches(path.join(L, 'Google', 'Chrome', 'User Data')) },
        { id: 'edge', group: 'browsers', safe: true, paths: () => chromiumCaches(path.join(L, 'Microsoft', 'Edge', 'User Data')) },
        { id: 'brave', group: 'browsers', safe: true, paths: () => chromiumCaches(path.join(L, 'BraveSoftware', 'Brave-Browser', 'User Data')) },
        { id: 'firefox', group: 'browsers', safe: true, paths: () => subdirs(path.join(L, 'Mozilla', 'Firefox', 'Profiles')).map((p) => path.join(p, 'cache2')) },
        { id: 'discord', group: 'apps', safe: true, paths: () => electronApp(path.join(R, 'discord')) },
        { id: 'slack', group: 'apps', safe: true, paths: () => electronApp(path.join(R, 'Slack')) },
        { id: 'teams', group: 'apps', safe: true, paths: () => [...electronApp(path.join(R, 'Microsoft', 'Teams')), path.join(L, 'Packages', 'MSTeams_8wekyb3d8bbwe', 'LocalCache')] },
        { id: 'vscode', group: 'apps', safe: true, paths: () => [path.join(R, 'Code', 'Cache'), path.join(R, 'Code', 'CachedData'), path.join(R, 'Code', 'CachedExtensionVSIXs'), path.join(R, 'Code', 'GPUCache'), path.join(R, 'Code', 'logs')] },
        { id: 'spotify', group: 'apps', safe: true, paths: () => [path.join(L, 'Spotify', 'Data'), path.join(L, 'Spotify', 'Storage')] },
        { id: 'dev_caches', group: 'dev', safe: false, paths: () => [path.join(L, 'npm-cache'), path.join(L, 'pip', 'Cache'), path.join(L, 'NuGet', 'v3-cache'), path.join(L, 'Yarn', 'Cache'), path.join(L, 'pnpm-cache'), path.join(os.homedir(), '.gradle', 'caches')] },
        { id: 'recent', group: 'privacy', safe: false, paths: () => [path.join(R, 'Microsoft', 'Windows', 'Recent')] },
    ];
}

// Limits simultaneous disk operations (hundreds of thousands of cache files).
const LIMIT = 96;
let active = 0;
const waiting = [];
async function gate(fn) {
    if (active >= LIMIT) await new Promise((r) => waiting.push(r));
    active += 1;
    try {
        return await fn();
    } finally {
        active -= 1;
        waiting.shift()?.();
    }
}

async function rootIsLink(p) {
    try {
        return (await fs.promises.lstat(p)).isSymbolicLink();
    } catch {
        return true; // does not exist: nothing to do
    }
}

/** Sum of bytes (and count) under a root, in parallel, without following symlinks/junctions. */
async function measure(root, minAgeMs = 0) {
    const out = { bytes: 0, files: 0 };
    const cutoff = Date.now() - minAgeMs;
    async function walk(dir) {
        let entries;
        try {
            entries = await gate(() => fs.promises.readdir(dir, { withFileTypes: true }));
        } catch {
            return;
        }
        await Promise.all(entries.map(async (ent) => {
            const full = path.join(dir, ent.name);
            if (ent.isSymbolicLink()) return;
            if (ent.isDirectory()) return walk(full);
            try {
                const st = await gate(() => fs.promises.lstat(full));
                if (minAgeMs && st.mtimeMs > cutoff) return;
                out.bytes += st.size;
                out.files += 1;
            } catch { /* sumiu */ }
        }));
    }
    if (await rootIsLink(root)) return out;
    let st;
    try { st = await fs.promises.lstat(root); } catch { return out; }
    if (st.isDirectory()) await walk(root);
    else if (!minAgeMs || st.mtimeMs <= cutoff) { out.bytes += st.size; out.files += 1; }
    return out;
}

/** Deletes the content of a root (the root folder stays). Returns { freed, files, skipped }. Never follows links. */
async function purge(root, minAgeMs = 0) {
    const res = { freed: 0, files: 0, skipped: 0 };
    const cutoff = Date.now() - minAgeMs;
    async function removeFile(full, st) {
        if (minAgeMs && st.mtimeMs > cutoff) return false;
        try {
            await gate(() => fs.promises.unlink(full));
            res.freed += st.size;
            res.files += 1;
            return true;
        } catch {
            res.skipped += 1; // in use or no permission
            return false;
        }
    }
    /** true if the folder became empty (and can be removed). */
    async function clear(dir) {
        let entries;
        try {
            entries = await gate(() => fs.promises.readdir(dir, { withFileTypes: true }));
        } catch {
            res.skipped += 1;
            return false;
        }
        const done = await Promise.all(entries.map(async (ent) => {
            const full = path.join(dir, ent.name);
            if (ent.isSymbolicLink()) { // removes only the link, never the target
                try { await gate(() => fs.promises.unlink(full)); return true; } catch { try { await gate(() => fs.promises.rmdir(full)); return true; } catch { return false; } }
            }
            if (ent.isDirectory()) {
                const empty = await clear(full);
                if (!empty) return false;
                try { await gate(() => fs.promises.rmdir(full)); return true; } catch { return false; }
            }
            try {
                return await removeFile(full, await gate(() => fs.promises.lstat(full)));
            } catch {
                return true;
            }
        }));
        return done.every(Boolean);
    }
    if (await rootIsLink(root)) return res;
    let st;
    try { st = await fs.promises.lstat(root); } catch { return res; }
    if (st.isDirectory()) await clear(root);
    else await removeFile(root, st);
    return res;
}

async function recycleSize() {
    try {
        const r = await psJson("$s=0;$n=0;(New-Object -ComObject Shell.Application).NameSpace(10).Items()|%{$s+=[int64]$_.Size;$n++};@{bytes=$s;files=$n}|ConvertTo-Json -Compress", { timeoutMs: 30_000 });
        return { bytes: Number(r?.bytes) || 0, files: Number(r?.files) || 0 };
    } catch {
        return { bytes: 0, files: 0 };
    }
}

/**
 * @param {{ isAdmin: () => Promise<boolean> }} ctx
 */
function createCleaner(ctx) {
    const cats = categories();
    const byId = new Map(cats.map((c) => [c.id, c]));

    return {
        async scan() {
            const admin = await ctx.isAdmin();
            return Promise.all(cats.map(async (c) => {
                let bytes = 0;
                let files = 0;
                if (c.special === 'recycle') ({ bytes, files } = await recycleSize());
                else for (const m of await Promise.all(c.paths().map((root) => measure(root, c.minAgeMs ?? 0)))) { bytes += m.bytes; files += m.files; }
                return { id: c.id, group: c.group, safe: c.safe, admin: Boolean(c.admin), locked: Boolean(c.admin) && !admin, bytes, files };
            }));
        },
        /** @param {string[]} ids */
        async clean(ids) {
            const admin = await ctx.isAdmin();
            const results = [];
            for (const id of ids) {
                const c = byId.get(id);
                if (!c) continue;
                if (c.admin && !admin) { results.push({ id, freed: 0, files: 0, skipped: 0, needsAdmin: true }); continue; }
                if (c.special === 'recycle') {
                    const before = await recycleSize();
                    await ps('Clear-RecycleBin -Force -ErrorAction SilentlyContinue', { timeoutMs: 120_000 }).catch(() => undefined);
                    const after = await recycleSize();
                    results.push({ id, freed: Math.max(0, before.bytes - after.bytes), files: Math.max(0, before.files - after.files), skipped: 0 });
                } else {
                    const total = { id, freed: 0, files: 0, skipped: 0 };
                    for (const root of c.paths()) {
                        const r = await purge(root, c.minAgeMs ?? 0);
                        total.freed += r.freed; total.files += r.files; total.skipped += r.skipped;
                    }
                    results.push(total);
                }
            }
            return results;
        },
    };
}

module.exports = { createCleaner, measure, purge, categories };
