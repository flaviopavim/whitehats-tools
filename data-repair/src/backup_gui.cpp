// WhiteHats Backup — backups agendados na bandeja do sistema (C++ / Win32).
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <thread>
#include <mutex>
#include <deque>
#include <memory>
#include "backup.h"
#include "i18n.h"
using namespace bk;

#define APP_NAME L"WhiteHats Backup"
static std::wstring T(const wchar_t* pt) { return wd(i18n::tr(u8(pt))); }
static std::wstring T(const std::wstring& pt) { return T(pt.c_str()); }

enum { WM_FN = WM_APP + 1, WM_TRAY = WM_APP + 2, WM_SHOWME = WM_APP + 3 };
enum { ID_LIST = 100, ID_NEW, ID_EDIT, ID_DEL, ID_NOW, ID_TOGGLE, ID_OPEN, ID_SET, ID_LOG, ID_STATUS, ID_PAUSE,
       M_SHOW = 200, M_ALL, M_PAUSE, M_EXIT };
static HINSTANCE hInst; static HWND hMain, hList, hLog, hStat, bNew, bEdit, bDel, bNow, bTog, bOpen, bSet; static HFONT fN, fB; static double K = 1;
static int S(int v) { return (int)(v * K + 0.5); }
static NOTIFYICONDATAW nid{}; static UINT WM_TBC; static HICON hIcon;
static std::vector<Job> jobs; static Settings cfg; static fs_::path cfgFile;
static std::mutex mq; static std::deque<std::pair<Job, bool>> queue; static std::atomic<bool> workerOn{false}, cancelAll{false}; static int curJob = -1; static std::wstring curProg; static std::atomic<bool> quitting{false};
static bool shotMode = false; static std::wstring shotPath;

static void postFn(std::function<void()> f) { if (hMain) PostMessageW(hMain, WM_FN, 0, (LPARAM) new std::function<void()>(std::move(f))); }
static std::wstring ctext(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return w; }
static std::wstring trim(std::wstring s) { while (!s.empty() && iswspace(s.back())) s.pop_back(); size_t i = 0; while (i < s.size() && iswspace(s[i])) i++; return s.substr(i); }
static std::wstring fmtSize(u64 b) { wchar_t t[48]; double v = (double)b; const wchar_t* u[] = {L"B", L"KB", L"MB", L"GB", L"TB"}; int i = 0; while (v >= 1024 && i < 4) { v /= 1024; i++; } swprintf(t, 48, i ? L"%.1f %ls" : L"%.0f %ls", v, u[i]); return t; }

static void capture(HWND h, const std::wstring& shotPath) { RECT r; GetWindowRect(h, &r); int ww = r.right - r.left, hh = r.bottom - r.top; HDC sdc = GetDC(0), mdc = CreateCompatibleDC(sdc); HBITMAP bmp = CreateCompatibleBitmap(sdc, ww, hh); SelectObject(mdc, bmp); PrintWindow(h, mdc, 2);
            BITMAPINFOHEADER bi{sizeof bi, ww, hh, 1, 24, BI_RGB}; int st = (ww * 3 + 3) & ~3; std::vector<unsigned char> px((size_t)st * hh); GetDIBits(mdc, bmp, 0, hh, px.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS); BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi};
            FILE* f = _wfopen(shotPath.c_str(), L"wb"); if (f) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); } DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(0, sdc); }
