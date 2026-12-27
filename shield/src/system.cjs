'use strict';
const { execFile } = require('node:child_process');

/**
 WhiteHats Shield integration with Windows: Explorer context menus ("Scan with
 * WhiteHats Shield"), Jump List, keyboard shortcut and whitehats-shield:// links.
 * Start Menu and Desktop shortcuts are created by the WhiteHats Tools installer.
 */

const SECTIONS = new Set(['dash', 'av', 'audit', 'net', 'ports', 'block', 'lan', 'startup', 'tweaks', 'agent', 'clean', 'perf', 'files', 'pw', 'more', 'repair']);
const RUNS = new Set(['quick-scan', 'full-audit']);
const PROTOCOL = 'whitehats-shield';
// The installer deletes these keys when removing Shield (installer/setup.cpp): keep the names in sync.
const SCAN_KEY = 'WhiteHatsShield';
const CTX_ROOTS = ['HKCU\\Software\\Classes\\*\\shell', 'HKCU\\Software\\Classes\\Directory\\shell'];

/** Reads the command line arguments (including those from the Jump List and the context menu). */
function parseArgs(argv) {
    const out = { toolkit: false, section: null, run: null, scan: [] };
    for (let i = 0; i < argv.length; i++) {
        const a = String(argv[i]);
        if (a === '--toolkit') out.toolkit = true;
        else if (a.startsWith('--section=') && SECTIONS.has(a.slice(10))) { out.toolkit = true; out.section = a.slice(10); }
        else if (a.startsWith('--run=') && RUNS.has(a.slice(6))) { out.toolkit = true; out.run = a.slice(6); }
        else if (a === '--scan' && argv[i + 1]) { out.toolkit = true; out.scan.push(String(argv[++i])); }
        else if (a.startsWith('--scan=')) { out.toolkit = true; out.scan.push(a.slice(7)); }
    }
    return out;
}

/** whitehats-shield://section → request to open that section. Links never carry paths nor trigger actions. */
function parseShieldLink(raw) {
    try {
        const url = new URL(raw);
        if (url.protocol !== `${PROTOCOL}:`) return null;
        return { toolkit: true, section: SECTIONS.has(url.hostname) ? url.hostname : 'dash', run: null, scan: [] };
    } catch {
        return null;
    }
}

function createSystem({ app, settings, i18n, onOpen }) {
    const exe = process.execPath;
    const packaged = app.isPackaged;
    const reg = (args) => new Promise((resolve) => execFile('reg.exe', args, { windowsHide: true }, (err) => resolve(!err)));

    const menus = {
        context: { key: SCAN_KEY, label: () => i18n.t('system.ctx_scan'), flag: '--scan' },
    };
    const menuEnabled = (m) => reg(['query', `${CTX_ROOTS[0]}\\${m.key}\\command`]);
    async function setMenu(m, on) {
        if (!packaged) return false;
        let ok = true;
        for (const root of CTX_ROOTS) {
            const key = `${root}\\${m.key}`;
            if (on) {
                ok = (await reg(['add', key, '/ve', '/d', m.label(), '/f'])) && ok;
                ok = (await reg(['add', key, '/v', 'Icon', '/d', `"${exe}"`, '/f'])) && ok;
                ok = (await reg(['add', `${key}\\command`, '/ve', '/d', `"${exe}" ${m.flag} "%1"`, '/f'])) && ok;
            } else {
                await reg(['delete', key, '/f']);
            }
        }
        return ok;
    }

    function setJumpList() {
        if (!packaged) return;
        const task = (args, titleKey, descKey) => ({ program: exe, arguments: args, iconPath: exe, iconIndex: 0, title: i18n.t(titleKey), description: i18n.t(descKey) });
        try {
            app.setUserTasks([
                task('--toolkit', 'system.task_shield', 'system.task_shield_d'),
                task('--toolkit --run=quick-scan', 'system.task_scan', 'system.task_scan_d'),
                task('--toolkit --section=clean', 'system.task_clean', 'system.task_clean_d'),
                task('--toolkit --run=full-audit', 'system.task_audit', 'system.task_audit_d'),
            ]);
        } catch { /* ignore: the Jump List is only a convenience */ }
    }

    let hotkey = null;
    function applyHotkey(globalShortcut, on) {
        try { if (hotkey) globalShortcut.unregister(hotkey); } catch { /* nada */ }
        hotkey = null;
        if (!on) return false;
        const accel = 'CommandOrControl+Alt+S';
        try {
            if (globalShortcut.register(accel, () => onOpen())) { hotkey = accel; return true; }
        } catch { /* nada */ }
        return false;
    }

    return {
        parseArgs, parseShieldLink, packaged, protocol: PROTOCOL,
        /** Called once when the app starts. */
        async init(globalShortcut) {
            setJumpList();
            if (packaged) {
                app.setAsDefaultProtocolClient(PROTOCOL);
            }
            if (settings.get().sysHotkey) applyHotkey(globalShortcut, true);
        },
        async state() {
            return {
                packaged,
                context: packaged ? await menuEnabled(menus.context) : false,
                hotkey: Boolean(settings.get().sysHotkey),
                hotkeyKeys: 'Ctrl+Alt+S',
                link: `${PROTOCOL}://`,
            };
        },
        async set(key, on, globalShortcut) {
            if (key === 'context') return setMenu(menus.context, on);
            if (key === 'hotkey') { const ok = applyHotkey(globalShortcut, on); settings.set({ sysHotkey: on && ok }); return ok || !on; }
            return false;
        },
        unregisterAll(globalShortcut) { try { if (hotkey) globalShortcut.unregister(hotkey); } catch { /* nada */ } },
    };
}

module.exports = { createSystem, parseArgs, parseShieldLink, SECTIONS };
