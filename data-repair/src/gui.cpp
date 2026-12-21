// WhiteHats Data Repair — interface gráfica nativa (Win32): menu lateral com Recuperação de arquivos e ferramentas de disco.
#include "engine.h"
#include "partscan.h"
#include "diskfix.h"
#include "imaging.h"
#include "partitioner.h"
#include "fileman.h"
#include "similar.h"
#include "clone.h"
#include "i18n.h"
#include <commctrl.h>
#include <commdlg.h>

#define APP_NAME L"WhiteHats Data Repair"

// ================================================================== tema e utilitários
static const COLORREF cBG = RGB(244, 246, 250), cCARD = RGB(255, 255, 255), cBORDER = RGB(225, 230, 238), cINK = RGB(17, 24, 39), cMUTED = RGB(107, 114, 128), cACCENT = RGB(37, 99, 235),
    cDANGER = RGB(220, 38, 38), cWARN = RGB(180, 83, 9), cSIDE = RGB(15, 23, 42), cSIDEHOV = RGB(30, 41, 59), cSIDETXT = RGB(203, 213, 225), cSIDEMUT = RGB(100, 116, 139);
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
static void info(const std::string& t, const std::string& title = "WhiteHats Data Repair") { MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_ICONINFORMATION); }
static void warn(const std::string& t, const std::string& title = "Atenção") { MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_ICONWARNING); }
static bool ask(const std::string& t, const std::string& title = "Confirmar") { return MessageBoxW(hMain, W(tr(t)).c_str(), W(tr(title)).c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES; }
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

// ================================================================== páginas
enum { PG_FILES, PG_OPTICAL, PG_VREPAIR, PG_FIXF, PG_DISKS, PG_LOST, PG_SECTOR, PG_BROWSE, PG_CLONE, PG_CONV, PG_PART, PG_CLEAN, PG_DUPS, PG_TOOLS, PG_HEALTH, PG_RESCUE, PG_USB, PG_PHONE, NPG };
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

// ---- estado global de discos
static std::vector<DiskInfo> gDisks; static int gTrim = -1; static bool gAdmin = false;
static std::vector<HWND> diskCombos;
static void fillDiskCombo(HWND c) { int s = cursel(c); SendMessage(c, CB_RESETCONTENT, 0, 0); for (auto& d : gDisks) comboAdd(c, d.label()); SendMessage(c, CB_SETCURSEL, s >= 0 && s < (int)gDisks.size() ? s : (gDisks.empty() ? -1 : 0), 0); }
static const DiskInfo* diskOf(HWND combo) { int i = cursel(combo); if (i < 0 || i >= (int)gDisks.size()) { info("Selecione um disco.", "Disco"); return nullptr; } return &gDisks[i]; }
static void onDisksChanged();
static void thread(std::function<void()> f) { auto* p = new std::function<void()>(std::move(f)); CloseHandle(CreateThread(0, 0, [](LPVOID q) -> DWORD { std::unique_ptr<std::function<void()>> g((std::function<void()>*)q); try { (*g)(); } catch (std::exception& e) { std::string m = e.what(); postFn([m] { warn(m, "Erro"); }); } return 0; }, p, 0, 0)); }
static void refreshDisks() { thread([] { auto d = list_disks(); int tr = trim_enabled(); postFn([d, tr] { gDisks = d; gTrim = tr; onDisksChanged(); }); }); }

// ---- confirmação digitada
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
static bool confirmDialog(const std::string& title, const std::string& msg, const std::wstring& word = L"CONFIRMAR", const std::string& okText = "Executar") {
    static bool regd = false; if (!regd) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = confirmProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = brCard; wc.lpszClassName = L"RcConfirm"; RegisterClassExW(&wc); regd = true; }
    ConfirmCtx c; c.word = word; int w = S(560), h = S(440); RECT r; GetWindowRect(hMain, &r);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"RcConfirm", W(tr(title)).c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, r.left + (r.right - r.left - w) / 2, r.top + S(80), w, h, hMain, 0, hInst, 0);
    SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c); EnableWindow(hMain, FALSE);
    auto sub = [&](const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int ww, int hh, int id, DWORD ex = 0) { HWND k = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(ww), S(hh), d, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(k, WM_SETFONT, (WPARAM)fN, TRUE); return k; };
    HWND t = sub(L"STATIC", W(tr(title)), 0, 16, 12, 520, 22, 0); SendMessage(t, WM_SETFONT, (WPARAM)fH, TRUE);
    sub(L"EDIT", W(msg), ES_MULTILINE | ES_READONLY | WS_VSCROLL, 16, 42, 520, 250, 0, WS_EX_CLIENTEDGE);
    sub(L"STATIC", tr(L"Para continuar, digite ") + word + L":", 0, 16, 302, 520, 20, 0); c.edit = sub(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 16, 326, 200, 24, 10, WS_EX_CLIENTEDGE);
    c.okb = sub(L"BUTTON", W(okText), WS_TABSTOP | BS_DEFPUSHBUTTON | WS_DISABLED, 346, 326, 90, 28, IDOK); sub(L"BUTTON", L"Cancelar", WS_TABSTOP, 444, 326, 90, 28, IDCANCEL);
    SetFocus(c.edit); MSG mm;
    while (!c.done && GetMessage(&mm, 0, 0, 0)) { if (!IsDialogMessage(d, &mm)) { TranslateMessage(&mm); DispatchMessage(&mm); } }
    EnableWindow(hMain, TRUE); DestroyWindow(d); SetForegroundWindow(hMain); return c.ok;
}
// Fluxo seguro de escrita: bloqueia o disco do Windows, faz backup, mostra o plano e exige confirmação digitada.
static void writeFlow(const DiskInfo& dk, std::function<Plan(Device&)> build, const std::string& extra = "", std::function<void()> pre = nullptr, std::function<void()> post = nullptr) {
    if (dk.boot || dk.system) { warn("Este é o disco onde o Windows está rodando. Por segurança o programa não altera a tabela dele. Use a mídia de recuperação do Windows para isso."); return; }
    Device d; std::string err; if (!d.open(dk.path(), dk.sector, true, err)) { warn("Não foi possível abrir o disco para escrita:\n" + err + "\n\nSe houver volumes em uso nele, feche os programas que os usam."); return; }
    Plan pl; try { pl = build(d); } catch (std::exception& e) { warn(e.what(), "Não foi possível"); return; }
    std::string bk = default_backup_path(d.path);
    std::string msg = "Disco " + std::to_string(dk.number) + " — " + dk.name + "\r\n\r\n" + pl.summary + "\r\n\r\n" + extra + "Antes de gravar, um backup dos primeiros e últimos setores será salvo em:\r\n" + bk + "\r\nEle permite desfazer (Setor zero › Restaurar).";
    if (!confirmDialog(pl.title, msg)) return;
    try { if (pre) pre(); apply_plan(d, pl, bk); } catch (std::exception& e) { warn(std::string("Falhou: ") + e.what() + "\n\nBackup (se já criado): " + bk, pl.title); return; }
    info("Gravado e conferido.\n\nBackup: " + bk, pl.title); d.refresh(); refreshDisks(); if (post) post();
}

