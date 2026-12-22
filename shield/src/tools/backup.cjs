'use strict';
const fs = require('node:fs');
const path = require('node:path');

const SKIP = new Set(['node_modules', '$recycle.bin', 'system volume information', '.git', '__pycache__', '.cache', 'cache', 'code cache', 'gpucache']);
const SKIP_FILES = /^(?:thumbs\.db|desktop\.ini|~\$.*|.*\.tmp)$/i;
const ROOT_NAME = 'WhiteHats-Backup';

const inside = (child, parent) => {
    const rel = path.relative(path.resolve(parent), path.resolve(child));
    return rel === '' || (!rel.startsWith('..') && !path.isAbsolute(rel));
};

/** Validates the settings: destination outside the sources (and vice versa), paths exist. */
function validate(sources, dest) {
    if (!dest) return 'no_dest';
    if (!sources.length) return 'no_sources';
    for (const s of sources) {
        if (inside(dest, s) || inside(s, path.join(dest, ROOT_NAME))) return 'dest_inside_source';
    }
    return null;
}

/**
 Incremental backup that deletes nothing: copies what is new or changed (size/date) to <destination>/WhiteHats-Backup/<folder>.
 * When a file changed, the old version goes to _versions/<date>/ instead of being blindly overwritten.
 */
function createBackup({ settings }) {
    let current = null;

    const get = () => {
        const b = settings.get().backup ?? {};
        return { sources: Array.isArray(b.sources) ? b.sources : [], dest: b.dest ?? null, last: b.last ?? null };
    };
    const save = (patch) => settings.set({ backup: { ...get(), ...patch } });

    async function copyFile(src, dst, st, versionDir, rel, stats) {
        let old = null;
        try { old = await fs.promises.stat(dst); } catch { /* new */ }
        if (old && old.size === st.size && Math.abs(old.mtimeMs - st.mtimeMs) < 2000) { stats.same++; return; }
        await fs.promises.mkdir(path.dirname(dst), { recursive: true });
        if (old) {
            const keep = path.join(versionDir, rel);
            await fs.promises.mkdir(path.dirname(keep), { recursive: true });
            await fs.promises.rename(dst, keep);
            stats.updated++;
        } else stats.added++;
        await fs.promises.copyFile(src, dst);
        await fs.promises.utimes(dst, st.atime, st.mtime);
        stats.bytes += st.size;
    }

    return {
        get,
        addSource(dir) {
            const b = get();
            const abs = path.resolve(dir);
            if (b.sources.some((s) => inside(abs, s) || inside(s, abs))) return { error: 'overlap' };
            save({ sources: [...b.sources, abs] });
            return { ok: true };
        },
        removeSource(i) { const b = get(); save({ sources: b.sources.filter((_, k) => k !== i) }); },
        setDest(dir) {
            const b = get();
            const err = validate(b.sources, path.resolve(dir));
            if (err === 'dest_inside_source') return { error: err };
            save({ dest: path.resolve(dir) });
            return { ok: true };
        },
        cancel() { if (current) current.cancelled = true; },
        running: () => Boolean(current),
        async run(onProgress) {
            if (current) return { error: 'running' };
            const b = get();
            const err = validate(b.sources, b.dest);
            if (err) return { error: err };
            current = { cancelled: false };
            const stats = { added: 0, updated: 0, same: 0, failed: 0, bytes: 0, cancelled: false };
            const stamp = new Date().toISOString().slice(0, 16).replace(/[T:]/g, '-');
            const base = path.join(b.dest, ROOT_NAME);
            try {
                await fs.promises.mkdir(base, { recursive: true });
                for (const src of b.sources) {
                    const name = path.basename(src) || src.replace(/[:\\/]/g, '');
                    const stack = [src];
                    while (stack.length) {
                        if (current.cancelled) { stats.cancelled = true; break; }
                        const dir = stack.pop();
                        let entries;
                        try { entries = await fs.promises.readdir(dir, { withFileTypes: true }); } catch { stats.failed++; continue; }
                        for (const ent of entries) {
                            if (current.cancelled) break;
                            const full = path.join(dir, ent.name);
                            if (ent.isSymbolicLink()) continue;
                            if (ent.isDirectory()) { if (!SKIP.has(ent.name.toLowerCase())) stack.push(full); continue; }
                            if (!ent.isFile() || SKIP_FILES.test(ent.name)) continue;
                            const rel = path.join(name, path.relative(src, full));
                            try {
                                const st = await fs.promises.stat(full);
                                await copyFile(full, path.join(base, rel), st, path.join(base, '_versions', stamp), rel, stats);
                            } catch { stats.failed++; }
                            if ((stats.added + stats.updated + stats.same + stats.failed) % 50 === 0) onProgress?.({ ...stats, file: rel });
                        }
                    }
                    if (stats.cancelled) break;
                }
            } finally {
                current = null;
            }
            if (!stats.cancelled) save({ last: { at: Date.now(), added: stats.added, updated: stats.updated, bytes: stats.bytes, failed: stats.failed } });
            return { ok: true, ...stats, path: base };
        },
    };
}

module.exports = { createBackup, validate, inside, ROOT_NAME };
