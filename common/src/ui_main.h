#pragma once
// Main window (side menu + pages) and entry point. Before including it, the program defines:
//   APP_SHORT, APP_FOOTER, NavItem NAV[], PAGE_NAMES[NPG] e appInit, appStart, appPageShown, appTimer, appCancel.

#include "update.h"

static const size_t NNAV = sizeof NAV / sizeof *NAV;
static int hoverNav = -1; static const int SIDEW = 250;
// A long menu (more than 22 lines) uses shorter rows so that it still fits above the language box.
static RECT navRect(size_t i) {
    const bool tight = sizeof NAV / sizeof *NAV > 22; const int row = tight ? 24 : 28, head = tight ? 20 : 24;
    int y = tight ? 100 : 110; for (size_t k = 0; k < i; k++) y += NAV[k].page < 0 ? head : row; if (NAV[i].page < 0 && i) y += tight ? 4 : 6;
    return {S(10), S(y), S(SIDEW - 10), S(y + (NAV[i].page < 0 ? head - 4 : row - 2))};
}
static void layoutAll() { RECT rc; GetClientRect(hMain, &rc); int w = (int)((rc.right - S(SIDEW)) / K), h = (int)(rc.bottom / K); for (int i = 0; i < NPG; i++) { SetWindowPos(pg[i].hw, 0, S(SIDEW), 0, rc.right - S(SIDEW), rc.bottom, SWP_NOZORDER); if (pg[i].layout) pg[i].layout(w, h); InvalidateRect(pg[i].hw, 0, TRUE); } }
static void showPage(int i) { curPage = i; for (int k = 0; k < NPG; k++) ShowWindow(pg[k].hw, k == i ? SW_SHOW : SW_HIDE); appPageShown(i); InvalidateRect(hMain, 0, TRUE); }
static void paintPage(HWND h, int p) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); FillRect(dc, &r, brBG); SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, fT); SetTextColor(dc, cINK); RECT t{S(24), S(14), r.right, S(50)}; DrawTextW(dc, tr(pg[p].title.c_str()).c_str(), -1, &t, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, fN); SetTextColor(dc, cMUTED); RECT s{S(24), S(50), r.right - S(24), S(76)}; DrawTextW(dc, tr(pg[p].sub.c_str()).c_str(), -1, &s, DT_NOPREFIX | DT_WORDBREAK);
    for (auto& c : pg[p].cards) { RECT q{S(c.x), S(c.y), S(c.x + c.w), S(c.y + c.h)}; HPEN pen = CreatePen(PS_SOLID, 1, cBORDER); HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brCard); RoundRect(dc, q.left, q.top, q.right, q.bottom, S(8), S(8)); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        int x = q.left + S(14); if (!c.step.empty()) { SelectObject(dc, fH); SetTextColor(dc, cACCENT); RECT sr{x, q.top + S(10), x + S(20), q.top + S(32)}; DrawTextW(dc, c.step.c_str(), -1, &sr, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER); x += S(22); }
        SelectObject(dc, fH); SetTextColor(dc, cINK); RECT tr{x, q.top + S(10), q.right - S(10), q.top + S(32)}; DrawTextW(dc, ::tr(c.title.c_str()).c_str(), -1, &tr, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS); }
    EndPaint(h, &ps);
}
static void drawButton(DRAWITEMSTRUCT* d) {
    int kind = btnKind.count(d->hwndItem) ? btnKind[d->hwndItem] : 1; bool dis = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED; COLORREF bg = kind == 2 ? cDANGER : cACCENT; if (dis) bg = kind == 2 ? RGB(241, 165, 165) : RGB(147, 180, 240); else if (down) bg = kind == 2 ? RGB(185, 28, 28) : RGB(29, 78, 216);
    HBRUSH b = CreateSolidBrush(bg); HPEN pen = CreatePen(PS_SOLID, 1, bg); HGDIOBJ op = SelectObject(d->hDC, pen), ob = SelectObject(d->hDC, b); RoundRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom, S(6), S(6)); SelectObject(d->hDC, op); SelectObject(d->hDC, ob); DeleteObject(b); DeleteObject(pen);
    wchar_t t[128]; GetWindowTextW(d->hwndItem, t, 128); SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, RGB(255, 255, 255)); SelectObject(d->hDC, fB); DrawTextW(d->hDC, t, -1, &d->rcItem, DT_CENTER | DT_VCENTER | DT_NOPREFIX | DT_SINGLELINE);
}
static LRESULT CALLBACK pageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int p = (int)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_PAINT: paintPage(h, p); return 0; case WM_ERASEBKGND: return 1;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: { HDC dc = (HDC)w; SetBkColor(dc, cCARD); auto it = txtColor.find((HWND)l); SetTextColor(dc, it != txtColor.end() ? it->second : cINK); return (LRESULT)brCard; }
    case WM_COMMAND: if (pg[p].cmd) pg[p].cmd(LOWORD(w), HIWORD(w)); return 0;
    case WM_NOTIFY: if (pg[p].notify) return pg[p].notify((NMHDR*)l); return 0;
    case WM_HSCROLL: if (pg[p].cmd) pg[p].cmd(0x7F00, LOWORD(w)); return 0;
    case WM_DRAWITEM: drawButton((DRAWITEMSTRUCT*)l); return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}
