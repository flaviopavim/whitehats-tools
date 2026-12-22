#pragma once
// Cleanup, duplicates and file tools pages.
#include "fileman.h"
#include "similar.h"

// ================================================================== file management: cleanup, duplicates, tools
static void lvChecks(HWND l) { ListView_SetExtendedListViewStyleEx(l, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES); }
static std::string fmtDate(i64 t) { return t ? fmt_time(t) : ""; }
// ---- temporary files cleanup
enum { C_LIST = 700, C_ANALYZE, C_CLEAN, C_PROG, C_INFO, C_ALLB };
static HWND cList, cAnalyze, cClean, cProg, cInfo, cStatus; static std::vector<fm::CleanCat> cCats; static Control cctl; static bool cBusy = false;
static void cFill() {
    ListView_DeleteAllItems(cList);
    for (auto& c : cCats) { int i = lvAddT(cList, {c.name, c.id == "recycle" || !c.roots.empty() ? (c.bytes || c.files ? fmt_size(c.bytes) : "—") : "(not found)", c.files ? std::to_string(c.files) : "", c.admin && !gAdmin ? "needs administrator" : ""}); ListView_SetCheckState(cList, i, c.def && (!c.admin || gAdmin) && (c.id == "recycle" || !c.roots.empty())); }
}
static void cSetBusy(bool b) { cBusy = b; EnableWindow(cAnalyze, !b); EnableWindow(cClean, !b); }
static void buildClean() {
    int p = PG_CLEAN; building = p; pg[p].title = L"Temp file cleanup"; pg[p].sub = L"Free up space by deleting disposable files: temporary files, caches, error reports and the Recycle Bin. See how much each item uses before cleaning.";
    cList = mkList(C_LIST); lvInit(cList, {{L"Category", 330}, {L"Size", 110}, {L"Files", 90}, {L"Note", 220}}, {1, 2}); lvChecks(cList);
    cAnalyze = mkBtn(L"Analyze", C_ANALYZE); cClean = mkBtn(L"Clean selected", C_CLEAN, 1); cProg = mk(PROGRESS_CLASSW, L"", 0, C_PROG); cInfo = mkInfo(C_INFO); cStatus = mkLbl(L"Click “Analyze” to calculate the space.", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_CLEAN; pg[P].cards.clear(); card(P, 24, 78, w - 48, h - 90, L"Disposable files");
        at(cAnalyze, 38, 116, 130, 30); at(cClean, 176, 116, 190, 30); at(cProg, 380, 123, 300, 16); at(cList, 38, 158, w - 76, std::max(80, h - 158 - 110)); at(cInfo, 38, h - 100, w - 76, 52); at(cStatus, 38, h - 42, w - 76, 20); };
    pg[p].cmd = [](int id, int) {
        if (id == C_ANALYZE && !cBusy) { cctl = Control(); cSetBusy(true); setText(cStatus, "Analyzing…"); cctl.hook = [](u64, u64, const std::string&) {};
            thread([] { auto cats = fm::clean_categories(); int n = 0; for (auto& c : cats) { fm::clean_measure(c, cctl); n++; postFn([n, tot = cats.size()] { SendMessage(cProg, PBM_SETPOS, 100 * n / tot, 0); }); }
                postFn([cats] { cCats = cats; cFill(); cSetBusy(false); SendMessage(cProg, PBM_SETPOS, 0, 0); u64 t = 0; for (auto& c : cCats) t += c.bytes; setText(cStatus, "Total found: " + fmt_size(t)); }); }); }
        else if (id == C_CLEAN && !cBusy) { if (cCats.empty()) { info("Click “Analyze” first.", "Cleanup"); return; } std::vector<int> sel; u64 tot = 0; for (size_t i = 0; i < cCats.size(); i++) if (ListView_GetCheckState(cList, (int)i)) { sel.push_back((int)i); tot += cCats[i].bytes; }
            if (sel.empty()) { info("Check at least one category.", "Cleanup"); return; } bool rb = false; for (int i : sel) if (cCats[i].id == "recycle") rb = true;
            if (!ask("Delete " + fmt_size(tot) + " in " + std::to_string(sel.size()) + " category(ies)?" + (rb ? "\n\nThe Recycle Bin will be emptied permanently." : "") + "\n\nFiles in use will be skipped.", "Clean")) return;
            cctl = Control(); cSetBusy(true); setText(cStatus, "Cleaning…"); auto cats = cCats; thread([sel, cats]() mutable { fm::CleanResult all; std::string rep; int n = 0;
                for (int i : sel) { auto r = fm::clean_run(cats[i], cctl); all.freed += r.freed; all.files += r.files; all.failed += r.failed; rep += cats[i].name + ": " + fmt_size(r.freed) + (r.failed ? " (" + std::to_string(r.failed) + " in use/skipped)" : "") + "\r\n"; n++; postFn([n, k = sel.size()] { SendMessage(cProg, PBM_SETPOS, 100 * n / k, 0); }); }
                postFn([all, rep] { cSetBusy(false); SendMessage(cProg, PBM_SETPOS, 0, 0); setText(cInfo, rep); setText(cStatus, "Freed: " + fmt_size(all.freed) + " in " + std::to_string(all.files) + " files."); info("Freed " + fmt_size(all.freed) + ".\n" + std::to_string(all.failed) + " file(s) were in use and were skipped.", "Cleanup complete"); }); }); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom == C_LIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) { int i = lvSel(cList); if (i >= 0 && i < (int)cCats.size()) { auto& c = cCats[i]; std::string t = c.desc + "\r\n"; for (auto& r : c.roots) t += r.u8string() + "\r\n"; setText(cInfo, t); } } return 0; };
}
// ---- shared filter bar (duplicates and tools)
struct FBar { HWND type, exts, extMode, name, minS, maxS, date, excl, lbl[7]; };
static const u64 MINSZ[] = {0, 1024, 100 * 1024, MB, 10 * MB, 100 * MB, 500 * MB, 1024 * MB}, MAXSZ[] = {0, 100 * 1024, MB, 10 * MB, 100 * MB, 1024 * MB};
static FBar mkFBar() {
    FBar f{}; f.lbl[0] = mkLbl(L"Type:"); f.type = mkCombo(0); for (auto s : {"All types", "Images", "Videos", "Documents", "Audio", "Archives", "Programs"}) comboAdd(f.type, s); SendMessage(f.type, CB_SETCURSEL, 0, 0);
    f.lbl[1] = mkLbl(L"Extensions:"); f.exts = mkEdit(0); f.extMode = mkCombo(0); comboAdd(f.extMode, "only these"); comboAdd(f.extMode, "all except these"); SendMessage(f.extMode, CB_SETCURSEL, 0, 0);
    f.lbl[2] = mkLbl(L"Name contains:"); f.name = mkEdit(0);
    f.lbl[3] = mkLbl(L"Size from:"); f.minS = mkCombo(0); for (auto s : {"any", "1 KB", "100 KB", "1 MB", "10 MB", "100 MB", "500 MB", "1 GB"}) comboAdd(f.minS, s); SendMessage(f.minS, CB_SETCURSEL, 0, 0);
    f.lbl[4] = mkLbl(L"to:"); f.maxS = mkCombo(0); for (auto s : {"no limit", "100 KB", "1 MB", "10 MB", "100 MB", "1 GB"}) comboAdd(f.maxS, s); SendMessage(f.maxS, CB_SETCURSEL, 0, 0);
    f.lbl[5] = mkLbl(L"Date:"); f.date = mkCombo(0); for (auto s : {"any date", "untouched for 30+ days", "untouched for 6+ months", "untouched for 1+ year", "untouched for 2+ years", "untouched for 5+ years", "modified in the last 7 days", "modified in the last 30 days", "modified in the last year"}) comboAdd(f.date, s); SendMessage(f.date, CB_SETCURSEL, 0, 0);
    f.lbl[6] = mkLbl(L"Skip folders:"); f.excl = mkEdit(0); SendMessage(f.excl, EM_SETCUEBANNER, TRUE, (LPARAM)L"fragments separated by ; (e.g. backup;node_modules)"); return f;
}
static void layFBar(FBar& f, int x, int y, int w) {   // ocupa 2 linhas (68 px)
    int c1 = std::max(90, (w - 60) / 4); at(f.lbl[0], x, y + 4, 36, 20); atc(f.type, x + 38, y, 130); at(f.lbl[1], x + 180, y + 4, 70, 20); at(f.exts, x + 252, y, 150, 24); atc(f.extMode, x + 410, y, 140); at(f.lbl[2], x + 566, y + 4, 90, 20); at(f.name, x + 658, y, std::max(80, w - 658), 24); (void)c1;
    int y2 = y + 34; at(f.lbl[3], x, y2 + 4, 76, 20); atc(f.minS, x + 78, y2, 90); at(f.lbl[4], x + 178, y2 + 4, 30, 20); atc(f.maxS, x + 210, y2, 100); at(f.lbl[5], x + 326, y2 + 4, 40, 20); atc(f.date, x + 368, y2, 210); at(f.lbl[6], x + 590, y2 + 4, 90, 20); at(f.excl, x + 682, y2, std::max(80, w - 682), 24);
}
static void layFBarGrid(FBar& f, HWND modeLbl, int x, int y, int w) {   // 2 rows × 4 columns, label above the field (98 px tall)
    int g = 12, cw = (w - 3 * g) / 4; auto cx = [&](int i) { return x + i * (cw + g); }; int y2 = y + 54;
    setText(f.lbl[3], "Minimum size"); setText(f.lbl[4], "Maximum size"); setText(f.lbl[1], "Extensions"); setText(f.lbl[0], "Type"); setText(f.lbl[2], "Name contains"); setText(f.lbl[5], "Date"); setText(f.lbl[6], "Ignore folders");
    at(f.lbl[0], cx(0), y, cw, 16); atc(f.type, cx(0), y + 18, cw); at(f.lbl[1], cx(1), y, cw, 16); at(f.exts, cx(1), y + 18, cw, 24); at(modeLbl, cx(2), y, cw, 16); atc(f.extMode, cx(2), y + 18, cw); at(f.lbl[2], cx(3), y, cw, 16); at(f.name, cx(3), y + 18, cw, 24);
    at(f.lbl[3], cx(0), y2, cw, 16); atc(f.minS, cx(0), y2 + 18, cw); at(f.lbl[4], cx(1), y2, cw, 16); atc(f.maxS, cx(1), y2 + 18, cw); at(f.lbl[5], cx(2), y2, cw, 16); atc(f.date, cx(2), y2 + 18, cw); at(f.lbl[6], cx(3), y2, cw, 16); at(f.excl, cx(3), y2 + 18, cw, 24);
}
static fm::Filter readFBar(FBar& f) {
    fm::Filter r; int t = cursel(f.type); static const char* keys[] = {"", "images", "videos", "documents", "audio", "archives"};
    if (t >= 1 && t <= 5) { auto g = group_exts(keys[t]); r.exts.insert(g.begin(), g.end()); } else if (t == 6) for (auto e : {"exe", "msi", "dll", "bat", "ps1", "apk", "com", "scr"}) r.exts.insert(e);
    auto ex = split_exts(text(f.exts)); r.exts.insert(ex.begin(), ex.end()); r.invert = cursel(f.extMode) == 1 && !ex.empty() && t == 0; r.nameHas = trim_s(text(f.name));
    r.minSize = MINSZ[std::max(0, cursel(f.minS))]; r.maxSize = MAXSZ[std::max(0, cursel(f.maxS))]; r.excludes = fm::split_list(text(f.excl));
    i64 now = (i64)time(nullptr), day = 86400; switch (cursel(f.date)) { case 1: r.modBefore = now - 30 * day; break; case 2: r.modBefore = now - 182 * day; break; case 3: r.modBefore = now - 365 * day; break; case 4: r.modBefore = now - 730 * day; break; case 5: r.modBefore = now - 1825 * day; break;
        case 6: r.modAfter = now - 7 * day; break; case 7: r.modAfter = now - 30 * day; break; case 8: r.modAfter = now - 365 * day; break; } return r;
}
static std::string csvPath(const wchar_t* def) { return pickFile(true, L"CSV spreadsheet (*.csv)\0*.csv\0", L"csv"); (void)def; }

