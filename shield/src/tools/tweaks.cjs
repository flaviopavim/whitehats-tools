'use strict';
/**
 Windows tweaks: a fixed list of preferences of the current user (HKCU only, no administrator), each one applied and
 undone on its own. The original value is written to disk BEFORE anything changes, and success is only reported
 after reading the registry back. Nothing here touches Defender, the firewall, Windows Update or services.
 */
const path = require('node:path');
const { psJson, q } = require('./ps.cjs');
const { jsonStore } = require('../store.cjs');

const SW = 'Software\\Microsoft\\Windows\\CurrentVersion';
const ADV = `${SW}\\Explorer\\Advanced`;
const CDM = `${SW}\\ContentDeliveryManager`;
const dword = (key, name, value) => ({ key, name, kind: 'DWord', value });
const text = (key, name, value) => ({ key, name, kind: 'String', value });

const TWEAKS = [
    { id: 'transparency', group: 'ui', specs: [dword(`${SW}\\Themes\\Personalize`, 'EnableTransparency', 0)] },
    { id: 'menu_delay', group: 'ui', specs: [text('Control Panel\\Desktop', 'MenuShowDelay', '100')] },
    { id: 'ad_id', group: 'privacy', specs: [dword(`${SW}\\AdvertisingInfo`, 'Enabled', 0)] },
    { id: 'tailored', group: 'privacy', specs: [dword(`${SW}\\Privacy`, 'TailoredExperiencesWithDiagnosticDataEnabled', 0)] },
    { id: 'suggestions', group: 'privacy', specs: ['SystemPaneSuggestionsEnabled', 'SoftLandingEnabled', 'SilentInstalledAppsEnabled', 'SubscribedContent-338388Enabled', 'SubscribedContent-338389Enabled'].map((n) => dword(CDM, n, 0)) },
    { id: 'bing_search', group: 'privacy', specs: [dword(`${SW}\\Search`, 'BingSearchEnabled', 0)] },
    { id: 'bg_apps', group: 'background', specs: [dword(`${SW}\\BackgroundAccessApplications`, 'GlobalUserDisabled', 1)] },
    { id: 'startup_delay', group: 'background', specs: [dword(`${SW}\\Explorer\\Serialize`, 'StartupDelayInMSec', 0)] },
    { id: 'restart_apps', group: 'background', specs: [dword('Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon', 'RestartApps', 0)] },
    { id: 'ext', group: 'explorer', specs: [dword(ADV, 'HideFileExt', 0)] },
    { id: 'hidden', group: 'explorer', specs: [dword(ADV, 'Hidden', 1)] },
    { id: 'launch_pc', group: 'explorer', specs: [dword(ADV, 'LaunchTo', 1)] },
    { id: 'no_recent', group: 'explorer', specs: [dword(`${SW}\\Explorer`, 'ShowRecent', 0), dword(`${SW}\\Explorer`, 'ShowFrequent', 0)] },
    { id: 'gamedvr', group: 'games', specs: [dword('System\\GameConfigStore', 'GameDVR_Enabled', 0), dword(`${SW}\\GameDVR`, 'AppCaptureEnabled', 0)] },
    { id: 'gamebar_pad', group: 'games', specs: [dword('Software\\Microsoft\\GameBar', 'UseNexusForGameBarEnabled', 0)] },
    { id: 'sticky', group: 'games', specs: [text('Control Panel\\Accessibility\\StickyKeys', 'Flags', '506')] },
];

