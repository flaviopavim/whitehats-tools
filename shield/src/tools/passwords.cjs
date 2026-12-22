'use strict';
const crypto = require('node:crypto');

const SETS = {
    lower: 'abcdefghijkmnopqrstuvwxyz',
    upper: 'ABCDEFGHJKLMNPQRSTUVWXYZ',
    digits: '23456789',
    symbols: '!@#$%&*?+-=_.:;',
};
const AMBIGUOUS = { lower: 'l', upper: 'IO', digits: '01', symbols: '' };

/** Random password with crypto.randomInt (no bias), with at least one character from each chosen set. */
function generate({ length = 20, lower = true, upper = true, digits = true, symbols = true, ambiguous = false } = {}) {
    length = Math.max(8, Math.min(128, Math.floor(Number(length) || 20)));
    const chosen = Object.entries({ lower, upper, digits, symbols }).filter(([, on]) => on).map(([k]) => k);
    if (!chosen.length) chosen.push('lower', 'upper', 'digits');
    const pools = chosen.map((k) => SETS[k] + (ambiguous ? AMBIGUOUS[k] : ''));
    const all = pools.join('');
    const pick = (s) => s[crypto.randomInt(s.length)];
    const chars = pools.map(pick);
    while (chars.length < length) chars.push(pick(all));
    for (let i = chars.length - 1; i > 0; i--) { // Fisher–Yates
        const j = crypto.randomInt(i + 1);
        [chars[i], chars[j]] = [chars[j], chars[i]];
    }
    return chars.join('');
}

const COMMON = new Set(['123456', '12345678', '123456789', 'password', 'senha', 'senha123', 'qwerty', 'qwerty123', 'abc123', '111111', '123123', 'admin', 'admin123', 'letmein', 'iloveyou', 'welcome', 'monkey', 'dragon', 'master', 'football', 'flamengo', 'corinthians', 'brasil', 'password1', 'p@ssw0rd', 'minhasenha', '1q2w3e4r', 'whitehats', 'hacker', 'root', 'toor', 'changeme', '000000', '654321', 'mudar123']);

/** Estimates entropy (bits) from the alphabet used, with penalties for predictable patterns. */
function strength(password) {
    const pw = String(password ?? '');
    if (!pw) return { bits: 0, score: 0, label: 'empty', crack: '', issues: [] };
    let pool = 0;
    if (/[a-z]/.test(pw)) pool += 26;
    if (/[A-Z]/.test(pw)) pool += 26;
    if (/\d/.test(pw)) pool += 10;
    if (/[^A-Za-z0-9]/.test(pw)) pool += 32;
    let bits = pw.length * Math.log2(Math.max(pool, 2));
    const issues = [];
    const lower = pw.toLowerCase();
    if (COMMON.has(lower)) { bits = Math.min(bits, 10); issues.push('common'); }
    if (/(.)\1{2,}/.test(pw)) { bits -= 6; issues.push('repeat'); }
    if (/(?:0123|1234|2345|3456|4567|5678|6789|abcd|bcde|cdef|qwer|wert|erty|asdf|sdfg|zxcv)/i.test(pw)) { bits -= 10; issues.push('sequence'); }
    if (/^(?:19|20)\d{2}$|(?:19|20)\d{2}$/.test(pw)) { bits -= 6; issues.push('year'); }
    if (pw.length < 12) issues.push('short');
    if (/^[a-zA-Z]+$/.test(pw)) issues.push('letters_only');
    bits = Math.max(0, bits);
    const score = bits < 28 ? 0 : bits < 40 ? 1 : bits < 60 ? 2 : bits < 80 ? 3 : 4;
    // Fast offline attack: 1e10 guesses/s (fast hash on GPU).
    const seconds = Math.pow(2, bits) / 1e10 / 2;
    return { bits: Math.round(bits), score, label: ['very_weak', 'weak', 'fair', 'strong', 'excellent'][score], crack: humanTime(seconds), issues };
}

function humanTime(s) {
    if (s < 1) return '<1s';
    const units = [['s', 60], ['min', 60], ['h', 24], ['d', 365], ['y', 1000], ['ky', 1000], ['My', 1000]];
    let v = s;
    for (const [u, k] of units) {
        if (v < k) return `${v < 10 ? v.toFixed(1) : Math.round(v)}${u}`;
        v /= k;
    }
    return '>1 Gy';
}

/**
 Queries Have I Been Pwned with k-anonymity: only the first 5 characters of the SHA-1 leave the computer;
 * the password (and the full hash) are never sent.
 */
async function pwned(password, fetchImpl = fetch) {
    const sha1 = crypto.createHash('sha1').update(String(password), 'utf8').digest('hex').toUpperCase();
    const prefix = sha1.slice(0, 5);
    const suffix = sha1.slice(5);
    const res = await fetchImpl(`https://api.pwnedpasswords.com/range/${prefix}`, { headers: { 'Add-Padding': 'true', 'User-Agent': 'WhiteHats-Desktop' }, signal: AbortSignal.timeout(10_000) });
    if (!res.ok) throw new Error(`hibp_${res.status}`);
    for (const line of (await res.text()).split(/\r?\n/)) {
        const [hash, count] = line.split(':');
        if (hash === suffix) return Number(count) || 0;
    }
    return 0;
}

module.exports = { generate, strength, pwned, humanTime, SETS };
