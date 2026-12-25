#pragma once
// UI foundation of the WhiteHats Tools programs: theme, controls, pages and typed confirmation.
// Before including it, a program defines APP_NAME and the page enum ending in NPG.
#include "core.h"
#include "i18n.h"
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <functional>
#include <map>
#include <memory>
#include <set>

// ================================================================== tema e utilitários
static const COLORREF cBG = RGB(244, 246, 250), cCARD = RGB(255, 255, 255), cBORDER = RGB(225, 230, 238), cINK = RGB(17, 24, 39), cMUTED = RGB(107, 114, 128), cACCENT = RGB(37, 99, 235),
    cDANGER = RGB(220, 38, 38), cWARN = RGB(180, 83, 9), cSIDE = RGB(15, 23, 42), cSIDEHOV = RGB(30, 41, 59), cSIDETXT = RGB(203, 213, 225), cSIDEMUT = RGB(100, 116, 139);
static bool gAdmin = false; static bool shotMode = false, gStartHidden = false;
static bool isAdmin() { return IsUserAnAdmin() != 0; }
static HINSTANCE hInst; static HWND hMain; static double K = 1.0; static HFONT fN, fB, fT, fS, fH; static HBRUSH brBG, brCard; static HICON hIcon;
static int S(int v) { return (int)(v * K + 0.5); }
enum { WM_FN = WM_APP + 1 };
static void postFn(std::function<void()> f) { PostMessage(hMain, WM_FN, 0, (LPARAM) new std::function<void()>(std::move(f))); }
static std::wstring W(const std::string& s) { return wide(s); }
static std::string U8(const std::wstring& w) { return utf8((const char16_t*)w.data(), w.size()); }
static std::string tr(const std::string& s) { return i18n::tr(s); }
static std::wstring tr(const wchar_t* s) { return wide(i18n::tr(utf8((const char16_t*)s, wcslen(s)))); }
static std::string text(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return U8(w); }
static bool translatable(HWND h) { wchar_t c[16]; GetClassNameW(h, c, 16); if (!wcscmp(c, L"Static") || !wcscmp(c, L"Button")) return true; return !wcscmp(c, L"Edit") && (GetWindowLongW(h, GWL_STYLE) & ES_READONLY); }
static void setText(HWND h, const std::string& s) { SetWindowTextW(h, W(translatable(h) ? tr(s) : s).c_str()); }
static bool checked(HWND h) { return SendMessage(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void setCheck(HWND h, bool b) { SendMessage(h, BM_SETCHECK, b ? BST_CHECKED : BST_UNCHECKED, 0); }
static int cursel(HWND h) { return (int)SendMessage(h, CB_GETCURSEL, 0, 0); }
static void comboAdd(HWND h, const std::string& s) { SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)W(tr(s)).c_str()); }
static HFONT mkfont(int pt, bool bold) { return CreateFontW(-MulDiv(pt, (int)(96 * K), 72), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); }
static void info(const std::string& t, const std::string& title = utf8((const char16_t*)APP_NAME, wcslen(APP_NAME))) { MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_ICONINFORMATION); }
static void warn(const std::string& t, const std::string& title = "Attention") { MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_ICONWARNING); }
static bool ask(const std::string& t, const std::string& title = "Confirm") { return MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES; }
static std::string pickFile(bool save, const wchar_t* filter, const wchar_t* defext = nullptr) {
    wchar_t f[MAX_PATH] = {}; OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = hMain; o.lpstrFile = f; o.nMaxFile = MAX_PATH; o.lpstrFilter = filter; o.lpstrDefExt = defext; o.Flags = save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? U8(f) : "";
}
static std::string pickFolder(const wchar_t* title) {
    BROWSEINFOW b{}; b.hwndOwner = hMain; b.lpszTitle = title; b.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS; std::string r;
    if (PIDLIST_ABSOLUTE pi = SHBrowseForFolderW(&b)) { wchar_t p[MAX_PATH]; if (SHGetPathFromIDListW(pi, p)) r = U8(p); CoTaskMemFree(pi); } return r;
}
static void lvInit(HWND l, std::vector<std::pair<const wchar_t*, int>> cols, std::vector<int> right = {}) {
    ListView_SetExtendedListViewStyle(l, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
    int i = 0; for (auto& c : cols) { LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT; std::wstring ct = tr(c.first); col.pszText = ct.data(); col.cx = S(c.second); col.fmt = std::find(right.begin(), right.end(), i) != right.end() ? LVCFMT_RIGHT : LVCFMT_LEFT; SendMessageW(l, LVM_INSERTCOLUMNW, i++, (LPARAM)&col); }
}
static int lvAdd(HWND l, const std::vector<std::string>& cells, LPARAM param = 0, bool xl = false) {
    LVITEMW it{}; it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = ListView_GetItemCount(l); std::wstring w0 = W(xl ? tr(cells[0]) : cells[0]); it.pszText = w0.data(); it.lParam = param; int i = (int)SendMessageW(l, LVM_INSERTITEMW, 0, (LPARAM)&it);
    for (size_t c = 1; c < cells.size(); c++) { std::wstring w = W(xl ? tr(cells[c]) : cells[c]); LVITEMW s{}; s.iSubItem = (int)c; s.pszText = w.data(); SendMessageW(l, LVM_SETITEMTEXTW, i, (LPARAM)&s); } return i;
}
static int lvAddT(HWND l, const std::vector<std::string>& cells, LPARAM param = 0) { return lvAdd(l, cells, param, true); }
static int lvSel(HWND l) { return ListView_GetNextItem(l, -1, LVNI_SELECTED); }

// opens another program of the suite installed in the same folder
static void openTool(const wchar_t* exe, const wchar_t* args) {
    std::wstring dir(MAX_PATH, 0); dir.resize(GetModuleFileNameW(nullptr, dir.data(), MAX_PATH)); dir = dir.substr(0, dir.find_last_of(L'\\') + 1);
    if ((INT_PTR)ShellExecuteW(0, L"open", (dir + exe).c_str(), args, dir.c_str(), SW_SHOWNORMAL) <= 32) warn("This tool is not installed. Run the WhiteHats Tools installer and select it.", "WhiteHats Tools");
}

// ================================================================== páginas
static void showPage(int i);
struct Card { int x, y, w, h; std::wstring title, step; };
struct Page { HWND hw = 0; std::vector<Card> cards; std::vector<HWND> kids; std::wstring title, sub; std::function<void(int, int)> layout; std::function<void(int, int)> cmd; std::function<LRESULT(NMHDR*)> notify; };
static Page pg[NPG]; static int curPage = -1, building = 0;
static std::map<HWND, int> btnKind; static std::map<HWND, COLORREF> txtColor;
static HWND reg(HWND h) { pg[building].kids.push_back(h); return h; }
static HWND mk(const wchar_t* cls, const wchar_t* txt, DWORD st, int id, DWORD ex = 0) { bool xl = txt && (!wcscmp(cls, L"STATIC") || !wcscmp(cls, L"BUTTON")); std::wstring tt = xl ? tr(txt) : std::wstring(txt ? txt : L""); HWND h = CreateWindowExW(ex, cls, tt.c_str(), WS_CHILD | WS_VISIBLE | st, 0, 0, 10, 10, pg[building].hw, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(h, WM_SETFONT, (WPARAM)fN, TRUE); return reg(h); }
static HWND mkBtn(const wchar_t* t, int id, int kind = 0) { HWND h = mk(L"BUTTON", t, WS_TABSTOP | (kind ? BS_OWNERDRAW : BS_PUSHBUTTON), id); if (kind) { btnKind[h] = kind; SendMessage(h, WM_SETFONT, (WPARAM)fB, TRUE); } return h; }
static HWND mkLbl(const wchar_t* t, COLORREF c = cINK, DWORD st = 0) { HWND h = mk(L"STATIC", t, st, 0); txtColor[h] = c; return h; }
static HWND mkEdit(int id, DWORD st = 0) { return mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL | st, id, WS_EX_CLIENTEDGE); }
static HWND mkCombo(int id) { return mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id); }
static HWND mkCheck(const wchar_t* t, int id, bool on = false) { HWND h = mk(L"BUTTON", t, BS_AUTOCHECKBOX | WS_TABSTOP, id); setCheck(h, on); return h; }
static HWND mkList(int id) { return mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, id); }
static HWND mkInfo(int id) { HWND h = mk(L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, id, WS_EX_CLIENTEDGE); SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(ANSI_FIXED_FONT), TRUE); return h; }
static void at(HWND h, int x, int y, int w, int hh) { SetWindowPos(h, 0, S(x), S(y), S(w), S(hh), SWP_NOZORDER); }
static void atc(HWND h, int x, int y, int w) { SetWindowPos(h, 0, S(x), S(y), S(w), S(320), SWP_NOZORDER); }
static void card(int p, int x, int y, int w, int h, const wchar_t* title, const wchar_t* step = L"") { pg[p].cards.push_back({x, y, w, h, title, step}); }
static HWND ctl_(int p, int id) { return GetDlgItem(pg[p].hw, id); }