/** The real registry. read → [{existed, kind, value}] in the order asked; write takes {key,name,kind,value} or {…, remove:true}. */
const registry = {
    async read(specs) {
        const list = specs.map((s) => `@{k=${q(s.key)};n=${q(s.name)}}`).join(',');
        const rows = await psJson(`@(foreach($i in @(${list})){$k=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($i.k);$v=$null;if($k){$v=$k.GetValue($i.n,$null,'DoNotExpandEnvironmentNames')};if($null -eq $v){@{existed=$false}}else{@{existed=$true;kind=[string]$k.GetValueKind($i.n);value=$v}};if($k){$k.Close()}})|ConvertTo-Json -Compress`, { asArray: true, timeoutMs: 30_000 });
        if (rows.length !== specs.length) throw new Error('registry_read');
        return rows;
    },
    async write(changes) {
        const lines = changes.map((c) => {
            // CreateSubKey opens an existing key without touching its other values
            const open = `$k=[Microsoft.Win32.Registry]::CurrentUser.CreateSubKey(${q(c.key)});`;
            if (c.remove) return `${open}$k.DeleteValue(${q(c.name)},$false);$k.Close();`;
            const value = c.kind === 'DWord' ? `[int]${Number(c.value) | 0}` : q(c.value);
            return `${open}$k.SetValue(${q(c.name)},${value},[Microsoft.Win32.RegistryValueKind]::${c.kind});$k.Close();`;
        });
        await psJson(`$ErrorActionPreference='Stop';try{${lines.join('')}@{ok=1}|ConvertTo-Json -Compress}catch{@{ok=0}|ConvertTo-Json -Compress}`, { timeoutMs: 30_000 });
    },
};

const matches = (spec, cur) => Boolean(cur?.existed) && cur.kind === spec.kind && String(cur.value) === String(spec.value);
const WRITABLE = new Set(['DWord', 'String', 'ExpandString']);

function createTweaks({ dir, reg = registry }) {
    const store = jsonStore(path.join(dir, 'tweaks.json'));
    let journal = store.load() ?? {};
    const byId = new Map(TWEAKS.map((t) => [t.id, t]));
    const save = () => store.save(journal);

    async function list() {
        const current = await reg.read(TWEAKS.flatMap((t) => t.specs));
        let at = 0;
        return TWEAKS.map((t) => {
            const hits = t.specs.filter((s) => matches(s, current[at++])).length;
            return { id: t.id, group: t.group, state: hits === t.specs.length ? 'applied' : hits ? 'partial' : 'original', restorable: Boolean(journal[t.id]) };
        });
    }

    const putBack = (originals) => reg.write(originals.map((o) => (o.existed ? { key: o.key, name: o.name, kind: o.kind, value: o.value } : { key: o.key, name: o.name, remove: true })));
    async function isBack(originals) {
        const now = await reg.read(originals);
        return originals.every((o, i) => (o.existed ? now[i].existed && now[i].kind === o.kind && String(now[i].value) === String(o.value) : !now[i].existed));
    }

    async function apply(id) {
        const t = byId.get(id);
        if (!t) return { error: 'unknown' };
        const current = await reg.read(t.specs);
        if (t.specs.every((s, i) => matches(s, current[i]))) return { ok: true, already: true };
        if (current.some((c) => c.existed && !WRITABLE.has(c.kind))) return { error: 'unexpected_type' };
        const created = !journal[id];
        if (created) {
            journal[id] = t.specs.map((s, i) => ({ key: s.key, name: s.name, existed: current[i].existed, kind: current[i].kind ?? null, value: current[i].value ?? null }));
            save(); // the original is on disk before anything changes
        }
        await reg.write(t.specs).catch(() => undefined);
        const after = await reg.read(t.specs);
        if (t.specs.every((s, i) => matches(s, after[i]))) return { ok: true };
        await putBack(journal[id]).catch(() => undefined);
        if (created && await isBack(journal[id])) { delete journal[id]; save(); }
        return { error: 'denied' };
    }

    async function restore(id) {
        const originals = journal[id];
        if (!originals) return { error: 'nothing' };
        await putBack(originals).catch(() => undefined);
        if (!(await isBack(originals))) return { error: 'denied' }; // keep the record to try again
        delete journal[id];
        save();
        return { ok: true };
    }

    return { list, apply, restore };
}

module.exports = { createTweaks, TWEAKS, registry };