// ================================================================== página: recuperação de arquivos
enum { F_DRIVE = 100, F_REFRESH, F_IMAGE, F_FOLDER, F_PICKF, F_SUB, F_ALL, F_G0, F_G1, F_G2, F_G3, F_G4, F_EXTRA = 120, F_QUICK, F_DEEP, F_STOP, F_WHOLE, F_PROG, F_SEARCH, F_CAT, F_CHANCE, F_NOISE, F_LIST, F_INFO, F_DEST, F_PICK, F_KEEP, F_RECSEL, F_RECALL, F_TREE, F_SIZE, F_SRC, F_CLEAR };
static HWND fDrive, fFolder, fSub, fHint, fAll, fG[5], fExtra, fQuick, fDeep, fStop, fWhole, fProg, fSearch, fCat, fChance, fNoise, fList, fInfo, fDest, fKeep, fRecSel, fRecAll, fStatus, fTree, fSize, fSrc, fClear, fLbl[3];
static std::string treeSel; static std::vector<std::string> treePaths; static bool treeBusy = false; static std::set<std::string> treeChecked; static std::vector<const Item*> gBase;
static std::vector<std::string> fSpecs; static std::unique_ptr<Volume> gvol; static std::unique_ptr<FS> gfs; static std::string gspec;
static std::vector<Item> items; static std::vector<const Item*> view; static Control ctl; static bool busy = false; static int sortCol = 5; static bool sortAsc = false;
static const char* CATS[] = {"Todos", "Imagens", "Documentos", "Vídeos", "Áudio", "Compactados", "Programas", "Bancos de dados", "Outros"};
static const char* CATEXT[] = {"", "jpg jpeg png gif bmp webp heic heif tif tiff ico psd raw cr2 nef arw dng svg ", "doc docx xls xlsx ppt pptx pdf txt rtf odt ods odp csv md msg epub ", "mp4 mov avi mkv wmv flv webm 3gp m4v mpg mpeg ts mts m2ts ", "mp3 wav flac ogg m4a aac wma opus mid ", "zip rar 7z gz tar bz2 xz iso jar apk ", "exe dll sys msi bat ps1 py js ", "sqlite db mdb accdb sql "};
static int category_of(const Item& it) { std::string e = " " + it.extn() + " "; if (e == "  ") return 8; for (int i = 1; i < 8; i++) if ((" " + std::string(CATEXT[i])).find(e) != std::string::npos) return i; return 8; }
static void setStatus(const std::string& s) { setText(fStatus, s); }
static void setBusy(bool b) { busy = b; for (HWND h : {fQuick, fDeep, fRecSel, fRecAll}) EnableWindow(h, !b); EnableWindow(fStop, b); InvalidateRect(fQuick, 0, 1); InvalidateRect(fRecSel, 0, 1); }
static bool noisy(const Item& it) {
    if (it.source != "mft") return false; std::string p = lower(it.path) + "\\";
    for (auto n : {"\\windows\\", "\\programdata\\", "\\appdata\\local\\temp", "\\appdata\\local\\microsoft", "\\appdata\\local\\packages", "\\$", "\\system volume information"}) if (p.find(n) != std::string::npos) return true;
    std::string e = it.extn(); return e == "tmp" || e == "etl" || e == "log" || e == "lnk" || e == "pf";
}
static void sortView() {
    auto key = [&](const Item* a, const Item* b) -> bool { switch (sortCol) { case 0: return lower(a->name) < lower(b->name); case 1: return lower(a->path) < lower(b->path); case 2: return a->size < b->size; case 3: return a->mtime < b->mtime; case 4: return category_of(*a) < category_of(*b); case 5: return a->chance < b->chance; default: return a->source < b->source; } };
    std::stable_sort(view.begin(), view.end(), [&](auto a, auto b) { return sortAsc ? key(a, b) : key(b, a); });
}
static std::string treeKey(const Item& it) {
    std::string p = it.path; if (it.source == "carve") p = "\\(varredura profunda)\\" + (it.extn().empty() ? std::string("outros") : it.extn());
    while (p.size() > 1 && p.back() == '\\') p.pop_back(); if (p.empty() || p[0] != '\\') p = "\\" + p; if (p == "\\") p = ""; return p;
}
static void rebuildTree(const std::vector<const Item*>& base) {
    treeBusy = true; SendMessage(fTree, WM_SETREDRAW, FALSE, 0); TreeView_DeleteAllItems(fTree); treePaths.clear();
    std::map<std::string, std::pair<std::string, int>> cnt; // chave minúscula -> (nome original, arquivos abaixo)
    for (auto it : base) { std::string k = treeKey(*it); std::string cur; size_t pos = 0; while (pos < k.size()) { size_t e = k.find('\\', pos + 1); if (e == std::string::npos) e = k.size(); cur = k.substr(0, e); auto& c = cnt[lower(cur)]; if (c.first.empty()) c.first = cur; c.second++; pos = e; } }
    auto addNode = [](HTREEITEM par, const std::wstring& txt, const std::string& path) { treePaths.push_back(path); TVINSERTSTRUCTW t{}; t.hParent = par; t.hInsertAfter = TVI_LAST; t.item.mask = TVIF_TEXT | TVIF_PARAM; t.item.pszText = (LPWSTR)txt.c_str(); t.item.lParam = (LPARAM)(treePaths.size() - 1); return TreeView_InsertItem(fTree, &t); };
    std::unordered_map<std::string, HTREEITEM> nodes; HTREEITEM root = addNode(TVI_ROOT, W(tr("Todas as pastas") + "  (" + std::to_string(base.size()) + ")"), ""); nodes[""] = root; HTREEITEM want = root;
    for (auto& kv : cnt) { const std::string& orig = kv.second.first; size_t sl = orig.rfind('\\'); std::string par = lower(orig.substr(0, sl)), nm = orig.substr(sl + 1); auto pi = nodes.find(par); HTREEITEM ph = pi == nodes.end() ? root : pi->second;
        HTREEITEM h = addNode(ph, W(nm + "  (" + std::to_string(kv.second.second) + ")"), orig); nodes[kv.first] = h; if (treeChecked.count(kv.first)) TreeView_SetCheckState(fTree, h, TRUE); if (!treeSel.empty() && lower(orig) == lower(treeSel)) want = h; }
    TreeView_Expand(fTree, root, TVE_EXPAND); TreeView_SelectItem(fTree, want); if (want == root) treeSel.clear(); SendMessage(fTree, WM_SETREDRAW, TRUE, 0); treeBusy = false;
}
static void applyFilter(bool rebuild = true) {
    std::string q = lower(text(fSearch)); int cat = cursel(fCat), mc = cursel(fChance) * 25; bool hide = checked(fNoise) && trim_s(text(fFolder)).empty(); view.clear(); std::vector<const Item*> base;
    static const u64 SZ[] = {0, 100 * 1024ull, MB, 10 * MB, 100 * MB, 1024 * MB}; u64 minSz = SZ[std::max(0, std::min(5, cursel(fSize)))]; int srcSel = std::max(0, cursel(fSrc));
    for (auto& it : items) { if (it.chance < mc || (cat > 0 && category_of(it) != cat) || (hide && noisy(it)) || it.size < minSz) continue;
        if (srcSel == 1 && it.source != "mft" && it.source != "fat" && it.source != "exfat") continue; if (srcSel == 2 && it.source != "carve") continue; if (srcSel == 3 && it.source != "recycle") continue; if (!q.empty() && lower(it.name).find(q) == std::string::npos && lower(it.path).find(q) == std::string::npos) continue; base.push_back(&it); }
    gBase = base; if (rebuild) rebuildTree(base);
    std::string sel = lower(treeSel); for (auto it : base) { if (!sel.empty()) { std::string k = lower(treeKey(*it)); if (k != sel && k.compare(0, sel.size() + 1, sel + "\\") != 0) continue; } view.push_back(it); }
    sortView(); ListView_SetItemCountEx(fList, view.size(), LVSICF_NOINVALIDATEALL); InvalidateRect(fList, 0, TRUE); if (!items.empty()) setStatus(std::to_string(view.size()) + " de " + std::to_string(items.size()) + " itens");
}
static void showInfo() {
    int i = ListView_GetNextItem(fList, -1, LVNI_FOCUSED); if (i < 0 || i >= (int)view.size()) { setText(fInfo, ""); return; } const Item& it = *view[i];
    std::string t = "Nome: " + it.name + "\r\nPasta: " + (it.path.empty() ? "(desconhecida)" : it.path) + "\r\nTamanho: " + fmt_size(it.size) + "   Modificado: " + fmt_time(it.mtime) + "   Chance: " + std::to_string(it.chance) + "%";
    if (!it.note.empty()) t += "\r\nNotas: " + it.note; setText(fInfo, t);
}
static std::set<std::string> selectedExts() {
    if (checked(fAll)) return {}; std::set<std::string> ex; for (size_t i = 0; i < NGROUPS; i++) if (checked(fG[i])) { auto g = split_exts(GROUPS[i].exts); ex.insert(g.begin(), g.end()); }
    auto e = split_exts(text(fExtra)); ex.insert(e.begin(), e.end()); return ex;
}
static void addSource(const std::string& label, const std::string& spec) { comboAdd(fDrive, label); fSpecs.push_back(spec); SendMessage(fDrive, CB_SETCURSEL, fSpecs.size() - 1, 0); }
static void onSource() {
    std::string spec = cursel(fDrive) >= 0 ? fSpecs[cursel(fDrive)] : "", hint; char letter = 0;
    if (spec.size() == 1) letter = spec[0]; else if (spec.rfind("SH:", 0) == 0) { size_t c2 = spec.find(':', 3); letter = c2 != std::string::npos && c2 + 1 < spec.size() ? spec[c2 + 1] : 0; hint = "Cópia de sombra: mostra o disco como estava quando o Windows criou o instantâneo. Arquivos apagados depois dele costumam estar aqui, inteiros, mesmo em SSD."; } else if (spec.rfind("PD:", 0) == 0) { size_t a = 0; for (int k = 0; k < 4; k++) a = spec.find(':', a) + 1; letter = a < spec.size() ? spec[a] : 0; if (letter == ':') letter = 0; }
    for (auto& d : gDisks) if (letter) for (auto& l : d.letters) if (l.letter == letter && d.is_ssd() && hint.empty()) hint = std::string("⚠ SSD/NVMe detectado") + (gTrim == 1 ? " com TRIM ativo" : "") + ": arquivos apagados costumam aparecer zerados. Faça a rápida logo, não grave nada neste disco e salve o resultado em outro.";
    setText(fHint, hint);
}
static void refreshSources() {
    SendMessage(fDrive, CB_RESETCONTENT, 0, 0); fSpecs.clear(); DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveTypeW(root); if (t != 2 && t != 3) continue;
        wchar_t lab[261] = {}, fsn[261] = {}; GetVolumeInformationW(root, lab, 261, 0, 0, 0, fsn, 261); ULARGE_INTEGER tot{}; GetDiskFreeSpaceExW(root, 0, &tot, 0);
        std::string s = std::string(1, (char)('A' + i)) + ":  " + (lab[0] ? U8(lab) : "(sem rótulo)") + " · " + (fsn[0] ? U8(fsn) : "?") + " · " + fmt_size(tot.QuadPart); comboAdd(fDrive, s); fSpecs.push_back(std::string(1, (char)('A' + i))); }
    size_t nd = fSpecs.size(); if (gAdmin) for (auto& sh : shadow_sources()) { comboAdd(fDrive, std::string("[cópia de sombra #") + std::to_string(sh.n) + "] " + (sh.letter ? std::string(1, sh.letter) + ": " : "") + "· instantâneo antigo · " + fmt_size(sh.size)); fSpecs.push_back(sh.spec()); }
    if (!fSpecs.empty()) SendMessage(fDrive, CB_SETCURSEL, 0, 0); (void)nd; onSource();
}
struct ScanArgs { std::string spec, folder; bool deep, whole, sub; std::set<std::string> exts; };
static void startScan(bool deep) {
    if (busy) return; int sel = cursel(fDrive); if (sel < 0) { info("Selecione uma unidade.", "Unidade"); return; }
    auto a = std::make_shared<ScanArgs>(ScanArgs{fSpecs[sel], trim_s(text(fFolder)), deep, checked(fWhole), checked(fSub), selectedExts()});
    if (deep && !a->folder.empty()) info("A varredura profunda acha arquivos pelo conteúdo e não sabe em que pasta eles estavam — o filtro de pasta será ignorado (o de tipo continua valendo).", "Varredura profunda");
    ctl = Control(); ctl.hook = [](u64 d, u64 t, const std::string& m) { postFn([=] { SendMessage(fProg, PBM_SETPOS, t ? (WPARAM)(100 * d / t) : 0, 0); setStatus(m); }); };
    if (!deep) { treeSel.clear(); treeChecked.clear(); items.clear(); view.clear(); ListView_SetItemCountEx(fList, 0, 0); }
    setBusy(true); setStatus("Iniciando…");
    thread([a] {
        try {
            if (!gfs || gspec != a->spec) { gfs.reset(); gvol = std::make_unique<Volume>(); std::string err; if (!gvol->open(a->spec, err)) { gvol.reset(); postFn([err] { setBusy(false); setStatus("Erro."); warn(err, "Erro"); }); return; } gfs = detect(*gvol); gspec = a->spec; }
            std::vector<Item> found; std::string head = gfs->describe() + (gfs->error.empty() ? "" : " — " + gfs->error);
            if (!a->deep) quick_scan(*gfs, ctl, a->folder, a->exts, a->sub, found); else deep_scan(*gfs, ctl, items, a->whole, a->exts, found);
            bool cancelled = ctl.cancel;
            postFn([=]() mutable { if (a->deep) for (auto& f : found) items.push_back(std::move(f)); else items = std::move(found); setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); applyFilter(); setStatus(std::to_string(items.size()) + " itens encontrados · " + head + (cancelled ? " — cancelado" : "")); });
        } catch (std::exception& e) { std::string m = e.what(); postFn([m] { setBusy(false); setStatus("Erro."); warn(m, "Erro"); }); }
    });
}
static void startRecover(bool onlySel) {
    if (busy || !gfs) return; std::vector<const Item*> sel;
    if (onlySel) { std::set<const Item*> seen; for (int i = ListView_GetNextItem(fList, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(fList, i, LVNI_SELECTED)) if (seen.insert(view[i]).second) sel.push_back(view[i]);
        if (!treeChecked.empty()) for (auto it : gBase) { std::string k = lower(treeKey(*it)); bool in = treeChecked.count("") > 0; for (auto& c : treeChecked) if (!c.empty() && (k == c || k.compare(0, c.size() + 1, c + "\\") == 0)) { in = true; break; } if (in && seen.insert(it).second) sel.push_back(it); } } else sel = view;
    if (sel.empty()) { info("Nenhum item selecionado.", "Recuperar"); return; }
    std::string d = trim_s(text(fDest)); if (d.empty()) { info("Escolha a pasta de destino.", "Recuperar"); return; }
    fsys::path dest = fsys::absolute(fsys::u8path(d)); std::string drv = dest.root_name().string(); char dl = drv.empty() ? 0 : (char)toupper((u8)drv[0]);
    if (gvol->same_disk_letter(dl)) { warn(std::string("O destino está na própria unidade/disco (") + dl + ":) — gravar nela pode destruir os dados que você quer recuperar.\nEscolha outra unidade (outro disco ou pendrive).", "Destino inválido"); return; }
    std::error_code ec; fsys::create_directories(dest, ec); if (ec) { warn(ec.message(), "Destino"); return; }
    if (!ask("Recuperar " + std::to_string(sel.size()) + " arquivo(s) para\n" + dest.u8string() + " ?", "Recuperar")) return;
    ctl = Control(); setBusy(true); bool keep = checked(fKeep);
    thread([sel, dest, keep] {
        int ok = 0, wn = 0, fail = 0, n = 0, np = 0; std::string probs;
        for (auto it : sel) { if (ctl.cancel) break; n++; Result r = recover_item(*gfs, *it, dest, keep, true); if (!r.ok) fail++; else if (!r.warn.empty()) wn++; else ok++;
            if ((!r.ok || !r.warn.empty()) && np < 12) { np++; probs += "\n" + it->name + ": "; for (size_t i = 0; i < r.warn.size(); i++) probs += (i ? "; " : "") + r.warn[i]; }
            postFn([=] { SendMessage(fProg, PBM_SETPOS, 100 * n / sel.size(), 0); setStatus("Recuperando " + std::to_string(n) + "/" + std::to_string(sel.size()) + ": " + it->name); }); }
        std::string s = std::to_string(ok) + " íntegros, " + std::to_string(wn) + " com avisos, " + std::to_string(fail) + " falhas.\nDestino: " + dest.u8string(); if (!probs.empty()) s += "\n\nAvisos:" + probs;
        postFn([=] { setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); setStatus("Recuperação concluída."); info(s, "Recuperação concluída"); ShellExecuteW(0, L"open", dest.c_str(), 0, 0, SW_SHOWNORMAL); });
    });
}
static void buildFiles() {
    int p = PG_FILES; building = p; pg[p].title = L"Recuperação de arquivos"; pg[p].sub = L"Escolha onde procurar e o que procurar. A varredura só lê o disco — nada é gravado na origem.";
    mkLbl(L"Unidade:"); fDrive = mkCombo(F_DRIVE); mkBtn(L"↻", F_REFRESH); mkBtn(L"Abrir imagem…", F_IMAGE); mkLbl(L"Pasta:"); fFolder = mkEdit(F_FOLDER); mkBtn(L"Escolher…", F_PICKF); fSub = mkCheck(L"subpastas", F_SUB, true);
    fHint = mkLbl(L"", cWARN);
    fAll = mkCheck(L"Tudo", F_ALL, true); for (size_t i = 0; i < NGROUPS; i++) fG[i] = mkCheck(W(GROUPS[i].name).c_str(), F_G0 + (int)i);
    mkLbl(L"Outras:"); fExtra = mkEdit(F_EXTRA);
    fQuick = mkBtn(L"Varredura rápida", F_QUICK, 1); fDeep = mkBtn(L"Varredura profunda", F_DEEP); fStop = mkBtn(L"Parar", F_STOP); EnableWindow(fStop, FALSE); fWhole = mkCheck(L"profunda no volume inteiro", F_WHOLE); fProg = mk(PROGRESS_CLASSW, L"", 0, F_PROG);
    mkLbl(L"Rápida: lê os registros do sistema de arquivos (nomes e pastas originais) e a Lixeira. Profunda: procura pelo conteúdo — acha mais, mas sem nome nem pasta.", cMUTED);
    mkLbl(L"Buscar:"); fSearch = mkEdit(F_SEARCH); fCat = mkCombo(F_CAT); for (auto c : CATS) comboAdd(fCat, c); SendMessage(fCat, CB_SETCURSEL, 0, 0);
    mkLbl(L"Chance mín.:"); fChance = mkCombo(F_CHANCE); for (auto c : {"0%", "25%", "50%", "75%", "100%"}) comboAdd(fChance, c); SendMessage(fChance, CB_SETCURSEL, 0, 0); fNoise = mkCheck(L"ocultar sistema/temporários", F_NOISE, true);
    fList = mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, F_LIST);
    lvInit(fList, {{L"Nome", 240}, {L"Pasta original", 280}, {L"Tamanho", 80}, {L"Modificado", 120}, {L"Tipo", 100}, {L"Chance", 64}, {L"Origem", 90}}, {2, 5});
    fInfo = mkInfo(F_INFO); mkLbl(L"Salvar em:"); fDest = mkEdit(F_DEST); mkBtn(L"Escolher…", F_PICK); fKeep = mkCheck(L"manter pastas", F_KEEP, true);
    fRecSel = mkBtn(L"Recuperar selecionados", F_RECSEL, 1); fRecAll = mkBtn(L"Recuperar tudo da lista", F_RECALL); fStatus = mkLbl(L"Escolha uma unidade e clique em “Varredura rápida”.", cMUTED, SS_ENDELLIPSIS);
    fTree = mk(WC_TREEVIEWW, L"", TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | TVS_CHECKBOXES | TVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, F_TREE);
    fSize = mkCombo(F_SIZE); for (auto c : {"Qualquer tamanho", "maior que 100 KB", "maior que 1 MB", "maior que 10 MB", "maior que 100 MB", "maior que 1 GB"}) comboAdd(fSize, c); SendMessage(fSize, CB_SETCURSEL, 0, 0);
    fSrc = mkCombo(F_SRC); for (auto c : {"Todas as origens", "Sistema de arquivos (nome e pasta)", "Assinatura (varredura profunda)", "Lixeira"}) comboAdd(fSrc, c); SendMessage(fSrc, CB_SETCURSEL, 0, 0);
    fClear = mkBtn(L"Limpar filtros", F_CLEAR); fLbl[0] = mkLbl(L"Tipo", cMUTED); fLbl[1] = mkLbl(L"Tamanho", cMUTED); fLbl[2] = mkLbl(L"Origem", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(fDest, (std::wstring(home) + L"\\Recuperados").c_str());
    pg[p].layout = [](int w, int h) {
        const int P = PG_FILES; pg[P].cards.clear(); int lw = (int)((w - 48) * 0.62) - 5, rx = 24 + lw + 10, rw = w - 24 - rx;
        card(P, 24, 78, lw, 150, L"Onde procurar", L"1"); card(P, rx, 78, rw, 150, L"O que procurar", L"2"); card(P, 24, 236, w - 48, 108, L"Varrer", L"3"); card(P, 24, 352, w - 48, h - 364, L"Resultados");
        auto& k = pg[P].kids; int x = 24 + 14, y = 78 + 38;
        at(k[0], x, y + 2, 66, 20); atc(fDrive, x + 70, y - 2, lw - 70 - 28 - 40 - 110); at(ctl_(P, F_REFRESH), 24 + lw - 14 - 108 - 40, y - 2, 34, 26); at(ctl_(P, F_IMAGE), 24 + lw - 14 - 104, y - 2, 104, 26);
        at(k[4], x, y + 36, 66, 20); at(fFolder, x + 70, y + 34, lw - 70 - 28 - 90 - 90, 24); at(ctl_(P, F_PICKF), 24 + lw - 14 - 86 - 86, y + 33, 80, 26); at(fSub, 24 + lw - 14 - 84, y + 34, 84, 24);
        at(fHint, x, y + 70, lw - 28, 40);
        int ry = 78 + 36, cw = (rw - 28) / 2; at(fAll, rx + 14, ry, cw, 20); for (size_t i = 0; i < NGROUPS; i++) at(fG[i], rx + 14 + ((int)(i + 1) % 2) * cw, ry + (int)((i + 1) / 2) * 24, cw, 20);
        at(k[15], rx + 14, ry + 82, 56, 20); at(fExtra, rx + 14 + 56, ry + 79, rw - 28 - 56, 22);
        int by = 236 + 36; at(fQuick, 24 + 14, by, 150, 30); at(fDeep, 24 + 14 + 158, by, 150, 30); at(fStop, 24 + 14 + 316, by, 70, 30); at(fWhole, 24 + 14 + 396, by + 4, 200, 22); at(fProg, w - 24 - 14 - 260, by + 6, 260, 16); at(k[22], 24 + 14, by + 40, w - 48 - 28, 34);
        int ry2 = 352 + 36; { int fx = 24 + 14, fy = ry2 - 2, fw = w - 48 - 28; setText(k[23], "Buscar"); setText(k[26], "Chance mínima"); int sw = std::max(160, fw - 150 - 100 - 130 - 190 - 120 - 5 * 8); int x = fx;
            at(k[23], x, fy, sw, 16); at(fSearch, x, fy + 18, sw, 24); x += sw + 8; at(fLbl[0], x, fy, 150, 16); atc(fCat, x, fy + 18, 150); x += 158; at(k[26], x, fy, 100, 16); atc(fChance, x, fy + 18, 100); x += 108;
            at(fLbl[1], x, fy, 130, 16); atc(fSize, x, fy + 18, 130); x += 138; at(fLbl[2], x, fy, 190, 16); atc(fSrc, x, fy + 18, 190); x += 198; at(fClear, x, fy + 17, std::max(90, fx + fw - x), 26);
            at(fNoise, fx, fy + 46, 300, 20); }
        int bh = 352 + (h - 364); int tw = std::min(300, (w - 48 - 28) / 4), ly = ry2 + 68; at(fTree, 24 + 14, ly, tw, bh - ly - 130); at(fList, 24 + 14 + tw + 6, ly, w - 48 - 28 - tw - 6, bh - ly - 130); at(fInfo, 24 + 14, bh - 124, w - 48 - 28, 58);
        int dw = std::max(100, w - 48 - 28 - 70 - 90 - 110 - 170 - 170 - 20); at(k[31], 24 + 14, bh - 53, 66, 20);
        at(fDest, 24 + 14 + 70, bh - 56, dw, 24); at(ctl_(P, F_PICK), 24 + 14 + 70 + dw + 6, bh - 57, 84, 26); at(fKeep, 24 + 14 + 70 + dw + 96, bh - 56, 110, 24);
        at(fRecAll, w - 24 - 14 - 170 - 176, bh - 58, 170, 30); at(fRecSel, w - 24 - 14 - 170, bh - 58, 170, 30); at(fStatus, 24 + 14, bh - 24, w - 48 - 28, 18);
        (void)k;
    };
    pg[p].cmd = [](int id, int ev) {
        switch (id) {
        case F_QUICK: startScan(false); break; case F_DEEP: startScan(true); break; case F_STOP: ctl.cancel = true; setStatus("Cancelando…"); break;
        case F_RECSEL: startRecover(true); break; case F_RECALL: startRecover(false); break; case F_REFRESH: refreshSources(); refreshDisks(); break;
        case F_SEARCH: if (ev == EN_CHANGE) SetTimer(hMain, 1, 250, 0); break; case F_CAT: case F_CHANCE: case F_SIZE: case F_SRC: if (ev == CBN_SELCHANGE) applyFilter(); break;
        case F_CLEAR: setText(fSearch, ""); for (HWND c : {fCat, fChance, fSize, fSrc}) SendMessage(c, CB_SETCURSEL, 0, 0); setCheck(fNoise, true); treeSel.clear(); applyFilter(); break; case F_NOISE: applyFilter(); break; case F_DRIVE: if (ev == CBN_SELCHANGE) onSource(); break;
        case F_ALL: if (checked(fAll)) { for (auto g : fG) setCheck(g, false); setText(fExtra, ""); } else { bool any = false; for (auto g : fG) any |= checked(g); if (!any && trim_s(text(fExtra)).empty()) setCheck(fAll, true); } break;
        case F_G0: case F_G1: case F_G2: case F_G3: case F_G4: { bool any = false; for (auto g : fG) any |= checked(g); setCheck(fAll, !any && trim_s(text(fExtra)).empty()); break; }
        case F_EXTRA: if (ev == EN_CHANGE && !trim_s(text(fExtra)).empty()) setCheck(fAll, false); break;
        case F_IMAGE: { std::string f = pickFile(false, L"Imagens de disco\0*.img;*.dd;*.raw;*.bin\0Todos\0*.*\0"); if (!f.empty()) addSource("[imagem] " + f, f); break; }
        case F_PICK: { std::string d = pickFolder(L"Pasta de destino (em OUTRA unidade)"); if (!d.empty()) setText(fDest, d); break; }
        case F_PICKF: { std::string d = pickFolder(L"Pasta onde estavam os arquivos"); if (d.empty()) break; int s = cursel(fDrive); std::string spec = s >= 0 ? fSpecs[s] : "";
            if (spec.size() == 1 && toupper(d[0]) != toupper(spec[0])) { warn(std::string("Essa pasta está em ") + d[0] + ":, mas a unidade escolhida é " + spec + ":."); break; } setText(fFolder, d.size() > 3 ? d.substr(2) : ""); break; }
        } };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom == F_TREE && n->code == NM_CLICK) { POINT pt; GetCursorPos(&pt); ScreenToClient(fTree, &pt); TVHITTESTINFO ht{}; ht.pt = pt; HTREEITEM h = TreeView_HitTest(fTree, &ht);
            if (h && (ht.flags & TVHT_ONITEMSTATEICON)) { bool on = !TreeView_GetCheckState(fTree, h); std::function<void(HTREEITEM)> setAll = [&](HTREEITEM x) { TreeView_SetCheckState(fTree, x, on); TVITEMW tv{}; tv.mask = TVIF_PARAM; tv.hItem = x; TreeView_GetItem(fTree, &tv); size_t i = (size_t)tv.lParam; if (i < treePaths.size()) { std::string k = lower(treePaths[i]); if (on) treeChecked.insert(k); else treeChecked.erase(k); } for (HTREEITEM c = TreeView_GetChild(fTree, x); c; c = TreeView_GetNextSibling(fTree, c)) setAll(c); };
                setAll(h); size_t n2 = 0; for (auto it : gBase) { std::string k = lower(treeKey(*it)); bool in = treeChecked.count(""); for (auto& c : treeChecked) if (!c.empty() && (k == c || k.compare(0, c.size() + 1, c + "\\") == 0)) { in = true; break; } n2 += in; } setStatus(std::to_string(n2) + " arquivo(s) em pastas marcadas — use “Recuperar selecionados”."); return 1; } return 0; }
        if (n->idFrom == F_TREE) { if (n->code == TVN_SELCHANGEDW && !treeBusy) { auto* t = (NMTREEVIEWW*)n; size_t i = (size_t)t->itemNew.lParam; if (i < treePaths.size()) { treeSel = treePaths[i]; applyFilter(false); } } return 0; }
        if (n->idFrom != F_LIST) return 0;
        if (n->code == LVN_GETDISPINFOW) { auto* d = (NMLVDISPINFOW*)n; if (!(d->item.mask & LVIF_TEXT) || d->item.iItem >= (int)view.size()) return 0; const Item& it = *view[d->item.iItem]; static std::wstring buf[8]; static int bi = 0; std::string s;
            switch (d->item.iSubItem) { case 0: s = it.name; break; case 1: s = it.path; break; case 2: s = fmt_size(it.size); break; case 3: s = fmt_time(it.mtime); break; case 4: s = tr(CATS[category_of(it)]); break; case 5: s = std::to_string(it.chance) + "%"; break;
                default: s = it.source == "mft" ? "NTFS" : it.source == "fat" ? "FAT32" : it.source == "exfat" ? "exFAT" : it.source == "carve" ? "Assinatura" : "Lixeira"; s = tr(s); }
            bi = (bi + 1) & 7; buf[bi] = W(s); d->item.pszText = buf[bi].data(); return 0; }
        if (n->code == LVN_COLUMNCLICK) { int c = ((NMLISTVIEW*)n)->iSubItem; sortAsc = c == sortCol ? !sortAsc : (c == 0 || c == 1 || c == 6); sortCol = c; sortView(); InvalidateRect(fList, 0, TRUE); return 0; }
        if (n->code == LVN_ITEMCHANGED) { showInfo(); return 0; }
        if (n->code == NM_CUSTOMDRAW) { auto* cd = (NMLVCUSTOMDRAW*)n; if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && cd->nmcd.dwItemSpec < view.size()) { int c = view[cd->nmcd.dwItemSpec]->chance; cd->clrText = c >= 80 ? RGB(10, 122, 47) : c >= 40 ? RGB(154, 103, 0) : RGB(179, 38, 30); return CDRF_NEWFONT; } }
        return 0; };
}
static void showPage(int i);
static void recoverFromPartition(const DiskInfo& d, const Partition& p) {
    if (p.fs == "vazio" || p.fs == "BitLocker" || p.fs == "ReFS" || p.fs == "ext2/3/4") warn("Sistema de arquivos '" + p.fs + "': não há suporte para listar arquivos apagados. A varredura profunda ainda pode achar arquivos por assinatura.", "Partição");
    std::string others; for (auto& l : d.letters) others += l.letter; char letter = 0; for (auto& l : d.letters) if (l.offset == p.start) letter = l.letter;
    std::string spec = "PD:" + std::to_string(d.number) + ":" + std::to_string(p.start) + ":" + std::to_string(p.size) + ":" + (letter ? std::string(1, letter) : "") + ":" + others;
    gfs.reset(); gvol.reset(); gspec.clear(); addSource("[partição] Disco " + std::to_string(d.number) + " · " + (p.fs.empty() ? p.type_name : p.fs) + " · " + fmt_size(p.size) + " · início " + std::to_string(p.start / d.sector), spec); onSource(); showPage(PG_FILES);
}

