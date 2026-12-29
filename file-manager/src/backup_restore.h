// "Restore…" window of the Scheduled backups page: pick a version, browse it and copy files or folders back into a new
// folder. Part of backup_page.h (inside namespace bkp_ui).
enum { RS_VER = 20, RS_UP, RS_LIST, RS_SEL, RS_ALL, RS_OPEN };

struct RestoreCtx {
    Job job; std::wstring pw; std::vector<fs_::path> versions; std::vector<Entry> all; std::vector<int> shown;
    std::wstring folder; std::atomic<bool> cancel{false}; bool busy = false, done = false; HWND wnd = 0, cVer, bUp, path, list, bSel, bAll, status;
};
using RestorePtr = std::shared_ptr<RestoreCtx>;
static RestorePtr rsCtx;

static void rsButtons(RestoreCtx& c) { for (HWND h : {c.cVer, c.bUp, c.list, c.bSel, c.bAll}) EnableWindow(h, !c.busy); }
static void rsFill(RestoreCtx& c) {
    ListView_DeleteAllItems(c.list); c.shown.clear();
    std::wstring pre = c.folder.empty() ? L"" : c.folder + L"\\";
    for (int pass = 0; pass < 2; pass++)                                 // folders first
        for (size_t i = 0; i < c.all.size(); i++) { const Entry& e = c.all[i];
            if (e.dir != (pass == 0) || e.rel.compare(0, pre.size(), pre) != 0 || e.rel.find(L'\\', pre.size()) != std::wstring::npos) continue;
            std::wstring name = e.rel.substr(pre.size()), type = T(e.dir ? L"Folder" : L"File"), size = e.dir ? L"" : fmtSize(e.size);
            LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = (int)c.shown.size(); it.pszText = name.data(); int row = ListView_InsertItem(c.list, &it);
            ListView_SetItemText(c.list, row, 1, type.data()); ListView_SetItemText(c.list, row, 2, size.data()); c.shown.push_back((int)i);
        }
    SetWindowTextW(c.path, (c.folder.empty() ? T(L"(top of the backup)") : c.folder).c_str());
}
static std::wstring rsAskPassword(HWND owner);
static void rsLoad(const RestorePtr& c) {
    int i = cursel(c->cVer); if (i < 0 || i >= (int)c->versions.size()) return;
    fs_::path version = c->versions[i];
    if (is_encrypted(version) && c->pw.empty()) { c->pw = rsAskPassword(c->wnd); if (c->pw.empty()) return; }
    c->busy = true; c->cancel = false; c->all.clear(); c->folder.clear(); rsFill(*c); rsButtons(*c); SetWindowTextW(c->status, T(L"Reading the backup…").c_str());
    std::thread([c, version] {
        std::vector<Entry> v; std::wstring err;
        try { v = entries(version, c->pw, c->cancel); } catch (std::exception& x) { err = wd(x.what()); }
        postFn([c, v, err] { if (c->done) return; c->busy = false; c->all = v; rsFill(*c); rsButtons(*c);
            SetWindowTextW(c->status, (err.empty() ? std::to_wstring(v.size()) + L" " + T(L"item(s)") : ::tr(err.c_str())).c_str()); if (!err.empty()) c->pw.clear(); });
    }).detach();
}
static void rsRestore(const RestorePtr& c, bool everything) {
    int i = cursel(c->cVer); if (i < 0 || c->busy) return;
    std::set<std::wstring> chosen;
    if (!everything) {
        for (int k = -1; (k = ListView_GetNextItem(c->list, k, LVNI_SELECTED)) >= 0;) chosen.insert(c->all[c->shown[k]].rel);
        if (chosen.empty()) { SetWindowTextW(c->status, T(L"Select files or folders in the list first.").c_str()); return; }
    }
    fs_::path version = c->versions[i];
    if (is_encrypted(version) && c->pw.empty()) { c->pw = rsAskPassword(c->wnd); if (c->pw.empty()) return; }
    std::wstring dest = W(pickFolder(L"Restore into which folder? A new folder is created inside it.")); if (dest.empty()) return;
    c->busy = true; c->cancel = false; rsButtons(*c); SetWindowTextW(c->status, T(L"Restoring…").c_str());
    std::thread([c, version, chosen, dest] {
        Result r;
        try { r = restore(version, c->pw, chosen, dest, c->cancel, [c](const std::wstring& p) { postFn([c, p] { if (!c->done) SetWindowTextW(c->status, (T(L"Restoring…") + L" " + p).c_str()); }); }); }
        catch (std::exception& x) { r.error = wd(x.what()); }
        postFn([c, r] { if (c->done) return; c->busy = false; rsButtons(*c);
            std::wstring msg = r.cancelled ? T(L"Cancelled") : !r.ok ? T(L"Error: ") + ::tr(r.error.c_str()) : std::to_wstring(r.files) + L" " + T(L"file(s) restored");
            if (r.ok && r.failed) msg += L" — " + std::to_wstring(r.failed) + L" " + T(L"failure(s)");
            SetWindowTextW(c->status, msg.c_str()); logl(T(L"Restore") + L": " + msg + (r.folder.empty() ? L"" : L" → " + r.folder));
            if (r.ok) ShellExecuteW(0, L"open", r.folder.c_str(), 0, 0, SW_SHOWNORMAL); });
    }).detach();
}
static LRESULT CALLBACK restoreProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    RestorePtr c = rsCtx;
    if (c && c->wnd == h) switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == RS_VER && HIWORD(w) == CBN_SELCHANGE) rsLoad(c);
        else if (id == RS_UP && !c->busy) { size_t s = c->folder.rfind(L'\\'); c->folder = s == std::wstring::npos ? L"" : c->folder.substr(0, s); rsFill(*c); }
        else if (id == RS_SEL) rsRestore(c, false); else if (id == RS_ALL) rsRestore(c, true);
        else if (id == IDCANCEL) SendMessage(h, WM_CLOSE, 0, 0);
        return 0; }
    case WM_NOTIFY: { NMHDR* n = (NMHDR*)l; if (n->idFrom == RS_LIST && n->code == NM_DBLCLK && !c->busy) { int k = lvSel(c->list); if (k >= 0 && k < (int)c->shown.size() && c->all[c->shown[k]].dir) { c->folder = c->all[c->shown[k]].rel; rsFill(*c); } } return 0; }
    case WM_CLOSE: c->cancel = true; c->done = true; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