// ---- duplicados
enum { U_FOLDERS = 800, U_ADD, U_MODE, U_KEEP, U_PREFER, U_SCAN, U_STOP, U_PROG, U_LIST, U_APPLY, U_UNMARK, U_TRASH, U_OPEN, U_CSV, U_INFO, U_SIM, U_PREV };
static HWND uSim, uPrev; static HBITMAP uPrevBmp = nullptr; static std::string uPrevInfo;
static HWND uFolders, uMode, uKeep, uPrefer, uScan, uStop, uProg, uList, uSum, uInfo; static FBar uF; static std::vector<fm::DupGroup> uGroups; static std::vector<std::pair<int, int>> uRow; static Control uctl; static bool uBusyList = false;
static std::string baseName(const std::string& p) { auto a = p.find_last_of("\\/"); return a == std::string::npos ? p : p.substr(a + 1); }
static std::string dirName(const std::string& p) { auto a = p.find_last_of("\\/"); return a == std::string::npos ? "" : p.substr(0, a); }
static void uRefreshActions() {
    uBusyList = true; u64 fr = 0; size_t del = 0; for (size_t r = 0; r < uRow.size(); r++) { bool c = ListView_GetCheckState(uList, (int)r); ListView_SetItemText(uList, (int)r, 6, (LPWSTR)tr(c ? L"DELETE" : L"keep").c_str()); if (c) { del++; fr += uGroups[uRow[r].first].files[uRow[r].second].size; } }
    uBusyList = false; setText(uSum, std::to_string(uGroups.size()) + " groups · checked for the Recycle Bin: " + std::to_string(del) + " file(s) = " + fmt_size(fr) + " freed");
}
static void uFill() { ListView_DeleteAllItems(uList); uRow.clear(); uBusyList = true;
    for (size_t i = 0; i < uGroups.size(); i++) for (size_t j = 0; j < uGroups[i].files.size(); j++) { auto& f = uGroups[i].files[j]; lvAdd(uList, {std::to_string(i + 1), baseName(f.path), dirName(f.path), fmt_size(f.size), fmtDate(f.mtime), f.info, tr("keep")}); uRow.push_back({(int)i, (int)j}); } uBusyList = false; }