// ================================================================== página: discos e partições
enum { D_LIST = 200, D_REFRESH, D_BAR, D_PLIST, D_RECOVER, D_HEX, D_INFO, D_HELP };
static const char* GLOSSARY_PARTS =
    "PARTIÇÃO ATIVA (inicializável)\nÉ só uma marca do MBR que diz à BIOS antiga “inicie o sistema por esta partição”. Não quer dizer “em uso” nem “a principal”. Discos GPT/UEFI não usam essa marca (usam a partição EFI).\n\n"
    "NO WINDOWS\n“Em uso (D:)” = tem letra e aparece no Explorador. “Sem letra” = existe, mas o Windows não a mostra. “Reservada/oculta” = EFI, recuperação ou reservada da Microsoft (não mexa). “Não usada pelo Windows” = partição Linux/swap: o Windows não lê, mas o programa lê ext2/3/4 em ‘Explorar partições’.\n\n"
    "OCULTA\nA partição não recebe letra automaticamente (EFI, recuperação, reservada).\n\n"
    "SISTEMA DE ARQUIVOS\nO formato interno: NTFS/exFAT/FAT32 (Windows), ext4/Btrfs/XFS (Linux), swap (memória virtual do Linux), RAW = nada reconhecido.\n\n"
    "PARTIÇÕES ENCONTRADAS A MAIS (página ‘Partições perdidas’)\nSão partições que o programa achou no disco lendo os setores, mesmo sem constarem na tabela. “ausente da tabela” = foi apagada ou a tabela está danificada (dá para recuperar os arquivos ou gravá-la de volta na tabela). “já listada” = já existe normalmente. Também podem ser restos de partições antigas — por isso há a coluna Confiança.";