static void thread(std::function<void()> f) { auto* p = new std::function<void()>(std::move(f)); CloseHandle(CreateThread(0, 0, [](LPVOID q) -> DWORD { std::unique_ptr<std::function<void()>> g((std::function<void()>*)q); try { (*g)(); } catch (std::exception& e) { std::string m = e.what(); postFn([m] { warn(m, "Error"); }); } return 0; }, p, 0, 0)); }

// ---- typed confirmation
struct ConfirmCtx { bool ok = false, done = false; HWND edit = 0, okb = 0; std::wstring word; };
static LRESULT CALLBACK confirmProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* c = (ConfirmCtx*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_COMMAND:
        if (!c) break;
        if (LOWORD(w) == 10 && HIWORD(w) == EN_CHANGE) { wchar_t b[64] = {}; GetWindowTextW(c->edit, b, 63); std::wstring s = b; for (auto& ch : s) ch = towupper(ch); EnableWindow(c->okb, s == c->word); }
        if (LOWORD(w) == IDOK && IsWindowEnabled(c->okb)) { c->ok = true; c->done = true; } if (LOWORD(w) == IDCANCEL) c->done = true; return 0;
    case WM_CLOSE: if (c) c->done = true; return 0;
    case WM_CTLCOLORSTATIC: SetBkColor((HDC)w, cCARD); SetTextColor((HDC)w, cINK); return (LRESULT)brCard;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool confirmDialog(const std::string& title, const std::string& msg, const std::wstring& word = L"CONFIRM", const std::string& okText = "Run") {
    std::wstring typed = W(tr(utf8((const char16_t*)word.data(), word.size())));   // the word to type, in the user's language
    static bool regd = false; if (!regd) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = confirmProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = brCard; wc.lpszClassName = L"RcConfirm"; RegisterClassExW(&wc); regd = true; }
    ConfirmCtx c; c.word = typed; int w = S(560), h = S(440); RECT r; GetWindowRect(hMain, &r);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"RcConfirm", W(tr(title)).c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, r.left + (r.right - r.left - w) / 2, r.top + S(80), w, h, hMain, 0, hInst, 0);
    SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c); EnableWindow(hMain, FALSE);
    auto sub = [&](const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int ww, int hh, int id, DWORD ex = 0) { HWND k = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(ww), S(hh), d, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(k, WM_SETFONT, (WPARAM)fN, TRUE); return k; };
    HWND t = sub(L"STATIC", W(tr(title)), 0, 16, 12, 520, 22, 0); SendMessage(t, WM_SETFONT, (WPARAM)fH, TRUE);
    sub(L"EDIT", W(msg), ES_MULTILINE | ES_READONLY | WS_VSCROLL, 16, 42, 520, 250, 0, WS_EX_CLIENTEDGE);
    sub(L"STATIC", tr(L"To continue, type ") + typed + L":", 0, 16, 302, 520, 20, 0); c.edit = sub(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 16, 326, 200, 24, 10, WS_EX_CLIENTEDGE);
    c.okb = sub(L"BUTTON", W(okText), WS_TABSTOP | BS_DEFPUSHBUTTON | WS_DISABLED, 346, 326, 90, 28, IDOK); sub(L"BUTTON", L"Cancel", WS_TABSTOP, 444, 326, 90, 28, IDCANCEL);
    SetFocus(c.edit); MSG mm;
    while (!c.done && GetMessage(&mm, 0, 0, 0)) { if (!IsDialogMessage(d, &mm)) { TranslateMessage(&mm); DispatchMessage(&mm); } }
    EnableWindow(hMain, TRUE); DestroyWindow(d); SetForegroundWindow(hMain); return c.ok;
}