// ---------- log
static fs_::path logFile() { return cfgFile.parent_path() / L"backup.log"; }
static void logl(const std::wstring& s) {
    time_t t = time(0); tm l{}; localtime_s(&l, &t); wchar_t ts[32]; wcsftime(ts, 32, L"%Y-%m-%d %H:%M:%S  ", &l); std::wstring line = ts + s + L"\r\n";
    if (hLog) { int n = GetWindowTextLengthW(hLog); if (n > 60000) { SendMessage(hLog, EM_SETSEL, 0, 20000); SendMessage(hLog, EM_REPLACESEL, 0, (LPARAM)L""); n = GetWindowTextLengthW(hLog); } SendMessage(hLog, EM_SETSEL, n, n); SendMessageW(hLog, EM_REPLACESEL, 0, (LPARAM)line.c_str()); }
    std::error_code ec; if (fs_::exists(logFile(), ec) && fs_::file_size(logFile(), ec) > 1000000) fs_::remove(logFile(), ec); std::ofstream f(logFile(), std::ios::binary | std::ios::app); f << u8(line);
}
// ---------- bandeja
static void trayTip(const std::wstring& tip) { wcsncpy_s(nid.szTip, tip.c_str(), 127); nid.uFlags = NIF_TIP | NIF_ICON | NIF_MESSAGE; Shell_NotifyIconW(NIM_MODIFY, &nid); }
static void trayAdd() { nid = {}; nid.cbSize = sizeof nid; nid.hWnd = hMain; nid.uID = 1; nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; nid.uCallbackMessage = WM_TRAY; nid.hIcon = hIcon; wcscpy_s(nid.szTip, APP_NAME); Shell_NotifyIconW(NIM_ADD, &nid); }
static void balloon(const std::wstring& title, const std::wstring& msg, bool err) {
    if (!cfg.notify) return; NOTIFYICONDATAW n = nid; n.uFlags = NIF_INFO; wcsncpy_s(n.szInfoTitle, title.c_str(), 63); wcsncpy_s(n.szInfo, msg.c_str(), 255); n.dwInfoFlags = err ? NIIF_WARNING : NIIF_INFO; Shell_NotifyIconW(NIM_MODIFY, &n);
}
// ---------- inicialização com o Windows
static const wchar_t* RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static void applyStartup() {
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, RUNKEY, 0, 0, 0, KEY_WRITE, 0, &k, 0) != ERROR_SUCCESS) return;
    if (cfg.startup) { wchar_t ex[MAX_PATH]; GetModuleFileNameW(0, ex, MAX_PATH); std::wstring v = L"\"" + std::wstring(ex) + L"\" /tray"; RegSetValueExW(k, L"WhiteHatsBackup", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)); } else RegDeleteValueW(k, L"WhiteHatsBackup");
    RegCloseKey(k);
}
static void saveCfg() { save(cfgFile, cfg, jobs); }
static Job* findJob(int id) { for (auto& j : jobs) if (j.id == id) return &j; return nullptr; }

// ---------- texto da lista
static std::wstring freqText(const Job& j) {
    wchar_t b[96]; if (j.mode == 1) { swprintf(b, 96, L"%02d:%02d", j.hh, j.mm); return T(L"Todo dia às ") + b; }
    return T(L"A cada ") + std::to_wstring(j.every) + L" " + T(j.unit == 0 ? L"minuto(s)" : j.unit == 1 ? L"hora(s)" : L"dia(s)");
}
static std::wstring stateText(const Job& j) {
    { std::lock_guard<std::mutex> g(mq); if (curJob == j.id) return T(L"Executando…") + (curProg.empty() ? L"" : L" " + curProg); for (auto& q : queue) if (q.first.id == j.id) return T(L"Na fila"); }
    if (!j.last) return L"—"; if (j.lastRes == L"OK") return T(L"OK"); if (j.lastRes == L"SKIP") return T(L"Sem alterações (pulado)"); if (j.lastRes.rfind(L"ERR:", 0) == 0) return T(L"Erro: ") + T(j.lastRes.substr(4)); return j.lastRes;
}
static void fillRow(int i) {
    const Job& j = jobs[i]; std::wstring next = !j.enabled ? T(L"desativado") : cfg.paused ? T(L"pausado") : when_text(next_run(j)); std::wstring c[8] = {j.name, j.src, j.dst, freqText(j), when_text(j.last), next, std::to_wstring(j.keep ? j.keep : 0) == L"0" ? T(L"todos") : std::to_wstring(j.keep), stateText(j)};
    for (int k = 1; k < 8; k++) ListView_SetItemText(hList, i, k, (LPWSTR)c[k].c_str()); ListView_SetItemText(hList, i, 0, (LPWSTR)c[0].c_str());
}
static void refreshList() {
    int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED); ListView_DeleteAllItems(hList);
    for (size_t i = 0; i < jobs.size(); i++) { LVITEMW it{}; it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = (int)i; it.lParam = jobs[i].id; it.pszText = (LPWSTR)L""; ListView_InsertItem(hList, &it); fillRow((int)i); ListView_SetCheckState(hList, (int)i, jobs[i].enabled); }
    if (sel >= 0 && sel < (int)jobs.size()) ListView_SetItemState(hList, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    int nact = 0; for (auto& j : jobs) nact += j.enabled; std::wstring s = std::to_wstring(jobs.size()) + L" " + T(L"tarefa(s)") + L" · " + std::to_wstring(nact) + L" " + T(L"ativa(s)") + (cfg.paused ? L" · " + T(L"AGENDAMENTO PAUSADO") : L"");
    SetWindowTextW(hStat, s.c_str()); trayTip(APP_NAME L" — " + s);
}
static int selJob() { int i = ListView_GetNextItem(hList, -1, LVNI_SELECTED); if (i < 0 || i >= (int)jobs.size()) return -1; return i; }