static HWND dList, dHint, dBar, dPList, dInfo; static Layout dLayout; static const DiskInfo* dDisk = nullptr; static int dDiskNo = -1; static std::vector<int> dRows;
struct BarSeg { u64 start, size; std::wstring label; COLORREF color; int row; };
static std::vector<BarSeg> barSegs; static u64 barTotal = 1; static int barSel = -1;
static const COLORREF PALETTE[] = {RGB(59, 130, 246), RGB(16, 185, 129), RGB(245, 158, 11), RGB(139, 92, 246), RGB(236, 72, 153), RGB(20, 184, 166), RGB(249, 115, 22), RGB(99, 102, 241)};
static void segRect(const BarSeg& s, int W_, int& x0, int& x1) { x0 = (int)((double)s.start / barTotal * W_); x1 = std::max(x0 + 3, (int)((double)(s.start + s.size) / barTotal * W_)); }
static LRESULT CALLBACK prevProc(HWND h, UINT m, WPARAM w, LPARAM l);
static LRESULT CALLBACK barProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); HBRUSH f = CreateSolidBrush(RGB(229, 231, 235)); FillRect(dc, &r, brCard); RECT t{0, S(8), r.right, r.bottom - S(8)}; FillRect(dc, &t, f); DeleteObject(f);
        SelectObject(dc, fS); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
        for (size_t i = 0; i < barSegs.size(); i++) { auto& s = barSegs[i]; int x0, x1; segRect(s, r.right, x0, x1); RECT q{x0, S(8), x1, r.bottom - S(8)}; HBRUSH b = CreateSolidBrush(s.color); FillRect(dc, &q, b); DeleteObject(b);
            bool sel = (int)i == barSel; HPEN pen = CreatePen(PS_SOLID, sel ? S(3) : 1, sel ? RGB(17, 24, 39) : RGB(255, 255, 255)); HGDIOBJ o = SelectObject(dc, pen); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, q.left, q.top, q.right, q.bottom); SelectObject(dc, o); DeleteObject(pen);
            if (x1 - x0 > S(60)) { RECT tr{x0 + S(6), q.top, x1 - S(4), q.bottom}; DrawTextW(dc, s.label.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS); } }
        EndPaint(h, &ps); return 0; }
    if (m == WM_LBUTTONDOWN) { RECT r; GetClientRect(h, &r); int x = LOWORD(l); for (size_t i = 0; i < barSegs.size(); i++) { int x0, x1; segRect(barSegs[i], r.right, x0, x1); if (x >= x0 && x <= x1) { barSel = (int)i; InvalidateRect(h, 0, TRUE);
            for (int k = 0; k < ListView_GetItemCount(dPList); k++) if (dRows[k] == barSegs[i].row) { ListView_SetItemState(dPList, k, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); ListView_EnsureVisible(dPList, k, FALSE); } return 0; } } return 0; }
    if (m == WM_ERASEBKGND) return 1; return DefWindowProcW(h, m, w, l);
}
static void fillDisksList() {
    int sel = lvSel(dList); ListView_DeleteAllItems(dList);
    for (auto& d : gDisks) { std::vector<std::string> flags; if (d.boot || d.system) flags.push_back("disco do Windows"); if (d.readonly) flags.push_back("somente leitura"); if (!d.size) flags.push_back("sem mídia"); std::string fl; for (auto& f : flags) fl += (fl.empty() ? "" : ", ") + f;
        lvAddT(dList, {std::to_string(d.number), d.name, d.kind(), fmt_size(d.size), d.style, d.letters_str(), fl}); }
    if (sel >= 0 && sel < ListView_GetItemCount(dList)) ListView_SetItemState(dList, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    setText(dHint, gTrim < 0 ? "" : gTrim ? "TRIM do Windows: ATIVO — em SSD, arquivos apagados costumam ser zerados." : "TRIM do Windows: desativado.");
}
static void showLayout(int diskNo, Layout L, std::string err, std::vector<fi::FsInfo> infos = {}) {
    if (dDiskNo != diskNo) return; dLayout = L; ListView_DeleteAllItems(dPList); dRows.clear(); barSegs.clear(); barSel = -1; const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == diskNo) d = &x; if (!d) return;
    std::string t = "Disco " + std::to_string(d->number) + ": " + (d->name.empty() ? "?" : d->name) + " — " + d->kind() + (d->serial.empty() ? "" : " — nº de série " + d->serial) + " — tabela " + d->style + " — " + fmt_size(d->size) + " — setor " + std::to_string(d->sector) + " B\r\n"; if (d->is_ssd()) t += "Tipo: SSD/NVMe — a recuperação funciona, mas com TRIM os blocos apagados ficam zerados. Partições perdidas (tabela apagada) costumam estar intactas — use 'Partições perdidas'.\r\n";
    if (!err.empty()) { t += "⚠ " + err; setText(dInfo, t); return; } t += describe_layout(L); setText(dInfo, t);
    std::vector<int> order(L.parts.size()); for (size_t i = 0; i < order.size(); i++) order[i] = (int)i; std::sort(order.begin(), order.end(), [&](int a, int b) { return L.parts[a].start < L.parts[b].start; }); u64 pos = 0; int ci = 0;
    auto freeRow = [&](u64 sz) { lvAddT(dPList, {"", "", "(espaço não alocado)", "", "", "", fmt_size(sz), "", "", "", "", ""}); dRows.push_back(-1); };
    for (int i : order) { auto& p = L.parts[i]; if (p.start > pos && p.start - pos >= MB) freeRow(p.start - pos); std::string note; if ((p.fs == "vazio" || p.fs == "desconhecido" || p.fs.rfind("RAW", 0) == 0) && p.size > 10 * MB) note = "conteúdo não reconhecido — pode estar danificada ou ser de outro sistema"; if (p.fs == "BitLocker") note = "criptografada (BitLocker)"; if (p.fs == "Linux swap") note = "área de troca do Linux (sem arquivos)";
        std::string use = p.letter ? "Em uso (" + std::string(1, p.letter) + ":)" : p.hidden ? "Reservada/oculta" : (p.fs == "Linux swap" || p.fs.rfind("ext", 0) == 0 || p.fs == "Btrfs" || p.fs == "XFS") ? "Não usada pelo Windows" : "Sem letra";
        std::string usage; if (i < (int)infos.size() && infos[i].hasUsage) usage = fmt_size(infos[i].used) + " / " + fmt_size(infos[i].free) + " livres"; std::string where = (d->name.empty() ? "Disco " + std::to_string(d->number) : d->name) + " · " + d->kind();
        lvAddT(dPList, {std::to_string(p.index), where, p.type_name, p.fs, p.label, std::to_string(p.start / d->sector), fmt_size(p.size), usage, use, fi::clean_name(p.name), p.active ? (p.hidden ? "Ativa (inicializável) · oculta" : "Ativa (inicializável)") : p.hidden ? "Oculta" : "Normal", note}); dRows.push_back(i);
        barSegs.push_back({p.start, p.size, W(std::to_string(p.index) + ": " + (p.fs.empty() ? p.type_name : p.fs)), p.hidden ? RGB(148, 163, 184) : PALETTE[ci++ % 8], i}); pos = std::max(pos, p.end()); }
    if (d->size > pos && d->size - pos >= MB) freeRow(d->size - pos); barTotal = std::max<u64>(L.size ? L.size : d->size, 1); InvalidateRect(dBar, 0, TRUE);
}
static void onDiskSelected() {
    int i = lvSel(dList); if (i < 0 || i >= (int)gDisks.size()) return; DiskInfo d = gDisks[i]; dDiskNo = d.number; dDisk = &gDisks[i]; setText(dInfo, "Lendo tabela de partições…");
    thread([d] { Layout L; std::string err; std::vector<fi::FsInfo> infos; if (read_disk_layout(d, L, err)) { Device dv; std::string e2; if (dv.open(d.path(), d.sector, false, e2)) probeParts(dv, L, &infos); } postFn([=] { showLayout(d.number, L, err, infos); }); });
}
static bool selPart(const DiskInfo*& d, const Partition*& p) {
    int i = lvSel(dPList); if (i < 0 || i >= (int)dRows.size() || dRows[i] < 0 || !dDisk) { info("Selecione uma partição na lista.", "Partição"); return false; } d = dDisk; p = &dLayout.parts[dRows[i]]; return true;
}
static void buildDisks() {
    int p = PG_DISKS; building = p; pg[p].title = L"Discos e partições"; pg[p].sub = L"HD, SSD, M.2/NVMe e pendrives, com o mapa das partições — inclusive as ocultas, sem letra, EFI e de recuperação.";
    dList = mkList(D_LIST); lvInit(dList, {{L"Nº", 40}, {L"Modelo", 250}, {L"Tipo", 120}, {L"Tamanho", 90}, {L"Tabela", 70}, {L"Letras", 90}, {L"Observações", 200}}, {3}); mkBtn(L"↻ Atualizar lista", D_REFRESH); dHint = mkLbl(L"", cMUTED);
    dBar = mk(L"RcBar", L"", 0, D_BAR); dPList = mkList(D_PLIST); lvInit(dPList, {{L"#", 36}, {L"HD / SSD", 210}, {L"Tipo", 170}, {L"Formato", 80}, {L"Rótulo", 110}, {L"Início (setor)", 100}, {L"Tamanho", 80}, {L"Usado / livre", 170}, {L"No Windows", 120}, {L"Nome", 110}, {L"Estado", 140}, {L"Observação", 260}}, {5, 6});
    mkBtn(L"Recuperar arquivos desta partição", D_RECOVER, 1); mkBtn(L"Ver primeiro setor (hex)", D_HEX); mkBtn(L"O que significam estes termos?", D_HELP); dInfo = mkInfo(D_INFO);
    pg[p].layout = [](int w, int h) { const int P = PG_DISKS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 172, L"Discos conectados"); card(P, 24, 258, w - 48, h - 270, L"Mapa e partições do disco selecionado");
        at(dList, 38, 112, w - 76, 100); at(ctl_(P, D_REFRESH), 38, 218, 130, 26); at(dHint, 180, 222, w - 230, 20);
        int y = 258 + 36; at(dBar, 38, y, w - 76, 52); int bh = h - 270; at(dPList, 38, y + 58, w - 76, std::max(60, bh - 36 - 58 - 150)); int by = 258 + bh - 140; at(ctl_(P, D_RECOVER), 38, by, 250, 30); at(ctl_(P, D_HEX), 298, by, 170, 30); at(ctl_(P, D_HELP), 476, by, 230, 30); at(dInfo, 38, by + 38, w - 76, 96); };
    pg[p].cmd = [](int id, int ev) { const DiskInfo* d; const Partition* q;
        if (id == D_HELP) info(GLOSSARY_PARTS, "Partições: o que é cada coisa"); else if (id == D_REFRESH) refreshDisks(); else if (id == D_RECOVER && selPart(d, q)) recoverFromPartition(*d, *q);
        else if (id == D_HEX && selPart(d, q)) { Device dv; std::string e; if (!dv.open(d->path(), d->sector, false, e)) { warn(e, "Leitura"); return; } setText(dInfo, "Primeiro setor da partição " + std::to_string(q->index) + " (offset " + std::to_string(q->start) + ") — " + q->fs + "\r\n\r\n" + hexdump(dv.read(q->start, 512), q->start)); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom == D_LIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) onDiskSelected();
        if (n->idFrom == D_PLIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) { int i = lvSel(dPList); barSel = -1; if (i >= 0 && i < (int)dRows.size()) for (size_t k = 0; k < barSegs.size(); k++) if (barSegs[k].row == dRows[i]) barSel = (int)k; InvalidateRect(dBar, 0, TRUE); } return 0; };
}

// ================================================================== página: partições perdidas
enum { L_DISK = 300, L_REFRESH, L_FAST, L_FULL, L_START, L_STOP, L_PROG, L_LIST, L_RECOVER, L_STYLE, L_WRITE, L_HELP };
static HWND lDisk, lFast, lFull, lStart, lStop, lProg, lMsg, lList, lStyle; static std::vector<Partition> lFound; static Layout lLayout; static int lDiskNo = -1; static Control lctl;
static void buildLost() {
    int p = PG_LOST; building = p; pg[p].title = L"Partições perdidas"; pg[p].sub = L"Procura partições apagadas, formatadas por engano ou com a tabela danificada, pelos setores de boot (NTFS, exFAT, FAT32, FAT16). A busca só lê.";
    mkLbl(L"Disco:"); lDisk = mkCombo(L_DISK); diskCombos.push_back(lDisk); mkBtn(L"↻ Atualizar", L_REFRESH); lFast = mk(L"BUTTON", L"Rápida (a cada 1 MiB — segundos em SSD; ideal para partições alinhadas)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, L_FAST); setCheck(lFast, true);
    lFull = mk(L"BUTTON", L"Completa (todos os setores — lê o disco inteiro)", BS_AUTORADIOBUTTON, L_FULL); lStart = mkBtn(L"Procurar partições", L_START, 1); lStop = mkBtn(L"Parar", L_STOP); EnableWindow(lStop, FALSE); lProg = mk(PROGRESS_CLASSW, L"", 0, L_PROG); lMsg = mkLbl(L"", cMUTED);
    lList = mkList(L_LIST); lvInit(lList, {{L"#", 36}, {L"Sistema", 80}, {L"Início (setor)", 120}, {L"Tamanho", 100}, {L"Rótulo", 120}, {L"Confiança", 80}, {L"Na tabela?", 90}, {L"Observação", 320}}, {2, 3});
    mkBtn(L"Recuperar arquivos da partição selecionada", L_RECOVER, 1); mkLbl(L"Gravar na tabela:"); lStyle = mkCombo(L_STYLE); comboAdd(lStyle, "GPT"); comboAdd(lStyle, "MBR"); SendMessage(lStyle, CB_SETCURSEL, 0, 0); mkBtn(L"Gravar selecionadas…", L_WRITE); mkBtn(L"O que são as encontradas?", L_HELP);
    mkLbl(L"Gravar na tabela altera o disco (com backup automático e confirmação). Para só copiar seus arquivos, prefira 'Recuperar arquivos' — não escreve nada no disco.", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_LOST; pg[P].cards.clear(); card(P, 24, 78, w - 48, 134, L"Procurar", L"1"); card(P, 24, 220, w - 48, h - 232, L"Partições encontradas", L"2"); auto& k = pg[P].kids;
        at(k[0], 38, 118, 50, 20); atc(lDisk, 90, 114, 520); at(ctl_(P, L_REFRESH), 620, 113, 110, 26); at(lFast, 38, 148, 470, 22); at(lFull, 520, 148, 340, 22); at(lStart, 38, 176, 170, 30); at(lStop, 216, 176, 70, 30); at(lProg, 296, 183, 240, 16); at(lMsg, 546, 182, w - 600, 20);
        int bh = h - 232; at(lList, 38, 256, w - 76, std::max(60, bh - 36 - 90)); int by = 220 + bh - 80; at(ctl_(P, L_RECOVER), 38, by, 320, 30); at(k[k.size() - 4 + 0 * 1], 380, by + 6, 120, 20); atc(lStyle, 500, by + 2, 70); at(ctl_(P, L_WRITE), 580, by, 170, 30); at(ctl_(P, L_HELP), 758, by, 220, 30); at(k.back(), 38, by + 38, w - 76, 34); };
    pg[p].cmd = [](int id, int ev) {
        if (id == L_HELP) info(GLOSSARY_PARTS, "Partições encontradas a mais");
        else if (id == L_REFRESH) refreshDisks();
        else if (id == L_STOP) lctl.cancel = true;
        else if (id == L_START) { const DiskInfo* d = diskOf(lDisk); if (!d) return; if (!gAdmin) { warn("Execute como administrador para ler discos."); return; } DiskInfo dk = *d; bool full = checked(lFull); lctl = Control(); lctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(lProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(lMsg, m); }); };
            EnableWindow(lStart, FALSE); EnableWindow(lStop, TRUE); ListView_DeleteAllItems(lList); lFound.clear(); lDiskNo = dk.number;
            thread([dk, full] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { EnableWindow(lStart, TRUE); EnableWindow(lStop, FALSE); warn(e, "Disco"); }); return; }
                Layout L = parse_layout(dv.reader(), dv.size ? dv.size : dk.size, dk.sector); auto res = scan_partitions(dv.reader(), dv.size ? dv.size : dk.size, lctl, full, dk.sector); bool c = lctl.cancel;
                postFn([=] { lLayout = L; lFound = res; EnableWindow(lStart, TRUE); EnableWindow(lStop, FALSE); SendMessage(lProg, PBM_SETPOS, 0, 0);
                    for (auto& q : res) { bool in = false; for (auto& x : L.parts) if (x.start + 512 > q.start && x.start < q.start + 512) in = true; lvAddT(lList, {std::to_string(q.index), q.fs, std::to_string(q.start / dk.sector), fmt_size(q.size), q.label, q.confidence, in ? "já listada na tabela" : "AUSENTE da tabela", q.note}); }
                    setText(lMsg, std::to_string(res.size()) + " partição(ões) encontrada(s)" + (c ? " (cancelado)" : "")); if (res.empty() && !c) info("Nenhuma partição encontrada. Tente a busca Completa.", "Partições"); }); }); }
        else if (id == L_RECOVER) { int i = lvSel(lList); const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == lDiskNo) d = &x; if (i < 0 || i >= (int)lFound.size() || !d) { info("Selecione uma partição da lista.", "Partição"); return; } recoverFromPartition(*d, lFound[i]); }
        else if (id == L_WRITE) { const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == lDiskNo) d = &x; std::vector<Partition> sel; for (int i = ListView_GetNextItem(lList, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(lList, i, LVNI_SELECTED)) sel.push_back(lFound[i]);
            if (!d || sel.empty()) { info("Selecione as partições que deseja gravar na tabela.", "Partição"); return; } bool mbr = cursel(lStyle) == 1; Layout L = lLayout; std::string extra; if (L.style != "RAW" && !L.parts.empty() && L.style != (mbr ? "MBR" : "GPT")) extra = "ATENÇÃO: o disco usa " + L.style + "; será convertido para " + (mbr ? "MBR" : "GPT") + ".\r\n\r\n";
            writeFlow(*d, [=](Device& dv) { std::vector<Partition> keep; for (auto& q : L.parts) { bool ov = false; for (auto& s : sel) if (q.start < s.end() && s.start < q.end()) ov = true; if (!ov && q.fs != "vazio") keep.push_back(q); }
                for (auto& s : sel) keep.push_back(s); std::sort(keep.begin(), keep.end(), [](auto& a, auto& b) { return a.start < b.start; }); int n = 1; for (auto& q : keep) q.index = n++; return mbr ? plan_write_mbr(dv, keep) : plan_write_gpt(dv, keep, L.style == "GPT" ? L.disk_guid : ""); }, extra); } };
}

