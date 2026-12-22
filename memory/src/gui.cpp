// WhiteHats Memory — searches values in a process's memory, narrows them down on each change and edits the address found.
#include "memscan.h"

#define APP_NAME L"WhiteHats Memory"
#define APP_SHORT L"Memory"
#define APP_FOOTER L"Know what you are doing!"

enum { PG_SCAN, NPG };
#include "ui.h"

enum { Z_PROC = 100, Z_REFRESH, Z_TYPE, Z_CMP, Z_VALUE, Z_ALIGN, Z_FIRST, Z_NEXT, Z_NEW, Z_STOP, Z_PROG, Z_FOUND, Z_ADD, Z_SAVED, Z_NEWVAL, Z_WRITE, Z_FREEZE, Z_REMOVE };
static HWND zProc, zType, zCmp, zValue, zAlign, zFound, zSaved, zNewVal, zStatus, zProg;
static std::vector<ms::Proc> procs; static ms::Scanner sc; static Control zctl; static bool zBusy = false;
struct Saved { u64 addr; ms::Type type; size_t len; bool frozen; Bytes value; };
static std::vector<Saved> saved; static const size_t SHOW = 1000;

static std::string hexAddr(u64 a) { char b[20]; snprintf(b, sizeof b, "%012llX", (unsigned long long)a); return b; }
static void zBusySet(bool b) {
    zBusy = b; for (int id : {Z_PROC, Z_REFRESH, Z_NEW, Z_ADD, Z_WRITE}) EnableWindow(ctl_(PG_SCAN, id), !b);
    EnableWindow(ctl_(PG_SCAN, Z_FIRST), !b && !sc.scanned); EnableWindow(ctl_(PG_SCAN, Z_NEXT), !b && sc.scanned); EnableWindow(zType, !b && !sc.scanned); EnableWindow(zAlign, !b && !sc.scanned);
    EnableWindow(ctl_(PG_SCAN, Z_STOP), b); InvalidateRect(ctl_(PG_SCAN, Z_FIRST), 0, TRUE);
}
static void zRefreshProcs() {
    DWORD keep = sc.pid; procs = ms::list_processes(); SendMessage(zProc, CB_RESETCONTENT, 0, 0); int sel = -1;
    for (size_t i = 0; i < procs.size(); i++) { auto& p = procs[i]; std::wstring s = W(p.name + "  (PID " + std::to_string(p.pid) + ", " + fmt_size(p.mem) + ")" + (p.title.empty() ? "" : "  — " + p.title)); SendMessageW(zProc, CB_ADDSTRING, 0, (LPARAM)s.c_str()); if (p.pid == keep) sel = (int)i; }
    SendMessage(zProc, CB_SETCURSEL, sel, 0);
}
static void zFill() {
    ListView_DeleteAllItems(zFound);
    for (size_t i = 0; i < sc.hits.size() && i < SHOW; i++) { std::string now; bool ok = sc.current(sc.hits[i].addr, now, sc.len); lvAdd(zFound, {hexAddr(sc.hits[i].addr), ok ? now : "?", ms::decode(sc.type, (const u8*)&sc.hits[i].value, std::min<size_t>(sc.len, 8))}); }
}
static void zSavedFill() {
    int sel = lvSel(zSaved); ListView_DeleteAllItems(zSaved);
    for (auto& s : saved) { std::vector<u8> b(s.len); bool ok = sc.read(s.addr, b.data(), s.len) == s.len; lvAdd(zSaved, {hexAddr(s.addr), tr(ms::TYPE_NAMES[s.type]), ok ? ms::decode(s.type, b.data(), s.len) : "?", s.frozen ? tr("frozen") : ""}); }
    if (sel >= 0) ListView_SetItemState(zSaved, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}
static void zNewSearch() { sc.reset(); ListView_DeleteAllItems(zFound); SendMessage(zProg, PBM_SETPOS, 0, 0); setText(zStatus, "Type the value shown in the program and click “First scan”."); zBusySet(false); }
static void zPick() {
    int i = cursel(zProc); if (i < 0 || i >= (int)procs.size()) return;
    ms::Proc p = procs[i]; if (p.pid == sc.pid) return;
    saved.clear(); ListView_DeleteAllItems(zSaved);
    if (ms::is_critical(p.name)) { sc.close(); SendMessage(zProc, CB_SETCURSEL, -1, 0); zNewSearch(); warn("This is a Windows system process. Changing its memory crashes the computer, so the program will not open it.", "WhiteHats Memory"); return; }
    std::string err; if (!sc.open(p.pid, err)) warn(err, "WhiteHats Memory");
    zNewSearch();
}
static bool zReady() {
    if (!sc.h) { info("Choose a process.", "WhiteHats Memory"); return false; }
    if (!sc.alive()) { warn("The process has ended. Refresh the list and choose again.", "WhiteHats Memory"); return false; }
    return true;
}
static void zSearch(bool isFirst) {
    if (zBusy || !zReady()) return;
    static const ms::Cmp FIRST[] = {ms::C_EXACT, ms::C_UNKNOWN, ms::C_EXACT, ms::C_EXACT, ms::C_EXACT, ms::C_EXACT};
    int ci = std::max(0, cursel(zCmp)); ms::Cmp mode = isFirst ? FIRST[ci] : (ms::Cmp)ci;
    ms::Type t = isFirst ? (ms::Type)std::max(0, cursel(zType)) : sc.type;
    if (isFirst && ci >= 2) { info("For the first scan use “Exact value” or “Unknown value”.", "WhiteHats Memory"); return; }
    if (!isFirst && mode == ms::C_UNKNOWN) { info("“Unknown value” only applies to the first scan.", "WhiteHats Memory"); return; }
    Bytes needle; if (mode == ms::C_EXACT && !ms::encode(t, text(zValue), needle)) { info("That value does not fit the chosen type.", "WhiteHats Memory"); return; }
    if (isFirst && mode == ms::C_UNKNOWN && !ms::type_size(t)) { info("For text you must enter the value.", "WhiteHats Memory"); return; }
    if (!isFirst && mode == ms::C_EXACT && needle.size() != sc.len) { info("The next scan text must have the same length as the first.", "WhiteHats Memory"); return; }
    bool aligned = checked(zAlign);
    zctl = Control(); zctl.hook = [](u64 a, u64 tot, const std::string& m) { postFn([=] { SendMessage(zProg, PBM_SETPOS, tot ? (WPARAM)(100 * a / tot) : 0, 0); setText(zStatus, m); }); };
    zBusySet(true); ListView_DeleteAllItems(zFound);
    thread([isFirst, t, mode, needle, aligned] {
        bool ok = false; std::string err;
        try { ok = isFirst ? sc.first(t, mode, needle, aligned, zctl) : sc.next(mode, needle, zctl); } catch (std::bad_alloc&) { err = "Not enough memory to keep the results. Use “Exact value” or a larger type."; sc.reset(); }
        postFn([ok, err] { SendMessage(zProg, PBM_SETPOS, 0, 0); zBusySet(false); zFill();
            std::string s = std::to_string(sc.hits.size()) + " addresses found";
            if (sc.hits.size() > SHOW) s += " (showing the " + std::to_string(SHOW) + " first ones; filter more)";
            if (sc.truncated) s += ". Too many results: the list was cut. Prefer a less common value.";
            if (!ok) s += " (cancelled)";
            setText(zStatus, err.empty() ? s : err); });
    });
}
static void zAdd() {
    for (int i = ListView_GetNextItem(zFound, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(zFound, i, LVNI_SELECTED)) {
        if (i >= (int)sc.hits.size()) break; u64 a = sc.hits[i].addr; bool dup = false; for (auto& s : saved) dup |= s.addr == a;
        if (!dup) saved.push_back({a, sc.type, sc.len, false, Bytes()});
    }
    zSavedFill();
}
static void zWrite(bool freeze) {
    if (!zReady()) return; int i = lvSel(zSaved); if (i < 0 || i >= (int)saved.size()) { info("Select an address in the list below.", "WhiteHats Memory"); return; }
    Saved& s = saved[i];
    if (freeze && s.frozen) { s.frozen = false; zSavedFill(); return; }
    Bytes v; std::string txt = text(zNewVal);
    if (freeze && trim_s(txt).empty()) { std::vector<u8> b(s.len); if (sc.read(s.addr, b.data(), s.len) != s.len) return; v.assign(b.begin(), b.end()); }
    else if (!ms::encode(s.type, txt, v)) { info("Type the new value in the field beside.", "WhiteHats Memory"); return; }
    if (v.size() > s.len) { warn("The new text is longer than the original and may corrupt the program. Use one of the same length or shorter.", "WhiteHats Memory"); return; }
    if (!sc.write(s.addr, v)) { warn("Could not write to that address. It may no longer exist.", "WhiteHats Memory"); return; }
    s.value = v; if (freeze) s.frozen = true; else if (s.frozen) s.value = v; zSavedFill();
}
static void buildScan() {
    int p = PG_SCAN; building = p; pg[p].title = L"Process memory"; pg[p].sub = L"WARNING: changing memory can crash the program, corrupt data or break the rules of games and services. Use it only on what is yours and if you know what you are doing.";
    mkLbl(L"Process:"); zProc = mkCombo(Z_PROC); mkBtn(L"↻ Refresh", Z_REFRESH);
    mkLbl(L"Type:"); zType = mkCombo(Z_TYPE); for (auto s : ms::TYPE_NAMES) comboAdd(zType, s); SendMessage(zType, CB_SETCURSEL, ms::T_I32, 0);
    mkLbl(L"Scan:"); zCmp = mkCombo(Z_CMP); for (auto s : {"Exact value", "Unknown value", "Changed", "Unchanged", "Increased", "Decreased"}) comboAdd(zCmp, s); SendMessage(zCmp, CB_SETCURSEL, 0, 0);
    mkLbl(L"Value:"); zValue = mkEdit(Z_VALUE); zAlign = mkCheck(L"aligned addresses only (faster)", Z_ALIGN, true);
    mkBtn(L"First scan", Z_FIRST, 1); mkBtn(L"Next scan", Z_NEXT); mkBtn(L"New scan", Z_NEW); mkBtn(L"Stop", Z_STOP); zProg = mk(PROGRESS_CLASSW, L"", 0, Z_PROG); zStatus = mkLbl(L"Choose a process.", cMUTED);
    zFound = mkList(Z_FOUND); lvInit(zFound, {{L"Address", 140}, {L"Current value", 180}, {L"At last scan", 180}}); mkBtn(L"Keep selected ↓", Z_ADD);
    zSaved = mkList(Z_SAVED); lvInit(zSaved, {{L"Address", 140}, {L"Type", 140}, {L"Current value", 180}, {L"Status", 110}});
    mkLbl(L"New value:"); zNewVal = mkEdit(Z_NEWVAL); mkBtn(L"Change value", Z_WRITE, 2); mkBtn(L"Freeze / release", Z_FREEZE); mkBtn(L"Remove from list", Z_REMOVE);
    pg[p].layout = [](int w, int h) { const int P = PG_SCAN; pg[P].cards.clear(); auto& k = pg[P].kids;
        card(P, 24, 90, w - 48, 74, L""); card(P, 24, 172, w - 48, 150, L"Search", L"1"); int rest = h - 330 - 12, top = rest * 55 / 100, bot = rest - top - 8; card(P, 24, 330, w - 48, top, L"Results", L"2"); card(P, 24, 338 + top, w - 48, bot, L"Saved addresses", L"3");
        at(k[0], 38, 118, 70, 20); atc(zProc, 110, 114, w - 110 - 180); at(ctl_(P, Z_REFRESH), w - 24 - 14 - 110, 113, 110, 26);
        at(k[3], 38, 214, 36, 20); atc(zType, 80, 210, 160); at(k[5], 254, 214, 46, 20); atc(zCmp, 304, 210, 170); at(k[7], 488, 214, 46, 20); at(zValue, 538, 210, std::max(100, w - 538 - 38), 24);
        at(ctl_(P, Z_FIRST), 38, 246, 150, 32); at(ctl_(P, Z_NEXT), 196, 246, 140, 32); at(ctl_(P, Z_NEW), 344, 246, 110, 32); at(ctl_(P, Z_STOP), 462, 246, 80, 32); at(zAlign, 556, 251, w - 556 - 38, 22);
        at(zProg, 38, 288, 260, 14); at(zStatus, 310, 286, w - 310 - 38, 30);
        at(zFound, 38, 368, w - 76, std::max(40, top - 82)); at(ctl_(P, Z_ADD), 38, 330 + top - 38, 220, 28);
        int y = 338 + top; at(zSaved, 38, y + 38, w - 76, std::max(30, bot - 38 - 46)); int by = y + bot - 40; at(k[k.size() - 5], 38, by + 5, 80, 20); at(zNewVal, 122, by + 2, 200, 24); at(ctl_(P, Z_WRITE), 332, by, 140, 30); at(ctl_(P, Z_FREEZE), 480, by, 160, 30); at(ctl_(P, Z_REMOVE), 648, by, 150, 30); };
    pg[p].cmd = [](int id, int ev) {
        if (id == Z_REFRESH) zRefreshProcs(); else if (id == Z_PROC && ev == CBN_SELCHANGE) zPick(); else if (id == Z_FIRST) zSearch(true); else if (id == Z_NEXT) zSearch(false);
        else if (id == Z_NEW) zNewSearch(); else if (id == Z_STOP) zctl.cancel = true; else if (id == Z_ADD) zAdd(); else if (id == Z_WRITE) zWrite(false); else if (id == Z_FREEZE) zWrite(true);
        else if (id == Z_REMOVE) { int i = lvSel(zSaved); if (i >= 0 && i < (int)saved.size()) { saved.erase(saved.begin() + i); zSavedFill(); } } };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom == Z_FOUND && n->code == NM_DBLCLK && !zBusy) zAdd(); return 0; };
}