static std::wstring shotDir; static int shotStep = 0;
static void savePrintWindow(const std::wstring& path) {
    RECT r; GetWindowRect(hMain, &r); int w = r.right - r.left, hh = r.bottom - r.top; HDC sdc = GetDC(0), mdc = CreateCompatibleDC(sdc); HBITMAP bmp = CreateCompatibleBitmap(sdc, w, hh); SelectObject(mdc, bmp); PrintWindow(hMain, mdc, 2);
    BITMAPINFOHEADER bi{sizeof bi, w, hh, 1, 24, BI_RGB}; int stride = (w * 3 + 3) & ~3; std::vector<u8> px((size_t)stride * hh); GetDIBits(mdc, bmp, 0, hh, px.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi}; FILE* f = _wfopen(path.c_str(), L"wb"); if (f) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); } DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(0, sdc);
}
static RECT langRect(const RECT& r) { return RECT{S(20), r.bottom - S(92), S(SIDEW) - S(10), r.bottom - S(68)}; }
// ---------- new version notice (see update.h)
static std::string gNewVersion;
static RECT updRect(const RECT& r) { return RECT{S(20), r.bottom - S(114), S(SIDEW) - S(10), r.bottom - S(94)}; }
static void readLatest() { std::string l = upd::latest(); gNewVersion = upd::newer(l, upd::mine()) ? l : ""; if (hMain) InvalidateRect(hMain, 0, FALSE); }
static void checkUpdate(bool asked) {
    thread([asked] { std::string v = upd::fetch(); postFn([v, asked] {
        if (!v.empty()) upd::remember(v); readLatest();
        if (asked && v.empty()) warn("Could not check for updates.");
        else if (asked && gNewVersion.empty()) info("You have the latest version.");
    }); });
}
static void updateMenu(HWND h, POINT at_) {
    HMENU mn = CreatePopupMenu();
    if (!gNewVersion.empty()) { AppendMenuW(mn, MF_STRING, 1, (tr(L"Download version") + L" " + W(gNewVersion)).c_str()); AppendMenuW(mn, MF_SEPARATOR, 0, 0); }
    AppendMenuW(mn, MF_STRING, 2, tr(L"Check now").c_str()); AppendMenuW(mn, MF_STRING | (upd::mode() == 1 ? MF_CHECKED : 0), 3, tr(L"Check once a day").c_str());
    ClientToScreen(h, &at_); int c = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_BOTTOMALIGN, at_.x, at_.y, 0, h, 0); DestroyMenu(mn);
    if (c == 1) ShellExecuteW(0, L"open", upd::PAGE, 0, 0, SW_SHOWNORMAL); else if (c == 2) checkUpdate(true); else if (c == 3) { bool on = upd::mode() != 1; upd::setMode(on); if (on) checkUpdate(false); }
}
// asked once, the first time any program of the suite opens; nothing goes to the network without a yes
static void startUpdates() {
    readLatest(); SetTimer(hMain, 3, 3600 * 1000, 0);
    if (upd::mode() < 0 && !gStartHidden) upd::setMode(ask("Do you want to be told when a new version comes out?\n\nOnce a day the program reads the current version number from whitehats.com.br. Nothing about you or your files is sent. You can change this later in \"Updates\", in the side menu.", "Updates"));
    if (upd::due()) checkUpdate(false);
}
static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (pg[0].hw) layoutAll(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {S(1100), S(840)}; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); RECT sb{0, 0, S(SIDEW), r.bottom}; HBRUSH b = CreateSolidBrush(cSIDE); FillRect(dc, &sb, b); SetBkMode(dc, TRANSPARENT);
        if (hIcon) DrawIconEx(dc, S(18), S(18), hIcon, S(40), S(40), 0, 0, DI_NORMAL);
        SelectObject(dc, fH); SetTextColor(dc, RGB(255, 255, 255)); RECT t{S(66), S(16), S(SIDEW), S(36)}; DrawTextW(dc, L"WhiteHats", -1, &t, DT_NOPREFIX | DT_SINGLELINE); SelectObject(dc, fB); SetTextColor(dc, cSIDETXT); RECT t2{S(66), S(36), S(SIDEW), S(58)}; DrawTextW(dc, W(tr(U8(APP_SHORT))).c_str(), -1, &t2, DT_NOPREFIX | DT_SINGLELINE);
        for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page < 0) { SelectObject(dc, fS); SetTextColor(dc, cSIDEMUT); RECT q2 = q; q2.left += S(10); DrawTextW(dc, tr(NAV[i].text).c_str(), -1, &q2, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOCLIP); continue; }
            bool sel = NAV[i].page == curPage, hov = (int)i == hoverNav; if (sel || hov) { HBRUSH hb = CreateSolidBrush(cSIDEHOV); FillRect(dc, &q, hb); DeleteObject(hb); } if (sel) { RECT st{q.left, q.top, q.left + S(4), q.bottom}; HBRUSH ab = CreateSolidBrush(cACCENT); FillRect(dc, &st, ab); DeleteObject(ab); }
            SelectObject(dc, fN); SetTextColor(dc, sel ? RGB(255, 255, 255) : cSIDETXT); RECT tr{q.left + S(16), q.top, q.right, q.bottom}; DrawTextW(dc, ::tr(NAV[i].text).c_str(), -1, &tr, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER); }
        SelectObject(dc, fB); SetTextColor(dc, gAdmin ? RGB(74, 222, 128) : RGB(251, 191, 36)); RECT a{S(20), r.bottom - S(60), S(SIDEW), r.bottom - S(40)}; DrawTextW(dc, tr(gAdmin ? L"● Administrator" : L"● No admin privileges").c_str(), -1, &a, DT_NOPREFIX | DT_SINGLELINE);
        { std::wstring lg = tr(L"Language:") + L" "; for (auto& g : i18n::LANGS) if (i18n::st().code == g.code) lg += g.native; lg += L"  \u25BE"; SelectObject(dc, fB); SetTextColor(dc, RGB(147, 197, 253)); RECT lr = langRect(r); DrawTextW(dc, lg.c_str(), -1, &lr, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER); }
        SelectObject(dc, fS); SetTextColor(dc, cSIDEMUT); RECT a2{S(20), r.bottom - S(38), S(SIDEW), r.bottom - S(16)}; DrawTextW(dc, tr(APP_FOOTER).c_str(), -1, &a2, DT_NOPREFIX | DT_SINGLELINE);
        { static HFONT tiny = mkfont(7, false); SelectObject(dc, tiny); SetTextColor(dc, RGB(71, 85, 105)); RECT a3{S(20), r.bottom - S(16), S(SIDEW), r.bottom - S(2)}; DrawTextW(dc, tr(L"Created by Flávio Pavim and Hasan").c_str(), -1, &a3, DT_NOPREFIX | DT_SINGLELINE); }
        { std::wstring u = gNewVersion.empty() ? tr(L"Updates") + L"  \u25BE" : L"\u25B2 " + tr(L"New version") + L" " + W(gNewVersion) + L"  \u25BE"; SelectObject(dc, fB); SetTextColor(dc, gNewVersion.empty() ? cSIDEMUT : RGB(253, 224, 71)); RECT ur = updRect(r); DrawTextW(dc, u.c_str(), -1, &ur, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER); }
        DeleteObject(b); EndPaint(h, &ps); return 0; }
    case WM_MOUSEMOVE: { TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0}; TrackMouseEvent(&te); POINT pt{(short)LOWORD(l), (short)HIWORD(l)}; int hv = -1; for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page >= 0 && PtInRect(&q, pt)) hv = (int)i; } if (hv != hoverNav) { hoverNav = hv; RECT sb{0, 0, S(SIDEW), 5000}; InvalidateRect(h, &sb, FALSE); } SetCursor(LoadCursor(0, hv >= 0 ? IDC_HAND : IDC_ARROW)); return 0; }
    case WM_MOUSELEAVE: hoverNav = -1; { RECT sb{0, 0, S(SIDEW), 5000}; InvalidateRect(h, &sb, FALSE); } return 0;
    case WM_LBUTTONDOWN: { POINT pt{(short)LOWORD(l), (short)HIWORD(l)}; RECT cr; GetClientRect(h, &cr); RECT lr = langRect(cr); RECT ur = updRect(cr);
        if (PtInRect(&ur, pt)) { updateMenu(h, {ur.left, ur.top}); return 0; }
        if (PtInRect(&lr, pt)) { HMENU mn = CreatePopupMenu(); int k = 1; for (auto& g : i18n::LANGS) AppendMenuW(mn, MF_STRING | (i18n::st().code == g.code ? MF_CHECKED : 0), k++, g.native); POINT sp{lr.left, lr.top}; ClientToScreen(h, &sp);
            int c = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_BOTTOMALIGN, sp.x, sp.y, 0, h, 0); DestroyMenu(mn);
            if (c > 0 && i18n::LANGS[c - 1].code != i18n::st().code) { i18n::store(i18n::LANGS[c - 1].code); wchar_t ex[MAX_PATH]; GetModuleFileNameW(0, ex, MAX_PATH); appCancel(); ShellExecuteW(0, L"open", ex, 0, 0, SW_SHOWNORMAL); DestroyWindow(h); } return 0; } for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page >= 0 && PtInRect(&q, pt)) { showPage(NAV[i].page); break; } } return 0; }
    case WM_TIMER: if (w == 2) { if (shotStep > 0 && shotStep <= NPG) savePrintWindow(shotDir + L"\\" + PAGE_NAMES[shotStep - 1] + L".bmp");
        if (shotStep >= NPG) { KillTimer(h, 2); DestroyWindow(h); return 0; } showPage(shotStep++); } else if (w == 3) { if (upd::due()) checkUpdate(false); } else appTimer(w); return 0;
    case WM_FN: { std::unique_ptr<std::function<void()>> f((std::function<void()>*)l); (*f)(); return 0; }
    case WM_CLOSE: appCancel(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmdline, int show) {
    hInst = hi; i18n::init(); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); CoInitialize(0); gAdmin = isAdmin();
    HDC sdc = GetDC(0); K = GetDeviceCaps(sdc, LOGPIXELSX) / 96.0; ReleaseDC(0, sdc); fN = mkfont(9, false); fB = mkfont(9, true); fT = mkfont(18, true); fS = mkfont(8, true); fH = mkfont(11, true); brBG = CreateSolidBrush(cBG); brCard = CreateSolidBrush(cCARD);
    hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 64, 64, 0);
    std::wstring cl = cmdline ? cmdline : L""; size_t sp = cl.find(L"--shot "); if (sp != std::wstring::npos) { shotMode = true; shotDir = cl.substr(sp + 7); }
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = mainProc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = 0; wc.lpszClassName = L"RcMain"; wc.hIcon = hIcon; wc.hIconSm = hIcon; RegisterClassExW(&wc);
    wc.lpfnWndProc = pageProc; wc.lpszClassName = L"RcPage"; wc.hIcon = 0; wc.hIconSm = 0; RegisterClassExW(&wc);
    hMain = CreateWindowExW(0, L"RcMain", W(tr(U8(APP_NAME))).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(1320), S(920), 0, 0, hi, 0);
    for (int i = 0; i < NPG; i++) { pg[i].hw = CreateWindowExW(0, L"RcPage", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 100, 100, hMain, 0, hi, 0); SetWindowLongPtrW(pg[i].hw, GWLP_USERDATA, i); }
    gStartHidden = !shotMode && cl.find(L"/tray") != std::wstring::npos;
    appInit(hi); layoutAll(); showPage(0); appStart();
    { size_t q = cl.find(L"--page "); if (q != std::wstring::npos) { std::wstring n = cl.substr(q + 7); n = n.substr(0, n.find(L' ')); for (int i = 0; i < NPG; i++) if (n == PAGE_NAMES[i]) showPage(i); } }
    ShowWindow(hMain, shotMode ? SW_SHOWNORMAL : gStartHidden ? SW_HIDE : show); UpdateWindow(hMain); if (shotMode) SetTimer(hMain, 2, 1500, 0); else postFn([] { startUpdates(); });
    MSG msg; while (GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(hMain, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } } return 0;
}
