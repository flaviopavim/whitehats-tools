'use strict';
/**
 * New version notice. Off until the user says yes: once a day it reads the current version number from
 * whitehats.com.br. The choice is shared with the other programs of the suite (same registry values as
 * common/src/update.h). Nothing is downloaded or installed.
 */
const { execFile } = require('node:child_process');

const URL_VERSION = 'https://whitehats.com.br/downloads/whitehats-tools.version';
const PAGE = 'https://whitehats.com.br/baixar';
const KEY = 'HKCU\\Software\\WhiteHatsTools';

const valid = (v) => /^\d{1,5}(\.\d{1,5}){1,3}$/.test(String(v));
function newer(a, b) {
    if (!valid(a) || !valid(b)) return false;
    const x = String(a).split('.').map(Number);
    const y = String(b).split('.').map(Number);
    for (let i = 0; i < 4; i += 1) if ((x[i] ?? 0) !== (y[i] ?? 0)) return (x[i] ?? 0) > (y[i] ?? 0);
    return false;
}

const reg = (args) => new Promise((resolve) => execFile('reg.exe', args, { windowsHide: true }, (error, out) => resolve(error ? null : String(out))));
async function read(name) {
    const out = await reg(['query', KEY, '/v', name]);
    return out?.match(/REG_\w+\s+(\S+)/)?.[1] ?? null;
}
const write = (name, type, value) => reg(['add', KEY, '/v', name, '/t', type, '/d', String(value), '/f']);

function createUpdates(current) {
    /** -1 = never asked, 0 = off, 1 = once a day */
    async function mode() {
        const v = await read('UpdateCheck');
        return v === null ? -1 : Number(v) ? 1 : 0;
    }
    async function state() {
        const latest = await read('Latest');
        return { auto: (await mode()) === 1, newVersion: newer(latest, current) ? latest : '' };
    }
    async function check() {
        let latest = '';
        try {
            const r = await fetch(URL_VERSION, { signal: AbortSignal.timeout(8000), redirect: 'error' });
            latest = r.ok ? (await r.text()).slice(0, 32).trim() : '';
        } catch { latest = ''; }
        if (!valid(latest)) return { ...(await state()), failed: true };
        await write('Latest', 'REG_SZ', latest);
        await write('UpdateLast', 'REG_QWORD', Math.floor(Date.now() / 1000));
        return state();
    }
    const setAuto = async (on) => { await write('UpdateCheck', 'REG_QWORD', on ? 1 : 0); return on ? check() : state(); };
    const due = async () => (await mode()) === 1 && Date.now() / 1000 - Number((await read('UpdateLast')) ?? 0) > 20 * 3600;
    return { mode, state, check, setAuto, due };
}

module.exports = { createUpdates, newer, valid, PAGE };