static void uApplyRule() { int st = cursel(uKeep); std::string pf = trim_s(text(uPrefer)); if ((st == 4 || st == 6) && pf.empty()) { warn("Enter the folder in the “Indicated folder” field."); return; } std::vector<size_t> keep; for (auto& g : uGroups) keep.push_back(fm::keep_index(g, st, pf)); uBusyList = true; for (size_t r = 0; r < uRow.size(); r++) ListView_SetCheckState(uList, (int)r, (int)keep[uRow[r].first] != uRow[r].second); uBusyList = false; uRefreshActions(); }
static HWND uModeLbl, tModeLbl;
static void buildDups() {
    int p = PG_DUPS; building = p; pg[p].title = L"Duplicate files"; pg[p].sub = L"Filter where and what to search, see matches grouped, and review exactly what will be deleted. Nothing is deleted permanently: it goes to the Recycle Bin.";
    mkLbl(L"Folders:"); uFolders = mkEdit(U_FOLDERS); mkBtn(L"Add…", U_ADD); uF = mkFBar(); uModeLbl = mkLbl(L"Extension mode");
    mkLbl(L"Compare by:"); uMode = mkCombo(U_MODE); for (auto s : {"identical content (SHA-256, safest)", "same name and size (fast)", "same name (different sizes)", "similar images (visual, any resolution)", "similar videos (duration + appearance, any resolution)"}) comboAdd(uMode, s); SendMessage(uMode, CB_SETCURSEL, 0, 0);
    mkLbl(L"Keep:"); uKeep = mkCombo(U_KEEP); for (auto s : {"the oldest", "the newest", "shortest path", "longest path", "the one in the indicated folder (deletes those outside it)", "the highest quality (resolution/size)", "the one outside the indicated folder (deletes those inside it)"}) comboAdd(uKeep, s); SendMessage(uKeep, CB_SETCURSEL, 0, 0);
    mkLbl(L"Indicated folder:"); uPrefer = mkEdit(U_PREFER); SendMessage(uPrefer, EM_SETCUEBANNER, TRUE, (LPARAM)L"folder or path fragment; several separated by ; (e.g. D:\\Backup)");
    uScan = mkBtn(L"Find duplicates", U_SCAN, 1); uStop = mkBtn(L"Stop", U_STOP); EnableWindow(uStop, FALSE); mkLbl(L"Similarity:"); uSim = mkCombo(U_SIM); for (auto s : {"very high (nearly identical)", "high", "medium", "low (more results)"}) comboAdd(uSim, s); SendMessage(uSim, CB_SETCURSEL, 1, 0); uProg = mk(PROGRESS_CLASSW, L"", 0, U_PROG);
    uPrev = mk(L"RcPrev", L"", 0, U_PREV); uList = mkList(U_LIST); lvInit(uList, {{L"Group", 44}, {L"File", 150}, {L"Folder", 150}, {L"Size", 70}, {L"Modified", 92}, {L"Resolution / quality", 150}, {L"Action", 64}}, {0, 3}); lvChecks(uList); uInfo = mkLbl(L"", cMUTED);
    mkBtn(L"Apply “Keep” rule", U_APPLY); mkBtn(L"Uncheck all", U_UNMARK); mkBtn(L"Review and move to Recycle Bin…", U_TRASH, 2); mkBtn(L"Show in folder", U_OPEN); mkBtn(L"Export CSV…", U_CSV); uSum = mkLbl(L"", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(uFolders, home);
    pg[p].layout = [](int w, int h) { const int P = PG_DUPS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 196, L"Where to search and filters", L"1"); card(P, 24, 282, w - 48, 138, L"How to compare and what to keep", L"2"); card(P, 24, 428, w - 48, h - 440, L"Matches — checked = goes to the Recycle Bin", L"3"); auto& k = pg[P].kids;
        int W = w - 76, g = 12, cw = (W - 3 * g) / 4; auto cx = [&](int i) { return 38 + i * (cw + g); };
        at(k[0], 38, 120, 54, 20); at(uFolders, 96, 116, W - 58 - 8 - 100, 24); at(ctl_(P, U_ADD), w - 24 - 14 - 100, 115, 100, 26); layFBarGrid(uF, uModeLbl, 38, 152, W);
        HWND lb[3] = {}; HWND sl = nullptr; { int n = 0; for (HWND c : pg[P].kids) { wchar_t t[64]; GetWindowTextW(c, t, 64); if (!wcscmp(t, tr(L"Compare by:").c_str()) || !wcscmp(t, tr(L"Keep:").c_str()) || !wcscmp(t, tr(L"Indicated folder:").c_str())) lb[n++ % 3] = c; if (!wcscmp(t, tr(L"Similarity:").c_str())) sl = c; } }
        int y = 320; int wide = cw * 2 + g; at(lb[0], cx(0), y, wide, 16); atc(uMode, cx(0), y + 18, wide); at(sl, cx(2), y, cw, 16); atc(uSim, cx(2), y + 18, cw); at(lb[1], cx(3), y, cw, 16); atc(uKeep, cx(3), y + 18, cw);
        at(lb[2], 38, y + 50, 120, 20); at(uPrefer, 160, y + 48, W - 122 - 330, 24); at(uScan, w - 24 - 14 - 320, y + 46, 170, 30); at(uStop, w - 24 - 14 - 142, y + 46, 70, 30); at(uProg, 38, y + 84, W, 10);
        int ly = 468; at(uList, 38, ly, w - 76 - 232, std::max(80, h - ly - 110)); at(uPrev, w - 24 - 14 - 220, ly, 220, std::max(80, h - ly - 110)); at(uInfo, 38, h - 106, w - 76, 20); int by = h - 80; at(ctl_(P, U_APPLY), 38, by, 190, 30); at(ctl_(P, U_UNMARK), 236, by, 130, 30); at(ctl_(P, U_TRASH), 374, by, 270, 30); at(ctl_(P, U_OPEN), 652, by, 100, 30); at(ctl_(P, U_CSV), 760, by, 120, 30); at(uSum, 38, h - 44, w - 76, 20); };
    pg[p].cmd = [](int id, int ev) {
        if (id == U_MODE && ev == CBN_SELCHANGE) { int m = cursel(uMode); SendMessage(uKeep, CB_SETCURSEL, m >= 3 ? 5 : 0, 0); EnableWindow(uSim, m >= 3); }
        if (id == U_ADD) { std::string d = pickFolder(L"Folder to search for duplicates"); if (!d.empty()) { std::string c = trim_s(text(uFolders)); setText(uFolders, c.empty() ? d : c + ";" + d); } }
        else if (id == U_STOP) uctl.cancel = true; else if (id == U_APPLY) uApplyRule(); else if (id == U_UNMARK) { uBusyList = true; for (size_t r = 0; r < uRow.size(); r++) ListView_SetCheckState(uList, (int)r, FALSE); uBusyList = false; uRefreshActions(); }
        else if (id == U_OPEN) { int i = lvSel(uList); if (i >= 0 && i < (int)uRow.size()) { std::wstring a = L"/select,\"" + W(uGroups[uRow[i].first].files[uRow[i].second].path) + L"\""; ShellExecuteW(0, L"open", L"explorer.exe", a.c_str(), 0, SW_SHOWNORMAL); } }
        else if (id == U_CSV) { if (uRow.empty()) { info("Nothing to export."); return; } std::string f = csvPath(L""); if (f.empty()) return; std::vector<std::vector<std::string>> rows = {{"Group", "File", "Folder", "Size (bytes)", "Modified", "Resolution / quality", "Action", "Criterion"}};
            for (size_t r = 0; r < uRow.size(); r++) { auto& g = uGroups[uRow[r].first]; auto& fl = g.files[uRow[r].second]; rows.push_back({std::to_string(uRow[r].first + 1), baseName(fl.path), dirName(fl.path), std::to_string(fl.size), fmtDate(fl.mtime), fl.info, ListView_GetCheckState(uList, (int)r) ? "DELETE" : "keep", g.how}); } if (!fm::write_csv(f, rows)) warn("Could not write the file."); else info("Exported."); }
        else if (id == U_SCAN) { std::vector<fsys::path> roots; for (auto& t : [&] { std::vector<std::string> v; std::string s = text(uFolders), cur; for (char c : s + ";") { if (c == ';') { auto t = trim_s(cur); if (!t.empty()) v.push_back(t); cur.clear(); } else cur += c; } return v; }()) roots.push_back(fsys::u8path(t));
            if (roots.empty()) { info("Choose at least one folder.", "Duplicates"); return; } for (auto& r : roots) if (!fsys::is_directory(r)) { warn("Invalid folder: " + r.u8string()); return; }
            fm::Filter flt = readFBar(uF); int mode = std::max(0, cursel(uMode)); uctl = Control(); uctl.hook = [](u64 d, u64 t, const std::string& m) { postFn([=] { SendMessage(uProg, PBM_SETPOS, t ? (WPARAM)(100 * d / t) : 0, 0); setText(uSum, m); }); };
            EnableWindow(uScan, FALSE); EnableWindow(uStop, TRUE); ListView_DeleteAllItems(uList); uGroups.clear(); uRow.clear(); setText(uInfo, "");
            int simi = std::max(0, cursel(uSim)); thread([roots, flt, mode, simi] { std::vector<fm::DupGroup> g; size_t skipped = 0;
                if (mode < 3) g = fm::find_duplicates(roots, flt, mode, uctl);
                else { bool vid = mode == 4; static const int THR[] = {4, 8, 12, 16}; for (auto& sg : sm::find_similar(roots, flt, vid, THR[simi], uctl, skipped)) { fm::DupGroup dg; dg.how = std::string(vid ? "videos" : "images") + " similar (difference " + std::to_string(sg.dist) + "/64)"; for (auto& m : sg.items) { fm::DupFile f; f.path = m.path; f.mtime = m.mtime; f.size = m.size; f.info = sm::res_text(m, vid); f.score = sm::quality(m, vid); dg.files.push_back(f); } dg.size = dg.files[0].size; g.push_back(dg); } }
                bool c = uctl.cancel; postFn([g, c, skipped] { uGroups = g; EnableWindow(uScan, TRUE); EnableWindow(uStop, FALSE); SendMessage(uProg, PBM_SETPOS, 0, 0); uFill(); uApplyRule(); if (c) setText(uInfo, "Search cancelled — partial result."); else if (uGroups.empty()) setText(uInfo, "No duplicates found with these filters."); if (skipped) setText(uInfo, text(uInfo) + (text(uInfo).empty() ? "" : " · ") + std::to_string(skipped) + " file(s) without a Windows thumbnail/codec were skipped."); }); }); }
        else if (id == U_TRASH) { std::vector<std::string> del; std::map<int, int> marked; for (size_t r = 0; r < uRow.size(); r++) if (ListView_GetCheckState(uList, (int)r)) { del.push_back(uGroups[uRow[r].first].files[uRow[r].second].path); marked[uRow[r].first]++; }
            for (auto& m : marked) if (m.second >= (int)uGroups[m.first].files.size()) { warn("In group " + std::to_string(m.first + 1) + " all copies are checked. Uncheck at least one so you don't lose the file."); return; }
            if (del.empty()) { info("Nothing checked.", "Duplicates"); return; }
            std::string prev; u64 fr = 0; int shown = 0; for (auto& m : marked) { auto& g = uGroups[m.first]; if (shown++ >= 60) { prev += "… and " + std::to_string(marked.size() - 60) + " more group(s)\r\n"; break; } prev += "Group " + std::to_string(m.first + 1) + " (" + g.how + "):\r\n"; for (size_t j = 0; j < g.files.size(); j++) { bool c = false; for (size_t r = 0; r < uRow.size(); r++) if (uRow[r].first == m.first && uRow[r].second == (int)j) c = ListView_GetCheckState(uList, (int)r); prev += std::string(c ? "   DELETE  " : "   keep    ") + g.files[j].path + "\r\n"; } }
            for (auto& m : marked) for (size_t r = 0; r < uRow.size(); r++) if (uRow[r].first == m.first && ListView_GetCheckState(uList, (int)r)) fr += uGroups[m.first].files[uRow[r].second].size;
            if (!confirmDialog("Move " + std::to_string(del.size()) + " file(s) to the Recycle Bin", "Frees " + fmt_size(fr) + ". The files go to the Recycle Bin and can be restored.\r\n\r\n" + prev, L"DELETE", "Move")) return;
            std::string err; bool ok = fm::to_recycle(del, err); if (!ok) warn(err, "Duplicates"); std::set<std::string> gone; for (auto& d : del) if (!fsys::exists(fsys::u8path(d))) gone.insert(d);
            for (auto& g : uGroups) g.files.erase(std::remove_if(g.files.begin(), g.files.end(), [&](auto& f) { return gone.count(f.path) > 0; }), g.files.end()); uGroups.erase(std::remove_if(uGroups.begin(), uGroups.end(), [](auto& g) { return g.files.size() < 2; }), uGroups.end()); uFill(); uApplyRule(); setText(uInfo, std::to_string(gone.size()) + " file(s) moved to the Recycle Bin."); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom != U_LIST) return 0;
        if (n->code == LVN_ITEMCHANGED && !uBusyList) { auto* nm = (NMLISTVIEW*)n; if ((nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK)) uRefreshActions();
            if ((nm->uNewState & LVIS_SELECTED) && nm->iItem >= 0 && nm->iItem < (int)uRow.size()) { if (uPrevBmp) DeleteObject(uPrevBmp); uPrevBmp = sm::preview_bitmap(uGroups[uRow[nm->iItem].first].files[uRow[nm->iItem].second].path, 256); uPrevInfo = uGroups[uRow[nm->iItem].first].files[uRow[nm->iItem].second].info; InvalidateRect(uPrev, 0, TRUE); auto& g = uGroups[uRow[nm->iItem].first]; u64 t = 0; for (auto& f : g.files) t += f.size; setText(uInfo, "Group " + std::to_string(uRow[nm->iItem].first + 1) + ": " + std::to_string(g.files.size()) + " copies · " + g.how + " · " + fmt_size(t) + " in total, " + fmt_size(t - g.size) + " recoverable"); } }
        if (n->code == NM_CUSTOMDRAW) { auto* cd = (NMLVCUSTOMDRAW*)n; if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW; if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && cd->nmcd.dwItemSpec < uRow.size()) { bool c = ListView_GetCheckState(uList, (int)cd->nmcd.dwItemSpec); cd->clrTextBk = c ? RGB(254, 235, 235) : (uRow[cd->nmcd.dwItemSpec].first % 2 ? RGB(240, 245, 255) : RGB(255, 255, 255)); cd->clrText = c ? RGB(153, 27, 27) : RGB(17, 24, 39); return CDRF_NEWFONT; } }
        return 0; };
}
// ---- file tools
enum { T_MODE = 900, T_FOLDER, T_PICK, T_PATTERN, T_REC, T_RUN, T_PROG, T_LIST, T_ACT, T_OPEN, T_CSV, T_ALL, T_NONE };
struct TRow { std::string path, detail; u64 size; i64 mtime; };
static HWND tMode, tFolder, tPattern, tRec, tRun, tProg, tList, tAct, tSum, tPatL; static FBar tF; static int tKind = -1; static std::vector<TRow> tRows; static std::vector<fm::MoveOp> tMoves; static Control tctl;
static const char* TMODES[] = {"Large files", "Old / idle files", "Folders using the most space", "Empty files (0 bytes)", "Empty folders", "Statistics by extension", "Organize by type", "Organize by date (year/month)", "Batch rename"};
static int tModeSel() { int m = cursel(tMode); return m >= 4 ? m + 1 : m; }
static void tModeChanged() { int m = tModeSel(); EnableWindow(tPattern, m == 8); EnableWindow(tPatL, m == 8); EnableWindow(tRec, m < 6);
    const char* acts[] = {"Move checked to Recycle Bin", "Move checked to Recycle Bin", "—", "Move checked to Recycle Bin", "Delete checked folders", "—", "Move checked to folders", "Move checked to folders", "Rename checked"}; setText(tAct, acts[m]); EnableWindow(tAct, m != 2 && m != 5);
    ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); tKind = -1;
    const char* tips[] = {"The largest files in the folder (use the type and size filters).", "Files you haven't modified in a long time — pick the date under “Date” (e.g. untouched for 1+ year).", "Ranking of folders by total size, to find where the space went.", "Files with no content, usually leftovers.", "Folders with no files inside (not even in subfolders).", "Count and space per extension, largest first.",
        "Sorts the loose files of the folder into Images, Videos, Audio, Documents, Archives and Programs. Nothing is deleted.", "Sorts the loose files of the folder into Year\\Year-Month subfolders by modification date.", "Pattern: {n} counter, {name} current name, {date} YYYY-MM-DD. E.g. Holiday_{n}  ·  or replace text: IMG_=>Photo_"}; setText(tSum, tips[m]); }
