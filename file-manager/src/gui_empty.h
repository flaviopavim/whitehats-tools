#pragma once
// "Empty folders" page: finds, lists, and removes only what is still empty.
#include "fileman.h"

enum { E_FOLDER = 1900, E_PICK, E_JUNK, E_RUN, E_STOP, E_LIST, E_DEL, E_ALL, E_NONE, E_OPEN };
static HWND eFolder, eJunk, eList, eSum; static std::vector<std::string> eDirs; static bool eJunkUsed = false, eBusy = false; static Control ectl;
static void eBusySet(bool b) { eBusy = b; for (int id : {E_RUN, E_DEL, E_PICK}) EnableWindow(ctl_(PG_EMPTY, id), !b); EnableWindow(ctl_(PG_EMPTY, E_STOP), b); }
static void eScan() {
    if (eBusy) return; std::string d = trim_s(text(eFolder));
    if (d.empty() || !fsys::is_directory(fsys::u8path(d))) { warn("Choose a valid folder."); return; }
    eJunkUsed = checked(eJunk); bool junk = eJunkUsed; ectl = Control(); eDirs.clear(); ListView_DeleteAllItems(eList); eBusySet(true); setText(eSum, "Analyzing…");
    thread([d, junk] { auto v = fm::find_empty_dirs(fsys::u8path(d), ectl, junk); bool c = ectl.cancel;
        postFn([v, c] { eDirs = v; for (auto& e : eDirs) lvAdd(eList, {e}); for (size_t i = 0; i < eDirs.size(); i++) ListView_SetCheckState(eList, (int)i, TRUE); eBusySet(false); setText(eSum, std::to_string(eDirs.size()) + " empty folders" + (c ? " (cancelled)" : "")); }); });
}
static void eRemove() {
    if (eBusy) return; std::vector<std::string> sel; for (int i = 0; i < (int)eDirs.size(); i++) if (ListView_GetCheckState(eList, i)) sel.push_back(eDirs[i]);
    if (sel.empty()) { info("Nothing checked.", "Empty folders"); return; }
    std::string prev; for (size_t k = 0; k < sel.size() && k < 80; k++) prev += sel[k] + "\r\n"; if (sel.size() > 80) prev += "… and " + std::to_string(sel.size() - 80) + "\r\n";
    if (!confirmDialog("Delete " + std::to_string(sel.size()) + " empty folder(s)", prev, L"DELETE", "Delete")) return;
    int ok = 0; for (auto& s : sel) if (fm::remove_empty_dir(fsys::u8path(s), eJunkUsed)) ok++;   // eDirs comes ordered from the deepest to the shallowest
    ListView_DeleteAllItems(eList); eDirs.clear(); int fail = (int)sel.size() - ok;
    setText(eSum, std::to_string(ok) + " folder(s) removed." + (fail ? " " + std::to_string(fail) + " folder(s) could not be removed (no longer empty or in use)." : ""));
}
static void buildEmpty() {
    int p = PG_EMPTY; building = p; pg[p].title = L"Empty folders"; pg[p].sub = L"Finds folders with no files, including those that only hold other empty folders. You review the list before deleting.";
    HWND l = mkLbl(L"Folder:"); (void)l; eFolder = mkEdit(E_FOLDER); mkBtn(L"Browse…", E_PICK); eJunk = mkCheck(L"treat as empty a folder that only has Thumbs.db, desktop.ini or .DS_Store", E_JUNK);
    mkBtn(L"Find empty folders", E_RUN, 1); mkBtn(L"Stop", E_STOP); EnableWindow(ctl_(p, E_STOP), FALSE);
    eList = mkList(E_LIST); lvInit(eList, {{L"Folder", 700}}); lvChecks(eList);
    mkBtn(L"Delete checked folders", E_DEL, 2); mkBtn(L"Check all", E_ALL); mkBtn(L"Uncheck", E_NONE); mkBtn(L"Show in folder", E_OPEN); eSum = mkLbl(L"", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(eFolder, (std::wstring(home) + L"\\Downloads").c_str());
    pg[p].layout = [](int w, int h) { const int P = PG_EMPTY; pg[P].cards.clear(); card(P, 24, 78, w - 48, 152, L"Where to search", L"1"); card(P, 24, 238, w - 48, h - 250, L"Folders found", L"2");
        at(pg[P].kids[0], 38, 120, 50, 20); at(eFolder, 96, 116, w - 96 - 150, 24); at(ctl_(P, E_PICK), w - 24 - 14 - 100, 115, 100, 26); at(eJunk, 96, 148, w - 96 - 40, 22);
        at(ctl_(P, E_RUN), 38, 182, 220, 32); at(ctl_(P, E_STOP), 266, 182, 80, 32);
        at(eList, 38, 274, w - 76, std::max(80, h - 274 - 100)); int by = h - 90; at(ctl_(P, E_DEL), 38, by, 220, 30); at(ctl_(P, E_ALL), 266, by, 110, 30); at(ctl_(P, E_NONE), 384, by, 100, 30); at(ctl_(P, E_OPEN), 492, by, 110, 30); at(eSum, 38, h - 50, w - 76, 36); };
    pg[p].cmd = [](int id, int ev) {
        if (id == E_PICK) { std::string d = pickFolder(L"Folder"); if (!d.empty()) setText(eFolder, d); }
        else if (id == E_RUN) eScan(); else if (id == E_STOP) ectl.cancel = true; else if (id == E_DEL) eRemove();
        else if (id == E_ALL || id == E_NONE) { for (int i = 0; i < (int)eDirs.size(); i++) ListView_SetCheckState(eList, i, id == E_ALL); }
        else if (id == E_OPEN) { int i = lvSel(eList); if (i >= 0 && i < (int)eDirs.size()) ShellExecuteW(0, L"open", W(eDirs[i]).c_str(), 0, 0, SW_SHOWNORMAL); }
        (void)ev; };
}
