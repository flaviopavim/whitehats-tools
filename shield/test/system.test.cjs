'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');

const { analyzeArchive } = require('../src/tools/archive.cjs');
const { correlate } = require('../src/tools/syscheck.cjs');
const { createAv } = require('../src/tools/av.cjs');
const { EICAR } = require('../src/tools/av-rules.cjs');

const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'wh-shield-'));

/** Minimal ZIP writer: entries = [name, content, { method, encrypted }]. */
function zip(entries) {
    const locals = [];
    const central = [];
    let off = 0;
    for (const [name, content, opt = {}] of entries) {
        const data = opt.method === 0 ? Buffer.from(content) : zlib.deflateRawSync(Buffer.from(content));
        const n = Buffer.from(name);
        const local = Buffer.alloc(30);
        local.writeUInt32LE(0x04034b50, 0);
        local.writeUInt16LE(n.length, 26);
        const cd = Buffer.alloc(46);
        cd.writeUInt32LE(0x02014b50, 0);
        cd.writeUInt16LE(opt.encrypted ? 1 : 0, 8);
        cd.writeUInt16LE(opt.method === 0 ? 0 : 8, 10);
        cd.writeUInt32LE(data.length, 20);
        cd.writeUInt32LE(Buffer.byteLength(content), 24);
        cd.writeUInt16LE(n.length, 28);
        cd.writeUInt32LE(off, 42);
        locals.push(local, n, data);
        central.push(cd, n);
        off += 30 + n.length + data.length;
    }
    const cdBuf = Buffer.concat(central);
    const end = Buffer.alloc(22);
    end.writeUInt32LE(0x06054b50, 0);
    end.writeUInt16LE(entries.length, 10);
    end.writeUInt32LE(cdBuf.length, 12);
    end.writeUInt32LE(off, 16);
    return Buffer.concat([...locals, cdBuf, end]);
}

/** Minimal ISO 9660 image with files in the root folder. */
function iso(files) {
    const img = Buffer.alloc((19 + files.length) * 2048);
    const record = (name, lba, size, flags) => {
        const n = Buffer.from(name, 'latin1');
        const r = Buffer.alloc(33 + n.length + ((n.length + 1) % 2));
        r[0] = r.length;
        r.writeUInt32LE(lba, 2);
        r.writeUInt32LE(size, 10);
        r[25] = flags;
        r[32] = n.length;
        n.copy(r, 33);
        return r;
    };
    const pvd = 16 * 2048;
    img[pvd] = 1;
    img.write('CD001', pvd + 1);
    record('\0', 18, 2048, 2).copy(img, pvd + 156);
    img[17 * 2048] = 255;
    img.write('CD001', 17 * 2048 + 1);
    let p = 18 * 2048;
    files.forEach(([name, content], i) => {
        img.write(content, (19 + i) * 2048, 'latin1');
        const r = record(`${name};1`, 19 + i, content.length, 0);
        r.copy(img, p);
        p += r.length;
    });
    return img;
}

async function check(name, buf) {
    const dir = tmp();
    const file = path.join(dir, name);
    fs.writeFileSync(file, buf);
    try {
        return await analyzeArchive(file, buf.length);
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
}

test('archives: a threat inside a zip is found, also in a zip inside a zip', async () => {
    const r = await check('a.zip', zip([['readme.txt', 'hello '.repeat(100)], ['docs/eicar.com', EICAR]]));
    assert.equal(r.verdict, 'malicious');
    assert.equal(r.findings[0].in, 'docs/eicar.com');
    const nested = await check('b.zip', zip([['inner.zip', zip([['x.com', EICAR]]), { method: 0 }]]));
    assert.equal(nested.verdict, 'malicious');
    assert.equal(nested.findings[0].in, 'inner.zip \u203a x.com');
});

test('archives: ordinary files are clean, a locked program is suspicious, damage does not throw', async () => {
    assert.equal((await check('c.zip', zip([['photo.txt', 'x'.repeat(5000)], ['notes.md', '# notes']]))).score, 0);
    const locked = await check('d.zip', zip([['setup.exe', 'MZ', { encrypted: true }]]));
    assert.equal(locked.verdict, 'suspicious');
    assert.equal((await check('e.zip', Buffer.from('not a zip at all'))).score, 0);
    assert.equal((await check('f.zip', zip([['a.com', EICAR]]).subarray(10))).score >= 0, true);
});

test('archives: a disc image with a script is read and reported', async () => {
    const r = await check('g.iso', iso([['RUN.VBS', 'WScript.Echo 1'], ['EICAR.COM', EICAR]]));
    assert.equal(r.entries, 2);
    assert.equal(r.verdict, 'malicious');
    assert.ok(r.findings.some((f) => f.id === 'iso_launcher'));
});

test('system check: signals only count together', () => {
    const app = 'C:\\Users\\x\\AppData\\Roaming\\upd\\upd.exe';
    const tool = 'C:\\Tools\\tool.exe';
    const fake = 'C:\\Users\\x\\AppData\\Local\\svchost.exe';
    const psh = 'C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe';
    const data = {
        procs: [{ pid: 1, path: app }, { pid: 2, path: tool }, { pid: 3, path: fake }, { pid: 4, path: psh, cmd: `powershell.exe -w hidden -enc ${'QQBC'.repeat(20)}` }],
        est: [{ pid: 1, addr: '203.0.113.9' }, { pid: 2, addr: '192.168.0.10' }],
        listen: [],
        sig: { [app]: 'NotSigned', [tool]: 'NotSigned', [fake]: 'NotSigned', [psh]: 'Valid' },
    };
    const found = correlate(data, [{ exe: app, name: 'Updater' }], 'C:\\Windows');
    assert.deepEqual(found.map((f) => f.path).sort(), [app, fake, psh].sort(), 'an unsigned tool in an ordinary folder is left alone');
    const upd = found.find((f) => f.path === app);
    assert.deepEqual(upd.findings.map((f) => f.id), ['sys_unsigned', 'sys_location', 'sys_autostart', 'sys_online']);
    assert.equal(found.find((f) => f.path === psh).system, true);
});

test('trusted list: a trusted file is not reported again until it changes', async () => {
    const dir = tmp();
    const file = path.join(dir, 'sample.com');
    try {
        const av = createAv({ dir: path.join(dir, 'data'), getVtKey: () => null, onEvent: () => undefined });
        fs.writeFileSync(path.join(dir, 'box.zip'), zip([['e.com', EICAR]]));
        fs.writeFileSync(file, 'echo off\r\nvssadmin delete shadows /all /quiet\r\n'.replace('echo off', '@echo off'));
        const first = await av.scan({ files: [path.join(dir, 'box.zip')] });
        assert.equal(first.threats.length, 1);
        assert.equal(await av.trust(first.threats[0].id), true);
        const again = await av.scan({ files: [path.join(dir, 'box.zip')] });
        assert.deepEqual([again.threats.length, again.trusted], [0, 1]);
        assert.equal(av.untrust(av.trustedList()[0].sha256), true);
        assert.equal((await av.scan({ files: [path.join(dir, 'box.zip')] })).threats.length, 1);
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
});
