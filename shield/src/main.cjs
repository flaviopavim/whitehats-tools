'use strict';
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { app, Menu, Tray, globalShortcut } = require('electron');
const { createSettings } = require('./settings.cjs');
const { createToolkit } = require('./tools/index.cjs');
const { createSystem, parseArgs, parseShieldLink } = require('./system.cjs');
const i18n = require('./i18n.cjs');

const ICON = path.join(__dirname, '..', 'build', 'icon.ico');

/** Language chosen in the installer (HKLM) or in a WhiteHats Tools program (HKCU). */
function toolsLang() {
    for (const hive of ['HKCU', 'HKLM']) {
        try {
            const out = execFileSync('reg.exe', ['query', `${hive}\\Software\\WhiteHatsTools`, '/v', 'Lang'], { windowsHide: true, encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] });
            const m = out.match(/REG_SZ\s+(\S+)/);
            if (m) return m[1];
        } catch { /* no saved choice */ }
    }
    return null;
}

/** whitehats-shield:// links arrive as an ordinary argument. */
const parse = (argv) => argv.map(parseShieldLink).find(Boolean) ?? parseArgs(argv);

if (!app.requestSingleInstanceLock()) {
    app.quit();
} else {
    let toolkit = null;
    let tray = null;
    const pending = [];

    function handle(cli) {
        if (!toolkit) { pending.push(cli); return; }
        toolkit.run(cli);
    }

    app.on('second-instance', (_e, argv) => handle(parse(argv.slice(1))));
    app.setAppUserModelId('br.com.whitehats.shield');

    app.whenReady().then(async () => {
        i18n.setLocale(toolsLang() ?? app.getLocale());
        Menu.setApplicationMenu(null);
        const settings = createSettings();
        const system = createSystem({ app, settings, i18n, onOpen: () => toolkit?.open() });
        toolkit = createToolkit({ app, settings, system, globalShortcut });
        toolkit.startGuardIfEnabled();
        void toolkit.startAgent();
        // "--background" is how Shield starts with Windows: only the tray, and nothing at all if nothing is enabled
        if (process.argv.includes('--background')) {
            if (toolkit.background()) showTray();
            else app.quit();
        } else handle(parse(process.argv.slice(1)));
        pending.splice(0).forEach(handle);
        await system.init(globalShortcut);
    });

    function showTray() {
        if (tray) return;
        tray = new Tray(ICON);
        tray.setToolTip('WhiteHats Shield');
        tray.setContextMenu(Menu.buildFromTemplate([
            { label: i18n.t('menu.shield'), click: () => toolkit.open() },
            { label: i18n.t('tray.quit'), click: () => app.quit() },
        ]));
        tray.on('click', () => toolkit.open());
    }

    // With Downloads protection or the agent on, Shield stays in the tray; without them, closing the window quits.
    app.on('window-all-closed', () => {
        if (toolkit?.background()) showTray();
        else app.quit();
    });

    app.on('will-quit', () => { toolkit?.stop(); globalShortcut.unregisterAll(); });
}
