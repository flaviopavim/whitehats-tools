'use strict';
const { execFile } = require('node:child_process');

const PREAMBLE = "$ErrorActionPreference='SilentlyContinue';$ProgressPreference='SilentlyContinue';[Console]::OutputEncoding=[Text.Encoding]::UTF8;";

/**
 Runs a PowerShell script (Windows PowerShell 5.1, present on every Windows) without profile nor execution policy.
 * The script goes in -EncodedCommand: no UI text is interpolated into the command line.
 * Resolves with stdout (text). Rejects on timeout/execution error.
 */
function ps(script, { timeoutMs = 60_000 } = {}) {
    return new Promise((resolve, reject) => {
        if (process.platform !== 'win32') return reject(new Error('windows_only'));
        const encoded = Buffer.from(PREAMBLE + script, 'utf16le').toString('base64');
        execFile('powershell.exe', ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-EncodedCommand', encoded], {
            windowsHide: true, timeout: timeoutMs, maxBuffer: 64 * 1024 * 1024, encoding: 'utf8',
        }, (error, stdout) => {
            if (error && !stdout) return reject(error);
            resolve(String(stdout ?? ''));
        });
    });
}

/** Script printing JSON → object. Always returns an array when `asArray` (PowerShell flattens 1-item lists). */
async function psJson(script, { timeoutMs, asArray = false } = {}) {
    const out = (await ps(script, { timeoutMs })).trim();
    if (!out) return asArray ? [] : null;
    const start = out.search(/[[{]/);
    const value = JSON.parse(start > 0 ? out.slice(start) : out);
    return asArray ? (Array.isArray(value) ? value : [value]) : value;
}

/** Escapes text for a single-quoted PowerShell string. */
const q = (s) => `'${String(s).replace(/'/g, "''")}'`;

module.exports = { ps, psJson, q };
