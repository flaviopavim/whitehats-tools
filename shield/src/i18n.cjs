'use strict';
/**
 Strings of the Shield main process (context menu, tray, native dialogs); the window has its own catalog.
 * Language: the one chosen in the WhiteHats Tools installer → system language → English.
 */
const fs = require('node:fs');
const path = require('node:path');

const DIR = path.join(__dirname, 'locales');
const catalogs = {};
for (const file of fs.readdirSync(DIR)) {
    if (file.endsWith('.json')) catalogs[file.replace(/\.json$/, '')] = JSON.parse(fs.readFileSync(path.join(DIR, file), 'utf8'));
}

let current = 'en';
let plural = new Intl.PluralRules('en');
const RTL = new Set(['ar']);

/** "pt-BR", "zh-Hans-CN", "es_MX" → closest catalog code, or null. */
function match(tag) {
    if (!tag) return null;
    const lower = String(tag).toLowerCase().replace('_', '-');
    if (catalogs[lower]) return lower;
    const base = lower.split('-')[0];
    return catalogs[base] ? base : null;
}

function setLocale(tag) {
    current = match(tag) ?? 'en';
    plural = new Intl.PluralRules(current);
    return current;
}

const locale = () => current;
const isRtl = () => RTL.has(current);

function t(key, params) {
    let text;
    if (params && typeof params.count === 'number') {
        const rule = plural.select(params.count);
        text = catalogs[current]?.[`${key}_${rule}`] ?? catalogs[current]?.[`${key}_other`] ?? catalogs.en[`${key}_${rule}`] ?? catalogs.en[`${key}_other`];
    }
    text ??= catalogs[current]?.[key] ?? catalogs.en[key] ?? key;
    return params ? text.replace(/\{(\w+)\}/g, (whole, name) => (params[name] === undefined ? whole : String(params[name]))) : text;
}

module.exports = { t, setLocale, locale, match, isRtl, catalogs };
