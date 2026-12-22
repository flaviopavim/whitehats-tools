'use strict';
const crypto = require('node:crypto');
const fs = require('node:fs');

const ALGOS = ['md5', 'sha1', 'sha256', 'sha512'];

/** Computes several hashes of a file in a single read (streaming). */
function hashFile(file, algos = ALGOS) {
    return new Promise((resolve, reject) => {
        const hashes = Object.fromEntries(algos.map((a) => [a, crypto.createHash(a)]));
        let size = 0;
        const stream = fs.createReadStream(file);
        stream.on('data', (chunk) => {
            size += chunk.length;
            for (const h of Object.values(hashes)) h.update(chunk);
        });
        stream.on('error', reject);
        stream.on('end', () => resolve({ size, ...Object.fromEntries(Object.entries(hashes).map(([a, h]) => [a, h.digest('hex')])) }));
    });
}

/** Compares the expected hash (any algorithm, hex) with the computed ones. */
function matchExpected(hashes, expected) {
    const e = String(expected ?? '').trim().toLowerCase().replace(/[^0-9a-f]/g, '');
    if (!e) return null;
    const algo = ALGOS.find((a) => hashes[a]?.length === e.length);
    if (!algo) return { ok: false, algo: null };
    return { ok: hashes[algo] === e, algo };
}

module.exports = { hashFile, matchExpected, ALGOS };