// mandatory warning: the program closes unless you agree
static bool zAgree() {
    return confirmDialog("Warning: only touch this if you know what you are doing",
        "WhiteHats Memory reads and changes the memory of running programs.\r\n\r\n"
        "• A wrong value can crash the program, lose unsaved work or corrupt files and saved games.\r\n"
        "• Online games and protected services treat this as cheating and may ban the account.\r\n"
        "• Use it only on your own programs, or ones you are authorized to analyze.\r\n\r\n"
        "Save anything open before continuing.", L"I UNDERSTAND", "Continue");
}

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"WARNING: ADVANCED", -1}, {L"Process memory", PG_SCAN}};
static const wchar_t* PAGE_NAMES[] = {L"memory"};
static void appInit(HINSTANCE) { buildScan(); zRefreshProcs(); zNewSearch(); }
static void appStart() { SetTimer(hMain, 3, 500, 0); PostMessage(hMain, WM_TIMER, 4, 0); }
static void appPageShown(int) {}
static void appTimer(WPARAM w) {
    static bool asked = false;
    if (w == 4 && !asked) { asked = true; if (!shotMode && !zAgree()) DestroyWindow(hMain); }
    if (w != 3 || zBusy || !sc.h) return;
    bool froze = false; for (auto& s : saved) if (s.frozen) { sc.write(s.addr, s.value); froze = true; }
    (void)froze;
    // only the value column is updated, so the selection is kept and nothing flickers
    for (size_t i = 0; i < saved.size() && (int)i < ListView_GetItemCount(zSaved); i++) { auto& s = saved[i]; std::vector<u8> b(s.len); std::wstring t = sc.read(s.addr, b.data(), s.len) == s.len ? W(ms::decode(s.type, b.data(), s.len)) : L"?"; ListView_SetItemText(zSaved, (int)i, 2, (LPWSTR)t.c_str()); }
}
static void appCancel() { zctl.cancel = true; }
#include "ui_main.h"