// ================================================================== página: setor zero / tabelas
enum { S_DISK = 400, S_REFRESH, S_READ, S_BACKUP, S_REPAIR, S_RESTORE, S_OUT };
static HWND sDisk, sOut;
static void buildSector() {
    int p = PG_SECTOR; building = p; pg[p].title = L"Setor zero e tabelas de partição"; pg[p].sub = L"Veja o setor 0 (MBR) e a GPT, faça backup e restaure. Se a tabela foi corrompida, repare a GPT pela cópia do fim do disco ou reconstrua pela busca de partições.";
    mkLbl(L"Disco:"); sDisk = mkCombo(S_DISK); diskCombos.push_back(sDisk); mkBtn(L"↻ Atualizar", S_REFRESH); mkBtn(L"Ler setor 0 e diagnosticar", S_READ, 1); mkBtn(L"Fazer backup (MBR + GPT)…", S_BACKUP);
    mkBtn(L"Reparar GPT (usar a cópia boa)", S_REPAIR); mkBtn(L"Restaurar de um backup…", S_RESTORE); mkLbl(L"Tabela apagada de vez? Use ‘Partições perdidas’ para reconstruí-la.", cMUTED); sOut = mkInfo(S_OUT);
    pg[p].layout = [](int w, int h) { const int P = PG_SECTOR; pg[P].cards.clear(); card(P, 24, 78, w - 48, 108, L"Disco", L"1"); card(P, 24, 194, w - 48, 82, L"Reparar (escreve no disco — backup automático + confirmação)", L"2"); card(P, 24, 284, w - 48, h - 296, L"Diagnóstico e setor 0"); auto& k = pg[P].kids;
        at(k[0], 38, 118, 50, 20); atc(sDisk, 90, 114, 560); at(ctl_(P, S_REFRESH), 660, 113, 110, 26); at(ctl_(P, S_READ), 38, 148, 220, 30); at(ctl_(P, S_BACKUP), 268, 148, 220, 30);
        at(ctl_(P, S_REPAIR), 38, 232, 230, 30); at(ctl_(P, S_RESTORE), 278, 232, 200, 30); at(k[k.size() - 2], 490, 238, w - 530, 20); at(sOut, 38, 322, w - 76, std::max(60, h - 296 - 50)); };
    pg[p].cmd = [](int id, int ev) { const DiskInfo* d;
        if (id == S_REFRESH) refreshDisks();
        else if (id == S_READ && (d = diskOf(sDisk))) { DiskInfo dk = *d; setText(sOut, "Lendo…"); thread([dk] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { setText(sOut, "⚠ " + e + "\r\n\r\nExecute como administrador para ler discos."); }); return; }
            Bytes s0 = dv.read(0, 512); Layout L = parse_layout(dv.reader(), dv.size ? dv.size : dk.size, dk.sector); std::string t = "Disco " + std::to_string(dk.number) + " — " + dk.name + " — " + fmt_size(dv.size) + " — setor " + std::to_string(dk.sector) + " B\r\n\r\n" + describe_layout(L) + "\r\n";
            for (auto& q : L.parts) t += "  #" + std::to_string(q.index) + "  " + q.type_name + "  " + q.fs + "  início " + std::to_string(q.start / dk.sector) + "  " + fmt_size(q.size) + (q.hidden ? "  [oculta]" : "") + "\r\n"; t += "\r\nSetor 0 (512 bytes):\r\n" + hexdump(s0); postFn([t] { setText(sOut, t); }); }); }
        else if (id == S_BACKUP && (d = diskOf(sDisk))) { std::string f = pickFile(true, L"Backup (*.frbk)\0*.frbk\0", L"frbk"); if (f.empty()) return; DiskInfo dk = *d; thread([dk, f] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { warn(e, "Disco"); }); return; } make_backup(dv, f); postFn([f] { info("Backup salvo em:\n" + f); }); }); }
        else if (id == S_REPAIR && (d = diskOf(sDisk))) writeFlow(*d, [](Device& dv) { return plan_repair_gpt(dv); });
        else if (id == S_RESTORE && (d = diskOf(sDisk))) { std::string f = pickFile(false, L"Backup (*.frbk) ou setor 0 (512 bytes)\0*.frbk;*.bin;*.img\0Todos\0*.*\0"); if (!f.empty()) writeFlow(*d, [f](Device& dv) { return plan_restore(dv, f); }); } };
}

// ================================================================== gerenciamento de arquivos: limpeza, duplicados, ferramentas
static void lvChecks(HWND l) { ListView_SetExtendedListViewStyleEx(l, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES); }
static std::string fmtDate(i64 t) { return t ? fmt_time(t) : ""; }
// ---- limpeza de temporários
enum { C_LIST = 700, C_ANALYZE, C_CLEAN, C_PROG, C_INFO, C_ALLB };
static HWND cList, cAnalyze, cClean, cProg, cInfo, cStatus; static std::vector<fm::CleanCat> cCats; static Control cctl; static bool cBusy = false;
static void cFill() {
    ListView_DeleteAllItems(cList);
    for (auto& c : cCats) { int i = lvAddT(cList, {c.name, c.id == "recycle" || !c.roots.empty() ? (c.bytes || c.files ? fmt_size(c.bytes) : "—") : "(não encontrado)", c.files ? std::to_string(c.files) : "", c.admin && !gAdmin ? "precisa de administrador" : ""}); ListView_SetCheckState(cList, i, c.def && (!c.admin || gAdmin) && (c.id == "recycle" || !c.roots.empty())); }
}
static void cSetBusy(bool b) { cBusy = b; EnableWindow(cAnalyze, !b); EnableWindow(cClean, !b); }
static void buildClean() {
    int p = PG_CLEAN; building = p; pg[p].title = L"Limpeza de temporários"; pg[p].sub = L"Libere espaço apagando arquivos descartáveis: temporários, caches, relatórios de erro e Lixeira. Veja quanto cada item ocupa antes de limpar.";
    cList = mkList(C_LIST); lvInit(cList, {{L"Categoria", 330}, {L"Tamanho", 110}, {L"Arquivos", 90}, {L"Observação", 220}}, {1, 2}); lvChecks(cList);
    cAnalyze = mkBtn(L"Analisar", C_ANALYZE); cClean = mkBtn(L"Limpar selecionados", C_CLEAN, 1); cProg = mk(PROGRESS_CLASSW, L"", 0, C_PROG); cInfo = mkInfo(C_INFO); cStatus = mkLbl(L"Clique em “Analisar” para calcular o espaço.", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_CLEAN; pg[P].cards.clear(); card(P, 24, 78, w - 48, h - 90, L"Arquivos descartáveis");
        at(cAnalyze, 38, 116, 130, 30); at(cClean, 176, 116, 190, 30); at(cProg, 380, 123, 300, 16); at(cList, 38, 158, w - 76, std::max(80, h - 158 - 110)); at(cInfo, 38, h - 100, w - 76, 52); at(cStatus, 38, h - 42, w - 76, 20); };
    pg[p].cmd = [](int id, int) {
        if (id == C_ANALYZE && !cBusy) { cctl = Control(); cSetBusy(true); setText(cStatus, "Analisando…"); cctl.hook = [](u64, u64, const std::string&) {};
            thread([] { auto cats = fm::clean_categories(); int n = 0; for (auto& c : cats) { fm::clean_measure(c, cctl); n++; postFn([n, tot = cats.size()] { SendMessage(cProg, PBM_SETPOS, 100 * n / tot, 0); }); }
                postFn([cats] { cCats = cats; cFill(); cSetBusy(false); SendMessage(cProg, PBM_SETPOS, 0, 0); u64 t = 0; for (auto& c : cCats) t += c.bytes; setText(cStatus, "Total encontrado: " + fmt_size(t)); }); }); }
        else if (id == C_CLEAN && !cBusy) { if (cCats.empty()) { info("Clique em “Analisar” primeiro.", "Limpeza"); return; } std::vector<int> sel; u64 tot = 0; for (size_t i = 0; i < cCats.size(); i++) if (ListView_GetCheckState(cList, (int)i)) { sel.push_back((int)i); tot += cCats[i].bytes; }
            if (sel.empty()) { info("Marque pelo menos uma categoria.", "Limpeza"); return; } bool rb = false; for (int i : sel) if (cCats[i].id == "recycle") rb = true;
            if (!ask("Apagar " + fmt_size(tot) + " em " + std::to_string(sel.size()) + " categoria(s)?" + (rb ? "\n\nA Lixeira será esvaziada de vez." : "") + "\n\nArquivos em uso serão ignorados.", "Limpar")) return;
            cctl = Control(); cSetBusy(true); setText(cStatus, "Limpando…"); auto cats = cCats; thread([sel, cats]() mutable { fm::CleanResult all; std::string rep; int n = 0;
                for (int i : sel) { auto r = fm::clean_run(cats[i], cctl); all.freed += r.freed; all.files += r.files; all.failed += r.failed; rep += cats[i].name + ": " + fmt_size(r.freed) + (r.failed ? " (" + std::to_string(r.failed) + " em uso/ignorados)" : "") + "\r\n"; n++; postFn([n, k = sel.size()] { SendMessage(cProg, PBM_SETPOS, 100 * n / k, 0); }); }
                postFn([all, rep] { cSetBusy(false); SendMessage(cProg, PBM_SETPOS, 0, 0); setText(cInfo, rep); setText(cStatus, "Liberado: " + fmt_size(all.freed) + " em " + std::to_string(all.files) + " arquivos."); info("Liberado " + fmt_size(all.freed) + ".\n" + std::to_string(all.failed) + " arquivo(s) estavam em uso e foram ignorados.", "Limpeza concluída"); }); }); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom == C_LIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) { int i = lvSel(cList); if (i >= 0 && i < (int)cCats.size()) { auto& c = cCats[i]; std::string t = c.desc + "\r\n"; for (auto& r : c.roots) t += r.u8string() + "\r\n"; setText(cInfo, t); } } return 0; };
}
// ---- barra de filtros compartilhada (duplicados e ferramentas)
struct FBar { HWND type, exts, extMode, name, minS, maxS, date, excl, lbl[7]; };
static const u64 MINSZ[] = {0, 1024, 100 * 1024, MB, 10 * MB, 100 * MB, 500 * MB, 1024 * MB}, MAXSZ[] = {0, 100 * 1024, MB, 10 * MB, 100 * MB, 1024 * MB};
static FBar mkFBar() {
    FBar f{}; f.lbl[0] = mkLbl(L"Tipo:"); f.type = mkCombo(0); for (auto s : {"Todos os tipos", "Imagens", "Vídeos", "Documentos", "Áudio", "Compactados", "Programas"}) comboAdd(f.type, s); SendMessage(f.type, CB_SETCURSEL, 0, 0);
    f.lbl[1] = mkLbl(L"Extensões:"); f.exts = mkEdit(0); f.extMode = mkCombo(0); comboAdd(f.extMode, "somente estas"); comboAdd(f.extMode, "todas, menos estas"); SendMessage(f.extMode, CB_SETCURSEL, 0, 0);
    f.lbl[2] = mkLbl(L"Nome contém:"); f.name = mkEdit(0);
    f.lbl[3] = mkLbl(L"Tamanho de:"); f.minS = mkCombo(0); for (auto s : {"qualquer", "1 KB", "100 KB", "1 MB", "10 MB", "100 MB", "500 MB", "1 GB"}) comboAdd(f.minS, s); SendMessage(f.minS, CB_SETCURSEL, 0, 0);
    f.lbl[4] = mkLbl(L"até:"); f.maxS = mkCombo(0); for (auto s : {"sem limite", "100 KB", "1 MB", "10 MB", "100 MB", "1 GB"}) comboAdd(f.maxS, s); SendMessage(f.maxS, CB_SETCURSEL, 0, 0);
    f.lbl[5] = mkLbl(L"Data:"); f.date = mkCombo(0); for (auto s : {"qualquer data", "parados há +30 dias", "parados há +6 meses", "parados há +1 ano", "parados há +2 anos", "parados há +5 anos", "modificados nos últimos 7 dias", "modificados nos últimos 30 dias", "modificados no último ano"}) comboAdd(f.date, s); SendMessage(f.date, CB_SETCURSEL, 0, 0);
    f.lbl[6] = mkLbl(L"Ignorar pastas:"); f.excl = mkEdit(0); SendMessage(f.excl, EM_SETCUEBANNER, TRUE, (LPARAM)L"trechos separados por ; (ex.: backup;node_modules)"); return f;
}
static void layFBar(FBar& f, int x, int y, int w) {   // ocupa 2 linhas (68 px)
    int c1 = std::max(90, (w - 60) / 4); at(f.lbl[0], x, y + 4, 36, 20); atc(f.type, x + 38, y, 130); at(f.lbl[1], x + 180, y + 4, 70, 20); at(f.exts, x + 252, y, 150, 24); atc(f.extMode, x + 410, y, 140); at(f.lbl[2], x + 566, y + 4, 90, 20); at(f.name, x + 658, y, std::max(80, w - 658), 24); (void)c1;
    int y2 = y + 34; at(f.lbl[3], x, y2 + 4, 76, 20); atc(f.minS, x + 78, y2, 90); at(f.lbl[4], x + 178, y2 + 4, 30, 20); atc(f.maxS, x + 210, y2, 100); at(f.lbl[5], x + 326, y2 + 4, 40, 20); atc(f.date, x + 368, y2, 210); at(f.lbl[6], x + 590, y2 + 4, 90, 20); at(f.excl, x + 682, y2, std::max(80, w - 682), 24);
}
static void layFBarGrid(FBar& f, HWND modeLbl, int x, int y, int w) {   // 2 linhas × 4 colunas, rótulo acima do campo (ocupa 98 px)
    int g = 12, cw = (w - 3 * g) / 4; auto cx = [&](int i) { return x + i * (cw + g); }; int y2 = y + 54;
    setText(f.lbl[3], "Tamanho mínimo"); setText(f.lbl[4], "Tamanho máximo"); setText(f.lbl[1], "Extensões"); setText(f.lbl[0], "Tipo"); setText(f.lbl[2], "Nome contém"); setText(f.lbl[5], "Data"); setText(f.lbl[6], "Ignorar pastas");
    at(f.lbl[0], cx(0), y, cw, 16); atc(f.type, cx(0), y + 18, cw); at(f.lbl[1], cx(1), y, cw, 16); at(f.exts, cx(1), y + 18, cw, 24); at(modeLbl, cx(2), y, cw, 16); atc(f.extMode, cx(2), y + 18, cw); at(f.lbl[2], cx(3), y, cw, 16); at(f.name, cx(3), y + 18, cw, 24);
    at(f.lbl[3], cx(0), y2, cw, 16); atc(f.minS, cx(0), y2 + 18, cw); at(f.lbl[4], cx(1), y2, cw, 16); atc(f.maxS, cx(1), y2 + 18, cw); at(f.lbl[5], cx(2), y2, cw, 16); atc(f.date, cx(2), y2 + 18, cw); at(f.lbl[6], cx(3), y2, cw, 16); at(f.excl, cx(3), y2 + 18, cw, 24);
}
static fm::Filter readFBar(FBar& f) {
    fm::Filter r; int t = cursel(f.type); static const char* keys[] = {"", "imagens", "videos", "documentos", "audio", "compactados"};
    if (t >= 1 && t <= 5) { auto g = group_exts(keys[t]); r.exts.insert(g.begin(), g.end()); } else if (t == 6) for (auto e : {"exe", "msi", "dll", "bat", "ps1", "apk", "com", "scr"}) r.exts.insert(e);
    auto ex = split_exts(text(f.exts)); r.exts.insert(ex.begin(), ex.end()); r.invert = cursel(f.extMode) == 1 && !ex.empty() && t == 0; r.nameHas = trim_s(text(f.name));
    r.minSize = MINSZ[std::max(0, cursel(f.minS))]; r.maxSize = MAXSZ[std::max(0, cursel(f.maxS))]; r.excludes = fm::split_list(text(f.excl));
    i64 now = (i64)time(nullptr), day = 86400; switch (cursel(f.date)) { case 1: r.modBefore = now - 30 * day; break; case 2: r.modBefore = now - 182 * day; break; case 3: r.modBefore = now - 365 * day; break; case 4: r.modBefore = now - 730 * day; break; case 5: r.modBefore = now - 1825 * day; break;
        case 6: r.modAfter = now - 7 * day; break; case 7: r.modAfter = now - 30 * day; break; case 8: r.modAfter = now - 365 * day; break; } return r;
}
static std::string csvPath(const wchar_t* def) { return pickFile(true, L"Planilha CSV (*.csv)\0*.csv\0", L"csv"); (void)def; }

