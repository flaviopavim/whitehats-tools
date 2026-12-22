'use strict';
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { walk } = require('./av.cjs');

const mkState = () => ({ cancelled: false });

/** Default roots for the space searches: personal folders. */
function userRoots() {
    const h = os.homedir();
    return ['Downloads', 'Documents', 'Desktop', 'Videos', 'Pictures', 'Music'].map((d) => path.join(h, d)).filter((d) => fs.existsSync(d));
}

function createDisk() {
    let current = null;
    let known = new Map(); // id → caminho
    let seq = 0;
    const register = (file) => { const id = `f${++seq}`; known.set(id, file); return id; };

    async function run(fn) {
        if (current) throw new Error('already_running');
        current = mkState();
        try {
            return await fn(current);
        } finally {
            current = null;
        }
    }

    return {
        cancel() { if (current) current.cancelled = true; },
        roots: userRoots,
        /** Largest files (≥ minBytes) in the personal folders. */
        big({ minBytes = 100 * 1024 * 1024, limit = 50 } = {}) {
            return run(async (state) => {
                known = new Map();
                const found = [];
                for (const root of userRoots()) {
                    for await (const file of walk(root, () => state.cancelled)) {
                        try {
                            const st = await fs.promises.stat(file);
                            if (st.size >= minBytes) found.push({ file, size: st.size, mtime: st.mtimeMs });
                        } catch { /* sumiu */ }
                    }
                }
                return found.sort((a, b) => b.size - a.size).slice(0, limit).map((f) => ({ id: register(f.file), name: path.basename(f.file), dir: path.dirname(f.file), size: f.size, mtime: f.mtime }));
            });
        },
        /** Duplicates: groups by size, then by partial hash (start+end) and finally by full hash. */
        duplicates({ minBytes = 1024 * 1024 } = {}) {
            return run(async (state) => {
                known = new Map();
                const bySize = new Map();
                for (const root of userRoots()) {
                    for await (const file of walk(root, () => state.cancelled)) {
                        try {
                            const st = await fs.promises.stat(file);
                            if (st.size < minBytes) continue;
                            const list = bySize.get(st.size) ?? [];
                            list.push({ file, mtime: st.mtimeMs });
                            bySize.set(st.size, list);
                        } catch { /* sumiu */ }
                    }
                }
                const groups = [];
                for (const [size, list] of bySize) {
                    if (state.cancelled) break;
                    if (list.length < 2) continue;
                    const byHash = new Map();
                    for (const it of list) {
                        try {
                            const h = await fullHash(it.file);
                            const arr = byHash.get(h) ?? [];
                            arr.push(it);
                            byHash.set(h, arr);
                        } catch { /* no access */ }
                    }
                    for (const arr of byHash.values()) {
                        if (arr.length < 2) continue;
                        arr.sort((a, b) => a.mtime - b.mtime);
                        groups.push({ size, files: arr.map((it, i) => ({ id: register(it.file), name: path.basename(it.file), dir: path.dirname(it.file), mtime: it.mtime, original: i === 0 })) });
                    }
                }
                return groups.sort((a, b) => b.size * (b.files.length - 1) - a.size * (a.files.length - 1)).slice(0, 100);
            });
        },
        /** Identical or very similar images (64-bit dHash perceptual hash). `nativeImage` comes from Electron. */
        similarImages(nativeImage, { maxDistance = 5, maxFiles = 6000 } = {}) {
            return run(async (state) => {
                known = new Map();
                const items = [];
                for (const root of userRoots()) {
                    for await (const file of walk(root, () => state.cancelled)) {
                        if (items.length >= maxFiles) break;
                        if (!IMG.test(file)) continue;
                        try {
                            const st = await fs.promises.stat(file);
                            if (st.size < 8 * 1024 || st.size > 60 * 1024 * 1024) continue;
                            const img = nativeImage.createFromPath(file);
                            if (img.isEmpty()) continue;
                            const sz = img.getSize();
                            const hash = dhash(img.resize({ width: 9, height: 8, quality: 'good' }).toBitmap());
                            if (hash === null) continue;
                            items.push({ file, size: st.size, mtime: st.mtimeMs, w: sz.width, h: sz.height, hash });
                        } catch { /* unreadable */ }
                    }
                }
                const seen = new Array(items.length).fill(false);
                const groups = [];
                for (let i = 0; i < items.length && !state.cancelled; i++) {
                    if (seen[i]) continue;
                    const g = [i];
                    for (let j = i + 1; j < items.length; j++) {
                        if (!seen[j] && hamming(items[i].hash, items[j].hash) <= maxDistance) g.push(j);
                    }
                    if (g.length < 2) continue;
                    g.forEach((k) => { seen[k] = true; });
                    const files = g.map((k) => items[k]).sort((a, b) => b.w * b.h - a.w * a.h || b.size - a.size);
                    groups.push(files.map((it, n) => ({
                        id: register(it.file), name: path.basename(it.file), dir: path.dirname(it.file), size: it.size, mtime: it.mtime, w: it.w, h: it.h, best: n === 0,
                        thumb: nativeImage.createFromPath(it.file).resize({ width: 88 }).toDataURL(),
                    })));
                }
                return { scanned: items.length, groups: groups.sort((a, b) => b.length - a.length).slice(0, 80) };
            });
        },
        pathOf: (id) => known.get(id) ?? null,
        forget(id) { known.delete(id); },
    };
}

function fullHash(file) {
    return new Promise((resolve, reject) => {
        const h = crypto.createHash('sha1');
        fs.createReadStream(file).on('data', (c) => h.update(c)).on('error', reject).on('end', () => resolve(h.digest('hex')));
    });
}

const IMG = /\.(?:jpe?g|png|bmp|gif|ico)$/i;

/** dHash: compares neighbouring pixels of a 9×8 grayscale thumbnail (BGRA) → 64 bits. */
function dhash(bitmap) {
    if (!bitmap || bitmap.length < 9 * 8 * 4) return null;
    const gray = (i) => 0.114 * bitmap[i] + 0.587 * bitmap[i + 1] + 0.299 * bitmap[i + 2];
    let bits = 0n;
    for (let y = 0; y < 8; y++) {
        for (let x = 0; x < 8; x++) {
            bits = (bits << 1n) | (gray((y * 9 + x) * 4) > gray((y * 9 + x + 1) * 4) ? 1n : 0n);
        }
    }
    return bits;
}

function hamming(a, b) {
    let v = a ^ b;
    let n = 0;
    while (v) { n += Number(v & 1n); v >>= 1n; }
    return n;
}

module.exports = { createDisk, dhash, hamming };
