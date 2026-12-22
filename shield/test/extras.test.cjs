'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { createBackup, validate, inside } = require('../src/tools/backup.cjs');
const { dhash, hamming } = require('../src/tools/disk.cjs');
const extra = require('../src/tools/extra.cjs');

const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'wh-extra-'));
const memSettings = () => { let d = {}; return { get: () => d, set: (p) => { d = { ...d, ...p }; } }; };

test('backup: a destination inside the source is refused', () => {
    assert.equal(validate(['C:\\a'], 'C:\\a\\b'), 'dest_inside_source');
    assert.equal(validate(['C:\\a'], 'D:\\x'), null);
    assert.ok(inside('C:\\a\\b', 'C:\\a'));
    assert.ok(!inside('C:\\ab', 'C:\\a'));
});

test('backup: copies only what is new, keeps the old version and never deletes', async () => {
    const src = tmp();
    const dst = tmp();
    fs.writeFileSync(path.join(src, 'a.txt'), 'um');
    fs.mkdirSync(path.join(src, 'node_modules'));
    fs.writeFileSync(path.join(src, 'node_modules', 'x.js'), 'ignorado');
    const b = createBackup({ settings: memSettings() });
    assert.ok(b.addSource(src).ok);
    assert.ok(b.setDest(dst).ok);
    let r = await b.run();
    assert.equal(r.added, 1);
    const copy = path.join(dst, 'WhiteHats-Backup', path.basename(src), 'a.txt');
    assert.equal(fs.readFileSync(copy, 'utf8'), 'um');
    assert.ok(!fs.existsSync(path.join(dst, 'WhiteHats-Backup', path.basename(src), 'node_modules')));
    r = await b.run();
    assert.equal(r.same, 1);
    assert.equal(r.added + r.updated, 0);
    fs.writeFileSync(path.join(src, 'a.txt'), 'dois!');
    r = await b.run();
    assert.equal(r.updated, 1);
    assert.equal(fs.readFileSync(copy, 'utf8'), 'dois!');
    const versions = path.join(dst, 'WhiteHats-Backup', '_versions');
    assert.equal(fs.readdirSync(versions).length, 1);
    fs.rmSync(path.join(src, 'a.txt'));
    await b.run();
    assert.ok(fs.existsSync(copy), 'a file deleted at the source stays in the backup');
    assert.deepEqual(b.addSource(path.join(src, 'sub')), { error: 'overlap' });
});

test('dHash: identical images have distance 0, very different ones a high distance', () => {
    const mk = (fn) => { const buf = Buffer.alloc(9 * 8 * 4); for (let y = 0; y < 8; y++) for (let x = 0; x < 9; x++) { const v = fn(x, y); const i = (y * 9 + x) * 4; buf[i] = buf[i + 1] = buf[i + 2] = v; buf[i + 3] = 255; } return buf; };
    const grad = mk((x) => x * 28);
    const gradLight = mk((x) => x * 28 + 6);
    const inv = mk((x) => 255 - x * 28);
    assert.equal(hamming(dhash(grad), dhash(gradLight)), 0);
    assert.ok(hamming(dhash(grad), dhash(inv)) > 20);
    assert.equal(dhash(Buffer.alloc(4)), null);
});

test('remote assistance: only opens tools from the fixed list', async () => {
    assert.equal(await extra.openRemote('calc'), false);
    assert.equal(await extra.openRemote('../../evil'), false);
});