// ---- duplicados
enum { U_FOLDERS = 800, U_ADD, U_MODE, U_KEEP, U_PREFER, U_SCAN, U_STOP, U_PROG, U_LIST, U_APPLY, U_UNMARK, U_TRASH, U_OPEN, U_CSV, U_INFO, U_SIM, U_PREV };
static HWND uSim, uPrev; static HBITMAP uPrevBmp = nullptr; static std::string uPrevInfo;
static HWND uFolders, uMode, uKeep, uPrefer, uScan, uStop, uProg, uList, uSum, uInfo; static FBar uF; static std::vector<fm::DupGroup> uGroups; static std::vector<std::pair<int, int>> uRow; static Control uctl; static bool uBusyList = false;
static std::string baseName(const std::string& p) { auto a = p.find_last_of("\\/"); return a == std::string::npos ? p : p.substr(a + 1); }
static std::string dirName(const std::string& p) { auto a = p.find_last_of("\\/"); return a == std::string::npos ? "" : p.substr(0, a); }
static void uRefreshActions() {
    uBusyList = true; u64 fr = 0; size_t del = 0; for (size_t r = 0; r < uRow.size(); r++) { bool c = ListView_GetCheckState(uList, (int)r); ListView_SetItemText(uList, (int)r, 6, (LPWSTR)tr(c ? L"APAGAR" : L"manter").c_str()); if (c) { del++; fr += uGroups[uRow[r].first].files[uRow[r].second].size; } }
    uBusyList = false; setText(uSum, std::to_string(uGroups.size()) + " grupos · marcados para a Lixeira: " + std::to_string(del) + " arquivo(s) = " + fmt_size(fr) + " liberados");
}
static void uFill() { ListView_DeleteAllItems(uList); uRow.clear(); uBusyList = true;
    for (size_t i = 0; i < uGroups.size(); i++) for (size_t j = 0; j < uGroups[i].files.size(); j++) { auto& f = uGroups[i].files[j]; lvAdd(uList, {std::to_string(i + 1), baseName(f.path), dirName(f.path), fmt_size(f.size), fmtDate(f.mtime), f.info, tr("manter")}); uRow.push_back({(int)i, (int)j}); } uBusyList = false; }
static void uApplyRule() { int st = cursel(uKeep); std::string pf = trim_s(text(uPrefer)); if ((st == 4 || st == 6) && pf.empty()) { warn("Informe a pasta no campo “Pasta indicada”."); return; } std::vector<size_t> keep; for (auto& g : uGroups) keep.push_back(fm::keep_index(g, st, pf)); uBusyList = true; for (size_t r = 0; r < uRow.size(); r++) ListView_SetCheckState(uList, (int)r, (int)keep[uRow[r].first] != uRow[r].second); uBusyList = false; uRefreshActions(); }
static HWND uModeLbl, tModeLbl;
static void buildDups() {
    int p = PG_DUPS; building = p; pg[p].title = L"Arquivos duplicados"; pg[p].sub = L"Filtre onde e o que procurar, veja as coincidências agrupadas e revise exatamente o que será apagado. Nada é apagado de vez: vai para a Lixeira.";
    mkLbl(L"Pastas:"); uFolders = mkEdit(U_FOLDERS); mkBtn(L"Adicionar…", U_ADD); uF = mkFBar(); uModeLbl = mkLbl(L"Modo das extensões");
    mkLbl(L"Comparar por:"); uMode = mkCombo(U_MODE); for (auto s : {"conteúdo idêntico (SHA-256, mais seguro)", "mesmo nome e tamanho (rápido)", "mesmo nome (tamanhos diferentes)", "imagens semelhantes (visual, qualquer resolução)", "vídeos semelhantes (duração + aparência, qualquer resolução)"}) comboAdd(uMode, s); SendMessage(uMode, CB_SETCURSEL, 0, 0);
    mkLbl(L"Manter:"); uKeep = mkCombo(U_KEEP); for (auto s : {"a mais antiga", "a mais nova", "caminho mais curto", "caminho mais longo", "a da pasta indicada (apaga as de fora dela)", "a de maior qualidade (resolução/tamanho)", "a de fora da pasta indicada (apaga as de dentro dela)"}) comboAdd(uKeep, s); SendMessage(uKeep, CB_SETCURSEL, 0, 0);
    mkLbl(L"Pasta indicada:"); uPrefer = mkEdit(U_PREFER); SendMessage(uPrefer, EM_SETCUEBANNER, TRUE, (LPARAM)L"pasta ou trecho do caminho; vários separados por ; (ex.: D:\\Backup)");
    uScan = mkBtn(L"Buscar duplicados", U_SCAN, 1); uStop = mkBtn(L"Parar", U_STOP); EnableWindow(uStop, FALSE); mkLbl(L"Similaridade:"); uSim = mkCombo(U_SIM); for (auto s : {"muito alta (quase idênticas)", "alta", "média", "baixa (mais resultados)"}) comboAdd(uSim, s); SendMessage(uSim, CB_SETCURSEL, 1, 0); uProg = mk(PROGRESS_CLASSW, L"", 0, U_PROG);
    uPrev = mk(L"RcPrev", L"", 0, U_PREV); uList = mkList(U_LIST); lvInit(uList, {{L"Grupo", 44}, {L"Arquivo", 150}, {L"Pasta", 150}, {L"Tamanho", 70}, {L"Modificado", 92}, {L"Resolução / qualidade", 150}, {L"Ação", 64}}, {0, 3}); lvChecks(uList); uInfo = mkLbl(L"", cMUTED);
    mkBtn(L"Aplicar regra “Manter”", U_APPLY); mkBtn(L"Desmarcar tudo", U_UNMARK); mkBtn(L"Revisar e mover para a Lixeira…", U_TRASH, 2); mkBtn(L"Abrir local", U_OPEN); mkBtn(L"Exportar CSV…", U_CSV); uSum = mkLbl(L"", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(uFolders, home);
    pg[p].layout = [](int w, int h) { const int P = PG_DUPS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 196, L"Onde procurar e filtros", L"1"); card(P, 24, 282, w - 48, 138, L"Como comparar e o que manter", L"2"); card(P, 24, 428, w - 48, h - 440, L"Coincidências — marcado = vai para a Lixeira", L"3"); auto& k = pg[P].kids;
        int W = w - 76, g = 12, cw = (W - 3 * g) / 4; auto cx = [&](int i) { return 38 + i * (cw + g); };
        at(k[0], 38, 120, 54, 20); at(uFolders, 96, 116, W - 58 - 8 - 100, 24); at(ctl_(P, U_ADD), w - 24 - 14 - 100, 115, 100, 26); layFBarGrid(uF, uModeLbl, 38, 152, W);
        HWND lb[3] = {}; HWND sl = nullptr; { int n = 0; for (HWND c : pg[P].kids) { wchar_t t[64]; GetWindowTextW(c, t, 64); if (!wcscmp(t, tr(L"Comparar por:").c_str()) || !wcscmp(t, tr(L"Manter:").c_str()) || !wcscmp(t, tr(L"Pasta indicada:").c_str())) lb[n++ % 3] = c; if (!wcscmp(t, tr(L"Similaridade:").c_str())) sl = c; } }
        int y = 320; int wide = cw * 2 + g; at(lb[0], cx(0), y, wide, 16); atc(uMode, cx(0), y + 18, wide); at(sl, cx(2), y, cw, 16); atc(uSim, cx(2), y + 18, cw); at(lb[1], cx(3), y, cw, 16); atc(uKeep, cx(3), y + 18, cw);
        at(lb[2], 38, y + 50, 120, 20); at(uPrefer, 160, y + 48, W - 122 - 330, 24); at(uScan, w - 24 - 14 - 320, y + 46, 170, 30); at(uStop, w - 24 - 14 - 142, y + 46, 70, 30); at(uProg, 38, y + 84, W, 10);
        int ly = 468; at(uList, 38, ly, w - 76 - 232, std::max(80, h - ly - 110)); at(uPrev, w - 24 - 14 - 220, ly, 220, std::max(80, h - ly - 110)); at(uInfo, 38, h - 106, w - 76, 20); int by = h - 80; at(ctl_(P, U_APPLY), 38, by, 190, 30); at(ctl_(P, U_UNMARK), 236, by, 130, 30); at(ctl_(P, U_TRASH), 374, by, 270, 30); at(ctl_(P, U_OPEN), 652, by, 100, 30); at(ctl_(P, U_CSV), 760, by, 120, 30); at(uSum, 38, h - 44, w - 76, 20); };
    pg[p].cmd = [](int id, int ev) {
        if (id == U_MODE && ev == CBN_SELCHANGE) { int m = cursel(uMode); SendMessage(uKeep, CB_SETCURSEL, m >= 3 ? 5 : 0, 0); EnableWindow(uSim, m >= 3); }
        if (id == U_ADD) { std::string d = pickFolder(L"Pasta para procurar duplicados"); if (!d.empty()) { std::string c = trim_s(text(uFolders)); setText(uFolders, c.empty() ? d : c + ";" + d); } }
        else if (id == U_STOP) uctl.cancel = true; else if (id == U_APPLY) uApplyRule(); else if (id == U_UNMARK) { uBusyList = true; for (size_t r = 0; r < uRow.size(); r++) ListView_SetCheckState(uList, (int)r, FALSE); uBusyList = false; uRefreshActions(); }
        else if (id == U_OPEN) { int i = lvSel(uList); if (i >= 0 && i < (int)uRow.size()) { std::wstring a = L"/select,\"" + W(uGroups[uRow[i].first].files[uRow[i].second].path) + L"\""; ShellExecuteW(0, L"open", L"explorer.exe", a.c_str(), 0, SW_SHOWNORMAL); } }
        else if (id == U_CSV) { if (uRow.empty()) { info("Nada para exportar."); return; } std::string f = csvPath(L""); if (f.empty()) return; std::vector<std::vector<std::string>> rows = {{"Grupo", "Arquivo", "Pasta", "Tamanho (bytes)", "Modificado", "Resolução / qualidade", "Ação", "Critério"}};
            for (size_t r = 0; r < uRow.size(); r++) { auto& g = uGroups[uRow[r].first]; auto& fl = g.files[uRow[r].second]; rows.push_back({std::to_string(uRow[r].first + 1), baseName(fl.path), dirName(fl.path), std::to_string(fl.size), fmtDate(fl.mtime), fl.info, ListView_GetCheckState(uList, (int)r) ? "APAGAR" : "manter", g.how}); } if (!fm::write_csv(f, rows)) warn("Não foi possível gravar o arquivo."); else info("Exportado."); }
        else if (id == U_SCAN) { std::vector<fsys::path> roots; for (auto& t : [&] { std::vector<std::string> v; std::string s = text(uFolders), cur; for (char c : s + ";") { if (c == ';') { auto t = trim_s(cur); if (!t.empty()) v.push_back(t); cur.clear(); } else cur += c; } return v; }()) roots.push_back(fsys::u8path(t));
            if (roots.empty()) { info("Escolha ao menos uma pasta.", "Duplicados"); return; } for (auto& r : roots) if (!fsys::is_directory(r)) { warn("Pasta inválida: " + r.u8string()); return; }
            fm::Filter flt = readFBar(uF); int mode = std::max(0, cursel(uMode)); uctl = Control(); uctl.hook = [](u64 d, u64 t, const std::string& m) { postFn([=] { SendMessage(uProg, PBM_SETPOS, t ? (WPARAM)(100 * d / t) : 0, 0); setText(uSum, m); }); };
            EnableWindow(uScan, FALSE); EnableWindow(uStop, TRUE); ListView_DeleteAllItems(uList); uGroups.clear(); uRow.clear(); setText(uInfo, "");
            int simi = std::max(0, cursel(uSim)); thread([roots, flt, mode, simi] { std::vector<fm::DupGroup> g; size_t skipped = 0;
                if (mode < 3) g = fm::find_duplicates(roots, flt, mode, uctl);
                else { bool vid = mode == 4; static const int THR[] = {4, 8, 12, 16}; for (auto& sg : sm::find_similar(roots, flt, vid, THR[simi], uctl, skipped)) { fm::DupGroup dg; dg.how = std::string(vid ? "vídeos" : "imagens") + " semelhantes (diferença " + std::to_string(sg.dist) + "/64)"; for (auto& m : sg.items) { fm::DupFile f; f.path = m.path; f.mtime = m.mtime; f.size = m.size; f.info = sm::res_text(m, vid); f.score = sm::quality(m, vid); dg.files.push_back(f); } dg.size = dg.files[0].size; g.push_back(dg); } }
                bool c = uctl.cancel; postFn([g, c, skipped] { uGroups = g; EnableWindow(uScan, TRUE); EnableWindow(uStop, FALSE); SendMessage(uProg, PBM_SETPOS, 0, 0); uFill(); uApplyRule(); if (c) setText(uInfo, "Busca cancelada — resultado parcial."); else if (uGroups.empty()) setText(uInfo, "Nenhuma duplicata encontrada com esses filtros."); if (skipped) setText(uInfo, text(uInfo) + (text(uInfo).empty() ? "" : " · ") + std::to_string(skipped) + " arquivo(s) sem miniatura/codec do Windows foram ignorados."); }); }); }
        else if (id == U_TRASH) { std::vector<std::string> del; std::map<int, int> marked; for (size_t r = 0; r < uRow.size(); r++) if (ListView_GetCheckState(uList, (int)r)) { del.push_back(uGroups[uRow[r].first].files[uRow[r].second].path); marked[uRow[r].first]++; }
            for (auto& m : marked) if (m.second >= (int)uGroups[m.first].files.size()) { warn("No grupo " + std::to_string(m.first + 1) + " todas as cópias estão marcadas. Desmarque ao menos uma para não perder o arquivo."); return; }
            if (del.empty()) { info("Nada marcado.", "Duplicados"); return; }
            std::string prev; u64 fr = 0; int shown = 0; for (auto& m : marked) { auto& g = uGroups[m.first]; if (shown++ >= 60) { prev += "… e mais " + std::to_string(marked.size() - 60) + " grupo(s)\r\n"; break; } prev += "Grupo " + std::to_string(m.first + 1) + " (" + g.how + "):\r\n"; for (size_t j = 0; j < g.files.size(); j++) { bool c = false; for (size_t r = 0; r < uRow.size(); r++) if (uRow[r].first == m.first && uRow[r].second == (int)j) c = ListView_GetCheckState(uList, (int)r); prev += std::string(c ? "   APAGAR  " : "   manter  ") + g.files[j].path + "\r\n"; } }
            for (auto& m : marked) for (size_t r = 0; r < uRow.size(); r++) if (uRow[r].first == m.first && ListView_GetCheckState(uList, (int)r)) fr += uGroups[m.first].files[uRow[r].second].size;
            if (!confirmDialog("Mover " + std::to_string(del.size()) + " arquivo(s) para a Lixeira", "Libera " + fmt_size(fr) + ". Os arquivos vão para a Lixeira e podem ser restaurados.\r\n\r\n" + prev, L"APAGAR", "Mover")) return;
            std::string err; bool ok = fm::to_recycle(del, err); if (!ok) warn(err, "Duplicados"); std::set<std::string> gone; for (auto& d : del) if (!fsys::exists(fsys::u8path(d))) gone.insert(d);
            for (auto& g : uGroups) g.files.erase(std::remove_if(g.files.begin(), g.files.end(), [&](auto& f) { return gone.count(f.path) > 0; }), g.files.end()); uGroups.erase(std::remove_if(uGroups.begin(), uGroups.end(), [](auto& g) { return g.files.size() < 2; }), uGroups.end()); uFill(); uApplyRule(); setText(uInfo, std::to_string(gone.size()) + " arquivo(s) movidos para a Lixeira."); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom != U_LIST) return 0;
        if (n->code == LVN_ITEMCHANGED && !uBusyList) { auto* nm = (NMLISTVIEW*)n; if ((nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK)) uRefreshActions();
            if ((nm->uNewState & LVIS_SELECTED) && nm->iItem >= 0 && nm->iItem < (int)uRow.size()) { if (uPrevBmp) DeleteObject(uPrevBmp); uPrevBmp = sm::preview_bitmap(uGroups[uRow[nm->iItem].first].files[uRow[nm->iItem].second].path, 256); uPrevInfo = uGroups[uRow[nm->iItem].first].files[uRow[nm->iItem].second].info; InvalidateRect(uPrev, 0, TRUE); auto& g = uGroups[uRow[nm->iItem].first]; u64 t = 0; for (auto& f : g.files) t += f.size; setText(uInfo, "Grupo " + std::to_string(uRow[nm->iItem].first + 1) + ": " + std::to_string(g.files.size()) + " cópias · " + g.how + " · " + fmt_size(t) + " no total, " + fmt_size(t - g.size) + " recuperáveis"); } }
        if (n->code == NM_CUSTOMDRAW) { auto* cd = (NMLVCUSTOMDRAW*)n; if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW; if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && cd->nmcd.dwItemSpec < uRow.size()) { bool c = ListView_GetCheckState(uList, (int)cd->nmcd.dwItemSpec); cd->clrTextBk = c ? RGB(254, 235, 235) : (uRow[cd->nmcd.dwItemSpec].first % 2 ? RGB(240, 245, 255) : RGB(255, 255, 255)); cd->clrText = c ? RGB(153, 27, 27) : RGB(17, 24, 39); return CDRF_NEWFONT; } }
        return 0; };
}
// ---- ferramentas de arquivos
enum { T_MODE = 900, T_FOLDER, T_PICK, T_PATTERN, T_REC, T_RUN, T_PROG, T_LIST, T_ACT, T_OPEN, T_CSV, T_ALL, T_NONE };
struct TRow { std::string path, detail; u64 size; i64 mtime; };
static HWND tMode, tFolder, tPattern, tRec, tRun, tProg, tList, tAct, tSum, tPatL; static FBar tF; static int tKind = -1; static std::vector<TRow> tRows; static std::vector<fm::MoveOp> tMoves; static Control tctl;
static const char* TMODES[] = {"Arquivos grandes", "Arquivos antigos / parados", "Pastas que mais ocupam espaço", "Arquivos vazios (0 bytes)", "Pastas vazias", "Estatísticas por extensão", "Organizar por tipo", "Organizar por data (ano/mês)", "Renomear em lote"};
static void tModeChanged() { int m = cursel(tMode); EnableWindow(tPattern, m == 8); EnableWindow(tPatL, m == 8); EnableWindow(tRec, m < 6);
    const char* acts[] = {"Mover marcados para a Lixeira", "Mover marcados para a Lixeira", "—", "Mover marcados para a Lixeira", "Excluir pastas marcadas", "—", "Mover marcados para as pastas", "Mover marcados para as pastas", "Renomear marcados"}; setText(tAct, acts[m]); EnableWindow(tAct, m != 2 && m != 5);
    ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); tKind = -1;
    const char* tips[] = {"Os maiores arquivos da pasta (use os filtros de tipo e tamanho).", "Arquivos que você não modifica há muito tempo — escolha a data em “Data” (ex.: parados há +1 ano).", "Ranking de pastas por tamanho total, para achar onde o espaço foi parar.", "Arquivos sem conteúdo, geralmente sobras.", "Pastas sem nenhum arquivo dentro (nem em subpastas).", "Quantidade e espaço por extensão, do maior para o menor.",
        "Separa os arquivos soltos da pasta em Imagens, Vídeos, Áudio, Documentos, Compactados e Programas. Nada é apagado.", "Separa os arquivos soltos da pasta em subpastas Ano\\Ano-Mês pela data de modificação.", "Padrão: {n} contador, {nome} nome atual, {data} AAAA-MM-DD. Ex.: Ferias_{n}  ·  ou troque texto: IMG_=>Foto_"}; setText(tSum, tips[m]); }