// ---------- execução em segundo plano
static void workerLoop() {
    for (;;) {
        std::pair<Job, bool> w; { std::lock_guard<std::mutex> g(mq); if (queue.empty() || quitting) { workerOn = false; curJob = -1; return; } w = queue.front(); queue.pop_front(); curJob = w.first.id; curProg.clear(); }
        postFn([] { refreshList(); }); Job j = w.first; postFn([j] { logl(T(L"Iniciando backup: ") + j.name); });
        cancelAll = false; Result r = run(j, w.second, cancelAll, [&](const std::wstring& p) { std::lock_guard<std::mutex> g(mq); curProg = p + L" " + T(L"arquivos"); });
        { std::lock_guard<std::mutex> g(mq); curJob = -1; curProg.clear(); }
        postFn([j, r] {
            Job* p = findJob(j.id); std::wstring msg; bool err = false;
            if (r.cancelled) { msg = T(L"Backup cancelado: ") + j.name; if (p) p->lastRes = T(L"Cancelado"); }
            else if (!r.ok) { std::wstring why = r.error == L"src" ? T(L"origem não encontrada") : r.error == L"dst" ? T(L"destino não definido") : r.error == L"inside" ? T(L"o destino está dentro da origem") : r.error == L"mkdir" ? T(L"não foi possível criar a pasta de destino") : T(L"falha ao finalizar a cópia"); msg = T(L"Falha no backup de ") + j.name + L": " + why; err = true; if (p) p->lastRes = L"ERR:" + why; }
            else if (r.skipped) { msg = T(L"Sem alterações em ") + j.name + T(L" — backup pulado"); if (p) p->lastRes = L"SKIP"; }
            else { msg = T(L"Backup concluído: ") + j.name + L" → " + fs_::path(r.folder).filename().wstring() + L" (" + std::to_wstring(r.files) + L" " + T(L"arquivos") + L", " + fmtSize(r.bytes) + L")"; if (r.failed) { msg += L" — " + std::to_wstring(r.failed) + L" " + T(L"falha(s)"); err = true; } if (r.removed) msg += L" · " + std::to_wstring(r.removed) + L" " + T(L"antigo(s) removido(s)"); if (p) { p->lastRes = L"OK"; if (r.failed) p->lastRes = std::to_wstring(r.failed) + L" " + T(L"arquivo(s) não copiado(s)"); } }
            if (p && !r.cancelled) { p->last = now_s(); if (r.ok && !r.skipped) p->sig = r.sig; }
            logl(msg); for (auto& e : r.errs) logl(L"   ! " + e); saveCfg(); refreshList(); if (!r.cancelled) balloon(APP_NAME, msg, err); });
    }
}
static void enqueue(const Job& j, bool manual) {
    { std::lock_guard<std::mutex> g(mq); if (curJob == j.id) return; for (auto& q : queue) if (q.first.id == j.id) return; queue.push_back({j, manual}); if (workerOn) return; workerOn = true; }
    std::thread(workerLoop).detach();
}
static void checkDue() {
    if (cfg.paused) return; i64 now = now_s();
    for (auto& j : jobs) if (is_due(j, now)) { enqueue(j, false); }
}