static void buildTools() {
    int p = PG_TOOLS; building = p; pg[p].title = L"File tools"; pg[p].sub = L"Find what takes up space and forgotten files; organize by type or date and batch rename. Everything is previewed first.";
    mkLbl(L"Tool:"); tMode = mkCombo(T_MODE); for (size_t i = 0; i < 9; i++) if (i != 4) comboAdd(tMode, TMODES[i]); SendMessage(tMode, CB_SETCURSEL, 0, 0); mkLbl(L"Folder:"); tFolder = mkEdit(T_FOLDER); mkBtn(L"Browse…", T_PICK); tF = mkFBar(); tModeLbl = mkLbl(L"Extension mode");
    tPatL = mkLbl(L"Pattern:"); tPattern = mkEdit(T_PATTERN); SendMessage(tPattern, EM_SETCUEBANNER, TRUE, (LPARAM)L"Holiday_{n}  or  old text=>new"); tRec = mkCheck(L"include subfolders", T_REC, true);
    tRun = mkBtn(L"Analyze", T_RUN, 1); tProg = mk(PROGRESS_CLASSW, L"", 0, T_PROG); tList = mkList(T_LIST); lvInit(tList, {{L"Item", 360}, {L"Detail / destination", 230}, {L"Size", 80}, {L"Modified", 100}}, {2}); lvChecks(tList);
    tAct = mkBtn(L"Move checked to Recycle Bin", T_ACT, 2); mkBtn(L"Show in folder", T_OPEN); mkBtn(L"Check all", T_ALL); mkBtn(L"Uncheck", T_NONE); mkBtn(L"Export CSV…", T_CSV); tSum = mkLbl(L"", cMUTED);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(tFolder, (std::wstring(home) + L"\\Downloads").c_str());
    pg[p].layout = [](int w, int h) { const int P = PG_TOOLS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 262, L"Tool, folder and filters", L"1"); card(P, 24, 348, w - 48, h - 360, L"Result", L"2");
        HWND lb[3] = {}; { int n = 0; for (HWND c : pg[P].kids) { wchar_t t[64]; GetWindowTextW(c, t, 64); if (!wcscmp(t, tr(L"Tool:").c_str()) || !wcscmp(t, tr(L"Folder:").c_str())) lb[n++] = c; } }
        at(lb[0], 38, 120, 80, 20); atc(tMode, 120, 116, 240); at(lb[1], 380, 120, 50, 20); at(tFolder, 432, 116, std::max(100, w - 48 - 14 - 100 - 432 - 8 + 24), 24); at(ctl_(P, T_PICK), w - 24 - 14 - 100, 115, 100, 26); layFBarGrid(tF, tModeLbl, 38, 152, w - 76);
        at(tPatL, 38, 262, 60, 20); at(tPattern, 100, 258, 360, 24); at(tRec, 476, 260, 150, 22); at(tRun, 38, 294, 150, 32); at(tProg, 204, 303, std::max(100, w - 24 - 14 - 204), 16);
        at(tList, 38, 386, w - 76, std::max(80, h - 386 - 100)); int by = h - 90; at(tAct, 38, by, 250, 30); at(ctl_(P, T_OPEN), 296, by, 100, 30); at(ctl_(P, T_ALL), 404, by, 110, 30); at(ctl_(P, T_NONE), 522, by, 100, 30); at(ctl_(P, T_CSV), 630, by, 120, 30); at(tSum, 38, h - 50, w - 76, 36); };
    pg[p].cmd = [](int id, int ev) {
        if (id == T_MODE && ev == CBN_SELCHANGE) tModeChanged();
        else if (id == T_PICK) { std::string d = pickFolder(L"Folder"); if (!d.empty()) setText(tFolder, d); }
        else if (id == T_ALL || id == T_NONE) { for (int i = 0; i < (int)tRows.size(); i++) ListView_SetCheckState(tList, i, id == T_ALL); }
        else if (id == T_OPEN) { int i = lvSel(tList); if (i >= 0 && i < (int)tRows.size()) { std::wstring a = L"/select,\"" + W(tRows[i].path) + L"\""; ShellExecuteW(0, L"open", L"explorer.exe", a.c_str(), 0, SW_SHOWNORMAL); } }
        else if (id == T_CSV) { if (tRows.empty()) { info("Nothing to export."); return; } std::string f = csvPath(L""); if (f.empty()) return; std::vector<std::vector<std::string>> rows = {{"Item", "Detail", "Size (bytes)", "Modified"}}; for (auto& r : tRows) rows.push_back({r.path, r.detail, std::to_string(r.size), fmtDate(r.mtime)}); if (!fm::write_csv(f, rows)) warn("Could not write."); else info("Exported."); }
        else if (id == T_RUN) { std::string d = trim_s(text(tFolder)); if (d.empty() || !fsys::is_directory(fsys::u8path(d))) { warn("Choose a valid folder."); return; } int m = tModeSel(); fm::Filter flt = readFBar(tF); flt.recursive = m >= 6 ? false : checked(tRec); if (m == 3) { flt.zeroOnly = true; } std::string pat = trim_s(text(tPattern));
            if (m == 8 && pat.empty()) { warn("Enter the renaming pattern."); return; } tctl = Control(); EnableWindow(tRun, FALSE); ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); setText(tSum, "Analyzing…");
            SetWindowLongPtrW(tProg, GWL_STYLE, GetWindowLongPtrW(tProg, GWL_STYLE) | PBS_MARQUEE); SendMessage(tProg, PBM_SETMARQUEE, 1, 40);
            thread([m, d, flt, pat] { std::vector<TRow> rows; std::vector<fm::MoveOp> mv; fsys::path root = fsys::u8path(d); std::string sum;
                if (m == 0 || m == 1 || m == 3) { auto v = fm::find_files(root, flt, 2000, m == 1 ? 1 : 0, tctl); u64 t = 0; for (auto& f : v) { rows.push_back({f.path, "", f.size, f.mtime}); t += f.size; } sum = std::to_string(v.size()) + " files · " + fmt_size(t) + (v.size() >= 2000 ? " (showing the first 2000)" : ""); }
                else if (m == 2) { for (auto& e : fm::folder_sizes(root, flt, 500, tctl)) rows.push_back({e.first, "", e.second, 0}); sum = std::to_string(rows.size()) + " folders (including subfolders)"; }
                else if (m == 5) { auto st = fm::stats_by_ext(root, flt, tctl); std::vector<std::pair<std::string, std::pair<u64, u64>>> v(st.begin(), st.end()); std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.second > b.second.second; }); for (auto& e : v) rows.push_back({"." + e.first, std::to_string(e.second.first) + " file(s)", e.second.second, 0}); sum = std::to_string(v.size()) + " extensions"; }
                else { mv = m == 6 ? fm::plan_organize(root) : m == 7 ? fm::plan_organize_date(root, flt) : fm::plan_rename(root, pat, flt);
                    for (auto& o : mv) rows.push_back({o.from, o.to, 0, 0}); sum = std::to_string(mv.size()) + " files will be " + (m == 8 ? "renamed" : "moved") + " (check before applying)"; }
                postFn([=] { tRows = rows; tMoves = mv; tKind = m; SetWindowLongPtrW(tProg, GWL_STYLE, GetWindowLongPtrW(tProg, GWL_STYLE) & ~PBS_MARQUEE); SendMessage(tProg, PBM_SETPOS, 0, 0); EnableWindow(tRun, TRUE);
                    for (auto& r : rows) lvAdd(tList, {r.path, r.detail, r.size ? fmt_size(r.size) : "", fmtDate(r.mtime)}); for (size_t i = 0; i < rows.size(); i++) ListView_SetCheckState(tList, (int)i, m >= 4 && m != 5); setText(tSum, sum + (m < 4 || m == 5 ? "" : ". All checked.")); }); }); }
        else if (id == T_ACT) { if (tKind < 0) { info("Click “Analyze” first.", "Tools"); return; } std::vector<int> sel; for (int i = 0; i < (int)tRows.size(); i++) if (ListView_GetCheckState(tList, i)) sel.push_back(i); if (sel.empty()) { info("Nothing checked.", "Tools"); return; }
            std::string prev; for (size_t k = 0; k < sel.size() && k < 80; k++) prev += (tKind >= 6 ? tRows[sel[k]].path + "\r\n      →  " + tRows[sel[k]].detail : tRows[sel[k]].path) + "\r\n"; if (sel.size() > 80) prev += "… and " + std::to_string(sel.size() - 80) + "\r\n";
            if (tKind == 0 || tKind == 1 || tKind == 3) { std::vector<std::string> del; u64 t = 0; for (int i : sel) { del.push_back(tRows[i].path); t += tRows[i].size; } if (!confirmDialog("Move " + std::to_string(del.size()) + " file(s) to the Recycle Bin", fmt_size(t) + " will be freed. You can restore from the Recycle Bin.\r\n\r\n" + prev, L"DELETE", "Move")) return; std::string e; if (!fm::to_recycle(del, e)) warn(e); }
            else if (tKind >= 6) { if (!confirmDialog(tKind == 8 ? "Rename " + std::to_string(sel.size()) + " file(s)" : "Move " + std::to_string(sel.size()) + " file(s)", prev, L"APLICAR", "Apply")) return; int fail = 0; std::string e; for (int i : sel) if (!fm::apply_move(tMoves[i], e)) fail++; if (fail) warn(std::to_string(fail) + " file(s) failed: " + e); }
            ListView_DeleteAllItems(tList); tRows.clear(); tMoves.clear(); tKind = -1; setText(tSum, "Done. Click “Analyze” to refresh."); } };
}