static void buildTools() {
    int p = PG_TOOLS; building = p; pg[p].title = L"Ferramentas de arquivos"; pg[p].sub = L"Ache o que ocupa espaço, arquivos esquecidos, pastas vazias; organize por tipo ou data e renomeie em lote. Tudo com prévia antes de aplicar.";
    mkLbl(L"Ferramenta:"); tMode = mkCombo(T_MODE); for (auto s : TMODES) comboAdd(tMode, s); SendMessage(tMode, CB_SETCURSEL, 0, 0); mkLbl(L"Pasta:"); tFolder = mkEdit(T_FOLDER); mkBtn(L"Escolher…", T_PICK); tF = mkFBar(); tModeLbl = mkLbl(L"Modo das extensões");
    tPatL = mkLbl(L"Padrão:"); tPattern = mkEdit(T_PATTERN); SendMessage(tPattern, EM_SETCUEBANNER, TRUE, (LPARAM)L"Ferias_{n}  ou  texto antigo=>novo"); tRec = mkCheck(L"incluir subpastas", T_REC, true);
    tRun = mkBtn(L"Analisar", T_RUN, 1); tProg = mk(PROGRESS_CLASSW, L"", 0, T_PROG); tList = mkList(T_LIST); lvInit(tList, {{L"Item", 360}, {L"Detalhe / destino", 230}, {L"Tamanho", 80}, {L"Modificado", 100}}, {2}); lvChecks(tList);
    tAct = mkBtn(L"Mover marcados para a Lixeira", T_ACT, 2); mkBtn(L"Abrir local", T_OPEN); mkBtn(L"Marcar todos", T_ALL); mkBtn(L"Desmarcar", T_NONE); mkBtn(L"Exportar CSV…", T_CSV); tSum = mkLbl(L"", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(tFolder, (std::wstring(home) + L"\\Downloads").c_str());
    pg[p].layout = [](int w, int h) { const int P = PG_TOOLS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 262, L"Ferramenta, pasta e filtros", L"1"); card(P, 24, 348, w - 48, h - 360, L"Resultado", L"2");
        HWND lb[3] = {}; { int n = 0; for (HWND c : pg[P].kids) { wchar_t t[64]; GetWindowTextW(c, t, 64); if (!wcscmp(t, tr(L"Ferramenta:").c_str()) || !wcscmp(t, tr(L"Pasta:").c_str())) lb[n++] = c; } }
        at(lb[0], 38, 120, 80, 20); atc(tMode, 120, 116, 240); at(lb[1], 380, 120, 50, 20); at(tFolder, 432, 116, std::max(100, w - 48 - 14 - 100 - 432 - 8 + 24), 24); at(ctl_(P, T_PICK), w - 24 - 14 - 100, 115, 100, 26); layFBarGrid(tF, tModeLbl, 38, 152, w - 76);
        at(tPatL, 38, 262, 60, 20); at(tPattern, 100, 258, 360, 24); at(tRec, 476, 260, 150, 22); at(tRun, 38, 294, 150, 32); at(tProg, 204, 303, std::max(100, w - 24 - 14 - 204), 16);
        at(tList, 38, 386, w - 76, std::max(80, h - 386 - 100)); int by = h - 90; at(tAct, 38, by, 250, 30); at(ctl_(P, T_OPEN), 296, by, 100, 30); at(ctl_(P, T_ALL), 404, by, 110, 30); at(ctl_(P, T_NONE), 522, by, 100, 30); at(ctl_(P, T_CSV), 630, by, 120, 30); at(tSum, 38, h - 50, w - 76, 36); };
    pg[p].cmd = [](int id, int ev) {
        if (id == T_MODE && ev == CBN_SELCHANGE) tModeChanged();
        else if (id == T_PICK) { std::string d = pickFolder(L"Pasta"); if (!d.empty()) setText(tFolder, d); }
        else if (id == T_ALL || id == T_NONE) { for (int i = 0; i < (int)tRows.size(); i++) ListView_SetCheckState(tList, i, id == T_ALL); }
        else if (id == T_OPEN) { int i = lvSel(tList); if (i >= 0 && i < (int)tRows.size()) { std::wstring a = L"/select,\"" + W(tRows[i].path) + L"\""; ShellExecuteW(0, L"open", L"explorer.exe", a.c_str(), 0, SW_SHOWNORMAL); } }
        else if (id == T_CSV) { if (tRows.empty()) { info("Nada para exportar."); return; } std::string f = csvPath(L""); if (f.empty()) return; std::vector<std::vector<std::string>> rows = {{"Item", "Detalhe", "Tamanho (bytes)", "Modificado"}}; for (auto& r : tRows) rows.push_back({r.path, r.detail, std::to_string(r.size), fmtDate(r.mtime)}); if (!fm::write_csv(f, rows)) warn("Não foi possível gravar."); else info("Exportado."); }
        else if (id == T_RUN) { std::string d = trim_s(text(tFolder)); if (d.empty() || !fsys::is_directory(fsys::u8path(d))) { warn("Escolha uma pasta válida."); return; } int m = cursel(tMode); fm::Filter flt = readFBar(tF); flt.recursive = m >= 6 ? false : checked(tRec); if (m == 3) { flt.zeroOnly = true; } std::string pat = trim_s(text(tPattern));
            if (m == 8 && pat.empty()) { warn("Digite o padrão de renomeação."); return; } tctl = Control(); EnableWindow(tRun, FALSE); ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); setText(tSum, "Analisando…");
            SetWindowLongPtrW(tProg, GWL_STYLE, GetWindowLongPtrW(tProg, GWL_STYLE) | PBS_MARQUEE); SendMessage(tProg, PBM_SETMARQUEE, 1, 40);
            thread([m, d, flt, pat] { std::vector<TRow> rows; std::vector<fm::MoveOp> mv; fsys::path root = fsys::u8path(d); std::string sum;
                if (m == 0 || m == 1 || m == 3) { auto v = fm::find_files(root, flt, 2000, m == 1 ? 1 : 0, tctl); u64 t = 0; for (auto& f : v) { rows.push_back({f.path, "", f.size, f.mtime}); t += f.size; } sum = std::to_string(v.size()) + " arquivos · " + fmt_size(t) + (v.size() >= 2000 ? " (mostrando os 2000 primeiros)" : ""); }
                else if (m == 2) { for (auto& e : fm::folder_sizes(root, flt, 500, tctl)) rows.push_back({e.first, "", e.second, 0}); sum = std::to_string(rows.size()) + " pastas (somando subpastas)"; }
                else if (m == 4) { for (auto& e : fm::find_empty_dirs(root, tctl)) rows.push_back({e, "", 0, 0}); sum = std::to_string(rows.size()) + " pastas vazias"; }
                else if (m == 5) { auto st = fm::stats_by_ext(root, flt, tctl); std::vector<std::pair<std::string, std::pair<u64, u64>>> v(st.begin(), st.end()); std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.second > b.second.second; }); for (auto& e : v) rows.push_back({"." + e.first, std::to_string(e.second.first) + " arquivo(s)", e.second.second, 0}); sum = std::to_string(v.size()) + " extensões"; }
                else { mv = m == 6 ? fm::plan_organize(root) : m == 7 ? fm::plan_organize_date(root, flt) : fm::plan_rename(root, pat, flt);
                    for (auto& o : mv) rows.push_back({o.from, o.to, 0, 0}); sum = std::to_string(mv.size()) + " arquivos serão " + (m == 8 ? "renomeados" : "movidos") + " (confira antes de aplicar)"; }
                postFn([=] { tRows = rows; tMoves = mv; tKind = m; SetWindowLongPtrW(tProg, GWL_STYLE, GetWindowLongPtrW(tProg, GWL_STYLE) & ~PBS_MARQUEE); SendMessage(tProg, PBM_SETPOS, 0, 0); EnableWindow(tRun, TRUE);
                    for (auto& r : rows) lvAdd(tList, {r.path, r.detail, r.size ? fmt_size(r.size) : "", fmtDate(r.mtime)}); for (size_t i = 0; i < rows.size(); i++) ListView_SetCheckState(tList, (int)i, m >= 4 && m != 5); setText(tSum, sum + (m < 4 || m == 5 ? "" : ". Todos marcados.")); }); }); }
        else if (id == T_ACT) { if (tKind < 0) { info("Clique em “Analisar” primeiro.", "Ferramentas"); return; } std::vector<int> sel; for (int i = 0; i < (int)tRows.size(); i++) if (ListView_GetCheckState(tList, i)) sel.push_back(i); if (sel.empty()) { info("Nada marcado.", "Ferramentas"); return; }
            std::string prev; for (size_t k = 0; k < sel.size() && k < 80; k++) prev += (tKind >= 6 ? tRows[sel[k]].path + "\r\n      →  " + tRows[sel[k]].detail : tRows[sel[k]].path) + "\r\n"; if (sel.size() > 80) prev += "… e mais " + std::to_string(sel.size() - 80) + "\r\n";
            if (tKind == 0 || tKind == 1 || tKind == 3) { std::vector<std::string> del; u64 t = 0; for (int i : sel) { del.push_back(tRows[i].path); t += tRows[i].size; } if (!confirmDialog("Mover " + std::to_string(del.size()) + " arquivo(s) para a Lixeira", fmt_size(t) + " serão liberados. Dá para restaurar pela Lixeira.\r\n\r\n" + prev, L"APAGAR", "Mover")) return; std::string e; if (!fm::to_recycle(del, e)) warn(e); }
            else if (tKind == 4) { if (!confirmDialog("Excluir " + std::to_string(sel.size()) + " pasta(s) vazia(s)", prev, L"APAGAR", "Excluir")) return; int fail = 0; for (int i : sel) { std::error_code ec; if (!fsys::remove(fsys::u8path(tRows[i].path), ec) || ec) fail++; } if (fail) warn(std::to_string(fail) + " pasta(s) não puderam ser removidas (não estão mais vazias ou estão em uso)."); }
            else if (tKind >= 6) { if (!confirmDialog(tKind == 8 ? "Renomear " + std::to_string(sel.size()) + " arquivo(s)" : "Mover " + std::to_string(sel.size()) + " arquivo(s)", prev, L"APLICAR", "Aplicar")) return; int fail = 0; std::string e; for (int i : sel) if (!fm::apply_move(tMoves[i], e)) fail++; if (fail) warn(std::to_string(fail) + " arquivo(s) falharam: " + e); }
            ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); tKind = -1; setText(tSum, "Concluído. Clique em “Analisar” para atualizar."); } };
}


static LRESULT CALLBACK prevProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); FillRect(dc, &r, brCard); HPEN pen = CreatePen(PS_SOLID, 1, cBORDER); HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, 0, 0, r.right, r.bottom); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        SetBkMode(dc, TRANSPARENT); SelectObject(dc, fN);
        if (uPrevBmp) { BITMAP bm; GetObject(uPrevBmp, sizeof bm, &bm); int aw = r.right - 12, ah = r.bottom - S(30); double sc = std::min((double)aw / bm.bmWidth, (double)ah / bm.bmHeight); int dw = (int)(bm.bmWidth * sc), dh = (int)(bm.bmHeight * sc); HDC md = CreateCompatibleDC(dc); HGDIOBJ o = SelectObject(md, uPrevBmp); SetStretchBltMode(dc, HALFTONE);
            StretchBlt(dc, (r.right - dw) / 2, 6 + (ah - dh) / 2, dw, dh, md, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY); SelectObject(md, o); DeleteDC(md); }
        else { SetTextColor(dc, cMUTED); RECT t{6, 6, r.right - 6, r.bottom - 30}; t.top = r.bottom / 2 - S(30); DrawTextW(dc, tr(L"Selecione um item para ver a prévia").c_str(), -1, &t, DT_WORDBREAK | DT_CENTER); }
        SetTextColor(dc, cMUTED); RECT t2{6, r.bottom - S(26), r.right - 6, r.bottom - 4}; DrawTextW(dc, W(uPrevInfo).c_str(), -1, &t2, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS); EndPaint(h, &ps); return 0; }
    if (m == WM_ERASEBKGND) return 1; return DefWindowProcW(h, m, w, l);
}