// small modal box that asks for the password of an encrypted backup
static LRESULT CALLBACK passProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int* state = (int*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (state && m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) { *state = LOWORD(w); return 0; }
    if (state && m == WM_CLOSE) { *state = IDCANCEL; return 0; }
    return DefWindowProcW(h, m, w, l);
}
static std::wstring rsAskPassword(HWND owner) {
    static bool reg = false; if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = passProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"BkPass"; RegisterClassExW(&wc); reg = true; }
    RECT pr; GetWindowRect(owner, &pr);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"BkPass", T(L"Password of this backup").c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU, pr.left + S(120), pr.top + S(100), S(420), S(160), owner, 0, hInst, 0);
    int state = 0; SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&state);
    HWND e = mkc(d, L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL | WS_TABSTOP, 20, 24, 366, 24, 0, WS_EX_CLIENTEDGE);
    mkc(d, L"BUTTON", T(L"OK"), BS_DEFPUSHBUTTON | WS_TABSTOP, 180, 70, 100, 30, IDOK); mkc(d, L"BUTTON", T(L"Cancel"), WS_TABSTOP, 286, 70, 100, 30, IDCANCEL);
    EnableWindow(owner, FALSE); ShowWindow(d, SW_SHOW); SetFocus(e);
    MSG msg; while (!state && GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(d, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    std::wstring pw = state == IDOK ? ctext(e) : L""; EnableWindow(owner, TRUE); DestroyWindow(d); SetForegroundWindow(owner); return pw;
}
static void restoreWindow(const Job& job) {
    static bool reg = false; if (!reg) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = restoreProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); wc.lpszClassName = L"BkRestore"; RegisterClassExW(&wc); reg = true; }
    std::wstring dst = resolve_dst(job);
    auto c = std::make_shared<RestoreCtx>(); c->job = job; if (!dst.empty()) c->versions = list_backups(dst, base_name(job.src));
    if (c->versions.empty()) { MessageBoxW(hMain, T(L"No backup of this task was found in the destination. Is the drive connected?").c_str(), L"WhiteHats Backup", MB_ICONINFORMATION); return; }
    std::reverse(c->versions.begin(), c->versions.end());           // newest first
    if (job.encrypt) c->pw = unprotect(job.secret);
    RECT pr; GetWindowRect(hMain, &pr); int wide_ = S(700), tall = S(560);
    c->wnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"BkRestore", (T(L"Restore") + L" — " + job.name).c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU, pr.left + (pr.right - pr.left - wide_) / 2, pr.top + S(50), wide_, tall, hMain, 0, hInst, 0);
    HWND d = c->wnd; rsCtx = c;
    mkc(d, L"STATIC", T(L"Backup made on:"), 0, 16, 18, 130, 20);
    c->cVer = mkc(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 150, 14, 520, 300, RS_VER);
    for (auto& v : c->versions) { std::wstring n = v.filename().wstring(); SendMessageW(c->cVer, CB_ADDSTRING, 0, (LPARAM)n.c_str()); } SendMessage(c->cVer, CB_SETCURSEL, 0, 0);
    c->bUp = mkc(d, L"BUTTON", T(L"Up one level"), WS_TABSTOP, 16, 50, 130, 28, RS_UP); c->path = mkc(d, L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, 156, 56, 514, 20);
    c->list = mkc(d, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP, 16, 86, 654, 350, RS_LIST, WS_EX_CLIENTEDGE);
    lvInit(c->list, {{L"Name", 420}, {L"Type", 100}, {L"Size", 100}});
    mkc(d, L"STATIC", T(L"Restored files go into a new folder: nothing is overwritten."), 0, 16, 444, 650, 20);
    c->status = mkc(d, L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, 16, 466, 650, 20);
    c->bSel = mkc(d, L"BUTTON", T(L"Restore selected…"), WS_TABSTOP, 16, 490, 180, 30, RS_SEL); c->bAll = mkc(d, L"BUTTON", T(L"Restore everything…"), WS_TABSTOP, 206, 490, 190, 30, RS_ALL);
    mkc(d, L"BUTTON", T(L"Close"), WS_TABSTOP, 570, 490, 100, 30, IDCANCEL);
    EnableWindow(hMain, FALSE); ShowWindow(d, SW_SHOW); rsLoad(c);
    MSG msg; while (!c->done && GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(d, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } }
    c->cancel = true; EnableWindow(hMain, TRUE); DestroyWindow(d); c->wnd = 0; rsCtx.reset(); SetForegroundWindow(hMain);
}
