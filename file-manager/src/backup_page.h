#pragma once
// Page "Scheduled backups" of WhiteHats File Manager (engine in backup.h). Include after ui.h and files_ui.h.
// While there are backup tasks the program keeps running in the system tray: closing the window only hides it, and
// Windows starts it hidden (/tray) at logon.
#include <mutex>
#include <deque>
#include <thread>
#include <dbt.h>
#include <commctrl.h>
#include "backup.h"

namespace bkp_ui {
using namespace bk;

enum { B_NEW = 100, B_EDIT, B_DEL, B_NOW, B_TOGGLE, B_OPEN, B_LIST, B_START, B_NOTIFY, B_PAUSE, B_LOG, B_STATUS,
       B_REST, M_SHOW = 200, M_ALL, M_PAUSE, M_EXIT };
static const UINT WM_TRAY = WM_APP + 40;
static const UINT_PTR TICK = 71, PLUG = 72;
static const wchar_t* RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* RUNVALUE = L"WhiteHatsBackup";     // same name as the former separate program

static HWND hList, hLog, hStat, kStart, kNotify, kPause; static NOTIFYICONDATAW nid{}; static UINT WM_TBC; static bool inTray = false, filling = false;
static std::vector<Job> jobs; static Settings cfg; static fs_::path cfgFile;
static std::mutex mq; static std::deque<std::pair<Job, bool>> queue; static std::atomic<bool> workerOn{false}, cancelAll{false}, quitting{false}; static int curJob = -1; static std::wstring curProg;

static std::wstring T(const wchar_t* s) { return ::tr(s); }
static std::wstring ctext(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return w; }
static std::wstring trim(std::wstring s) { while (!s.empty() && iswspace(s.back())) s.pop_back(); size_t i = 0; while (i < s.size() && iswspace(s[i])) i++; return s.substr(i); }
static std::wstring fmtSize(u64 b) { wchar_t t[48]; double v = (double)b; const wchar_t* u[] = {L"B", L"KB", L"MB", L"GB", L"TB"}; int i = 0; while (v >= 1024 && i < 4) { v /= 1024; i++; } swprintf(t, 48, i ? L"%.1f %ls" : L"%.0f %ls", v, u[i]); return t; }

// ---------- log
static void logl(const std::wstring& s) {
    time_t t = time(0); tm l{}; localtime_s(&l, &t); wchar_t ts[32]; wcsftime(ts, 32, L"%Y-%m-%d %H:%M:%S  ", &l); std::wstring line = ts + s + L"\r\n";
    int n = GetWindowTextLengthW(hLog); if (n > 60000) { SendMessage(hLog, EM_SETSEL, 0, 20000); SendMessage(hLog, EM_REPLACESEL, 0, (LPARAM)L""); n = GetWindowTextLengthW(hLog); } SendMessage(hLog, EM_SETSEL, n, n); SendMessageW(hLog, EM_REPLACESEL, 0, (LPARAM)line.c_str());
    fs_::path f = cfgFile.parent_path() / L"backup.log"; std::error_code ec; fs_::create_directories(f.parent_path(), ec);
    if (fs_::exists(f, ec) && fs_::file_size(f, ec) > 1000000) fs_::remove(f, ec); std::ofstream o(f, std::ios::binary | std::ios::app); o << bk::u8(line);
}
// ---------- tray
static bool running() { std::lock_guard<std::mutex> g(mq); return curJob >= 0 || !queue.empty(); }
static bool staysInTray() { return !jobs.empty() || running(); }
static void trayUpdate(const std::wstring& tip) {
    if (shotMode) return;
    if (!staysInTray()) { if (inTray && IsWindowVisible(hMain)) { Shell_NotifyIconW(NIM_DELETE, &nid); inTray = false; } return; }
    nid.cbSize = sizeof nid; nid.hWnd = hMain; nid.uID = 1; nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; nid.uCallbackMessage = WM_TRAY;
    if (!nid.hIcon) nid.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wcsncpy_s(nid.szTip, tip.c_str(), 127);
    if (inTray) Shell_NotifyIconW(NIM_MODIFY, &nid); else inTray = Shell_NotifyIconW(NIM_ADD, &nid) != 0;
}
static void balloon(const std::wstring& title, const std::wstring& msg, bool err) {
    if (!cfg.notify || !inTray) return; NOTIFYICONDATAW n = nid; n.uFlags = NIF_INFO; wcsncpy_s(n.szInfoTitle, title.c_str(), 63); wcsncpy_s(n.szInfo, msg.c_str(), 255); n.dwInfoFlags = err ? NIIF_WARNING : NIIF_INFO; Shell_NotifyIconW(NIM_MODIFY, &n);
}
// ---------- start with Windows (only while there is something to run)
static void applyStartup() {
    if (GetEnvironmentVariableW(L"WHBK_DIR", nullptr, 0)) return;      // test runs use their own folder and leave Windows alone
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, RUNKEY, 0, 0, 0, KEY_WRITE, 0, &k, 0) != ERROR_SUCCESS) return;
    if (cfg.startup && !jobs.empty()) { wchar_t ex[MAX_PATH]; GetModuleFileNameW(0, ex, MAX_PATH); std::wstring v = L"\"" + std::wstring(ex) + L"\" /tray"; RegSetValueExW(k, RUNVALUE, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)); } else RegDeleteValueW(k, RUNVALUE);
    RegCloseKey(k);
}
static void saveCfg() { save(cfgFile, cfg, jobs); applyStartup(); }
static Job* findJob(int id) { for (auto& j : jobs) if (j.id == id) return &j; return nullptr; }