#include "gui_storage.h"
#include "gui_parts.h"
#include "gui_ptedit.h"
#include "gui_fix.h"
// ================================================================== janela principal
struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"RECUPERAÇÃO", -1}, {L"Recuperação de arquivos", PG_FILES}, {L"CD, DVD e Blu-ray", PG_OPTICAL}, {L"Reparar vídeos", PG_VREPAIR}, {L"Reparar arquivos", PG_FIXF}, {L"DISCOS E PARTIÇÕES", -1}, {L"Discos e partições", PG_DISKS}, {L"Partições perdidas", PG_LOST}, {L"Setor zero / tabelas", PG_SECTOR}, {L"Explorar partições", PG_BROWSE}, {L"Backup e espelho", PG_CLONE}, {L"Conversor", PG_CONV}, {L"Particionador", PG_PART}, {L"GERENCIAR ARQUIVOS", -1}, {L"Limpeza de temporários", PG_CLEAN}, {L"Arquivos duplicados", PG_DUPS}, {L"Ferramentas", PG_TOOLS}, {L"SAÚDE E REPARO", -1}, {L"Saúde e diagnóstico", PG_HEALTH}, {L"Resgate de disco", PG_RESCUE}, {L"Pendrives e cartões", PG_USB}, {L"Celulares e tablets", PG_PHONE}};
static const size_t NNAV = sizeof NAV / sizeof *NAV;
static int hoverNav = -1; static const int SIDEW = 250;
static RECT navRect(size_t i) { int y = 110; for (size_t k = 0; k < i; k++) y += NAV[k].page < 0 ? 24 : 28; if (NAV[i].page < 0 && i) y += 6; return {S(10), S(y), S(SIDEW - 10), S(y + (NAV[i].page < 0 ? 20 : 26))}; }
static void layoutAll() { RECT rc; GetClientRect(hMain, &rc); int w = (int)((rc.right - S(SIDEW)) / K), h = (int)(rc.bottom / K); for (int i = 0; i < NPG; i++) { SetWindowPos(pg[i].hw, 0, S(SIDEW), 0, rc.right - S(SIDEW), rc.bottom, SWP_NOZORDER); if (pg[i].layout) pg[i].layout(w, h); InvalidateRect(pg[i].hw, 0, TRUE); } }
static void showPage(int i) { static bool phoneInit = false; if (i == PG_PHONE && !phoneInit) { phoneInit = true; phoneRefresh(); } if (i == PG_CLEAN && cCats.empty() && !cBusy) PostMessage(pg[PG_CLEAN].hw, WM_COMMAND, MAKEWPARAM(C_ANALYZE, 0), 0); curPage = i; for (int k = 0; k < NPG; k++) ShowWindow(pg[k].hw, k == i ? SW_SHOW : SW_HIDE); InvalidateRect(hMain, 0, TRUE); }
static void onDisksChanged() {
    for (HWND c : diskCombos) fillDiskCombo(c); storageDisksChanged(); partsDisksChanged(); fillDisksList(); onSource(); loadPartitioner(); opticalRefresh();
    if (lvSel(dList) < 0 && ListView_GetItemCount(dList) > 0) ListView_SetItemState(dList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}
static void paintPage(HWND h, int p) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); FillRect(dc, &r, brBG); SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, fT); SetTextColor(dc, cINK); RECT t{S(24), S(14), r.right, S(50)}; DrawTextW(dc, tr(pg[p].title.c_str()).c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, fN); SetTextColor(dc, cMUTED); RECT s{S(24), S(50), r.right - S(24), S(76)}; DrawTextW(dc, tr(pg[p].sub.c_str()).c_str(), -1, &s, DT_WORDBREAK);
    for (auto& c : pg[p].cards) { RECT q{S(c.x), S(c.y), S(c.x + c.w), S(c.y + c.h)}; HPEN pen = CreatePen(PS_SOLID, 1, cBORDER); HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brCard); RoundRect(dc, q.left, q.top, q.right, q.bottom, S(8), S(8)); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        int x = q.left + S(14); if (!c.step.empty()) { SelectObject(dc, fH); SetTextColor(dc, cACCENT); RECT sr{x, q.top + S(10), x + S(20), q.top + S(32)}; DrawTextW(dc, c.step.c_str(), -1, &sr, DT_SINGLELINE | DT_VCENTER); x += S(22); }
        SelectObject(dc, fH); SetTextColor(dc, cINK); RECT tr{x, q.top + S(10), q.right - S(10), q.top + S(32)}; DrawTextW(dc, ::tr(c.title.c_str()).c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS); }
    EndPaint(h, &ps);
}
static void drawButton(DRAWITEMSTRUCT* d) {
    int kind = btnKind.count(d->hwndItem) ? btnKind[d->hwndItem] : 1; bool dis = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED; COLORREF bg = kind == 2 ? cDANGER : cACCENT; if (dis) bg = kind == 2 ? RGB(241, 165, 165) : RGB(147, 180, 240); else if (down) bg = kind == 2 ? RGB(185, 28, 28) : RGB(29, 78, 216);
    HBRUSH b = CreateSolidBrush(bg); HPEN pen = CreatePen(PS_SOLID, 1, bg); HGDIOBJ op = SelectObject(d->hDC, pen), ob = SelectObject(d->hDC, b); RoundRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom, S(6), S(6)); SelectObject(d->hDC, op); SelectObject(d->hDC, ob); DeleteObject(b); DeleteObject(pen);
    wchar_t t[128]; GetWindowTextW(d->hwndItem, t, 128); SetBkMode(d->hDC, TRANSPARENT); SetTextColor(d->hDC, RGB(255, 255, 255)); SelectObject(d->hDC, fB); DrawTextW(d->hDC, t, -1, &d->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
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
static bool shotMode = false; static std::wstring shotDir; static int shotStep = 0;
static void savePrintWindow(const std::wstring& path) {
    RECT r; GetWindowRect(hMain, &r); int w = r.right - r.left, hh = r.bottom - r.top; HDC sdc = GetDC(0), mdc = CreateCompatibleDC(sdc); HBITMAP bmp = CreateCompatibleBitmap(sdc, w, hh); SelectObject(mdc, bmp); PrintWindow(hMain, mdc, 2);
    BITMAPINFOHEADER bi{sizeof bi, w, hh, 1, 24, BI_RGB}; int stride = (w * 3 + 3) & ~3; std::vector<u8> px((size_t)stride * hh); GetDIBits(mdc, bmp, 0, hh, px.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi}; FILE* f = _wfopen(path.c_str(), L"wb"); if (f) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); } DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(0, sdc);
}
static RECT langRect(const RECT& r) { return RECT{S(20), r.bottom - S(92), S(SIDEW) - S(10), r.bottom - S(68)}; }
static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (pg[0].hw) layoutAll(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {S(1100), S(840)}; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); RECT sb{0, 0, S(SIDEW), r.bottom}; HBRUSH b = CreateSolidBrush(cSIDE); FillRect(dc, &sb, b); SetBkMode(dc, TRANSPARENT);
        if (hIcon) DrawIconEx(dc, S(18), S(18), hIcon, S(40), S(40), 0, 0, DI_NORMAL);
        SelectObject(dc, fH); SetTextColor(dc, RGB(255, 255, 255)); RECT t{S(66), S(16), S(SIDEW), S(36)}; DrawTextW(dc, L"WhiteHats", -1, &t, DT_SINGLELINE); SelectObject(dc, fB); SetTextColor(dc, cSIDETXT); RECT t2{S(66), S(36), S(SIDEW), S(58)}; DrawTextW(dc, L"Data Repair", -1, &t2, DT_SINGLELINE);
        for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page < 0) { SelectObject(dc, fS); SetTextColor(dc, cSIDEMUT); RECT q2 = q; q2.left += S(10); DrawTextW(dc, tr(NAV[i].text).c_str(), -1, &q2, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOCLIP); continue; }
            bool sel = NAV[i].page == curPage, hov = (int)i == hoverNav; if (sel || hov) { HBRUSH hb = CreateSolidBrush(cSIDEHOV); FillRect(dc, &q, hb); DeleteObject(hb); } if (sel) { RECT st{q.left, q.top, q.left + S(4), q.bottom}; HBRUSH ab = CreateSolidBrush(cACCENT); FillRect(dc, &st, ab); DeleteObject(ab); }
            SelectObject(dc, fN); SetTextColor(dc, sel ? RGB(255, 255, 255) : cSIDETXT); RECT tr{q.left + S(16), q.top, q.right, q.bottom}; DrawTextW(dc, ::tr(NAV[i].text).c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER); }
        SelectObject(dc, fB); SetTextColor(dc, gAdmin ? RGB(74, 222, 128) : RGB(251, 191, 36)); RECT a{S(20), r.bottom - S(60), S(SIDEW), r.bottom - S(40)}; DrawTextW(dc, tr(gAdmin ? L"● Administrador" : L"● Sem privilégios de admin").c_str(), -1, &a, DT_SINGLELINE);
        { std::wstring lg = tr(L"Idioma:") + L" "; for (auto& g : i18n::LANGS) if (i18n::st().code == g.code) lg += g.native; lg += L"  \u25BE"; SelectObject(dc, fB); SetTextColor(dc, RGB(147, 197, 253)); RECT lr = langRect(r); DrawTextW(dc, lg.c_str(), -1, &lr, DT_SINGLELINE | DT_VCENTER); }
        SelectObject(dc, fS); SetTextColor(dc, cSIDEMUT); RECT a2{S(20), r.bottom - S(38), S(SIDEW), r.bottom - S(16)}; DrawTextW(dc, tr(L"A leitura nunca grava na origem.").c_str(), -1, &a2, DT_SINGLELINE); DeleteObject(b); EndPaint(h, &ps); return 0; }
    case WM_MOUSEMOVE: { TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0}; TrackMouseEvent(&te); POINT pt{(short)LOWORD(l), (short)HIWORD(l)}; int hv = -1; for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page >= 0 && PtInRect(&q, pt)) hv = (int)i; } if (hv != hoverNav) { hoverNav = hv; RECT sb{0, 0, S(SIDEW), 5000}; InvalidateRect(h, &sb, FALSE); } SetCursor(LoadCursor(0, hv >= 0 ? IDC_HAND : IDC_ARROW)); return 0; }
    case WM_MOUSELEAVE: hoverNav = -1; { RECT sb{0, 0, S(SIDEW), 5000}; InvalidateRect(h, &sb, FALSE); } return 0;
    case WM_LBUTTONDOWN: { POINT pt{(short)LOWORD(l), (short)HIWORD(l)}; RECT cr; GetClientRect(h, &cr); RECT lr = langRect(cr);
        if (PtInRect(&lr, pt)) { HMENU mn = CreatePopupMenu(); int k = 1; for (auto& g : i18n::LANGS) AppendMenuW(mn, MF_STRING | (i18n::st().code == g.code ? MF_CHECKED : 0), k++, g.native); POINT sp{lr.left, lr.top}; ClientToScreen(h, &sp);
            int c = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_BOTTOMALIGN, sp.x, sp.y, 0, h, 0); DestroyMenu(mn);
            if (c > 0 && i18n::LANGS[c - 1].code != i18n::st().code) { i18n::store(i18n::LANGS[c - 1].code); wchar_t ex[MAX_PATH]; GetModuleFileNameW(0, ex, MAX_PATH); if (busy) ctl.cancel = true; ShellExecuteW(0, L"open", ex, 0, 0, SW_SHOWNORMAL); DestroyWindow(h); } return 0; } for (size_t i = 0; i < NNAV; i++) { RECT q = navRect(i); if (NAV[i].page >= 0 && PtInRect(&q, pt)) { showPage(NAV[i].page); break; } } return 0; }
    case WM_TIMER: if (w == 1) { KillTimer(h, 1); applyFilter(); } else if (w == 2) {
        static const wchar_t* names[] = {L"files", L"optical", L"vrepair", L"fixfiles", L"disks", L"lost", L"sector", L"browse", L"clone", L"conv", L"partitioner", L"clean", L"dups", L"tools", L"health", L"rescue", L"usb", L"phone"}; if (shotStep > 0 && shotStep <= NPG) savePrintWindow(shotDir + L"\\" + names[shotStep - 1] + L".bmp");
        if (shotStep >= NPG) { KillTimer(h, 2); DestroyWindow(h); return 0; } showPage(shotStep++); } return 0;
    case WM_FN: { std::unique_ptr<std::function<void()>> f((std::function<void()>*)l); (*f)(); return 0; }
    case WM_CLOSE: if (busy) ctl.cancel = true; DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmdline, int show) {
    hInst = hi; i18n::init(); pe::Model::trfn = [](const std::string& s) { return tr(s); }; INITCOMMONCONTROLSEX ic{sizeof ic, ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic); CoInitialize(0); gAdmin = is_admin();
    HDC sdc = GetDC(0); K = GetDeviceCaps(sdc, LOGPIXELSX) / 96.0; ReleaseDC(0, sdc); fN = mkfont(9, false); fB = mkfont(9, true); fT = mkfont(18, true); fS = mkfont(8, true); fH = mkfont(11, true); brBG = CreateSolidBrush(cBG); brCard = CreateSolidBrush(cCARD);
    hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 64, 64, 0);
    std::wstring cl = cmdline ? cmdline : L""; size_t sp = cl.find(L"--shot "); if (sp != std::wstring::npos) { shotMode = true; shotDir = cl.substr(sp + 7); }
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = mainProc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = 0; wc.lpszClassName = L"RcMain"; wc.hIcon = hIcon; wc.hIconSm = hIcon; RegisterClassExW(&wc);
    wc.lpfnWndProc = pageProc; wc.lpszClassName = L"RcPage"; wc.hIcon = 0; wc.hIconSm = 0; RegisterClassExW(&wc); wc.lpfnWndProc = barProc; wc.lpszClassName = L"RcBar"; RegisterClassExW(&wc); wc.lpfnWndProc = prevProc; wc.lpszClassName = L"RcPrev"; RegisterClassExW(&wc); wc.lpfnWndProc = pmapProc; wc.lpszClassName = L"RcPmap"; RegisterClassExW(&wc); wc.lpfnWndProc = prevProc; registerStorageClasses(hi);
    hMain = CreateWindowExW(0, L"RcMain", APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(1320), S(920), 0, 0, hi, 0);
    for (int i = 0; i < NPG; i++) { pg[i].hw = CreateWindowExW(0, L"RcPage", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 100, 100, hMain, 0, hi, 0); SetWindowLongPtrW(pg[i].hw, GWLP_USERDATA, i); }
    buildFiles(); buildDisks(); buildLost(); buildSector(); buildBrowse(); buildClone(); buildConv(); buildVRepair(); buildFixFiles(); buildOptical(); buildPart(); buildClean(); buildDups(); buildTools(); buildHealth(); buildRescue(); buildUsb(); buildPhone(); tModeChanged(); refreshSources(); layoutAll(); showPage(PG_FILES); refreshDisks();
    ShowWindow(hMain, shotMode ? SW_SHOWNORMAL : show); UpdateWindow(hMain); if (shotMode) SetTimer(hMain, 2, 1500, 0);
    MSG msg; while (GetMessage(&msg, 0, 0, 0)) { if (!IsDialogMessage(hMain, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); } } return 0;
}