// ---------- janela de edição (modal)
struct EditCtx { Job job; bool ok = false, done = false; HWND eName, eSrc, eDst, cMode, eEvery, cUnit, eTime, eKeep, kSkip, kOn; };
static HWND mkc(HWND p, const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int w, int h, int id = 0, DWORD ex = 0) { HWND c = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(w), S(h), p, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(c, WM_SETFONT, (WPARAM)fN, TRUE); return c; }
static std::wstring pickFolder(HWND o, const std::wstring& title) { std::wstring t = title; BROWSEINFOW b{}; b.hwndOwner = o; b.lpszTitle = t.c_str(); b.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS; std::wstring r; if (PIDLIST_ABSOLUTE p = SHBrowseForFolderW(&b)) { wchar_t s[MAX_PATH]; if (SHGetPathFromIDListW(p, s)) r = s; CoTaskMemFree(p); } return r; }
static void editEnable(EditCtx* c) { bool daily = ComboBox_GetCurSel(c->cMode) == 1; EnableWindow(c->eEvery, !daily); EnableWindow(c->cUnit, !daily); EnableWindow(c->eTime, daily); }
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    EditCtx* c = (EditCtx*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == 11) { auto s = pickFolder(h, T(L"Pasta de origem (o que será copiado)")); if (!s.empty()) { SetWindowTextW(c->eSrc, s.c_str()); if (trim(ctext(c->eName)).empty()) SetWindowTextW(c->eName, base_name(fs_::path(s)).c_str()); } }
        else if (id == 12) { auto s = pickFolder(h, T(L"Pasta de destino (onde os backups serão guardados)")); if (!s.empty()) SetWindowTextW(c->eDst, s.c_str()); }
        else if (id == 13 && HIWORD(w) == CBN_SELCHANGE) editEnable(c);
        else if (id == IDCANCEL) { c->done = true; }
        else if (id == IDOK) {
            Job j = c->job; j.name = trim(ctext(c->eName)); j.src = trim(ctext(c->eSrc)); j.dst = trim(ctext(c->eDst)); j.mode = ComboBox_GetCurSel(c->cMode); j.unit = std::max(0, ComboBox_GetCurSel(c->cUnit)); j.every = _wtoi(ctext(c->eEvery).c_str());
            int hh = 0, mi = 0; if (swscanf(ctext(c->eTime).c_str(), L"%d:%d", &hh, &mi) != 2 || hh < 0 || hh > 23 || mi < 0 || mi > 59) { if (j.mode == 1) { MessageBoxW(h, T(L"Horário inválido. Use HH:MM (ex.: 03:30).").c_str(), APP_NAME, MB_ICONWARNING); return 0; } } else { j.hh = hh; j.mm = mi; }
            j.keep = std::max(0, _wtoi(ctext(c->eKeep).c_str())); j.skipUnchanged = Button_GetCheck(c->kSkip) == BST_CHECKED; j.enabled = Button_GetCheck(c->kOn) == BST_CHECKED;
            if (j.mode == 0 && j.every < 1) { MessageBoxW(h, T(L"Informe a frequência (número maior que zero).").c_str(), APP_NAME, MB_ICONWARNING); return 0; }
            if (j.name.empty()) j.name = base_name(fs_::path(j.src));
            std::wstring v = validate(j); if (!v.empty()) { MessageBoxW(h, T(v == L"src" ? L"A pasta de origem não existe." : v == L"dst" ? L"Escolha a pasta de destino." : L"O destino não pode ficar dentro da pasta de origem (o backup copiaria a si mesmo).").c_str(), APP_NAME, MB_ICONWARNING); return 0; }
            c->job = j; c->ok = true; c->done = true; }
        return 0; }
    case WM_TIMER: if (w == 9) { KillTimer(h, 9); capture(h, shotPath + L".edit.bmp"); c->done = true; } return 0;
    case WM_CLOSE: c->done = true; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool editJob(Job& job, bool isNew) {
    static bool reg = false; if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = editProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"BkEdit"; wc.hIcon = hIcon; RegisterClassExW(&wc); reg = true; }
    EditCtx c; c.job = job; RECT pr; GetWindowRect(hMain, &pr); int W = S(640), H = S(430);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"BkEdit", T(isNew ? L"Nova tarefa de backup" : L"Editar tarefa de backup").c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU, pr.left + (pr.right - pr.left - W) / 2, pr.top + S(60), W, H, hMain, 0, hInst, 0);
    SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c); int y = 16, lx = 18, fx = 150;
    auto row = [&](const wchar_t* lbl, int yy) { mkc(d, L"STATIC", T(lbl), 0, lx, yy + 4, 128, 20); };
    row(L"Nome:", y); c.eName = mkc(d, L"EDIT", job.name, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 450, 24, 0, WS_EX_CLIENTEDGE); y += 38;
    row(L"Origem (de onde):", y); c.eSrc = mkc(d, L"EDIT", job.src, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 360, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"BUTTON", T(L"Escolher…"), WS_TABSTOP, 520, y - 1, 90, 26, 11); y += 38;
    row(L"Destino (para onde):", y); c.eDst = mkc(d, L"EDIT", job.dst, ES_AUTOHSCROLL | WS_TABSTOP, fx, y, 360, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"BUTTON", T(L"Escolher…"), WS_TABSTOP, 520, y - 1, 90, 26, 12); y += 38;
    mkc(d, L"STATIC", T(L"Cada backup é salvo em uma pasta nova: “nome da origem - AAAA-MM-DD-HH-MM-SS”."), SS_LEFT, fx, y, 470, 20); y += 34;
    row(L"Frequência:", y); c.cMode = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, fx, y, 130, 200, 13); ComboBox_AddString(c.cMode, T(L"A cada").c_str()); ComboBox_AddString(c.cMode, T(L"Todo dia às").c_str()); ComboBox_SetCurSel(c.cMode, job.mode);
    c.eEvery = mkc(d, L"EDIT", std::to_wstring(job.every), ES_NUMBER | WS_TABSTOP, 290, y, 54, 24, 0, WS_EX_CLIENTEDGE); c.cUnit = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 352, y, 110, 200);
    for (auto u : {L"minuto(s)", L"hora(s)", L"dia(s)"}) ComboBox_AddString(c.cUnit, T(u).c_str()); ComboBox_SetCurSel(c.cUnit, job.unit);
    wchar_t tm_[16]; swprintf(tm_, 16, L"%02d:%02d", job.hh, job.mm); c.eTime = mkc(d, L"EDIT", tm_, WS_TABSTOP, 480, y, 70, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"STATIC", L"HH:MM", 0, 556, y + 4, 60, 20); y += 40;
    row(L"Manter os últimos:", y); c.eKeep = mkc(d, L"EDIT", std::to_wstring(job.keep), ES_NUMBER | WS_TABSTOP, fx, y, 54, 24, 0, WS_EX_CLIENTEDGE); mkc(d, L"STATIC", T(L"backups (0 = manter todos; os mais antigos além disso são APAGADOS após um backup bem-sucedido)"), SS_LEFT, 214, y, 400, 36); y += 46;
    c.kSkip = mkc(d, L"BUTTON", T(L"Pular o backup agendado se nada mudou desde o último"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 460, 22); Button_SetCheck(c.kSkip, job.skipUnchanged ? BST_CHECKED : BST_UNCHECKED); y += 28;
    c.kOn = mkc(d, L"BUTTON", T(L"Tarefa ativa"), BS_AUTOCHECKBOX | WS_TABSTOP, fx, y, 300, 22); Button_SetCheck(c.kOn, job.enabled ? BST_CHECKED : BST_UNCHECKED); y += 40;
    mkc(d, L"BUTTON", T(L"Salvar"), BS_DEFPUSHBUTTON | WS_TABSTOP, 400, y, 100, 30, IDOK); mkc(d, L"BUTTON", T(L"Cancelar"), WS_TABSTOP, 510, y, 100, 30, IDCANCEL);
    editEnable(&c); if (shotMode) SetTimer(d, 9, 700, 0); ShowWindow(d, SW_SHOW); EnableWindow(hMain, FALSE); SetFocus(c.eName);
    MSG msg; while (!c.done && GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(d, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    EnableWindow(hMain, TRUE); DestroyWindow(d); SetForegroundWindow(hMain); if (c.ok) job = c.job; return c.ok;
}
// ---------- configurações
struct SetCtx { bool done = false, ok = false; HWND kStart, kNote, kPause, cLang; };
static LRESULT CALLBACK setProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    SetCtx* c = (SetCtx*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_COMMAND) { if (LOWORD(w) == IDOK) { c->ok = true; c->done = true; } else if (LOWORD(w) == IDCANCEL) c->done = true; return 0; }
    if (m == WM_CLOSE) { c->done = true; return 0; } return DefWindowProcW(h, m, w, l);
}
static void relaunch() { wchar_t ex[MAX_PATH]; GetModuleFileNameW(0, ex, MAX_PATH); ShellExecuteW(0, L"open", ex, L"/relaunch", 0, SW_SHOWNORMAL); }
static void settingsDlg() {
    static bool reg = false; if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = setProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"BkSet"; wc.hIcon = hIcon; RegisterClassExW(&wc); reg = true; }
    SetCtx c; RECT pr; GetWindowRect(hMain, &pr); int W = S(520), H = S(300);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"BkSet", T(L"Configurações").c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU, pr.left + (pr.right - pr.left - W) / 2, pr.top + S(100), W, H, hMain, 0, hInst, 0); SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c);
    int y = 18; c.kStart = mkc(d, L"BUTTON", T(L"Iniciar com o Windows (em segundo plano, na bandeja)"), BS_AUTOCHECKBOX | WS_TABSTOP, 20, y, 470, 22); Button_SetCheck(c.kStart, cfg.startup); y += 32;
    c.kNote = mkc(d, L"BUTTON", T(L"Mostrar notificações quando um backup terminar"), BS_AUTOCHECKBOX | WS_TABSTOP, 20, y, 470, 22); Button_SetCheck(c.kNote, cfg.notify); y += 32;
    c.kPause = mkc(d, L"BUTTON", T(L"Pausar todos os agendamentos"), BS_AUTOCHECKBOX | WS_TABSTOP, 20, y, 470, 22); Button_SetCheck(c.kPause, cfg.paused); y += 40;
    mkc(d, L"STATIC", T(L"Idioma:"), 0, 20, y + 4, 90, 20); c.cLang = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 120, y, 180, 200); int cur = 0, k = 0; for (auto& g : i18n::LANGS) { ComboBox_AddString(c.cLang, g.native); if (i18n::st().code == g.code) cur = k; k++; } ComboBox_SetCurSel(c.cLang, cur); y += 44;
    mkc(d, L"STATIC", T(L"Fechar a janela não encerra o programa: ele continua na bandeja. Para sair, use o menu do ícone da bandeja › Sair."), SS_LEFT, 20, y, 470, 40);
    mkc(d, L"BUTTON", T(L"Salvar"), BS_DEFPUSHBUTTON | WS_TABSTOP, 290, 215, 100, 30, IDOK); mkc(d, L"BUTTON", T(L"Cancelar"), WS_TABSTOP, 400, 215, 100, 30, IDCANCEL);
    ShowWindow(d, SW_SHOW); EnableWindow(hMain, FALSE); MSG msg; while (!c.done && GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(d, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    int lg = ComboBox_GetCurSel(c.cLang); EnableWindow(hMain, TRUE);
    if (c.ok) { cfg.startup = Button_GetCheck(c.kStart) == BST_CHECKED; cfg.notify = Button_GetCheck(c.kNote) == BST_CHECKED; cfg.paused = Button_GetCheck(c.kPause) == BST_CHECKED; applyStartup(); saveCfg(); refreshList();
        if (lg >= 0 && i18n::LANGS[lg].code != i18n::st().code) { DestroyWindow(d); i18n::store(i18n::LANGS[lg].code); relaunch(); quitting = true; cancelAll = true; Shell_NotifyIconW(NIM_DELETE, &nid); ExitProcess(0); } }
    DestroyWindow(d); SetForegroundWindow(hMain);
}
// ---------- janela principal
static void layout() {
    RECT r; GetClientRect(hMain, &r); int w = r.right, h = r.bottom, m = S(12), bh = S(32), y = m;
    HWND bs[] = {bNew, bEdit, bDel, bNow, bTog, bOpen, bSet}; int ws[] = {110, 90, 90, 130, 150, 150, 130}; int x = m; for (int i = 0; i < 7; i++) { MoveWindow(bs[i], x, y, S(ws[i]), bh, TRUE); x += S(ws[i]) + S(8); }
    int logH = S(150), top = y + bh + S(10); MoveWindow(hList, m, top, w - 2 * m, h - top - logH - S(46), TRUE); MoveWindow(hLog, m, h - logH - S(30), w - 2 * m, logH, TRUE); MoveWindow(hStat, m, h - S(24), w - 2 * m, S(20), TRUE);
}
static void doNow() { int i = selJob(); if (i < 0) { MessageBoxW(hMain, T(L"Selecione uma tarefa na lista.").c_str(), APP_NAME, MB_ICONINFORMATION); return; } enqueue(jobs[i], true); refreshList(); }
static void onButton(int id) {
    if (id == ID_NEW) { Job j; int mx = 0; for (auto& q : jobs) mx = std::max(mx, q.id); j.id = mx + 1; j.created = now_s(); if (editJob(j, true)) { j.created = now_s(); jobs.push_back(j); saveCfg(); refreshList(); logl(T(L"Tarefa criada: ") + j.name); } }
    else if (id == ID_EDIT) { int i = selJob(); if (i < 0) return; Job j = jobs[i]; if (editJob(j, false)) { bool schedChanged = j.mode != jobs[i].mode || j.every != jobs[i].every || j.unit != jobs[i].unit || j.hh != jobs[i].hh || j.mm != jobs[i].mm; if (schedChanged) j.last = now_s(); if (j.src != jobs[i].src) j.sig = 0; jobs[i] = j; saveCfg(); refreshList(); } }
    else if (id == ID_DEL) { int i = selJob(); if (i < 0) return; if (MessageBoxW(hMain, (T(L"Excluir a tarefa “") + jobs[i].name + T(L"”?\n\nOs backups já feitos na pasta de destino NÃO serão apagados.")).c_str(), APP_NAME, MB_YESNO | MB_ICONQUESTION) == IDYES) { logl(T(L"Tarefa excluída: ") + jobs[i].name); jobs.erase(jobs.begin() + i); saveCfg(); refreshList(); } }
    else if (id == ID_NOW) doNow();
    else if (id == ID_TOGGLE) { int i = selJob(); if (i < 0) return; jobs[i].enabled = !jobs[i].enabled; if (jobs[i].enabled) jobs[i].last = now_s(); saveCfg(); refreshList(); }
    else if (id == ID_OPEN) { int i = selJob(); if (i < 0) return; std::error_code ec; fs_::create_directories(jobs[i].dst, ec); ShellExecuteW(0, L"open", jobs[i].dst.c_str(), 0, 0, SW_SHOWNORMAL); }
    else if (id == ID_SET) settingsDlg();
}
static void showMain() { ShowWindow(hMain, SW_SHOW); ShowWindow(hMain, SW_RESTORE); SetForegroundWindow(hMain); }
static void exitApp() {
    bool busy; { std::lock_guard<std::mutex> g(mq); busy = curJob >= 0 || !queue.empty(); }
    if (busy && MessageBoxW(hMain, T(L"Há um backup em andamento. Sair agora cancela e descarta a cópia parcial. Sair mesmo assim?").c_str(), APP_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    quitting = true; cancelAll = true; for (int i = 0; i < 100; i++) { { std::lock_guard<std::mutex> g(mq); if (!workerOn) break; } Sleep(100); } saveCfg(); Shell_NotifyIconW(NIM_DELETE, &nid); DestroyWindow(hMain);
}
static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TBC) { trayAdd(); refreshList(); return 0; }
    switch (m) {
    case WM_SIZE: if (hList) layout(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {S(980), S(520)}; return 0;
    case WM_COMMAND: { int id = LOWORD(w); if (id >= ID_NEW && id <= ID_SET) onButton(id);
        else if (id == M_SHOW) showMain(); else if (id == M_ALL) { for (auto& j : jobs) if (j.enabled) enqueue(j, true); refreshList(); } else if (id == M_PAUSE) { cfg.paused = !cfg.paused; saveCfg(); refreshList(); } else if (id == M_EXIT) exitApp(); return 0; }
    case WM_NOTIFY: { NMHDR* n = (NMHDR*)l; if (n->idFrom == ID_LIST) {
            if (n->code == LVN_ITEMCHANGED) { NMLISTVIEW* v = (NMLISTVIEW*)l; if ((v->uChanged & LVIF_STATE) && v->iItem >= 0 && v->iItem < (int)jobs.size() && ((v->uNewState ^ v->uOldState) & LVIS_STATEIMAGEMASK) && v->uOldState) { bool on = ListView_GetCheckState(hList, v->iItem) != 0; if (on != jobs[v->iItem].enabled) { jobs[v->iItem].enabled = on; if (on) jobs[v->iItem].last = now_s(); saveCfg(); PostMessage(h, WM_FN + 100, 0, 0); } } }
            else if (n->code == NM_DBLCLK) onButton(ID_EDIT); } return 0; }
    case WM_TIMER: if (w == 1) { checkDue(); static int tick = 0; if ((++tick % 3) == 0) refreshList(); } else if (w == 2) { KillTimer(h, 2); if (shotMode) { capture(h, shotPath); quitting = true; Shell_NotifyIconW(NIM_DELETE, &nid); DestroyWindow(h); } } return 0;
    case WM_TRAY: if (LOWORD(l) == WM_LBUTTONDBLCLK || LOWORD(l) == WM_LBUTTONUP) showMain(); else if (LOWORD(l) == WM_RBUTTONUP) {
            HMENU mn = CreatePopupMenu(); AppendMenuW(mn, MF_STRING, M_SHOW, T(L"Abrir WhiteHats Backup").c_str()); AppendMenuW(mn, MF_STRING, M_ALL, T(L"Fazer todos os backups agora").c_str()); AppendMenuW(mn, MF_STRING | (cfg.paused ? MF_CHECKED : 0), M_PAUSE, T(L"Pausar agendamentos").c_str()); AppendMenuW(mn, MF_SEPARATOR, 0, 0); AppendMenuW(mn, MF_STRING, M_EXIT, T(L"Sair").c_str());
            POINT p; GetCursorPos(&p); SetForegroundWindow(h); TrackPopupMenu(mn, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, p.x, p.y, 0, h, 0); PostMessage(h, WM_NULL, 0, 0); DestroyMenu(mn); } return 0;
    case WM_SHOWME: showMain(); return 0;
    case WM_FN: { std::unique_ptr<std::function<void()>> f((std::function<void()>*)l); (*f)(); return 0; }
    case WM_FN + 100: refreshList(); return 0;
    case WM_CLOSE: ShowWindow(h, SW_HIDE); return 0;                 // continua na bandeja
    case WM_ENDSESSION: if (w) { saveCfg(); Shell_NotifyIconW(NIM_DELETE, &nid); } return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static HWND mkb(const wchar_t* t, int id) { HWND b = CreateWindowExW(0, L"BUTTON", T(t).c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, hMain, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(b, WM_SETFONT, (WPARAM)fN, TRUE); return b; }
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmdline, int show) {
    hInst = hi; i18n::init(); std::wstring cl = cmdline ? cmdline : L""; bool tray = cl.find(L"/tray") != std::wstring::npos; size_t sp = cl.find(L"/shot "); if (sp != std::wstring::npos) { shotMode = true; shotPath = cl.substr(sp + 6); }
    bool relaunched = cl.find(L"/relaunch") != std::wstring::npos;
    HANDLE mtx = CreateMutexW(0, TRUE, L"WhiteHatsBackupSingleton"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (relaunched) { for (int i = 0; i < 30 && GetLastError() == ERROR_ALREADY_EXISTS; i++) { Sleep(200); CloseHandle(mtx); mtx = CreateMutexW(0, TRUE, L"WhiteHatsBackupSingleton"); } } if (GetLastError() == ERROR_ALREADY_EXISTS) { HWND o = FindWindowW(L"WhdrBackup", 0); if (o) PostMessage(o, WM_SHOWME, 0, 0); return 0; } }
    INITCOMMONCONTROLSEX ic{sizeof ic, ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); CoInitialize(0);
    HDC sdc = GetDC(0); K = GetDeviceCaps(sdc, LOGPIXELSX) / 96.0; ReleaseDC(0, sdc);
    fN = CreateFontW(-MulDiv(9, (int)(96 * K), 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fB = fN;
    hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0); HICON big = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, 0);
    cfgFile = config_dir() / L"config.ini"; bool first = !load(cfgFile, cfg, jobs); if (first) { cfg = Settings(); }
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = mainProc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"WhdrBackup"; wc.hIcon = big; wc.hIconSm = hIcon; RegisterClassExW(&wc);
    hMain = CreateWindowExW(0, L"WhdrBackup", APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(1180), S(680), 0, 0, hi, 0);
    bNew = mkb(L"+ Nova tarefa", ID_NEW); bEdit = mkb(L"Editar…", ID_EDIT); bDel = mkb(L"Excluir", ID_DEL); bNow = mkb(L"Fazer backup agora", ID_NOW); bTog = mkb(L"Ativar / desativar", ID_TOGGLE); bOpen = mkb(L"Abrir pasta de destino", ID_OPEN); bSet = mkb(L"Configurações", ID_SET);
    hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, 0, 0, 10, 10, hMain, (HMENU)ID_LIST, hi, 0); SendMessage(hList, WM_SETFONT, (WPARAM)fN, TRUE);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);
    struct { const wchar_t* n; int w; } cols[] = {{L"Nome", 140}, {L"Origem", 230}, {L"Destino", 230}, {L"Frequência", 130}, {L"Último backup", 120}, {L"Próximo", 120}, {L"Manter", 60}, {L"Estado", 220}}; int ci = 0;
    for (auto& c : cols) { std::wstring t = T(c.n); LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH; col.pszText = t.data(); col.cx = S(c.w); SendMessageW(hList, LVM_INSERTCOLUMNW, ci++, (LPARAM)&col); }
    hLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, 0, 10, 10, hMain, (HMENU)ID_LOG, hi, 0); SendMessage(hLog, WM_SETFONT, (WPARAM)fN, TRUE);
    hStat = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hMain, (HMENU)ID_STATUS, hi, 0); SendMessage(hStat, WM_SETFONT, (WPARAM)fN, TRUE);
    WM_TBC = RegisterWindowMessageW(L"TaskbarCreated"); trayAdd(); layout();
    if (first) { applyStartup(); saveCfg(); } else if (cfg.startup) applyStartup();
    logl(T(L"WhiteHats Backup iniciado.")); SetTimer(hMain, 1, 20000, 0); refreshList();
    bool hidden = tray && !shotMode; ShowWindow(hMain, hidden ? SW_HIDE : show); UpdateWindow(hMain); if (shotMode) { SetTimer(hMain, 2, 2500, 0); PostMessage(hMain, WM_COMMAND, ID_EDIT, 0); ListView_SetItemState(hList, 0, LVIS_SELECTED, LVIS_SELECTED); }
    if (first && !hidden && !shotMode) MessageBoxW(hMain, T(L"Bem-vindo! Crie uma tarefa em “+ Nova tarefa”: escolha a origem, o destino e a frequência. O programa fica na bandeja do sistema e inicia com o Windows (dá para desligar em Configurações).").c_str(), APP_NAME, MB_ICONINFORMATION);
    PostMessage(hMain, WM_TIMER, 1, 0);
    MSG msg; while (GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(hMain, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    ReleaseMutex(mtx); return 0;
}