// ---------- list
static std::wstring freqText(const Job& j) {
    if (j.mode == 2) return T(L"When the drive is plugged in");
    wchar_t b[96]; if (j.mode == 1) { swprintf(b, 96, L"%02d:%02d", j.hh, j.mm); return T(L"Every day at ") + b; }
    return T(L"Every ") + std::to_wstring(j.every) + L" " + T(j.unit == 0 ? L"minute(s)" : j.unit == 1 ? L"hour(s)" : L"day(s)");
}
static std::wstring stateText(const Job& j) {
    { std::lock_guard<std::mutex> g(mq); if (curJob == j.id) return T(L"Running…") + (curProg.empty() ? L"" : L" " + curProg); for (auto& q : queue) if (q.first.id == j.id) return T(L"Queued"); }
    if (!j.last) return L"—"; if (j.lastRes == L"OK") return T(L"OK"); if (j.lastRes == L"SKIP") return T(L"No changes (skipped)"); if (j.lastRes.rfind(L"ERR:", 0) == 0) return T(L"Error: ") + ::tr(j.lastRes.substr(4).c_str()); return j.lastRes;
}
static void fillRow(int i) {
    const Job& j = jobs[i]; std::wstring next = !j.enabled ? T(L"disabled") : cfg.paused ? T(L"paused") : j.mode == 2 ? L"—" : when_text(next_run(j));
    std::wstring c[8] = {j.name, j.src, j.dst, freqText(j), when_text(j.last), next, j.keep ? std::to_wstring(j.keep) : T(L"all"), stateText(j)};
    for (int k = 0; k < 8; k++) ListView_SetItemText(hList, i, k, (LPWSTR)c[k].c_str());
}
static void refreshList() {
    int sel = lvSel(hList); filling = true; SendMessage(hList, WM_SETREDRAW, FALSE, 0);
    if (ListView_GetItemCount(hList) != (int)jobs.size()) {
        ListView_DeleteAllItems(hList);
        for (size_t i = 0; i < jobs.size(); i++) { LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = (int)i; it.pszText = (LPWSTR)L""; ListView_InsertItem(hList, &it); }
    }
    for (size_t i = 0; i < jobs.size(); i++) { fillRow((int)i); ListView_SetCheckState(hList, (int)i, jobs[i].enabled); }
    if (sel >= 0 && sel < (int)jobs.size()) ListView_SetItemState(hList, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SendMessage(hList, WM_SETREDRAW, TRUE, 0); filling = false;
    int nact = 0; for (auto& j : jobs) nact += j.enabled;
    std::wstring s = std::to_wstring(jobs.size()) + L" " + T(L"task(s)") + L" · " + std::to_wstring(nact) + L" " + T(L"active") + (cfg.paused ? L" · " + T(L"SCHEDULING PAUSED") : L"");
    SetWindowTextW(hStat, s.c_str()); setCheck(kPause, cfg.paused); trayUpdate(L"WhiteHats File Manager — " + s);
}
static int selJob() { int i = lvSel(hList); return i < 0 || i >= (int)jobs.size() ? -1 : i; }

// ---------- background execution
static void workerLoop() {
    for (;;) {
        std::pair<Job, bool> w; { std::lock_guard<std::mutex> g(mq); if (queue.empty() || quitting) { workerOn = false; curJob = -1; return; } w = queue.front(); queue.pop_front(); curJob = w.first.id; curProg.clear(); }
        postFn([] { refreshList(); }); Job j = w.first; postFn([j] { logl(T(L"Starting backup: ") + j.name); });
        cancelAll = false; Result r = run(j, w.second, cancelAll, [&](const std::wstring& p) { std::lock_guard<std::mutex> g(mq); curProg = j.encrypt ? p : p + L" " + T(L"files"); });
        { std::lock_guard<std::mutex> g(mq); curJob = -1; curProg.clear(); }
        postFn([j, r] {
            Job* p = findJob(j.id); std::wstring msg; bool err = false;
            if (r.cancelled) { msg = T(L"Backup cancelled: ") + j.name; if (p) p->lastRes = T(L"Cancelled"); }
            else if (!r.ok) { std::wstring why = r.error == L"src" ? T(L"source not found") : r.error == L"dst" ? T(L"destination not set") : r.error == L"inside" ? T(L"the destination is inside the source") : r.error == L"mkdir" ? T(L"could not create the destination folder") : r.error == L"nodrive" ? T(L"the destination drive is not connected") : r.error == L"password" ? T(L"the password is missing: edit the task and type it again") : T(L"failed to finish the copy"); msg = T(L"Backup failed for ") + j.name + L": " + why; err = true; if (p) p->lastRes = L"ERR:" + why; }
            else if (r.skipped) { msg = T(L"No changes in ") + j.name + T(L" — backup skipped"); if (p) p->lastRes = L"SKIP"; }
            else { msg = T(L"Backup complete: ") + j.name + L" → " + fs_::path(r.folder).filename().wstring() + L" (" + std::to_wstring(r.files) + L" " + T(L"files") + L", " + fmtSize(r.bytes) + L")"; if (r.failed) { msg += L" — " + std::to_wstring(r.failed) + L" " + T(L"failure(s)"); err = true; } if (r.removed) msg += L" · " + std::to_wstring(r.removed) + L" " + T(L"old one(s) removed"); if (p) { p->lastRes = L"OK"; if (r.failed) p->lastRes = std::to_wstring(r.failed) + L" " + T(L"file(s) not copied"); } }
            if (p && !r.cancelled) { p->last = now_s(); if (r.ok && !r.skipped) p->sig = r.failed ? 0 : r.sig; }
            logl(msg); for (auto& e : r.errs) logl(L"   ! " + e); saveCfg(); refreshList(); if (!r.cancelled) balloon(L"WhiteHats Backup", msg, err); });
    }
}
static void enqueue(const Job& j, bool manual) {
    { std::lock_guard<std::mutex> g(mq); if (curJob == j.id) return; for (auto& q : queue) if (q.first.id == j.id) return; queue.push_back({j, manual}); if (workerOn) return; workerOn = true; }
    std::thread(workerLoop).detach();
}
static void checkDue() {
    if (cfg.paused) return; i64 now = now_s();
    for (auto& j : jobs) if (is_due(j, now)) enqueue(j, false);
}
// tasks that run when their drive shows up (at most once every 12 hours when the program itself starts)
static void checkPlugged(bool atStart) {
    if (cfg.paused) return; i64 now = now_s();
    for (auto& j : jobs) if (j.enabled && j.mode == 2 && drive_ready(j) && (!atStart || now - j.last > 12 * 3600)) enqueue(j, false);
    refreshList();
}
static void tick() { checkDue(); static int n = 0; if (++n % 3 == 0) refreshList(); }

// ---------- edit window (modal)
struct EditCtx { Job job; bool ok = false, done = false; HWND eName, eSrc, eDst, cMode, eEvery, cUnit, eTime, eKeep, kSkip, kOn, kVerify, kEnc, ePw, ePw2; };
static HWND mkc(HWND p, const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int w, int h, int id = 0, DWORD ex = 0) { HWND c = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(w), S(h), p, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(c, WM_SETFONT, (WPARAM)fN, TRUE); return c; }
static void editEnable(EditCtx* c) { int m = cursel(c->cMode); EnableWindow(c->eEvery, m == 0); EnableWindow(c->cUnit, m == 0); EnableWindow(c->eTime, m == 1); EnableWindow(c->ePw, checked(c->kEnc)); EnableWindow(c->ePw2, checked(c->kEnc)); }
static void boxWarn(HWND h, const wchar_t* msg) { MessageBoxW(h, T(msg).c_str(), L"WhiteHats Backup", MB_ICONWARNING); }
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    EditCtx* c = (EditCtx*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == 11) { std::wstring s = W(pickFolder(L"Source folder (what will be copied)")); if (!s.empty()) { SetWindowTextW(c->eSrc, s.c_str()); if (trim(ctext(c->eName)).empty()) SetWindowTextW(c->eName, base_name(fs_::path(s)).c_str()); } }
        else if (id == 12) { std::wstring s = W(pickFolder(L"Destination folder (where backups are stored)")); if (!s.empty()) SetWindowTextW(c->eDst, s.c_str()); }
        else if ((id == 13 && HIWORD(w) == CBN_SELCHANGE) || id == 14) editEnable(c);
        else if (id == IDCANCEL) c->done = true;
        else if (id == IDOK) {
            Job j = c->job; j.name = trim(ctext(c->eName)); j.src = trim(ctext(c->eSrc)); j.dst = trim(ctext(c->eDst)); j.mode = cursel(c->cMode); j.unit = std::max(0, cursel(c->cUnit)); j.every = _wtoi(ctext(c->eEvery).c_str());
            int hh = 0, mi = 0; if (swscanf(ctext(c->eTime).c_str(), L"%d:%d", &hh, &mi) != 2 || hh < 0 || hh > 23 || mi < 0 || mi > 59) { if (j.mode == 1) { boxWarn(h, L"Invalid time. Use HH:MM (e.g. 03:30)."); return 0; } } else { j.hh = hh; j.mm = mi; }
            j.keep = std::max(0, _wtoi(ctext(c->eKeep).c_str())); j.skipUnchanged = checked(c->kSkip); j.enabled = checked(c->kOn);
            if (j.mode == 0 && j.every < 1) { boxWarn(h, L"Enter the frequency (a number greater than zero)."); return 0; }
            if (j.name.empty()) j.name = base_name(fs_::path(j.src));
            j.verify = checked(c->kVerify); j.encrypt = checked(c->kEnc);
            if (j.encrypt) {
                std::wstring a = ctext(c->ePw), b = ctext(c->ePw2);
                if (!a.empty() || !b.empty()) {
                    if (a != b) { boxWarn(h, L"The two passwords are different."); return 0; }
                    if (a.size() < 8) { boxWarn(h, L"Use a password of at least 8 characters."); return 0; }
                    j.secret = protect(a);
                }
                if (j.secret.empty()) { boxWarn(h, L"Type the password of the encrypted backup."); return 0; }
            } else j.secret.clear();
            if (j.dst != c->job.dst || volume_of(j.dst)) j.volume = volume_of(j.dst);
            std::wstring v = validate(j); if (!v.empty()) { boxWarn(h, v == L"src" ? L"The source folder does not exist." : v == L"dst" ? L"Choose the destination folder." : L"The destination cannot be inside the source folder (the backup would copy itself)."); return 0; }
            c->job = j; c->ok = true; c->done = true; }
        return 0; }
    case WM_CLOSE: c->done = true; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool editJob(Job& job, bool isNew) {
    static bool reg = false; if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = editProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"BkEdit"; RegisterClassExW(&wc); reg = true; }
    EditCtx c; c.job = job; RECT pr; GetWindowRect(hMain, &pr); int wide_ = S(640), tall = S(560);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"BkEdit", T(isNew ? L"New backup task" : L"Edit backup task").c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU, pr.left + (pr.right - pr.left - wide_) / 2, pr.top + S(60), wide_, tall, hMain, 0, hInst, 0);
    SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c); int y = 16, lx = 18, fx = 150;
    auto row = [&](const wchar_t* lbl, int yy) { mkc(d, L"STATIC", T(lbl), 0, lx, yy + 4, 128, 20); };
    row(L"Name:", y); c.eName = mkc(d, L"EDIT", job.name, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 450, 24, 0, WS_EX_CLIENTEDGE); y += 38;
    row(L"Source (from where):", y); c.eSrc = mkc(d, L"EDIT", job.src, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 360, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"BUTTON", T(L"Browse…"), WS_TABSTOP, 520, y - 1, 90, 26, 11); y += 38;
    row(L"Destination (to where):", y); c.eDst = mkc(d, L"EDIT", job.dst, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 360, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"BUTTON", T(L"Browse…"), WS_TABSTOP, 520, y - 1, 90, 26, 12); y += 38;
    mkc(d, L"STATIC", T(L"Each backup is saved in a new folder: “source name - YYYY-MM-DD-HH-MM-SS”."), SS_LEFT, fx, y, 470, 34); y += 40;
    row(L"Frequency:", y); c.cMode = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, fx, y, 130, 200, 13); SendMessage(c.cMode, CB_SETDROPPEDWIDTH, S(260), 0); for (auto m : {L"Every", L"Every day at", L"On plugging the drive"}) SendMessageW(c.cMode, CB_ADDSTRING, 0, (LPARAM)T(m).c_str()); SendMessage(c.cMode, CB_SETCURSEL, job.mode, 0);
    c.eEvery = mkc(d, L"EDIT", std::to_wstring(job.every), ES_NUMBER | WS_TABSTOP, 290, y, 54, 24, 0, WS_EX_CLIENTEDGE); c.cUnit = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 352, y, 110, 200);
    for (auto u : {L"minute(s)", L"hour(s)", L"day(s)"}) SendMessageW(c.cUnit, CB_ADDSTRING, 0, (LPARAM)T(u).c_str()); SendMessage(c.cUnit, CB_SETCURSEL, job.unit, 0);
    wchar_t at_[16]; swprintf(at_, 16, L"%02d:%02d", job.hh, job.mm); c.eTime = mkc(d, L"EDIT", at_, WS_TABSTOP, 480, y, 70, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"STATIC", L"HH:MM", 0, 556, y + 4, 60, 20); y += 40;
    row(L"Keep the last:", y); c.eKeep = mkc(d, L"EDIT", std::to_wstring(job.keep), ES_NUMBER | WS_TABSTOP, fx, y, 54, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"STATIC", T(L"backups (0 = keep all; older ones beyond that are DELETED after a successful backup)"), SS_LEFT, 214, y, 400, 36); y += 46;
    c.kSkip = mkc(d, L"BUTTON", T(L"Skip the scheduled backup if nothing changed since the last one"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 460, 22); setCheck(c.kSkip, job.skipUnchanged); y += 28;
    c.kVerify = mkc(d, L"BUTTON", T(L"Check the copy against the original (takes longer)"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 460, 22); setCheck(c.kVerify, job.verify); y += 28;
    c.kEnc = mkc(d, L"BUTTON", T(L"Encrypt the backup (.whz file with a password)"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 460, 22, 14); setCheck(c.kEnc, job.encrypt); y += 28;
    mkc(d, L"STATIC", T(L"Password:"), 0, fx, y + 4, 90, 20); c.ePw = mkc(d, L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL | WS_TABSTOP, 250, y, 160, 24, 0, WS_EX_CLIENTEDGE);
    c.ePw2 = mkc(d, L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL | WS_TABSTOP, 420, y, 160, 24, 0, WS_EX_CLIENTEDGE); SendMessageW(c.ePw2, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"repeat").c_str()); if (!job.secret.empty()) SendMessageW(c.ePw, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"(unchanged)").c_str()); y += 30;
    mkc(d, L"STATIC", T(L"If you forget the password, the backup cannot be opened by anyone."), 0, fx, y, 460, 20); y += 30;
    c.kOn = mkc(d, L"BUTTON", T(L"Task enabled"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 300, 22); setCheck(c.kOn, job.enabled); y += 40;
    mkc(d, L"BUTTON", T(L"Save"), BS_DEFPUSHBUTTON | WS_TABSTOP, 400, y, 100, 30, IDOK); mkc(d, L"BUTTON", T(L"Cancel"), WS_TABSTOP, 510, y, 100, 30, IDCANCEL);
    editEnable(&c); ShowWindow(d, SW_SHOW); EnableWindow(hMain, FALSE); SetFocus(c.eName);
    MSG msg; while (!c.done && GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(d, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    EnableWindow(hMain, TRUE); DestroyWindow(d); SetForegroundWindow(hMain); if (c.ok) job = c.job; return c.ok;
}

#include "backup_restore.h"

// ---------- actions
static void onButton(int id) {
    if (id == B_NEW) { Job j; int mx = 0; for (auto& q : jobs) mx = std::max(mx, q.id); j.id = mx + 1; j.created = now_s(); if (editJob(j, true)) { j.created = now_s(); jobs.push_back(j); saveCfg(); refreshList(); logl(T(L"Task created: ") + j.name); } return; }
    if (id == B_START) { cfg.startup = checked(kStart); saveCfg(); return; }
    if (id == B_NOTIFY) { cfg.notify = checked(kNotify); saveCfg(); return; }
    if (id == B_PAUSE) { cfg.paused = checked(kPause); saveCfg(); refreshList(); return; }
    int i = selJob(); if (i < 0) { MessageBoxW(hMain, T(L"Select a task in the list.").c_str(), L"WhiteHats Backup", MB_ICONINFORMATION); return; }
    if (id == B_EDIT) { Job j = jobs[i]; if (editJob(j, false)) { bool sched = j.mode != jobs[i].mode || j.every != jobs[i].every || j.unit != jobs[i].unit || j.hh != jobs[i].hh || j.mm != jobs[i].mm; if (sched) j.last = now_s(); if (j.src != jobs[i].src || j.encrypt != jobs[i].encrypt) j.sig = 0; jobs[i] = j; saveCfg(); refreshList(); } }
    else if (id == B_DEL) { if (MessageBoxW(hMain, (T(L"Delete the task “") + jobs[i].name + T(L"”?\n\nBackups already made in the destination folder will NOT be deleted.")).c_str(), L"WhiteHats Backup", MB_YESNO | MB_ICONQUESTION) == IDYES) { logl(T(L"Task deleted: ") + jobs[i].name); jobs.erase(jobs.begin() + i); saveCfg(); refreshList(); } }
    else if (id == B_NOW) { enqueue(jobs[i], true); refreshList(); }
    else if (id == B_REST) { restoreWindow(jobs[i]); }
    else if (id == B_TOGGLE) { jobs[i].enabled = !jobs[i].enabled; if (jobs[i].enabled) jobs[i].last = now_s(); saveCfg(); refreshList(); }
    else if (id == B_OPEN) { std::error_code ec; fs_::create_directories(jobs[i].dst, ec); ShellExecuteW(0, L"open", jobs[i].dst.c_str(), 0, 0, SW_SHOWNORMAL); }
}
static void showMain() { ShowWindow(hMain, SW_SHOW); ShowWindow(hMain, SW_RESTORE); SetForegroundWindow(hMain); refreshList(); }
static void stop() { quitting = true; cancelAll = true; for (int i = 0; i < 100 && workerOn; i++) Sleep(100); }
static void exitApp() {
    if (running() && MessageBoxW(hMain, T(L"A backup is in progress. Exiting now cancels it and discards the partial copy. Exit anyway?").c_str(), L"WhiteHats Backup", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    stop(); Shell_NotifyIconW(NIM_DELETE, &nid); inTray = false; PostMessage(hMain, WM_CLOSE, 0, 0);
}
// Runs before the program's own window procedure.
static LRESULT CALLBACK trayProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_TBC) { inTray = false; refreshList(); return 0; }         // Explorer restarted
    if (m == WM_CLOSE && !quitting && staysInTray()) {                    // keep the schedule running
        static bool told = false; trayUpdate(L"WhiteHats File Manager"); ShowWindow(h, SW_HIDE);
        if (!told) { told = true; balloon(L"WhiteHats Backup", T(L"Still running here for your scheduled backups. To quit: right-click this icon › Exit."), false); }
        return 0;
    }
    if (m == WM_ENDSESSION && w) { save(cfgFile, cfg, jobs); Shell_NotifyIconW(NIM_DELETE, &nid); }
    if (m == WM_DESTROY) { Shell_NotifyIconW(NIM_DELETE, &nid); inTray = false; }
    if (m == WM_DEVICECHANGE && w == DBT_DEVICEARRIVAL && l && ((DEV_BROADCAST_HDR*)l)->dbch_devicetype == DBT_DEVTYP_VOLUME) SetTimer(h, PLUG, 4000, 0);   // give Windows time to mount it
    if (m == WM_TIMER && w == PLUG) { KillTimer(h, PLUG); checkPlugged(false); return 0; }
    if (m == WM_TRAY) {
        if (LOWORD(l) == WM_LBUTTONUP || LOWORD(l) == WM_LBUTTONDBLCLK) showMain();
        else if (LOWORD(l) == WM_RBUTTONUP) {
            HMENU mn = CreatePopupMenu(); AppendMenuW(mn, MF_STRING, M_SHOW, T(L"Open WhiteHats File Manager").c_str()); AppendMenuW(mn, MF_STRING, M_ALL, T(L"Run all backups now").c_str()); AppendMenuW(mn, MF_STRING | (cfg.paused ? MF_CHECKED : 0), M_PAUSE, T(L"Pause schedules").c_str()); AppendMenuW(mn, MF_SEPARATOR, 0, 0); AppendMenuW(mn, MF_STRING, M_EXIT, T(L"Exit").c_str());
            POINT p; GetCursorPos(&p); SetForegroundWindow(h); int c = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, p.x, p.y, 0, h, 0); PostMessage(h, WM_NULL, 0, 0); DestroyMenu(mn);
            if (c == M_SHOW) { showMain(); showPage(PG_BACKUP); } else if (c == M_ALL) { for (auto& j : jobs) if (j.enabled) enqueue(j, true); refreshList(); } else if (c == M_PAUSE) { cfg.paused = !cfg.paused; saveCfg(); refreshList(); } else if (c == M_EXIT) exitApp();
        }
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

static void build() {
    int p = PG_BACKUP; building = p; pg[p].title = L"Scheduled backups"; pg[p].sub = L"Each backup goes into a new dated folder. While there are tasks, the program stays in the system tray and runs them on time.";
    mkBtn(L"+ New task", B_NEW, 1); mkBtn(L"Edit…", B_EDIT); mkBtn(L"Delete", B_DEL); mkBtn(L"Back up now", B_NOW); mkBtn(L"Restore…", B_REST); mkBtn(L"Enable / disable", B_TOGGLE); mkBtn(L"Open destination folder", B_OPEN);
    hList = mkList(B_LIST); lvInit(hList, {{L"Name", 110}, {L"Source", 170}, {L"Destination", 170}, {L"Frequency", 130}, {L"Last backup", 115}, {L"Next", 115}, {L"Keep", 50}, {L"Status", 140}});
    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);
    hStat = mkLbl(L"", cINK);
    kStart = mkCheck(L"Start with Windows (in the background, in the tray)", B_START, true); kNotify = mkCheck(L"Show notifications when a backup finishes", B_NOTIFY, true); kPause = mkCheck(L"Pause all schedules", B_PAUSE);
    hLog = mkInfo(B_LOG);
    pg[p].layout = [](int w, int h) {
        const int P = PG_BACKUP; int x = 24; const int ws[] = {105, 75, 75, 140, 100, 125, 170}, ids[] = {B_NEW, B_EDIT, B_DEL, B_NOW, B_REST, B_TOGGLE, B_OPEN};
        for (int i = 0; i < 7; i++) { at(ctl_(P, ids[i]), x, 100, ws[i], 30); x += ws[i] + 4; }
        int logH = 130, listH = std::max(100, h - 140 - 180 - logH); pg[P].cards.clear();
        at(hList, 24, 140, w - 48, listH); int y = 140 + listH + 8; at(hStat, 24, y, w - 48, 20); y += 28; card(P, 24, y, w - 48, 124, L"Options", L""); y += 36;
        at(kStart, 38, y, w - 76, 22); y += 26; at(kNotify, 38, y, w - 76, 22); y += 26; at(kPause, 38, y, w - 76, 22); y += 40;
        at(hLog, 24, y, w - 48, std::max(60, h - y - 16)); };
    pg[p].cmd = [](int id, int) { if ((id >= B_NEW && id <= B_PAUSE && id != B_LIST) || id == B_REST) onButton(id); };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom != B_LIST || filling) return 0;
        if (n->code == LVN_ITEMCHANGED) {
            NMLISTVIEW* v = (NMLISTVIEW*)n;
            if ((v->uChanged & LVIF_STATE) && v->iItem >= 0 && v->iItem < (int)jobs.size() && ((v->uNewState ^ v->uOldState) & LVIS_STATEIMAGEMASK) && v->uOldState) {
                bool on = ListView_GetCheckState(hList, v->iItem) != 0; if (on != jobs[v->iItem].enabled) { jobs[v->iItem].enabled = on; if (on) jobs[v->iItem].last = now_s(); saveCfg(); postFn([] { refreshList(); }); }
            }
        } else if (n->code == NM_DBLCLK && selJob() >= 0) onButton(B_EDIT);
        return 0;
    };
}
// Call after build(): loads the tasks and starts the schedule.
static void start() {
    cfgFile = config_dir() / L"config.ini"; if (!load(cfgFile, cfg, jobs)) cfg = Settings();
    setCheck(kStart, cfg.startup); setCheck(kNotify, cfg.notify);
    WM_TBC = RegisterWindowMessageW(L"TaskbarCreated"); SetWindowSubclass(hMain, trayProc, 1, 0);
    if (!shotMode && !jobs.empty()) applyStartup();      // the path may have changed (update, new folder)
    refreshList(); if (!shotMode) { SetTimer(hMain, TICK, 20000, 0); postFn([] { checkDue(); checkPlugged(true); }); }
}

}  // namespace bkp_ui