static LRESULT CALLBACK prevProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); FillRect(dc, &r, brCard); HPEN pen = CreatePen(PS_SOLID, 1, cBORDER); HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, 0, 0, r.right, r.bottom); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        SetBkMode(dc, TRANSPARENT); SelectObject(dc, fN);
        if (uPrevBmp) { BITMAP bm; GetObject(uPrevBmp, sizeof bm, &bm); int aw = r.right - 12, ah = r.bottom - S(30); double sc = std::min((double)aw / bm.bmWidth, (double)ah / bm.bmHeight); int dw = (int)(bm.bmWidth * sc), dh = (int)(bm.bmHeight * sc); HDC md = CreateCompatibleDC(dc); HGDIOBJ o = SelectObject(md, uPrevBmp); SetStretchBltMode(dc, HALFTONE);
            StretchBlt(dc, (r.right - dw) / 2, 6 + (ah - dh) / 2, dw, dh, md, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY); SelectObject(md, o); DeleteDC(md); }
        else { SetTextColor(dc, cMUTED); RECT t{6, 6, r.right - 6, r.bottom - 30}; t.top = r.bottom / 2 - S(30); DrawTextW(dc, tr(L"Select an item to see the preview").c_str(), -1, &t, DT_WORDBREAK | DT_CENTER); }
        SetTextColor(dc, cMUTED); RECT t2{6, r.bottom - S(26), r.right - 6, r.bottom - 4}; DrawTextW(dc, W(uPrevInfo).c_str(), -1, &t2, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS); EndPaint(h, &ps); return 0; }
    if (m == WM_ERASEBKGND) return 1; return DefWindowProcW(h, m, w, l);
}
