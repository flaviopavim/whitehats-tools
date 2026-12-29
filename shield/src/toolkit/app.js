'use strict';
(() => {
    const origReplace = Element.prototype.replaceChildren;
    // Accepts nested arrays and skips null/false (native replaceChildren would print "null" on screen).
    Element.prototype.replaceChildren = function replaceChildren(...kids) {
        return origReplace.apply(this, kids.flat(Infinity).filter((k) => k !== null && k !== undefined && k !== false));
    };
    const S = window.shield;
    const T = window.T;

    // ── utilidades ──────────────────────────────────────────────────────────────────────────────
    const $ = (sel, root = document) => root.querySelector(sel);
    function h(tag, props, ...kids) {
        const el = document.createElement(tag);
        for (const [k, v] of Object.entries(props ?? {})) {
            if (v === undefined || v === null || v === false) continue;
            if (k === 'class') el.className = v;
            else if (k === 'text') el.textContent = v;
            else if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
            else if (k === 'value') el.value = v;
            else if (k === 'checked' || k === 'disabled') el[k] = Boolean(v);
            else el.setAttribute(k, v === true ? '' : String(v));
        }
        const add = (c) => {
            if (c === null || c === undefined || c === false) return;
            if (Array.isArray(c)) c.forEach(add);
            else el.append(c instanceof Node ? c : document.createTextNode(String(c)));
        };
        kids.forEach(add);
        return el;
    }
    const svg = (inner) => { const d = document.createElement('div'); d.innerHTML = `<svg viewBox="0 0 24 24">${inner}</svg>`; return d.firstChild; };
    const fmtBytes = (n) => {
        if (!Number.isFinite(n)) return '–';
        const u = ['B', 'KB', 'MB', 'GB', 'TB'];
        let i = 0;
        let v = n;
        while (v >= 1024 && i < u.length - 1) { v /= 1024; i++; }
        return `${v >= 100 || i === 0 ? Math.round(v) : v.toFixed(1)} ${u[i]}`;
    };
    const fmtDate = (ms) => (ms ? new Date(ms).toLocaleString(window.TL, { dateStyle: 'short', timeStyle: 'short' }) : '–');
    const fmtUptime = (s) => { const d = Math.floor(s / 86400); const hh = Math.floor((s % 86400) / 3600); const m = Math.floor((s % 3600) / 60); return d ? `${d}d ${hh}h` : `${hh}h ${m}m`; };
    const ago = (ms) => { const d = Math.floor((Date.now() - ms) / 86_400_000); return d <= 0 ? T('ago.today') : T('ago.d', { n: d }); };
    let toastTimer = 0;
    function toast(text) {
        const el = $('#toast');
        el.textContent = text;
        el.classList.add('show');
        clearTimeout(toastTimer);
        toastTimer = setTimeout(() => el.classList.remove('show'), 3600);
    }
    const guard = async (fn, fallback) => { try { return await fn(); } catch { toast(T('common.error')); return fallback; } };
    const busy = async (btn, fn) => {
        const old = btn.textContent;
        btn.disabled = true;
        try { return await fn(); } finally { btn.disabled = false; btn.textContent = old; }
    };
    const tone = (ok, warn) => (ok ? 'ok' : warn ? 'warn' : 'bad');
    const head = (title, sub, ...actions) => h('div', { class: 'row', style: 'margin-bottom:22px;align-items:flex-start' },
        h('div', { class: 'grow' }, h('h1', { text: title }), h('p', { class: 'sub', style: 'margin:0', text: sub })), h('div', { class: 'row gap' }, actions));

    function ringEl(score) {
        const R = 70;
        const C = 2 * Math.PI * R;
        const color = score >= 80 ? 'var(--ok)' : score >= 55 ? 'var(--warn)' : 'var(--bad)';
        const wrap = h('div', { class: 'ring' });
        wrap.innerHTML = `<svg width="160" height="160" viewBox="0 0 160 160"><circle cx="80" cy="80" r="${R}" fill="none" stroke="#1f1f23" stroke-width="10"/><circle class="arc" cx="80" cy="80" r="${R}" fill="none" stroke="${score == null ? '#333' : color}" stroke-width="10" stroke-linecap="round" stroke-dasharray="${C}" stroke-dashoffset="${C * (1 - (score ?? 0) / 100)}"/></svg>`;
        wrap.append(h('div', { class: 'c' }, h('b', { text: score == null ? '–' : String(score) }), h('span', { text: T('dash.score') })));
        return wrap;
    }

    // ── navigation ──────────────────────────────────────────────────────────────────────────────
    const ICONS = {
        dash: '<path d="M4 13h6V4H4zM14 20h6v-9h-6zM4 20h6v-3H4zM14 8h6V4h-6z"/>',
        av: '<path d="M12 3l8 3v6c0 4.5-3.2 8-8 9-4.8-1-8-4.5-8-9V6z"/><path d="M8.5 12l2.5 2.5L16 9.5"/>',
        audit: '<path d="M9 4h6l1 2h3v14H5V6h3z"/><path d="M9 13l2 2 4-4"/>',
        net: '<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18"/>',
        ports: '<rect x="4" y="5" width="16" height="14" rx="2"/><path d="M8 9v3M12 9v3M16 9v3M7 19v-3h10v3"/>',
        lan: '<circle cx="12" cy="5" r="2.5"/><circle cx="5" cy="19" r="2.5"/><circle cx="19" cy="19" r="2.5"/><path d="M12 7.5V12M5 16.5V12h14v4.5"/>',
        block: '<circle cx="12" cy="12" r="9"/><path d="M5.6 5.6l12.8 12.8"/>',
        startup: '<path d="M12 3v9"/><path d="M6.3 6.8a8 8 0 1 0 11.4 0"/>',
        clean: '<path d="M4 20l8-8M13 5l6 6-7 7-6-6z"/><path d="M16 3l1 2 2 1-2 1-1 2-1-2-2-1 2-1z"/>',
        perf: '<path d="M4 18a8 8 0 1 1 16 0"/><path d="M12 18l4-6"/>',
        agent: '<path d="M12 8a4 4 0 1 0 0 8a4 4 0 0 0 0-8z"/><path d="M12 2v3M12 19v3M2 12h3M19 12h3M5 5l2 2M17 17l2 2M19 5l-2 2M7 17l-2 2"/>',
        tweaks: '<path d="M4 7h10M18 7h2M4 17h4M12 17h8"/><path d="M16 4v6M10 14v6"/>',
        files: '<path d="M4 6a2 2 0 0 1 2-2h4l2 2h6a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z"/>',
        more: '<path d="M12 3v12"/><path d="M7 10l5 5 5-5"/><path d="M4 19h16"/>',
        repair: '<ellipse cx="12" cy="6" rx="7" ry="3"/><path d="M5 6v6c0 1.7 3.1 3 7 3M19 6v4"/><path d="M5 12v6c0 1.7 3.1 3 7 3"/><circle cx="17" cy="17" r="3"/><path d="M19.2 19.2L22 22"/>',
        pw: '<rect x="5" y="11" width="14" height="9" width="14" height="9" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>',
    };
    const sections = {};
    const order = ['dash', 'av', 'audit', 'net', 'ports', 'lan', 'block', 'startup', '-', 'clean', 'perf', 'agent', 'tweaks', 'files', 'more', 'pw', '-', 'repair'];
    let current = null;
    const timers = new Set();
    function show(id) {
        if (!sections[id]) return;
        if (current && sections[current].onHide) sections[current].onHide();
        current = id;
        const main = $('#main');
        for (const [k, s] of Object.entries(sections)) { s.el.style.display = k === id ? '' : 'none'; }
        main.scrollTop = 0;
        for (const b of document.querySelectorAll('#nav button')) b.classList.toggle('on', b.dataset.id === id);
        sections[id].onShow?.();
    }
    function every(ms, fn) { const t = setInterval(fn, ms); timers.add(t); return t; }

    // ── ADMIN / footer ──────────────────────────────────────────────────────────────────────────
    let isAdmin = false;
    function paintAdmin() {
        const b = $('#adminBadge');
        b.textContent = isAdmin ? T('admin.yes') : T('admin.no');
        b.className = `chip ${isAdmin ? 'ok' : ''}`;
        const side = $('.side-foot');
        $('#elev')?.remove();
        if (!isAdmin) side.prepend(h('button', { id: 'elev', class: 'btn sm', title: T('admin.hint'), onclick: () => guard(() => S.elevate()), text: T('admin.elevate') }));
    }

    // ── PAINEL ──────────────────────────────────────────────────────────────────────────────────
    function buildSystem() {
        const box = h("div", { class: "list" });
        const wrap = h("div", {}, h("h2", { text: T("sys.title") }), h("p", { class: "dim small", style: "margin:-4px 0 10px", text: T("sys.sub") }), box);
        async function paint() {
            const st = await guard(() => S.sys.state(), null);
            if (!st) return;
            const sw = (key, label, desc) => {
                const el = h("div", { class: "sw" + (st[key] ? " on" : ""), role: "switch" });
                if (!st.packaged && key !== "hotkey") el.style.opacity = ".4";
                el.addEventListener("click", async () => {
                    if (!st.packaged && key !== "hotkey") { toast(T("sys.dev")); return; }
                    const want = !el.classList.contains("on");
                    const r = await guard(() => S.sys.set(key, want), null);
                    if (!r) return;
                    if (key === "hotkey" && want && !r.ok) toast(T("sys.hotkey_fail"));
                    paint();
                });
                return h("div", { class: "item" }, h("div", { class: "grow" }, h("div", { class: "t", text: label }), h("div", { class: "d", text: desc })), el);
            };
            const copy = h("button", { class: "btn sm", text: T("sys.copy"), onclick: async () => { await S.copy(st.link); toast(T("sys.copied")); } });
            box.replaceChildren(
                sw("context", T("sys.context"), T("sys.context_d")),
                sw("hotkey", T("sys.hotkey", { keys: st.hotkeyKeys }), T("sys.hotkey_d")),
                h("div", { class: "item" }, h("div", { class: "grow" }, h("div", { class: "t" }, T("sys.link") + ": ", h("span", { class: "mono", text: st.link })), h("div", { class: "d", text: T("sys.link_d") })), copy),
                h("div", { class: "dim small", style: "margin:6px 2px", text: T("sys.jump") }));
        }
        void paint();
        return wrap;
    }

    function buildRepair() {
        const el = h('div');
        const body = h('div');
        el.append(head(T('repair.title'), T('repair.sub')), body);
        async function paint() {
            const st = await guard(() => S.repair.state(), null);
            if (!st) return;
            body.replaceChildren(
                h('div', { class: 'card' },
                    h('ul', { style: 'margin:0 0 14px;padding-left:20px;line-height:1.7' }, ['f1', 'f2', 'f3', 'f4'].map((k) => h('li', { text: T(`repair.${k}`) }))),
                    st.available
                        ? h('div', { class: 'row gap' }, h('button', { class: 'btn primary', text: T('repair.open'), onclick: () => S.repair.open() }))
                        : h('div', { class: 'notice warn', text: T('repair.missing') }),
                    h('p', { class: 'dim small', style: 'margin:12px 0 0', text: T('repair.admin') })),
                h('p', { class: 'dim small', style: 'margin:12px 2px', text: T('repair.tip') }));
        }
        return { el, onShow: paint };
    }

    function buildDash() {
        const el = h('div');
        const ringHost = h('div');
        const info = h('div', { class: 'grow' });
        const cards = h('div', { class: 'grid g4', style: 'margin-top:14px' });
        let lastAudit = null;
        let ov = null;

        const fullBtn = h('button', { class: 'btn primary', text: T('dash.full') });
        const progress = h('div', { class: 'scan-line', style: 'margin-top:10px' });

        function paintRing() {
            ringHost.replaceChildren(ringEl(lastAudit?.score ?? null));
            info.replaceChildren(
                h('h1', { style: 'font-size:18px', text: T('audit.score') }),
                h('p', { class: 'sub', style: 'margin:4px 0 12px', text: lastAudit ? T('dash.score_at', { when: fmtDate(lastAudit.at) }) : T('dash.score_none') }),
                h('div', { class: 'row gap wrap' }, fullBtn, h('span', { class: 'dim small', text: T('dash.full_hint') })), progress);
        }
        function stat(label, value, sub, ratio, cls) {
            return h('div', { class: 'card stat' }, h('span', { text: label }), h('b', { text: value }), sub ? h('span', { text: sub }) : null,
                ratio != null ? h('div', { class: `bar ${cls ?? ''}`, style: 'margin-top:10px' }, h('i', { style: `width:${Math.min(100, Math.max(0, ratio))}%` })) : null);
        }
        function paintCards() {
            if (!ov) return;
            const d = ov.defender;
            const sys = ov.stats.drives.find((x) => /^C:/i.test(x.root)) ?? ov.stats.drives[0];
            const ramPct = Math.round((ov.stats.ramUsed / ov.stats.ramTotal) * 100);
            const cpuCls = ov.stats.cpu > 85 ? 'bad' : ov.stats.cpu > 60 ? 'warn' : '';
            const ramCls = ramPct > 90 ? 'bad' : ramPct > 75 ? 'warn' : '';
            const diskPct = sys ? Math.round(((sys.total - sys.free) / sys.total) * 100) : 0;
            cards.replaceChildren(
                h('div', { class: 'card stat' }, h('span', { text: T('dash.protection') }),
                    h('div', { class: 'row', style: 'margin:6px 0' }, h('span', { class: `dot ${d.available && d.realtime ? 'ok' : 'bad'}` }), h('b', { style: 'font-size:18px', text: d.available ? (d.realtime ? T('common.on') : T('common.off')) : T('common.unknown') })),
                    h('span', { text: d.available ? `${T('dash.sigs')}: ${T('dash.sigs_days', { n: d.signatureAgeDays })}` : T('av.def_unavail') })),
                stat(T('dash.cpu'), `${ov.stats.cpu}%`, T('perf.cores', { n: ov.stats.cores }), ov.stats.cpu, cpuCls),
                stat(T('dash.ram'), `${ramPct}%`, `${fmtBytes(ov.stats.ramUsed)} / ${fmtBytes(ov.stats.ramTotal)}`, ramPct, ramCls),
                stat(T('dash.disk'), sys ? fmtBytes(sys.free) : '–', sys ? `${sys.root} · ${fmtBytes(sys.total)}` : '', diskPct, diskPct > 92 ? 'bad' : diskPct > 80 ? 'warn' : ''));
        }
        async function refresh() {
            ov = await guard(() => S.overview(), ov);
            if (!ov) return;
            isAdmin = ov.admin;
            paintAdmin();
            paintCards();
            miniGuard.paint(ov.guard);
            miniQ.textContent = String(ov.quarantine);
            $('#ver').textContent = `v${ov.version}`;
        }

        const miniGuard = {
            sw: h('div', { class: 'sw', role: 'switch' }),
            paint(on) { this.sw.classList.toggle('on', on); },
        };
        miniGuard.sw.addEventListener('click', async () => {
            const on = !miniGuard.sw.classList.contains('on');
            const res = await guard(() => S.av.guardSet(on), on);
            miniGuard.paint(res);
            toast(T(res ? 'toast.guard_on' : 'toast.guard_off'));
        });
        const miniQ = h('b', { style: 'font:700 26px var(--mono)', text: '0' });

        fullBtn.addEventListener('click', () => busy(fullBtn, async () => {
            fullBtn.textContent = T('common.working');
            progress.textContent = T('dash.step_audit');
            lastAudit = await guard(() => S.audit.run(), null);
            if (lastAudit) { sections.audit.setResult?.(lastAudit); paintRing(); }
            progress.textContent = T('dash.step_scan');
            const res = await guard(() => sections.av.scanNow('quick'), null);
            progress.textContent = res ? (res.threats.length ? T('dash.done_threats', { n: res.threats.length }) : T('dash.done_clean')) : '';
            refresh();
        }));

        const quick = h('div', { class: 'grid g4' },
            [['av', 'dash.q_scan'], ['clean', 'dash.q_clean'], ['audit', 'dash.q_audit'], ['startup', 'dash.q_startup']].map(([id, key]) =>
                h('button', { class: 'card', style: 'text-align:left;cursor:pointer;color:inherit;font:inherit', onclick: () => show(id) }, h('div', { style: 'width:22px;height:22px;margin-bottom:8px' }, svg(ICONS[id]).cloneNode(true)), h('b', { text: T(key) }))));
        for (const s of quick.querySelectorAll('svg')) { s.setAttribute('width', '22'); s.setAttribute('height', '22'); s.setAttribute('fill', 'none'); s.setAttribute('stroke', '#fff'); s.setAttribute('stroke-width', '1.7'); s.setAttribute('stroke-linecap', 'round'); s.setAttribute('stroke-linejoin', 'round'); }

        el.append(head(T('dash.title'), T('dash.sub')),
            h('div', { class: 'card row', style: 'gap:28px;padding:22px 26px' }, ringHost, info),
            cards,
            h('div', { class: 'grid g2', style: 'margin-top:12px' },
                h('div', { class: 'card row' }, h('div', { class: 'grow' }, h('b', { text: T('dash.guard') }), h('div', { class: 'dim small', text: T('av.guard_d') })), miniGuard.sw),
                h('div', { class: 'card row', style: 'cursor:pointer', onclick: () => show('av') }, h('div', { class: 'grow' }, h('span', { class: 'dim', text: T('dash.quarantine') })), miniQ)),
            h('h2', { text: T('dash.quick') }), quick, buildSystem());
        paintRing();
        return {
            el,
            setAudit(a) { lastAudit = a; paintRing(); },
            runFull() { fullBtn.click(); },
            async onShow() {
                if (!lastAudit) { const last = await S.audit.last(); if (last) { lastAudit = last; paintRing(); } }
                refresh();
                this.t = every(4000, refresh);
            },
            onHide() { clearInterval(this.t); timers.delete(this.t); },
        };
    }

    // ── ANTIVIRUS ───────────────────────────────────────────────────────────────────────────────
    function buildAv() {
        const el = h('div');
        const defBox = h('div');
        const scanBtns = h('div', { class: 'grid g4' });
        const useDef = h('input', { type: 'checkbox', class: 'ck', checked: true });
        const prog = h('div', { class: 'card', style: 'display:none;margin-top:12px' });
        const progBar = h('div', { class: 'bar ind' }, h('i'));
        const progText = h('div', { style: 'margin-top:10px' });
        const progFile = h('div', { class: 'scan-line ell', style: 'margin-top:4px' });
        const cancelBtn = h('button', { class: 'btn sm', text: T('common.cancel'), onclick: () => S.av.cancel() });
        prog.append(h('div', { class: 'row' }, h('div', { class: 'grow' }, progBar), cancelBtn), progText, progFile);
        const results = h('div', { style: 'margin-top:12px' });
        const qBox = h('div', { class: 'list' });
        const histBox = h('div', { class: 'list' });
        const vtBox = h('div');
        let scanning = false;
        let lastCount = 0;

        S.av.onEvent((e) => {
            if (e.type !== 'progress') return;
            lastCount = e.scanned;
            progText.textContent = e.phase === 'verify' ? T('av.verify') : T('av.progress', { n: e.scanned.toLocaleString(window.TL), t: e.threats });
            progFile.textContent = e.current ?? '';
        });

        S.onExtScan((e) => {
            if (e.state === "start") {
                scanning = true;
                prog.style.display = "";
                results.replaceChildren();
                progText.textContent = T("av.ext_scanning", { n: e.count });
                progFile.textContent = "";
                for (const b of scanBtns.querySelectorAll("button")) b.disabled = true;
                return;
            }
            scanning = false;
            prog.style.display = "none";
            for (const b of scanBtns.querySelectorAll("button")) b.disabled = false;
            if (e.state === "done") showResult(e.res, null); else toast(T("common.error"));
        });

        function threatCard(t, onGone) {
            const vt = h('div', { class: 'vt small' });
            const card = h('div', { class: 'item' });
            const verdict = h('span', { class: `chip ${t.verdict === 'malicious' ? 'bad' : 'warn'}`, text: T(`av.v.${t.verdict}`) });
            const vtBtn = h('button', { class: 'btn sm', text: T('av.vt') });
            vtBtn.addEventListener('click', () => busy(vtBtn, async () => {
                vtBtn.textContent = T('av.vt_checking');
                const r = await guard(() => S.av.vt(t.id), null);
                if (!r) return;
                if (r.error === 'no_key') vt.textContent = T('av.vt_nokey');
                else if (r.error === 'bad_key') vt.textContent = T('av.vt_badkey');
                else if (r.error === 'rate_limit') vt.textContent = T('av.vt_rate');
                else if (r.error) vt.textContent = T('common.error');
                else if (!r.known) vt.textContent = T('av.vt_unknown');
                else {
                    const total = r.malicious + r.suspicious + r.harmless + r.undetected;
                    vt.replaceChildren(h('span', { class: `chip ${r.malicious > 3 ? 'bad' : r.malicious > 0 ? 'warn' : 'ok'}`, text: T('av.vt_res', { m: r.malicious, t: total }) }), ' ',
                        h('button', { class: 'btn sm', text: T('av.vt_open'), onclick: () => S.av.vtOpen(t.sha256) }));
                }
            }));
            const qBtn = h('button', { class: 'btn sm danger', text: T('av.quarantine') });
            qBtn.addEventListener('click', () => busy(qBtn, async () => {
                const r = await guard(() => S.av.quarantine([t.id]), null);
                if (r?.done.length) { toast(T('av.quarantined')); card.remove(); onGone?.(); renderQuarantine(); }
                else if (r) toast(T('av.quarantine_fail'));
            }));
            const trustBtn = h('button', { class: 'btn sm', text: T('av.trust') });
            trustBtn.addEventListener('click', () => busy(trustBtn, async () => {
                if (await guard(() => S.av.trust(t.id), false)) { toast(T('av.trusted')); card.remove(); onGone?.(); renderTrusted(); }
            }));
            card.append(h('div', { class: 'grow', style: 'min-width:0' },
                h('div', { class: 'row gap wrap' }, verdict, h('span', { class: 't ell', text: t.name }), h('span', { class: 'dim small mono', text: T('av.score', { n: t.score }) })),
                h('div', { class: 'd ell', text: t.dir }),
                h('ul', {}, t.findings.map((f) => h('li', { text: f.text }))), vt),
            h('div', { class: 'row gap', style: 'flex:none' }, vtBtn, h('button', { class: 'btn sm', text: T('common.reveal'), onclick: () => S.av.reveal(t.id) }), t.locked ? null : trustBtn, t.locked ? null : qBtn));
            return card;
        }

        function showResult(res, defRes) {
            const frag = [];
            if (res.cancelled) frag.push(h('div', { class: 'notice', text: T('av.cancelled') }));
            else if (!res.threats.length) frag.push(h('div', { class: 'notice', style: 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6', text: T('av.result_clean', { n: res.scanned.toLocaleString(window.TL), s: (res.ms / 1000).toFixed(1) }) }));
            else frag.push(h('div', { class: 'notice warn', text: T('av.result_n', { n: res.threats.length, f: res.scanned.toLocaleString(window.TL), s: (res.ms / 1000).toFixed(1) }) }));
            if (defRes) {
                if (!defRes.detections.length) frag.push(h('div', { class: 'notice', style: 'margin-top:8px', text: T('av.def_clean') }));
                else frag.push(h('div', { class: 'notice bad', style: 'margin-top:8px' }, h('b', { text: T('av.def_found', { n: defRes.detections.length }) }), h('ul', { style: 'margin:6px 0 0;padding-left:18px' }, defRes.detections.map((d) => h('li', { text: `${d.name} — ${d.resources.join(', ')}` })))));
            }
            if (res.threats.length) {
                frag.push(h('div', { class: 'small dim', style: 'margin:10px 2px', text: T('av.disclaimer') }));
                frag.push(h('div', { class: 'list' }, res.threats.map((t) => threatCard(t))));
            }
            results.replaceChildren(...frag);
        }

        async function scanNow(mode) {
            if (scanning) return null;
            scanning = true;
            prog.style.display = '';
            results.replaceChildren();
            progText.textContent = T('av.scanning');
            progFile.textContent = '';
            for (const b of scanBtns.querySelectorAll('button')) b.disabled = true;
            try {
                const wantDef = useDef.checked && (mode === 'quick' || mode === 'full');
                const defP = wantDef ? S.av.defScan(mode).catch(() => ({ detections: [] })) : null;
                const res = await S.av.scan(mode);
                if (!res.picked) return null;
                let defRes = null;
                if (defP) { progText.textContent = T('av.def_scanning'); progFile.textContent = ''; defRes = await defP; }
                showResult(res, defRes);
                return res;
            } catch {
                toast(T('common.error'));
                return null;
            } finally {
                scanning = false;
                prog.style.display = 'none';
                for (const b of scanBtns.querySelectorAll('button')) b.disabled = false;
                refreshDefender();
            }
        }

        for (const [mode, k] of [['quick', 'quick'], ['full', 'full'], ['file', 'file'], ['folder', 'folder']]) {
            scanBtns.append(h('button', { class: 'card', style: 'text-align:left;cursor:pointer;color:inherit;font:inherit', onclick: () => scanNow(mode) },
                h('b', { text: T(`av.${k}`) }), h('div', { class: 'dim small', style: 'margin-top:4px', text: T(`av.${k}_d`) })));
        }

        async function refreshDefender() {
            const d = await S.av.defStatus().catch(() => ({ available: false }));
            const updBtn = h('button', { class: 'btn sm', text: T('av.def_update') });
            updBtn.addEventListener('click', () => busy(updBtn, async () => { updBtn.textContent = T('av.def_updating'); await guard(() => S.av.defUpdate()); refreshDefender(); }));
            let line;
            if (!d.available) line = T('av.def_unavail');
            else if (!d.enabled) line = T('av.def_off');
            else line = T('av.def_ok', { rt: d.realtime ? T('common.on') : T('common.off') });
            defBox.replaceChildren(
                h('div', { class: 'card row' }, h('span', { class: `dot ${d.available && d.enabled && d.realtime ? 'ok' : d.available ? 'warn' : 'bad'}` }),
                    h('div', { class: 'grow' }, h('b', { text: T('av.def') }), h('div', { class: 'dim small', text: line }),
                        d.available ? h('div', { class: 'dim small', text: `${T('av.def_sig', { v: d.signatureVersion ?? '–', age: T('dash.sigs_days', { n: d.signatureAgeDays }) })} · ${T('av.def_lastq', { d: d.lastQuick ? fmtDate(d.lastQuick) : T('av.never') })}` }) : null),
                    d.available ? updBtn : null),
                h('div', { class: 'card row', style: 'margin-top:8px' }, h('span', { class: 'dot ok' }), h('div', { class: 'grow' }, h('b', { text: T('av.own') }), h('div', { class: 'dim small', text: T('av.own_desc') }))));
        }

        async function renderQuarantine() {
            const list = await S.av.qlist().catch(() => []);
            if (!list.length) { qBox.replaceChildren(h('div', { class: 'empty', text: T('av.qempty') })); return; }
            qBox.replaceChildren(...list.sort((a, b) => b.at - a.at).map((e) => h('div', { class: 'item' },
                h('div', { class: 'grow', style: 'min-width:0' }, h('div', { class: 't ell', text: e.original.split('\\').pop() }), h('div', { class: 'd ell', text: `${e.original} · ${fmtBytes(e.size)} · ${fmtDate(e.at)}` })),
                h('div', { class: 'row gap' },
                    h('button', { class: 'btn sm', text: T('av.restore'), onclick: async () => { const r = await guard(() => S.av.restore(e.id), null); if (r?.path) { toast(T('av.restored', { p: r.path })); renderQuarantine(); } } }),
                    h('button', { class: 'btn sm danger', text: T('av.delete'), onclick: async () => { if (await guard(() => S.av.qdelete(e.id), false)) { toast(T('av.deleted')); renderQuarantine(); } } })))));
        }

        const sysBox = h('div', { style: 'margin-top:12px' });
        const sysBtn = h('button', { class: 'btn primary', text: T('av.sys_run') });
        sysBtn.addEventListener('click', () => busy(sysBtn, async () => {
            sysBtn.textContent = T('av.sys_running');
            sysBox.replaceChildren();
            const r = await guard(() => S.av.system(), null);
            if (!r) return;
            const note = T('av.sys_done', { p: r.processes, s: r.startup });
            sysBox.replaceChildren(
                r.threats.length
                    ? [h('div', { class: 'notice warn', text: `${T('av.sys_found', { n: r.threats.length })} ${note}` }), h('div', { class: 'small dim', style: 'margin:10px 2px', text: T('av.sys_hint') }), h('div', { class: 'list' }, r.threats.map((t) => threatCard(t)))]
                    : h('div', { class: 'notice', style: 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6', text: `${T('av.sys_clean')} ${note}` }),
                r.hidden && !r.admin ? h('div', { class: 'small dim', style: 'margin:8px 2px', text: T('av.sys_admin', { n: r.hidden }) }) : null);
        }));

        const trustBox = h('div', { class: 'list' });
        async function renderTrusted() {
            const list = await S.av.tlist().catch(() => []);
            if (!list.length) { trustBox.replaceChildren(h('div', { class: 'empty', text: T('av.tempty') })); return; }
            trustBox.replaceChildren(...list.sort((a, b) => b.at - a.at).map((e) => h('div', { class: 'item' },
                h('div', { class: 'grow', style: 'min-width:0' }, h('div', { class: 't ell', text: e.path.split('\\').pop() }), h('div', { class: 'd ell', text: `${e.path} · ${fmtDate(e.at)}` })),
                h('button', { class: 'btn sm', text: T('av.untrust'), onclick: async () => { await guard(() => S.av.untrust(e.sha256), false); renderTrusted(); } }))));
        }

        async function renderHistory() {
            const list = await S.av.defHistory().catch(() => []);
            histBox.replaceChildren(...(list.length ? list.map((e) => h('div', { class: 'item' }, h('div', { class: 'grow', style: 'min-width:0' }, h('div', { class: 't ell', text: e.name }), h('div', { class: 'd ell', text: `${fmtDate(e.at)} · ${e.resources.join(', ')}` })))) : [h('div', { class: 'empty', text: T('av.history_empty') })]));
        }

        async function renderVt() {
            const st = await S.av.vtState();
            const input = h('input', { class: 'tx', type: 'password', placeholder: st.hasKey ? T('av.vtkey_have') : 'x'.repeat(8) + '…', autocomplete: 'off', spellcheck: 'false' });
            vtBox.replaceChildren(h('div', { class: 'card' }, h('b', { text: T('av.vtkey') }), h('div', { class: 'dim small', style: 'margin:3px 0 10px', text: T('av.vtkey_d') }),
                h('div', { class: 'row gap' }, h('div', { class: 'grow' }, input),
                    h('button', { class: 'btn', text: T('av.vtkey_save'), onclick: async () => { const r = await guard(() => S.av.vtSet(input.value), null); if (r?.error) toast(T('av.vtkey_invalid')); else if (r) { toast(T('av.vtkey_saved')); renderVt(); } } }),
                    st.hasKey ? h('button', { class: 'btn danger', text: T('av.vtkey_remove'), onclick: async () => { await guard(() => S.av.vtSet('')); toast(T('av.vtkey_removed')); renderVt(); } }) : null)));
        }

        const guardSw = h('div', { class: 'sw', role: 'switch' });
        guardSw.addEventListener('click', async () => {
            const on = !guardSw.classList.contains('on');
            const r = await guard(() => S.av.guardSet(on), on);
            guardSw.classList.toggle('on', r);
            toast(T(r ? 'toast.guard_on' : 'toast.guard_off'));
        });

        S.av.onGuardThreat((t) => {
            toast(T('av.guard_alert', { name: t.name, v: T(`av.v.${t.verdict}`).toLowerCase() }));
            results.prepend(h('div', { class: 'list', style: 'margin-bottom:10px' }, threatCard(t)));
        });

        el.append(head(T('av.title'), T('av.sub')),
            h('h2', { text: T('av.engines') }), defBox,
            h('h2', { text: T('av.scan') }), scanBtns,
            h('label', { class: 'row gap', style: 'margin-top:12px;cursor:pointer' }, useDef, h('span', { text: T('av.use_def') })),
            prog, results,
            h('h2', { text: T('av.sys') }), h('div', { class: 'card row' }, h('div', { class: 'grow dim small', text: T('av.sys_d') }), sysBtn), sysBox,
            h('h2', { text: T('av.qtitle') }), h('p', { class: 'dim small', style: 'margin:-4px 0 10px', text: T('av.qdesc') }), qBox,
            h('h2', { text: T('av.ttitle') }), h('p', { class: 'dim small', style: 'margin:-4px 0 10px', text: T('av.tdesc') }), trustBox,
            h('h2', { text: T('av.guard') }), h('div', { class: 'card row' }, h('div', { class: 'grow dim small', text: T('av.guard_d') }), guardSw),
            h('h2', { text: 'VirusTotal' }), vtBox,
            h('h2', { text: T('av.history') }), histBox);
        return {
            el, scanNow,
            async onShow() {
                refreshDefender(); renderQuarantine(); renderTrusted(); renderHistory(); renderVt();
                guardSw.classList.toggle('on', await S.av.guardGet().catch(() => false));
            },
        };
    }

    // ── AUDITORIA ───────────────────────────────────────────────────────────────────────────────
    function buildAudit() {
        const el = h('div');
        const body = h('div');
        const runBtn = h('button', { class: 'btn primary', text: T('audit.run') });
        let fixable = new Set();

        function render(res) {
            fixable = new Set(res.fixable ?? []);
            const detail = (c) => {
                const key = `a.${c.id}.d`;
                return T(key, { d: c.detail ?? '' });
            };
            const row = (c) => h('div', { class: 'item' },
                h('span', { class: `dot ${c.status === 'ok' ? 'ok' : c.status === 'warn' ? 'warn' : c.status === 'bad' ? 'bad' : ''}`, style: 'margin-top:6px' }),
                h('div', { class: 'grow' }, h('div', { class: 'row gap' }, h('span', { class: 't', text: T(`a.${c.id}`) }), h('span', { class: `chip ${c.status === 'ok' ? 'ok' : c.status === 'warn' ? 'warn' : c.status === 'bad' ? 'bad' : ''}`, text: T(`audit.s.${c.status}`) })), h('div', { class: 'd', text: detail(c) })),
                c.status !== 'ok' && fixable.has(c.id) ? h('button', { class: 'btn sm', text: T('audit.fix'), onclick: () => S.audit.fix(c.id) }) : null);
            const problems = res.checks.filter((c) => c.status === 'bad' || c.status === 'warn').sort((a, b) => (a.status === 'bad' ? 0 : 1) - (b.status === 'bad' ? 0 : 1));
            const good = res.checks.filter((c) => c.status === 'ok');
            const unknown = res.checks.filter((c) => c.status === 'unknown');
            body.replaceChildren(
                h('div', { class: 'card row', style: 'gap:28px;padding:22px 26px' }, ringEl(res.score), h('div', { class: 'grow' }, h('h1', { style: 'font-size:18px', text: T('audit.score') }),
                    h('p', { class: 'sub', style: 'margin:4px 0 0', text: `${res.os?.product ?? ''} ${res.os?.display ?? ''} · build ${res.os?.build ?? ''}.${res.os?.ubr ?? ''}` }))),
                problems.length ? [h('h2', { text: `${T('audit.problems')} (${problems.length})` }), h('div', { class: 'list' }, problems.map(row))] : null,
                good.length ? [h('h2', { text: `${T('audit.good')} (${good.length})` }), h('div', { class: 'list' }, good.map(row))] : null,
                unknown.length ? [h('h2', { text: `${T('audit.unknown')} (${unknown.length})` }), h('p', { class: 'dim small', style: 'margin:-4px 0 10px', text: T('audit.unknown_d') }), h('div', { class: 'list' }, unknown.map(row))] : null);
        }

        runBtn.addEventListener('click', () => busy(runBtn, async () => {
            runBtn.textContent = T('audit.running');
            body.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' })));
            const res = await guard(() => S.audit.run(), null);
            if (res) { render(res); sections.dash.setAudit(res); } else body.replaceChildren();
        }));
        el.append(head(T('audit.title'), T('audit.sub'), runBtn), body);
        let ran = false;
        return { el, setResult: (r) => { ran = true; render(r); }, onShow() { if (!ran) { ran = true; runBtn.click(); } } };
    }

    // -- Ports
    function buildPorts() {
        const el = h('div');
        const box = h('div', { class: 'list' });
        const filter = h('input', { type: 'search', class: 'tx', placeholder: T('ports.filter'), style: 'margin:0 0 10px' });
        const number = h('input', { type: 'text', inputmode: 'numeric', placeholder: '3389', maxlength: '5' });
        const proto = h('select', {}, h('option', { value: 'TCP', text: 'TCP' }), h('option', { value: 'UDP', text: 'UDP' }));
        const blockBtn = h('button', { class: 'btn primary', text: T('block.add') });
        const refresh = h('button', { class: 'btn', text: T('common.refresh') });
        let list = [];
        const paint = () => {
            const q = filter.value.trim().toLowerCase();
            const shown = list.filter((p) => !q || `${p.proto} ${p.port} ${p.process ?? ''} ${p.usual ?? ''} ${p.services.join(' ')}`.toLowerCase().includes(q));
            box.replaceChildren(...(shown.length ? shown.map((p) => h('div', { class: 'item' },
                h('span', { class: `dot ${p.blocked ? 'ok' : p.reachable ? 'warn' : ''}`, style: 'margin-top:6px' }),
                h('div', { class: 'grow' },
                    h('div', { class: 't', text: `${p.proto} ${p.port}${p.usual ? ` · ${p.usual}` : ''}` }),
                    h('div', { class: 'd', title: p.path ?? '', text: `${p.process ?? T('ports.nobody')}${p.services.length ? ` (${p.services.join(', ')})` : ''} · ${T(p.blocked ? 'ports.blocked' : p.reachable ? 'ports.network' : 'ports.local')}` })),
                h('button', { class: 'btn sm', text: T(p.blocked ? 'block.remove' : 'block.add'), onclick: () => change(p.proto, p.port, !p.blocked) }))) : [h('div', { class: 'empty', text: T('ports.none') })]));
        };
        async function load() {
            box.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' })));
            list = (await guard(() => S.ports.list(), [])) ?? [];
            paint();
        }
        async function change(pr, port, block) {
            const r = await guard(() => (block ? S.ports.block(pr, port) : S.ports.unblock(pr, port)), null);
            if (!r) return;
            if (r.error) toast(T(`ports.err_${r.error}`));
            else await load();
        }
        filter.addEventListener('input', paint);
        refresh.addEventListener('click', () => busy(refresh, load));
        blockBtn.addEventListener('click', () => change(proto.value, Number(number.value), true));
        el.append(head(T('ports.title'), T('ports.sub'), refresh),
            h('div', { class: 'card' }, h('b', { text: T('ports.block_title') }),
                h('div', { class: 'form', style: 'margin-top:10px' },
                    h('label', { class: 'field', style: 'width:110px' }, h('span', { text: T('ports.proto') }), proto),
                    h('label', { class: 'field', style: 'width:160px' }, h('span', { text: T('ports.number') }), number),
                    blockBtn),
                h('div', { class: 'dim small', style: 'margin-top:10px', text: T('ports.note') })),
            h('h2', { text: T('ports.list') }), filter, box);
        return { el, onShow() { load(); } };
    }

    // -- Network tools
    function buildLan() {
        const el = h('div');
        const mono = 'white-space:pre-wrap;max-height:320px;overflow:auto;font:12px var(--mono);margin:12px 0 0';
        const input = (key, value = '') => h('input', { type: 'text', class: 'grow', placeholder: T(key), value, maxlength: '253' });
        const button = (key, onclick, cls = 'btn') => h('button', { class: cls, text: T(key), onclick });
        const rows = (list, line) => (list.length ? list.map((x) => h('div', { class: 'item' }, h('div', { class: 'grow' }, ...line(x)))) : [h('div', { class: 'empty', text: T('lan.none') })]);

        const target = input('lan.host', '1.1.1.1');
        const out = h('pre', { style: mono });
        let timer = 0;
        async function poll() {
            const r = await S.lan.read().catch(() => null);
            if (!r) return;
            out.textContent = r.text;
            out.scrollTop = out.scrollHeight;
            if (r.running) timer = setTimeout(poll, 400);
        }
        async function run(kind) {
            clearTimeout(timer);
            const r = await guard(() => S.lan.start(kind, target.value), null);
            if (r?.error) toast(T('lan.err_target'));
            else if (r) poll();
        }

        const devBox = h('div', { class: 'list' });
        const devBtn = button('lan.search', () => busy(devBtn, async () => {
            devBtn.textContent = T('lan.searching');
            const list = await guard(() => S.lan.devices(), null);
            if (list) devBox.replaceChildren(...rows(list, (d) => [h('div', { class: 't', text: `${d.ip}${d.name ? ` · ${d.name}` : ''}` }), h('div', { class: 'd', text: d.mac })]));
        }), 'btn primary');

        const host = input('lan.host', '127.0.0.1');
        const portBox = h('div', { class: 'list' });
        const portBtn = button('lan.check', () => busy(portBtn, async () => {
            const r = await guard(() => S.lan.ports(host.value), null);
            if (!r) return;
            if (r.error) toast(T(`lan.err_${r.error}`));
            else portBox.replaceChildren(...rows(r.ports, (p) => [h('div', { class: 't', text: `${p.port} · ${p.service}` })]));
        }), 'btn primary');

        const mac = input('lan.mac');
        const wakeBtn = button('lan.wake', async () => toast(T((await guard(() => S.lan.wake(mac.value), false)) ? 'lan.sent' : 'lan.err_mac')), 'btn primary');

        const inv = h('pre', { style: mono });
        const invBtn = button('lan.collect', () => busy(invBtn, async () => { inv.textContent = (await guard(() => S.lan.inventory(), '')) ?? ''; saveBtn.disabled = !inv.textContent; }), 'btn primary');
        const saveBtn = button('lan.save', async () => { if (await guard(() => S.lan.save(inv.textContent), false)) toast(T('lan.saved')); });
        saveBtn.disabled = true;

        const card = (...kids) => h('div', { class: 'card' }, ...kids);
        el.append(head(T('lan.title'), T('lan.sub')),
            h('h2', { text: T('lan.diag') }), card(h('div', { class: 'row gap wrap' }, target, button('lan.ping', () => run('ping'), 'btn primary'), button('lan.trace', () => run('trace')), button('lan.dns', () => run('dns')), button('lan.config', () => run('config')), button('lan.stop', () => S.lan.stop())), out),
            h('h2', { text: T('lan.devices') }), card(h('div', { class: 'row gap' }, devBtn, h('span', { class: 'dim small', text: T('lan.devices_d') }))), devBox,
            h('h2', { text: T('lan.ports') }), card(h('div', { class: 'row gap' }, host, portBtn)), portBox,
            h('h2', { text: T('lan.wol') }), card(h('div', { class: 'row gap' }, mac, wakeBtn), h('p', { class: 'dim small', text: T('lan.wol_d') })),
            h('h2', { text: T('lan.pc') }), card(h('div', { class: 'row gap' }, invBtn, saveBtn), inv));
        return { el };
    }

    // -- Blocked sites
    function buildBlock() {
        const el = h('div');
        const box = h('div', { class: 'list' });
        const input = h('input', { type: 'text', class: 'grow', placeholder: T('block.placeholder'), maxlength: '2048' });
        const btn = h('button', { class: 'btn primary', text: T('block.add') });
        const paint = (list) => {
            box.replaceChildren(...(list.length ? list.map((e) => h('div', { class: 'item' },
                h('div', { class: 'grow' }, h('div', { class: 't', text: e.host + e.path }), h('div', { class: 'd', text: T(e.path ? 'block.page' : 'block.site') })),
                h('button', { class: 'btn sm', text: T('block.remove'), onclick: () => change(S.block.remove(e.host + e.path)) }))) : [h('div', { class: 'empty', text: T('block.empty') })]));
        };
        async function change(promise) {
            const r = await guard(() => promise, null);
            if (!r) return false;
            if (r.list) paint(r.list);
            if (r.error) toast(T(`block.err_${r.error}`));
            else toast(T('block.done'));
            return !r.error;
        }
        const submit = () => busy(btn, async () => { if (await change(S.block.add(input.value))) input.value = ''; });
        btn.addEventListener('click', submit);
        input.addEventListener('keydown', (ev) => { if (ev.key === 'Enter') submit(); });
        el.append(head(T('block.title'), T('block.sub')), h('div', { class: 'card row', style: 'gap:10px' }, input, btn),
            h('p', { class: 'dim small', text: T('block.note') }), h('h2', { text: T('block.list') }), box);
        const ipBox = h('div', { class: 'list' });
        const ip = h('input', { type: 'text', class: 'grow', placeholder: T('ip.placeholder'), maxlength: '50' });
        const ipBtn = h('button', { class: 'btn primary', text: T('block.add') });
        const paintIps = async () => {
            const list = await S.ip.list().catch(() => []);
            ipBox.replaceChildren(...(list.length ? list.map((a) => h('div', { class: 'item' }, h('div', { class: 'grow t', text: a }),
                h('button', { class: 'btn sm', text: T('block.remove'), onclick: () => changeIp(S.ip.unblock(a)) }))) : [h('div', { class: 'empty', text: T('block.empty') })]));
        };
        async function changeIp(promise) {
            const r = await guard(() => promise, null);
            if (!r) return;
            if (r.error) { toast(T(`ip.err_${r.error}`)); return; }
            ip.value = '';
            await paintIps();
        }
        ipBtn.addEventListener('click', () => busy(ipBtn, () => changeIp(S.ip.block(ip.value))));
        el.append(h('h2', { text: T('ip.title') }), h('p', { class: 'dim small', text: T('ip.note') }), h('div', { class: 'card row', style: 'gap:10px' }, ip, ipBtn), ipBox);
        return { el, async onShow() { paintIps(); paint(await S.block.list().catch(() => [])); } };
    }

    // ── REDE ────────────────────────────────────────────────────────────────────────────────────
    function buildNet() {
        const el = h('div');
        const body = h('div');
        const btn = h('button', { class: 'btn primary', text: T('common.refresh') });
        const flush = h('button', { class: 'btn', text: T('net.flush'), onclick: async () => { await guard(() => S.net.flushDns()); toast(T('net.flushed')); } });
        const lvl = (l) => h('span', { class: `badge-l ${l}`, text: T(`net.level.${l}`) });

        async function load() {
            body.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' })));
            const s = await guard(() => S.net.snapshot(), null);
            if (!s) { body.replaceChildren(); return; }
            const hosts = s.hosts;
            const hostsBox = h('div', { class: 'card' },
                (hosts.redirects.length || hosts.blocksSecurity.length)
                    ? [hosts.redirects.length ? [h('b', { style: 'color:var(--bad)', text: T('net.hosts_redir') }), h('ul', {}, hosts.redirects.map((e) => h('li', { class: 'mono', text: `${e.ip}  ${e.name}` })))] : null,
                        hosts.blocksSecurity.length ? [h('b', { style: 'color:var(--warn)', text: T('net.hosts_block') }), h('ul', {}, hosts.blocksSecurity.map((e) => h('li', { class: 'mono', text: `${e.ip}  ${e.name}` })))] : null]
                    : h('div', { class: 'row gap' }, h('span', { class: 'dot ok' }), h('span', { text: T('net.hosts_ok') })),
                hosts.entries.length ? h('div', { class: 'dim small', style: 'margin-top:6px', text: T('net.hosts_entries', { n: hosts.entries.length }) }) : null);
            body.replaceChildren(
                h('h2', { text: T('net.listen') }),
                h('div', { class: 'tablewrap' }, h('table', {}, h('thead', {}, h('tr', {}, [T('net.port'), T('net.process'), '', T('net.risk')].map((x) => h('th', { text: x })))),
                    h('tbody', {}, s.listening.map((l) => h('tr', {}, h('td', { class: 'mono', text: String(l.port) }), h('td', {}, h('div', { text: l.process }), l.path ? h('div', { class: 'dim small ell', style: 'max-width:420px', text: l.path }) : null),
                        h('td', {}, h('span', { class: `chip ${l.exposed ? 'warn' : ''}`, text: l.exposed ? T('net.exposed') : T('net.local_only') }), l.service ? h('span', { class: 'chip info', style: 'margin-left:6px', text: l.service }) : null), h('td', {}, lvl(l.level))))))),
                h('h2', { text: T('net.conns') }),
                h('div', { class: 'tablewrap' }, h('table', {}, h('thead', {}, h('tr', {}, [T('net.process'), T('net.remote'), ''].map((x) => h('th', { text: x })))),
                    h('tbody', {}, s.connections.map((c) => h('tr', {}, h('td', { text: c.process }), h('td', { class: 'mono', text: `${c.remote}:${c.port}` }), h('td', {}, c.local ? h('span', { class: 'chip', text: T('net.lan') }) : null)))))),
                h('h2', { text: T('net.dns') }),
                h('div', { class: 'card' }, s.dns.map((d) => h('div', { class: 'row gap wrap', style: 'margin:3px 0' }, h('b', { text: d.iface }), d.servers.map((x) => h('span', { class: `chip ${x.provider ? 'ok' : 'warn'}`, text: x.provider ? `${x.ip} · ${x.provider}` : x.ip }))), ),
                    h('div', { class: 'dim small', style: 'margin-top:8px', text: T('net.dns_hint') })),
                h('h2', { text: T('net.hosts') }), hostsBox);
        }
        btn.addEventListener('click', () => busy(btn, load));
        el.append(head(T('net.title'), T('net.sub'), flush, btn), body);
        let loaded = false;
        return { el, onShow() { if (!loaded) { loaded = true; load(); } } };
    }

    // ── STARTUP ─────────────────────────────────────────────────────────────────────────────────
    function buildStartup() {
        const el = h('div');
        const body = h('div');
        const btn = h('button', { class: 'btn primary', text: T('startup.run') });
        const onlyRisk = h('input', { type: 'checkbox', class: 'ck' });
        let items = [];

        function render() {
            const list = onlyRisk.checked ? items.filter((i) => i.level !== 'low') : items;
            if (!list.length) { body.replaceChildren(h('div', { class: 'empty', text: T('common.none') })); return; }
            body.replaceChildren(h('div', { class: 'tablewrap', style: 'max-height:none' }, h('table', {}, h('thead', {}, h('tr', {}, [T('startup.col_name'), T('startup.col_kind'), T('startup.col_pub'), T('startup.col_risk'), T('startup.col_on')].map((x) => h('th', { text: x })))),
                h('tbody', {}, list.map((i) => {
                    const sw = h('div', { class: `sw ${i.enabled ? 'on' : ''} ${i.canToggle ? '' : 'off'}`, role: 'switch', title: i.canToggle ? T('startup.hint_toggle') : '' });
                    if (i.canToggle) sw.addEventListener('click', async () => {
                        const want = !sw.classList.contains('on');
                        const r = await guard(() => S.startup.toggle(i.id, want), null);
                        if (r?.ok) { sw.classList.toggle('on', want); i.enabled = want; toast(T(want ? 'startup.enabled' : 'startup.disabled')); } else toast(T('startup.toggle_fail'));
                    });
                    return h('tr', {},
                        h('td', { style: 'max-width:380px' }, h('div', { class: 't ell', text: i.display ?? i.name }), h('div', { class: 'dim small ell mono', text: i.command }),
                            i.flags.length ? h('div', { class: 'small', style: 'color:#d9b45a;margin-top:2px', text: i.flags.map((f) => T(`fl.${f}`)).join(' · ') }) : null),
                        h('td', { text: T(`startup.k.${i.kind}`) }),
                        h('td', { class: 'small' }, i.signature === 'Valid' ? (i.publisher || 'OK') : i.signature === 'NotSigned' ? T('startup.unsigned') : '–'),
                        h('td', {}, h('span', { class: `badge-l ${i.level}`, text: i.level === 'high' ? T('net.level.high') : i.level === 'medium' ? T('net.level.medium') : T('net.level.low') })),
                        h('td', {}, sw));
                })))));
        }
        async function load() {
            body.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text: T('startup.analysing') })));
            items = (await guard(() => S.startup.list(), [])) ?? [];
            render();
        }
        onlyRisk.addEventListener('change', render);
        btn.addEventListener('click', () => busy(btn, load));
        el.append(head(T('startup.title'), T('startup.sub'), btn), h('label', { class: 'row gap', style: 'margin-bottom:12px;cursor:pointer' }, onlyRisk, h('span', { text: T('startup.only_risk') })), body);
        let loaded = false;
        return { el, onShow() { if (!loaded) { loaded = true; load(); } } };
    }

    // ── LIMPEZA ─────────────────────────────────────────────────────────────────────────────────
    function buildClean() {
        const el = h('div');
        const body = h('div');
        const summary = h('div', { class: 'dim', style: 'margin-right:6px' });
        const scanBtn = h('button', { class: 'btn', text: T('clean.scan') });
        const runBtn = h('button', { class: 'btn primary', text: T('clean.run'), disabled: true });
        const result = h('div', { style: 'margin-top:14px' });
        let rows = [];
        const selected = () => rows.filter((r) => r.cb.checked);
        const label = (id) => (/^(chrome|edge|brave|firefox)$/.test(id) ? T('c.browser.d') : /^(discord|slack|teams|vscode|spotify)$/.test(id) ? T('c.app.d') : T(`c.${id}.d`));
        function updateSummary() {
            const sel = selected();
            summary.textContent = T('clean.selected', { size: fmtBytes(sel.reduce((s, r) => s + r.data.bytes, 0)) });
            runBtn.disabled = sel.length === 0;
        }
        async function scan() {
            result.replaceChildren();
            body.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text: T('files.searching') })));
            const data = await guard(() => S.clean.scan(), null);
            if (!data) { body.replaceChildren(); return; }
            rows = [];
            const groups = ['system', 'browsers', 'apps', 'dev', 'privacy'];
            body.replaceChildren(...groups.map((g) => {
                const items = data.filter((d) => d.group === g);
                if (!items.length) return null;
                return h('div', {}, h('h2', { text: T(`clean.g.${g}`) }), h('div', { class: 'list' }, items.map((d) => {
                    const cb = h('input', { type: 'checkbox', class: 'ck', checked: d.safe && !d.locked && d.bytes > 0, disabled: d.locked || d.bytes === 0 });
                    cb.addEventListener('change', updateSummary);
                    rows.push({ cb, data: d });
                    return h('label', { class: 'item', style: 'cursor:pointer;align-items:center' }, cb,
                        h('div', { class: 'grow' }, h('div', { class: 't', text: T(`c.${d.id}`) }), h('div', { class: 'd', text: label(d.id) })),
                        d.locked ? h('span', { class: 'chip warn', text: T('clean.needs_admin') }) : null,
                        h('div', { class: 'right mono', style: 'min-width:90px' }, h('b', { text: fmtBytes(d.bytes) })));
                })));
            }));
            updateSummary();
        }
        async function run() {
            const sel = selected();
            if (sel.some((r) => r.data.id === 'recycle') && !confirm(T('clean.confirm'))) return;
            runBtn.disabled = true;
            result.replaceChildren(h('div', { class: 'scan-line' }, h('span', { class: 'spin' }), ' ', T('common.working')));
            const res = await guard(() => S.clean.run(sel.map((r) => r.data.id)), null);
            if (!res) { result.replaceChildren(); return; }
            const freed = res.reduce((s, r) => s + r.freed, 0);
            const files = res.reduce((s, r) => s + r.files, 0);
            const skipped = res.reduce((s, r) => s + r.skipped, 0);
            result.replaceChildren(h('div', { class: 'notice', style: 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6' }, h('b', { text: T('clean.freed', { size: fmtBytes(freed), n: files.toLocaleString(window.TL) }) }), skipped ? h('div', { class: 'dim small', text: T('clean.skipped', { n: skipped }) }) : null));
            toast(T('clean.freed', { size: fmtBytes(freed), n: files }));
            scan();
        }
        scanBtn.addEventListener('click', () => busy(scanBtn, scan));
        runBtn.addEventListener('click', run);
        el.append(head(T('clean.title'), T('clean.sub'), scanBtn), body,
            h('div', { class: 'row', style: 'justify-content:flex-end;margin-top:16px' }, summary, runBtn), result);
        let loaded = false;
        return { el, onShow() { if (!loaded) { loaded = true; scan(); } } };
    }

    // ── DESEMPENHO ──────────────────────────────────────────────────────────────────────────────
    function buildPerf() {
        const el = h('div');
        const cards = h('div', { class: 'grid g3' });
        const drives = h('div', { class: 'grid g2' });
        const plans = h('div', { class: 'card' });
        const procBox = h('div');
        const procBtn = h('button', { class: 'btn', text: T('common.refresh') });

        async function stats() {
            const s = await S.perf.stats().catch(() => null);
            if (!s) return;
            const ramPct = Math.round((s.ramUsed / s.ramTotal) * 100);
            const mk = (label, value, sub, pct) => h('div', { class: 'card stat' }, h('span', { text: label }), h('b', { text: value }), h('span', { class: 'ell', text: sub }), h('div', { class: `bar ${pct > 90 ? 'bad' : pct > 75 ? 'warn' : ''}`, style: 'margin-top:10px' }, h('i', { style: `width:${pct}%` })));
            cards.replaceChildren(mk(T('perf.cpu'), `${s.cpu}%`, `${s.model} · ${T('perf.cores', { n: s.cores })}`, s.cpu), mk(T('perf.ram'), `${ramPct}%`, `${fmtBytes(s.ramUsed)} / ${fmtBytes(s.ramTotal)}`, ramPct),
                h('div', { class: 'card stat' }, h('span', { text: T('perf.uptime') }), h('b', { text: fmtUptime(s.uptime) }), h('span', { text: s.host })));
            drives.replaceChildren(...s.drives.map((d) => {
                const pct = Math.round(((d.total - d.free) / d.total) * 100);
                return h('div', { class: 'card' }, h('div', { class: 'row' }, h('b', { class: 'grow mono', text: d.root }), h('span', { class: 'dim small', text: `${pct}%` })), h('div', { class: `bar ${pct > 92 ? 'bad' : pct > 80 ? 'warn' : ''}`, style: 'margin:8px 0' }, h('i', { style: `width:${pct}%` })),
                    h('div', { class: 'dim small', text: T('perf.free', { free: fmtBytes(d.free), total: fmtBytes(d.total) }) }));
            }));
        }
        async function loadPlans() {
            const list = await S.perf.plans().catch(() => []);
            plans.replaceChildren(h('b', { text: T('perf.plan') }), h('div', { class: 'dim small', style: 'margin:3px 0 10px', text: T('perf.plan_d') }),
                h('div', { class: 'row gap wrap' }, list.map((p) => h('button', { class: `btn ${p.active ? 'primary' : ''}`, text: p.name, onclick: async () => { const r = await guard(() => S.perf.setPlan(p.guid), null); if (r?.ok) { toast(T('perf.plan_set')); loadPlans(); } } }))));
        }
        async function loadProcs() {
            procBox.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' })));
            const list = await guard(() => S.perf.procs(), []);
            procBox.replaceChildren(h('div', { class: 'tablewrap' }, h('table', {}, h('thead', {}, h('tr', {}, [T('perf.col_name'), T('perf.col_mem'), T('perf.col_cpu'), ''].map((x) => h('th', { text: x })))),
                h('tbody', {}, list.map((p) => h('tr', {}, h('td', {}, h('div', { text: p.name }), p.title ? h('div', { class: 'dim small ell', style: 'max-width:380px', text: p.title }) : null), h('td', { class: 'mono', text: fmtBytes(p.ws) }), h('td', { class: 'mono', text: String(p.cpu) }),
                    h('td', { class: 'right' }, p.protected ? h('span', { class: 'chip', text: T('perf.protected') }) : h('button', { class: 'btn sm danger', text: T('perf.end'), onclick: async () => {
                        if (!confirm(T('perf.end_confirm', { name: p.name }))) return;
                        const r = await guard(() => S.perf.kill(p.id), null);
                        toast(r?.ok ? T('perf.ended') : T('perf.end_fail'));
                        loadProcs();
                    } }))))))));
        }
        procBtn.addEventListener('click', () => busy(procBtn, loadProcs));
        const boost = buildBoost();
        const hardware = buildHardware();
        el.append(head(T('perf.title'), T('perf.sub')), cards, h('h2', { text: T('boost.title') }), boost.el, h('h2', { text: T('hw.title') }), hardware.el, h('h2', { text: T('perf.drives') }), drives, h('div', { style: 'margin-top:12px' }, plans),
            h('div', { class: 'notice', style: 'margin-top:12px', text: T('perf.tip') }),
            h('div', { class: 'row', style: 'margin:26px 0 10px' }, h('h2', { class: 'grow', style: 'margin:0', text: T('perf.procs') }), procBtn), procBox);
        let loaded = false;
        return {
            el,
            onShow() {
                stats(); this.t = every(3000, stats);
                hardware.sample(); this.h = every(4000, hardware.sample);
                if (!loaded) { loaded = true; loadPlans(); loadProcs(); boost.load(); hardware.identify(); }
            },
            onHide() { for (const t of [this.t, this.h]) { clearInterval(t); timers.delete(t); } },
        };
    }

    // ── WINDOWS TWEAKS ──────────────────────────────────────────────────────────────────────────
    function buildTweaks() {
        const el = h('div');
        const body = h('div');
        async function load() {
            const list = await guard(() => S.tweaks.list(), null);
            if (!list) { body.replaceChildren(); return; }
            const act = async (btn, fn) => busy(btn, async () => {
                const r = await guard(fn, null);
                if (r) toast(T(r.ok ? 'tw.done' : 'tw.failed'));
                await load();
            });
            body.replaceChildren(...['ui', 'privacy', 'background', 'explorer', 'games'].map((g) => h('div', {}, h('h2', { text: T(`tw.g.${g}`) }), h('div', { class: 'list' }, list.filter((t) => t.group === g).map((t) => {
                const apply = h('button', { class: 'btn sm primary', text: T('tw.apply'), onclick: () => act(apply, () => S.tweaks.apply(t.id)) });
                const undo = h('button', { class: 'btn sm', text: T('tw.undo'), onclick: () => act(undo, () => S.tweaks.restore(t.id)) });
                return h('div', { class: 'item', style: 'align-items:center' },
                    h('div', { class: 'grow', style: 'min-width:0' }, h('div', { class: 't', text: T(`tw.${t.id}`) }), h('div', { class: 'd', text: T(`tw.${t.id}_d`) })),
                    t.state === 'applied' ? h('span', { class: 'chip ok', text: T('tw.applied') }) : t.state === 'partial' ? h('span', { class: 'chip warn', text: T('tw.partial') }) : null,
                    h('div', { class: 'row gap', style: 'flex:none' }, t.state !== 'applied' ? apply : null, t.restorable ? undo : null));
            })))));
        }
        el.append(head(T('tw.title'), T('tw.sub')), h('div', { class: 'notice', text: T('tw.note') }), body);
        return { el, onShow() { load(); } };
    }

    // ── BACKGROUND AGENT ────────────────────────────────────────────────────────────────────────
    function buildAgent() {
        const el = h('div');
        const enabled = h('input', { type: 'checkbox', class: 'ck' });
        const autostart = h('input', { type: 'checkbox', class: 'ck' });
        const memory = h('input', { type: 'checkbox', class: 'ck' });
        const mode = h('select', {}, ['off', 'conservative', 'balanced', 'aggressive'].map((m) => h('option', { value: m, text: T(`agent.m_${m}`) })));
        const program = h('select', {});
        const priority = h('select', {}, ['', 'Idle', 'BelowNormal', 'Normal', 'AboveNormal', 'High'].map((p) => h('option', { value: p, text: T(`agent.p_${p || 'keep'}`) })));
        const cores = h('select', {});
        const limit = h('select', {}, [0, 5, 10, 20, 30, 50, 70].map((n) => h('option', { value: String(n), text: n ? `${n}%` : T('agent.no_limit') })));
        const rules = h('div', { class: 'list' });
        const log = h('div', { class: 'list' });
        const add = h('button', { class: 'btn primary', text: T('agent.add') });
        const label = (box, key) => h('label', { class: 'row gap', style: 'cursor:pointer;margin:6px 0' }, box, h('span', { text: T(key) }));
        const field = (key, control, width) => h('label', { class: 'field', style: `width:${width}px` }, h('span', { text: T(key) }), control);
        const summary = (r) => [r.priority ? T(`agent.p_${r.priority}`) : null, r.cores ? T('agent.r_cores', { n: r.cores }) : null, r.limit ? T('agent.r_limit', { n: r.limit }) : null].filter(Boolean).join(' · ');

        function paint(s) {
            if (!s) return;
            enabled.checked = s.enabled;
            memory.checked = s.memory;
            autostart.checked = s.autostart;
            autostart.disabled = !s.packaged;
            mode.value = s.mode;
            if (!cores.options.length) cores.replaceChildren(h('option', { value: '0', text: T('agent.all_cores') }), ...[1, 2, 4, 6, 8, 12, 16].filter((n) => n < s.ncpu).map((n) => h('option', { value: String(n), text: String(n) })));
            rules.replaceChildren(...(s.rules.length ? s.rules.map((r) => h('div', { class: 'item', style: 'align-items:center' },
                h('div', { class: 'grow' }, h('div', { class: 't', text: r.name }), h('div', { class: 'd', text: summary(r) })),
                h('button', { class: 'btn sm', text: T('agent.remove'), onclick: async () => { await guard(() => S.agent.unrule(r.name), null); await refresh(); } }))) : [h('div', { class: 'empty', text: T('agent.no_rules') })]));
            log.replaceChildren(...(s.log.length ? s.log.slice(0, 20).map((e) => h('div', { class: 'item' }, h('span', { class: 'mono dim', text: new Date(e.at).toLocaleTimeString(window.TL) }), h('div', { class: 'grow', text: T(`agent.l_${e.kind}`, { name: e.name }) }))) : [h('div', { class: 'empty', text: T('agent.no_log') })]));
        }
        const refresh = async () => paint(await S.agent.state().catch(() => null));
        const config = async (patch) => paint(await guard(() => S.agent.config(patch), null));
        async function programs() {
            const list = await guard(() => S.agent.programs(), []);
            program.replaceChildren(...list.map((p) => h('option', { value: String(p.id), text: `${p.name} (${fmtBytes(p.ws)})` })));
        }
        enabled.addEventListener('change', () => config({ enabled: enabled.checked }));
        memory.addEventListener('change', () => config({ memory: memory.checked }));
        autostart.addEventListener('change', () => config({ autostart: autostart.checked }));
        mode.addEventListener('change', () => config({ mode: mode.value }));
        add.addEventListener('click', () => busy(add, async () => {
            const r = await guard(() => S.agent.rule({ id: Number(program.value), priority: priority.value, cores: Number(cores.value), limit: Number(limit.value) }), null);
            if (r?.error) toast(T(`agent.err_${r.error}`));
            await refresh();
        }));

        el.append(head(T('agent.title'), T('agent.sub')),
            h('div', { class: 'card' }, label(enabled, 'agent.enable'), label(autostart, 'agent.autostart'), label(memory, 'agent.memory'),
                h('div', { class: 'form', style: 'margin-top:10px' }, field('agent.balance', mode, 260)),
                h('div', { class: 'dim small', style: 'margin-top:10px', text: T('agent.note') })),
            h('h2', { text: T('agent.rules') }),
            h('div', { class: 'card' }, h('div', { class: 'form' }, field('agent.program', program, 260), field('agent.priority', priority, 170), field('agent.cores', cores, 110), field('agent.limit', limit, 130), add)),
            rules, h('h2', { text: T('agent.history') }), log);
        return {
            el,
            onShow() { refresh(); programs(); this.t = every(4000, refresh); },
            onHide() { clearInterval(this.t); timers.delete(this.t); },
        };
    }

    // ── GAME MODE AND HARDWARE (parts of the performance page) ──────────────────────────────────
    function buildBoost() {
        const box = h('div', { class: 'card' });
        let procs = [];
        const check = (key, on) => h('input', { type: 'checkbox', class: 'ck', checked: on, 'data-k': key });
        const opts = { power: check('power', true), gameMode: check('gameMode', true), lower: check('lower', false), trim: check('trim', false) };
        const game = h('select', { class: 'tx' });
        const list = h('div', { style: 'max-height:180px;overflow:auto;margin:8px 0;display:none' });
        const result = h('div', { class: 'dim small', style: 'margin-top:8px' });
        const needList = () => opts.lower.checked || opts.trim.checked;
        async function loadProcs() {
            procs = await guard(() => S.boost.candidates(), []);
            game.replaceChildren(h('option', { value: '0', text: T('boost.nogame') }), ...procs.map((p) => h('option', { value: String(p.id), text: `${p.game ? '★ ' : ''}${p.name} (${fmtBytes(p.ws)})` })));
            const found = procs.find((p) => p.game);
            if (found) game.value = String(found.id);
            list.replaceChildren(...procs.map((p) => h('label', { class: 'row gap', style: 'cursor:pointer;padding:2px 0' }, h('input', { type: 'checkbox', class: 'ck', value: String(p.id), checked: !p.game && p.ws > 200 * 1048576 }), h('span', { class: 'grow ell', text: p.name }), h('span', { class: 'mono dim', text: fmtBytes(p.ws) }))));
        }
        for (const k of ['lower', 'trim']) opts[k].addEventListener('change', () => { list.style.display = needList() ? '' : 'none'; });
        async function refresh() {
            const st = await S.boost.status().catch(() => ({ active: false }));
            const head2 = [h('b', { text: T('boost.title') }), h('div', { class: 'dim small', style: 'margin:3px 0 10px', text: T('boost.d') })];
            if (st.active) {
                const off = h('button', { class: 'btn primary', text: T('boost.off'), onclick: () => busy(off, async () => { const r = await guard(() => S.boost.off(), null); if (r) toast(T(r.ok ? 'boost.restored' : 'boost.partial')); result.replaceChildren(); await refresh(); }) });
                box.replaceChildren(...head2, h('div', { class: 'row' }, h('span', { class: 'chip ok', text: T('boost.active', { d: fmtDate(st.since) }) }), h('span', { class: 'grow' }), off), result);
                return;
            }
            const on = h('button', { class: 'btn primary', text: T('boost.on'), onclick: () => busy(on, async () => {
                const r = await guard(() => S.boost.on({ power: opts.power.checked, gameMode: opts.gameMode.checked, lower: opts.lower.checked, trim: opts.trim.checked, gamePid: Number(game.value), background: needList() ? [...list.querySelectorAll('input:checked')].map((c) => Number(c.value)) : [] }), null);
                if (r?.done) result.replaceChildren(...r.done.map((x) => h('div', { text: `${T(`boost.${x.id}`)}: ${T(`boost.r.${x.result}`)}${x.count === undefined ? '' : ` (${x.count})`}` })));
                await refresh();
            }) });
            const label = (cb, key) => h('label', { class: 'row gap', style: 'cursor:pointer' }, cb, h('span', { text: T(key) }));
            box.replaceChildren(...head2, h('div', { class: 'grid g2' }, label(opts.power, 'boost.power'), label(opts.gameMode, 'boost.gamemode'), label(opts.lower, 'boost.lower'), label(opts.trim, 'boost.trim')),
                h('div', { class: 'row gap', style: 'margin-top:10px' }, h('span', { class: 'dim', text: T('boost.game') }), h('div', { class: 'grow' }, game), on), list, result);
        }
        return { el: box, async load() { await refresh(); await loadProcs(); } };
    }

    function buildHardware() {
        const info = h('div', { class: 'card' });
        const live = h('div', { class: 'card', style: 'margin-top:8px' });
        let busySample = false;
        const rows = (pairs) => pairs.filter(([, v]) => v).map(([k, v]) => h('div', { class: 'row' }, h('span', { class: 'dim', style: 'width:130px;flex:none', text: k }), h('span', { class: 'grow ell', text: v })));
        async function identify() {
            const i = await S.hw.identify().catch(() => null);
            if (!i) return;
            const arr = (x) => [x ?? []].flat();
            info.replaceChildren(...rows([[T('hw.cpu'), `${i.cpu} · ${i.cores}/${i.threads}`], [T('hw.gpu'), arr(i.gpus).map((g) => `${g.name} (${g.driver})`).join(', ')],
                [T('hw.ram'), `${fmtBytes(i.ram)} · ${arr(i.modules).map((m) => `${fmtBytes(m.size)} ${m.mhz} MHz`).join(' + ')}`], [T('hw.machine'), i.machine], [T('hw.board'), `${i.board} · BIOS ${i.bios}`], [T('hw.os'), i.os]]));
        }
        async function sample() {
            if (busySample) return;
            busySample = true;
            const s = await S.hw.sample().catch(() => null);
            busySample = false;
            if (!s) return;
            const bar = (pct) => h('div', { class: `bar ${pct > 90 ? 'bad' : pct > 75 ? 'warn' : ''}` }, h('i', { style: `width:${pct}%` }));
            live.replaceChildren(h('b', { text: T('hw.cores') }),
                h('div', { class: 'grid g4', style: 'margin:8px 0 12px' }, s.cores.map((c, n) => h('div', {}, h('div', { class: 'dim small mono', text: `#${n} ${c}%` }), bar(c)))),
                s.disks.map((d) => h('div', { class: 'row gap' }, h('span', { class: 'mono', style: 'width:130px;flex:none', text: d.name }), h('div', { class: 'grow' }, bar(Math.max(0, Math.min(100, d.busy)))), h('span', { class: 'mono dim small', style: 'width:190px;text-align:right', text: `↓ ${fmtBytes(d.read)}/s ↑ ${fmtBytes(d.write)}/s` }))),
                s.gpu.map((g) => h('div', { class: 'row gap', style: 'margin-top:8px' }, h('span', { class: 'ell', style: 'width:130px;flex:none', text: g.name }), h('div', { class: 'grow' }, bar(g.util ?? 0)), h('span', { class: 'mono dim small', style: 'width:190px;text-align:right', text: [g.util === null ? null : `${g.util}%`, g.used === null ? null : `${fmtBytes(g.used)}`, g.temp === null ? null : `${g.temp} °C`].filter(Boolean).join(' · ') }))),
                h('div', { class: 'dim small', style: 'margin-top:8px', text: T('hw.note') }));
        }
        return { el: h('div', {}, info, live), identify, sample };
    }

    // ── FILES ───────────────────────────────────────────────────────────────────────────────────
    function buildFiles() {
        const el = h('div');
        const panes = { big: h('div'), dups: h('div'), images: h('div'), hash: h('div') };
        const tabs = h('div', { class: 'tabs' });
        function pick(id) { for (const [k, p] of Object.entries(panes)) p.style.display = k === id ? '' : 'none'; for (const b of tabs.children) b.classList.toggle('on', b.dataset.id === id); }
        for (const id of ['big', 'dups', 'images', 'hash']) tabs.append(h('button', { 'data-id': id, text: T(`files.tab_${id}`), onclick: () => pick(id) }));

        const fileRow = (f, cb, extra) => h('label', { class: 'item', style: 'cursor:pointer;align-items:center' }, cb,
            h('div', { class: 'grow', style: 'min-width:0' }, h('div', { class: 't ell', text: f.name }), h('div', { class: 'd ell', text: f.dir })), extra,
            h('button', { class: 'btn sm', text: T('common.reveal'), onclick: (e) => { e.preventDefault(); S.disk.reveal(f.id); } }));
        async function trash(ids, reload) {
            if (!ids.length) return;
            const r = await guard(() => S.disk.trash(ids), null);
            if (r) { toast(T('files.trashed', { n: r.done.length })); reload?.(); }
        }

        // maiores
        const bigList = h('div');
        const minMb = h('input', { class: 'tx', type: 'number', value: 100, min: 10, style: 'width:100px' });
        const bigBtn = h('button', { class: 'btn primary', text: T('files.big_run') });
        const bigTrash = h('button', { class: 'btn danger', text: T('files.trash'), disabled: true });
        let bigRows = [];
        async function loadBig() {
            bigList.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text: T('files.searching') })));
            const list = await guard(() => S.disk.big(Number(minMb.value)), []);
            bigRows = [];
            bigTrash.disabled = true;
            bigList.replaceChildren(list.length ? h('div', { class: 'list' }, list.map((f) => {
                const cb = h('input', { type: 'checkbox', class: 'ck' });
                cb.addEventListener('change', () => { bigTrash.disabled = !bigRows.some((r) => r.cb.checked); });
                bigRows.push({ cb, f });
                return fileRow(f, cb, h('b', { class: 'mono', style: 'min-width:80px;text-align:right', text: fmtBytes(f.size) }));
            })) : h('div', { class: 'empty', text: T('common.none') }));
        }
        bigBtn.addEventListener('click', () => busy(bigBtn, loadBig));
        bigTrash.addEventListener('click', () => trash(bigRows.filter((r) => r.cb.checked).map((r) => r.f.id), loadBig));
        panes.big.append(h('div', { class: 'row gap', style: 'margin-bottom:6px' }, h('span', { class: 'dim', text: T('files.big_min') }), minMb, bigBtn, h('div', { class: 'grow' }), bigTrash), h('div', { class: 'dim small', style: 'margin-bottom:12px', text: T('files.where') }), bigList);

        // duplicados
        const dupList = h('div');
        const dupBtn = h('button', { class: 'btn primary', text: T('files.dup_run') });
        const dupTrash = h('button', { class: 'btn danger', text: T('files.trash'), disabled: true });
        let dupRows = [];
        async function loadDups() {
            dupList.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text: T('files.searching') })));
            const groups = await guard(() => S.disk.dups(), []);
            dupRows = [];
            dupTrash.disabled = true;
            dupList.replaceChildren(groups.length ? groups.map((g) => h('div', { style: 'margin-bottom:14px' },
                h('div', { class: 'small dim', style: 'margin:0 2px 6px', text: T('files.dup_group', { n: g.files.length, size: fmtBytes(g.size), waste: fmtBytes(g.size * (g.files.length - 1)) }) }),
                h('div', { class: 'list' }, g.files.map((f) => {
                    const cb = h('input', { type: 'checkbox', class: 'ck' });
                    cb.addEventListener('change', () => { dupTrash.disabled = !dupRows.some((r) => r.cb.checked); });
                    dupRows.push({ cb, f });
                    return fileRow(f, cb, h('span', { class: 'dim small', text: f.original ? T('files.original') : fmtDate(f.mtime) }));
                })))) : h('div', { class: 'empty', text: T('files.dup_none') }));
        }
        dupBtn.addEventListener('click', () => busy(dupBtn, loadDups));
        dupTrash.addEventListener('click', () => trash(dupRows.filter((r) => r.cb.checked).map((r) => r.f.id), loadDups));
        panes.dups.append(h('div', { class: 'row gap', style: 'margin-bottom:6px' }, dupBtn, h('span', { class: 'dim small', text: T('files.dup_hint') }), h('div', { class: 'grow' }), dupTrash), h('div', { class: 'dim small', style: 'margin-bottom:12px', text: T('files.where') }), dupList);

        // imagens semelhantes
        const imgList = h('div');
        const imgBtn = h('button', { class: 'btn primary', text: T('files.img_run') });
        const imgTrash = h('button', { class: 'btn danger', text: T('files.trash'), disabled: true });
        let imgRows = [];
        async function loadImgs() {
            imgList.replaceChildren(h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text: T('files.img_searching') })));
            const r = await guard(() => S.disk.images(), { scanned: 0, groups: [] });
            imgRows = [];
            imgTrash.disabled = true;
            imgList.replaceChildren(h('div', { class: 'dim small', style: 'margin-bottom:10px', text: T('files.img_scanned', { n: r.scanned.toLocaleString(window.TL) }) }),
                r.groups.length ? r.groups.map((g) => h('div', { style: 'margin-bottom:14px' }, h('div', { class: 'list' }, g.map((f) => {
                    const cb = h('input', { type: 'checkbox', class: 'ck' });
                    cb.addEventListener('change', () => { imgTrash.disabled = !imgRows.some((x) => x.cb.checked); });
                    imgRows.push({ cb, f });
                    return fileRow(f, cb, h('div', { class: 'row gap' }, h('img', { src: f.thumb, alt: '', style: 'width:64px;height:48px;object-fit:cover;border-radius:6px;background:#111' }),
                        h('span', { class: 'dim small mono', style: 'min-width:130px;text-align:right', text: `${f.w}×${f.h} · ${fmtBytes(f.size)}` }), f.best ? h('span', { class: 'chip ok', text: T('files.img_best') }) : null));
                })))) : h('div', { class: 'empty', text: T('files.img_none') }));
        }
        imgBtn.addEventListener('click', () => busy(imgBtn, loadImgs));
        imgTrash.addEventListener('click', () => trash(imgRows.filter((r) => r.cb.checked).map((r) => r.f.id), loadImgs));
        panes.images.append(h('div', { class: 'row gap', style: 'margin-bottom:6px' }, imgBtn, h('span', { class: 'dim small', text: T('files.img_hint') }), h('div', { class: 'grow' }), imgTrash), h('div', { class: 'dim small', style: 'margin-bottom:12px', text: T('files.where') }), imgList);

        // hash
        const hashOut = h('div', { style: 'margin-top:14px' });
        const expected = h('input', { class: 'tx', placeholder: T('hash.expected'), spellcheck: 'false' });
        let cur = null;
        async function compare() {
            const note = $('#hashnote', hashOut);
            if (!cur || !note) return;
            const r = await S.hash.compare(cur.hashes, expected.value);
            if (!r) { note.replaceChildren(); return; }
            if (!r.algo) note.replaceChildren(h('div', { class: 'notice warn', text: T('hash.badlen') }));
            else note.replaceChildren(h('div', { class: 'notice', style: r.ok ? 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6' : 'border-color:#6b2a2c;background:#1d0e0f;color:#ff8a8e', text: T(r.ok ? 'hash.match' : 'hash.mismatch') }));
        }
        const hashBtn = h('button', { class: 'btn primary', text: T('hash.pick') });
        hashBtn.addEventListener('click', () => busy(hashBtn, async () => {
            const r = await guard(() => S.hash.pick(), null);
            if (!r) return;
            cur = r;
            const line = (name, v) => h('div', { class: 'row gap', style: 'margin:4px 0' }, h('span', { class: 'dim mono', style: 'width:64px', text: name }), h('span', { class: 'code grow', text: v }), h('button', { class: 'btn sm', text: T('common.copy'), onclick: () => { S.copy(v); toast(T('common.copied')); } }));
            hashOut.replaceChildren(h('div', { class: 'card' }, h('b', { text: r.name }), h('div', { class: 'dim small', style: 'margin-bottom:8px', text: `${r.dir} · ${fmtBytes(r.hashes.size)}` }),
                line('MD5', r.hashes.md5), line('SHA-1', r.hashes.sha1), line('SHA-256', r.hashes.sha256), line('SHA-512', r.hashes.sha512),
                h('div', { class: 'row gap', style: 'margin-top:10px' }, h('div', { class: 'grow' }, expected), h('button', { class: 'btn', text: T('av.vt_open'), onclick: () => S.av.vtOpen(r.hashes.sha256) })), h('div', { id: 'hashnote', style: 'margin-top:10px' })));
            compare();
        }));
        expected.addEventListener('input', compare);
        panes.hash.append(h('h2', { style: 'margin-top:0', text: T('hash.title') }), h('p', { class: 'dim', style: 'margin:0 0 12px', text: T('hash.desc') }), hashBtn, hashOut);

        el.append(head(T('files.title'), T('files.sub')), tabs, panes.big, panes.dups, panes.images, panes.hash);
        pick('big');
        return { el };
    }

    // ── MORE TOOLS (backup, programs, health) ───────────────────────────────────────────────────
    function buildMore() {
        const el = h('div');
        const panes = { backup: h('div'), programs: h('div'), health: h('div'), remote: h('div') };
        const tabs = h('div', { class: 'tabs' });
        const loaders = {};
        function pick(id) {
            for (const [k, p] of Object.entries(panes)) p.style.display = k === id ? '' : 'none';
            for (const b of tabs.children) b.classList.toggle('on', b.dataset.id === id);
            loaders[id]?.();
        }
        for (const id of ['backup', 'programs', 'health', 'remote']) tabs.append(h('button', { 'data-id': id, text: T(`more.tab_${id}`), onclick: () => pick(id) }));
        const good = (text) => h('div', { class: 'notice', style: 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6', text });
        const spinner = (text) => h('div', { class: 'empty' }, h('span', { class: 'spin' }), h('div', { style: 'margin-top:10px', text }));

        // backup
        const bBody = h('div');
        const bOut = h('div', { style: 'margin-top:14px' });
        let running = false;
        async function paintBackup() {
            const st = await guard(() => S.backup.state(), null);
            if (!st) return;
            running = st.running;
            const runBtn = h('button', { class: 'btn primary', text: T('backup.run'), disabled: running || !st.dest || !st.sources.length });
            runBtn.addEventListener('click', async () => {
                runBtn.disabled = true;
                bOut.replaceChildren(spinner(T('backup.running')));
                const r = await guard(() => S.backup.run(), null);
                if (!r) { paintBackup(); return; }
                if (r.error) bOut.replaceChildren(h('div', { class: 'notice warn', text: T(`backup.err.${r.error}`) }));
                else bOut.replaceChildren(good(T(r.cancelled ? 'backup.cancelled' : 'backup.done', { added: r.added, updated: r.updated, same: r.same, size: fmtBytes(r.bytes), failed: r.failed ? ` · ${r.failed} ✗` : '' })));
                paintBackup();
            });
            bBody.replaceChildren(
                h('div', { class: 'card' },
                    h('div', { class: 'row', style: 'margin-bottom:8px' }, h('b', { class: 'grow', text: T('backup.sources') }), h('button', { class: 'btn sm', text: T('backup.add'), onclick: async () => { const r = await guard(() => S.backup.add(), null); if (r?.error) toast(T('backup.err.overlap')); paintBackup(); } })),
                    st.sources.length ? h('div', { class: 'list' }, st.sources.map((s, i) => h('div', { class: 'item' }, h('div', { class: 'grow ell mono small', text: s }), h('button', { class: 'btn sm', text: T('backup.remove'), onclick: async () => { await S.backup.remove(i); paintBackup(); } })))) : h('div', { class: 'dim small', text: T('backup.no_sources') }),
                    h('div', { class: 'row', style: 'margin:16px 0 8px' }, h('b', { class: 'grow', text: T('backup.dest') }), h('button', { class: 'btn sm', text: T('backup.choose'), onclick: async () => { const r = await guard(() => S.backup.dest(), null); if (r?.error) toast(T('backup.err.dest_inside_source')); paintBackup(); } })),
                    h('div', { class: 'ell mono small', text: st.dest ?? T('backup.no_dest') }),
                    h('div', { class: 'row gap', style: 'margin-top:16px' }, runBtn, st.dest ? h('button', { class: 'btn', text: T('backup.open'), onclick: () => S.backup.open() }) : null, running ? h('button', { class: 'btn', text: T('common.cancel'), onclick: () => S.backup.cancel() }) : null),
                    st.last ? h('div', { class: 'dim small', style: 'margin-top:12px', text: T('backup.last', { when: fmtDate(st.last.at), added: st.last.added, updated: st.last.updated, size: fmtBytes(st.last.bytes) }) }) : null),
                h('p', { class: 'dim small', style: 'margin:12px 2px', text: T('backup.note') }));
        }
        S.backup.onEvent((p) => { if (running) bOut.replaceChildren(spinner(T('backup.progress', { n: p.added + p.updated + p.same, copied: p.added + p.updated, file: p.file ?? '' }))); });
        panes.backup.append(h('h2', { style: 'margin-top:0', text: T('backup.title') }), h('p', { class: 'dim', style: 'margin:0 0 12px', text: T('backup.sub') }), bBody, bOut);
        loaders.backup = paintBackup;

        // programas
        const pBody = h('div');
        let progs = null;
        const filter = h('input', { class: 'tx', placeholder: T('prog.search'), spellcheck: 'false', style: 'max-width:280px' });
        function paintProgs() {
            const q = filter.value.trim().toLowerCase();
            const list = progs.filter((p) => !q || `${p.name} ${p.publisher}`.toLowerCase().includes(q));
            pBody.replaceChildren(h('div', { class: 'dim small', style: 'margin-bottom:8px', text: T('prog.count', { n: list.length }) }), h('div', { class: 'tablewrap', style: 'max-height:none' }, h('table', {}, h('thead', {}, h('tr', {}, [T('prog.col_name'), T('prog.col_pub'), T('prog.col_date'), T('prog.col_size')].map((x) => h('th', { text: x })))),
                h('tbody', {}, list.map((p) => h('tr', {}, h('td', {}, h('div', { class: 't ell', text: p.name }), h('div', { class: 'dim small', text: p.version })),
                    h('td', { class: 'small' }, p.noPublisher ? h('span', { style: 'color:#d9b45a', text: T('prog.no_pub') }) : p.publisher),
                    h('td', { class: 'small', text: p.installed ? fmtDate(p.installed).split(',')[0] : '–' }), h('td', { class: 'mono small', text: p.size ? fmtBytes(p.size) : '–' })))))));
        }
        filter.addEventListener('input', () => progs && paintProgs());
        loaders.programs = async () => {
            if (progs) return;
            pBody.replaceChildren(spinner(T('common.working')));
            progs = (await guard(() => S.x.programs(), [])) ?? [];
            paintProgs();
        };
        panes.programs.append(h('h2', { style: 'margin-top:0', text: T('prog.title') }), h('p', { class: 'dim', style: 'margin:0 0 12px', text: T('prog.sub') }),
            h('div', { class: 'row gap', style: 'margin-bottom:10px' }, filter, h('div', { class: 'grow' }), h('button', { class: 'btn', text: T('prog.uninstall'), onclick: () => S.x.uninstall() })), pBody);

        // health
        const hBody = h('div');
        let healthLoaded = false;
        async function paintHealth() {
            hBody.replaceChildren(spinner(T('common.working')));
            const [disks, bat, stats, ov] = await Promise.all([guard(() => S.x.health(), []), guard(() => S.x.battery(), null), guard(() => S.perf.stats(), null), guard(() => S.overview(), null)]);
            const admin = Boolean(ov?.admin);
            const frag = [h('h2', { style: 'margin-top:0', text: T('health.disks') })];
            if (!disks?.length) frag.push(h('div', { class: 'empty', text: T('health.none') }));
            for (const d of disks ?? []) {
                frag.push(h('div', { class: 'card', style: 'margin-bottom:10px' }, h('div', { class: 'row' }, h('b', { class: 'grow', text: `${d.name} · ${fmtBytes(d.size)}` }), h('span', { class: `badge-l ${d.level === 'ok' ? 'low' : d.level === 'warn' ? 'medium' : 'high'}`, text: T(`health.s.${d.level}`) })),
                    h('div', { class: 'dim small', style: 'margin-top:6px', text: [d.media, d.bus, d.temp != null ? `${d.temp} °C` : null, d.wear != null ? T('health.wear', { n: d.wear }) : null, d.hours != null ? T('health.hours', { n: d.hours.toLocaleString(window.TL) }) : null, d.errors ? T('health.errors', { n: d.errors }) : null].filter(Boolean).join(' · ') })));
            }
            frag.push(h('p', { class: 'dim small', style: 'margin:4px 2px 18px', text: T('health.note') }));
            frag.push(h('h2', { text: T('opt.title') }), h('p', { class: 'dim small', style: 'margin:-4px 0 10px', text: admin ? T('opt.sub') : T('opt.need_admin') }));
            const row = h('div', { class: 'row gap wrap' });
            for (const dr of stats?.drives ?? []) {
                const letter = dr.root[0];
                const b = h('button', { class: 'btn', text: T('opt.drive', { d: dr.root.slice(0, 2) }), disabled: !admin });
                b.addEventListener('click', () => busy(b, async () => {
                    toast(T('opt.running'));
                    const r = await guard(() => S.x.optimize(letter), null);
                    toast(r?.ok ? T(r.mode === 'trim' ? 'opt.done_trim' : 'opt.done_defrag', { d: dr.root.slice(0, 2) }) : T(r?.error === 'admin' ? 'opt.need_admin' : 'common.error'));
                }));
                row.append(b);
            }
            frag.push(row);
            if (bat?.present) frag.push(h('h2', { text: T('bat.title') }), h('div', { class: 'card' }, h('b', { text: T('bat.charge', { n: bat.charge, state: T(bat.charging ? 'bat.charging' : 'bat.discharging') }) }), h('div', { class: 'dim small', style: 'margin-top:6px', text: bat.wear == null ? T('bat.nowear') : T('bat.wear', { n: bat.wear }) })));
            hBody.replaceChildren(frag);
        }
        loaders.health = () => { if (!healthLoaded) { healthLoaded = true; paintHealth(); } };
        panes.health.append(hBody);

        // triturador
        const sOut = h('div', { style: 'margin-top:14px' });

        // remote assistance
        const rBody = h('div');
        async function paintRemote() {
            rBody.replaceChildren(spinner(T('common.working')));
            const st = await guard(() => S.remote.state(), null);
            const act = (kind, key) => h('button', { class: 'btn', text: T(key), onclick: async () => { const ok = await guard(() => S.remote.open(kind), false); toast(T(ok ? 'remote.opened' : 'remote.open_fail')); } });
            const frag = [
                h('div', { class: 'card', style: 'margin-bottom:14px' }, h('b', { text: T('remote.get_title') }), h('p', { class: 'dim small', style: 'margin:6px 0 12px', text: T('remote.get_desc') }),
                    h('div', { class: 'row gap wrap' }, act('quickassist', 'remote.qa'), act('msra_get', 'remote.msra_get'))),
                h('div', { class: 'card', style: 'margin-bottom:14px' }, h('b', { text: T('remote.give_title') }), h('p', { class: 'dim small', style: 'margin:6px 0 12px', text: T('remote.give_desc') }),
                    h('div', { class: 'row gap wrap' }, act('quickassist', 'remote.qa'), act('msra_offer', 'remote.msra_offer'))),
                h('div', { class: 'notice warn', style: 'margin-bottom:18px', text: T('remote.rules') }),
                h('div', { class: 'row', style: 'margin-bottom:8px' }, h('h2', { class: 'grow', style: 'margin:0', text: T('remote.now') }), h('button', { class: 'btn sm', text: T('common.refresh'), onclick: paintRemote })),
            ];
            if (!st) frag.push(h('div', { class: 'empty', text: T('common.error') }));
            else {
                frag.push(st.active.length ? h('div', { class: 'list' }, st.active.map((a) => h('div', { class: 'item' }, h('div', { class: 'grow' }, h('div', { class: 't', text: a.label }), h('div', { class: 'd mono', text: `${a.name} · pid ${a.pid}` })),
                    h('button', { class: 'btn sm danger', text: T('remote.stop'), onclick: async () => { const r = await guard(() => S.remote.stop(a.pid), null); toast(r?.ok ? T('remote.stopped') : T('remote.stop_fail')); paintRemote(); } })))) : good(T('remote.none')));
                const sw = (on, label) => h('div', { class: 'item' }, h('div', { class: 'grow t', text: label }), h('span', { class: `chip ${on === false ? 'ok' : on ? '' : ''}`, style: on ? 'color:#d9b45a' : '', text: on == null ? T('common.unknown') : T(on ? 'common.on' : 'common.off') }));
                frag.push(h('div', { class: 'list', style: 'margin-top:12px' }, sw(st.remoteAssistanceOn, T('remote.ra_setting')), sw(st.rdpOn, T('remote.rdp_setting'))), h('p', { class: 'dim small', style: 'margin:8px 2px', text: T('remote.settings_hint') }));
            }
            rBody.replaceChildren(frag);
        }
        loaders.remote = paintRemote;
        panes.remote.append(h('h2', { style: 'margin-top:0', text: T('remote.title') }), h('p', { class: 'dim', style: 'margin:0 0 14px', text: T('remote.sub') }), rBody);

        el.append(head(T('more.title'), T('more.sub')), tabs, panes.backup, panes.programs, panes.health, panes.remote);
        pick('backup');
        return { el, onShow() { loaders.backup?.(); } };
    }

    // ── SENHAS ──────────────────────────────────────────────────────────────────────────────────
    function buildPw() {
        const el = h('div');
        const out = h('div', { class: 'pwbox', text: '' });
        const len = h('input', { type: 'range', min: 8, max: 64, value: 20, style: 'width:200px;accent-color:#fff' });
        const lenLabel = h('b', { class: 'mono', text: '20' });
        const opt = (key, on = true) => { const cb = h('input', { type: 'checkbox', class: 'ck', checked: on }); return { cb, el: h('label', { class: 'row gap', style: 'cursor:pointer' }, cb, h('span', { text: T(`pw.${key}`) })) }; };
        const o = { lower: opt('lower'), upper: opt('upper'), digits: opt('digits'), symbols: opt('symbols'), amb: opt('amb', false) };
        const meter = h('div');
        async function gen() {
            lenLabel.textContent = len.value;
            const pw = await guard(() => S.pw.gen({ length: Number(len.value), lower: o.lower.cb.checked, upper: o.upper.cb.checked, digits: o.digits.cb.checked, symbols: o.symbols.cb.checked, ambiguous: o.amb.cb.checked }), '');
            out.textContent = pw;
            paintStrength(pw, meter, null);
        }
        const inputs = [len, ...Object.values(o).map((x) => x.cb)];
        inputs.forEach((i) => i.addEventListener('input', gen));

        const chk = h('input', { class: 'tx', type: 'text', placeholder: T('pw.check_ph'), autocomplete: 'off', spellcheck: 'false' });
        const chkMeter = h('div', { style: 'margin-top:12px' });
        const hibpOut = h('div', { style: 'margin-top:10px' });
        const hibpBtn = h('button', { class: 'btn', text: T('pw.hibp') });
        let timer = 0;
        chk.addEventListener('input', () => { clearTimeout(timer); hibpOut.replaceChildren(); timer = setTimeout(() => paintStrength(chk.value, chkMeter, null), 120); });
        hibpBtn.addEventListener('click', () => busy(hibpBtn, async () => {
            if (!chk.value) return;
            const r = await guard(() => S.pw.pwned(chk.value), null);
            if (!r) return;
            if (r.error) hibpOut.replaceChildren(h('div', { class: 'notice warn', text: T('pw.net_fail') }));
            else if (r.count > 0) hibpOut.replaceChildren(h('div', { class: 'notice bad', text: T('pw.pwned', { n: r.count.toLocaleString(window.TL) }) }));
            else hibpOut.replaceChildren(h('div', { class: 'notice', style: 'border-color:#1f5a3c;background:#0d1f16;color:#8fe5b6', text: T('pw.not_pwned') }));
        }));

        async function paintStrength(pw, host) {
            const r = await S.pw.strength(pw);
            const color = ['var(--bad)', 'var(--bad)', 'var(--warn)', 'var(--ok)', 'var(--ok)'][r.score];
            host.replaceChildren(
                h('div', { class: 'score-bar' }, [0, 1, 2, 3, 4].map((i) => h('i', { style: `background:${pw && i <= r.score ? color : '#222'}` }))),
                pw ? h('div', { class: 'row gap wrap small' }, h('b', { style: `color:${color}`, text: T(`pw.l.${r.score}`) }), h('span', { class: 'dim', text: `${T('pw.bits', { n: r.bits })} · ${T('pw.crack', { t: r.crack })}` })) : null,
                r.issues?.length ? h('ul', { class: 'small dim', style: 'margin:6px 0 0;padding-left:18px' }, r.issues.map((i) => h('li', { text: T(`pw.i.${i}`) }))) : null);
        }

        el.append(head(T('pw.title'), T('pw.sub')),
            h('h2', { text: T('pw.gen') }),
            h('div', { class: 'card' }, out, meter,
                h('div', { class: 'row gap wrap', style: 'margin-top:14px' }, h('span', { class: 'dim', text: T('pw.length') }), len, lenLabel), h('div', { class: 'row wrap', style: 'gap:18px;margin-top:12px' }, Object.values(o).map((x) => x.el)),
                h('div', { class: 'row gap', style: 'margin-top:16px' }, h('button', { class: 'btn primary', text: T('pw.again'), onclick: gen }), h('button', { class: 'btn', text: T('common.copy'), onclick: () => { S.copy(out.textContent); toast(T('common.copied')); } }))),
            h('h2', { text: T('pw.check') }),
            h('div', { class: 'card' }, chk, chkMeter, h('div', { class: 'row gap', style: 'margin-top:12px' }, hibpBtn, h('span', { class: 'dim small', text: T('pw.hibp_d') })), hibpOut));
        let first = true;
        return { el, onShow() { if (first) { first = false; gen(); paintStrength('', chkMeter); } } };
    }

    // ── montagem ────────────────────────────────────────────────────────────────────────────────
    sections.dash = buildDash();
    sections.av = buildAv();
    sections.audit = buildAudit();
    sections.net = buildNet();
    sections.ports = buildPorts();
    sections.lan = buildLan();
    sections.block = buildBlock();
    sections.startup = buildStartup();
    sections.clean = buildClean();
    sections.perf = buildPerf();
    sections.tweaks = buildTweaks();
    sections.agent = buildAgent();
    sections.files = buildFiles();
    sections.more = buildMore();
    sections.pw = buildPw();
    sections.repair = buildRepair();

    // new version notice (off until the user agrees, see tools/update.cjs)
    const updBtn = h('button', { class: 'upd' });
    const updBox = h('input', { type: 'checkbox' });
    let newVersion = '';
    const paintUpdate = (st) => {
        if (!st) return;
        newVersion = st.newVersion;
        updBox.checked = st.auto;
        updBtn.textContent = newVersion ? `▲ ${T('upd.new')} ${newVersion}` : T('upd.check');
        updBtn.classList.toggle('new', Boolean(newVersion));
    };
    updBtn.addEventListener('click', async () => {
        if (newVersion) { guard(() => S.update.download()); return; }
        const st = await guard(() => S.update.check(), null);
        paintUpdate(st);
        if (st && !st.newVersion) toast(T(st.failed ? 'upd.failed' : 'upd.latest'));
    });
    updBox.addEventListener('change', async () => paintUpdate(await guard(() => S.update.auto(updBox.checked), null)));
    paintUpdate({ newVersion: '', auto: false });
    $('.side-foot').append(updBtn, h('label', { class: 'upd-auto' }, updBox, h('span', { text: T('upd.daily') })), h('small', { class: 'credit', text: T('side.credit') }));
    void guard(() => S.update.start(), null).then(paintUpdate);
    const nav = $('#nav');
    for (const id of order) {
        if (id === '-') { nav.append(h('div', { class: 'sep' })); continue; }
        const btn = h('button', { 'data-id': id, onclick: () => show(id) }, svg(ICONS[id]), h('span', { text: T(`nav.${id}`) }));
        nav.append(btn);
        const el = sections[id].el;
        el.style.display = 'none';
        $('#main').append(el);
    }
    S.onSection((id) => show(id));
    S.onRun((what) => {
        if (what === "quick-scan") { show("av"); void sections.av.scanNow("quick"); }
        else if (what === "full-audit") { show("dash"); sections.dash.runFull(); }
    });
    paintAdmin();
    const first = new URLSearchParams(location.search).get('section');
    show(sections[first] ? first : 'dash');
})();
