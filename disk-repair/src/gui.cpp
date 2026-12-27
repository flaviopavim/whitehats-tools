// WhiteHats Recovery — corrupted files and videos (data-repair\), and repair and recovery on physical media (HDD, SSD, USB stick, card, CD/DVD, phone).
#include "engine.h"
#include "partscan.h"
#include "diskfix.h"
#include "imaging.h"
#include "partitioner.h"
#include "volumes.h"
#include "clone.h"
#include "usbwriter.h"
#include <commctrl.h>

#define APP_NAME L"WhiteHats Recovery"
#define APP_SHORT L"Recovery"
#define APP_FOOTER L"Reading never writes to the source."

enum { PG_FILES, PG_OPTICAL, PG_DISKS, PG_LOST, PG_SECTOR, PG_BROWSE, PG_CLONE, PG_CONV, PG_PART, PG_LETTERS, PG_HEALTH, PG_RESCUE, PG_USB, PG_BOOT, PG_PHONE, PG_FLOPPY, PG_FIXF, PG_VREPAIR, PG_WINFIX, NPG };
#include "ui.h"

// ---- global disk state
static std::vector<DiskInfo> gDisks; static int gTrim = -1;
static std::vector<HWND> diskCombos;
static void fillDiskCombo(HWND c) { int s = cursel(c); SendMessage(c, CB_RESETCONTENT, 0, 0); for (auto& d : gDisks) comboAdd(c, d.label()); SendMessage(c, CB_SETCURSEL, s >= 0 && s < (int)gDisks.size() ? s : (gDisks.empty() ? -1 : 0), 0); }
static const DiskInfo* diskOf(HWND combo) { int i = cursel(combo); if (i < 0 || i >= (int)gDisks.size()) { info("Select a disk.", "Disk"); return nullptr; } return &gDisks[i]; }
static void onDisksChanged();
static void refreshDisks() { thread([] { auto d = list_disks(); int tr = trim_enabled(); postFn([d, tr] { gDisks = d; gTrim = tr; onDisksChanged(); }); }); }

// Safe write flow: locks the disk in Windows, makes a backup, shows the plan and requires typed confirmation.
static void writeFlow(const DiskInfo& dk, std::function<Plan(Device&)> build, const std::string& extra = "", std::function<void()> pre = nullptr, std::function<void()> post = nullptr) {
    if (dk.boot || dk.system) { warn("This is the disk Windows is running from. For safety the program does not alter its table. Use Windows recovery media for that."); return; }
    Device d; std::string err; if (!d.open(dk.path(), dk.sector, true, err)) { warn("Could not open the disk for writing:\n" + err + "\n\nIf there are volumes in use on it, close the programs using them."); return; }
    Plan pl; try { pl = build(d); } catch (std::exception& e) { warn(e.what(), "Not possible"); return; }
    std::string bk = default_backup_path(d.path);
    std::string msg = "Disk " + std::to_string(dk.number) + " — " + dk.name + "\r\n\r\n" + pl.summary + "\r\n\r\n" + extra + "Before writing, a backup of the first and last sectors will be saved to:\r\n" + bk + "\r\nIt lets you undo (Sector zero › Restore).";
    if (!confirmDialog(pl.title, msg)) return;
    try { if (pre) pre(); apply_plan(d, pl, bk); } catch (std::exception& e) { warn(std::string("Failed: ") + e.what() + "\n\nBackup (if already created): " + bk, pl.title); return; }
    info("Written and verified.\n\nBackup: " + bk, pl.title); d.refresh(); refreshDisks(); if (post) post();
}

// ================================================================== page: file recovery
enum { F_DRIVE = 100, F_REFRESH, F_IMAGE, F_FOLDER, F_PICKF, F_SUB, F_ALL, F_G0, F_G1, F_G2, F_G3, F_G4, F_EXTRA = 120, F_QUICK, F_DEEP, F_STOP, F_WHOLE, F_PROG, F_SEARCH, F_CAT, F_CHANCE, F_NOISE, F_LIST, F_INFO, F_DEST, F_PICK, F_KEEP, F_RECSEL, F_RECALL, F_TREE, F_SIZE, F_SRC, F_CLEAR, F_LIVE, F_PREVIEW, F_SAVE, F_OPEN };
static HWND fDrive, fFolder, fSub, fHint, fAll, fG[5], fExtra, fQuick, fDeep, fStop, fWhole, fProg, fSearch, fCat, fChance, fNoise, fList, fInfo, fDest, fKeep, fRecSel, fRecAll, fStatus, fTree, fSize, fSrc, fClear, fLbl[3], fLive, fPreview, fSave, fOpen;
static std::string treeSel; static std::vector<std::string> treePaths; static bool treeBusy = false; static std::set<std::string> treeChecked; static std::vector<const Item*> gBase;
static std::vector<std::string> fSpecs; static std::unique_ptr<Volume> gvol; static std::unique_ptr<FS> gfs; static std::string gspec;
static std::vector<Item> items; static std::vector<const Item*> view; static Control ctl; static bool busy = false; static int sortCol = 5; static bool sortAsc = false;
static const char* CATS[] = {"All", "Images", "Documents", "Videos", "Audio", "Archives", "Programs", "Databases", "Other"};
static const char* CATEXT[] = {"", "jpg jpeg png gif bmp webp heic heif tif tiff ico psd raw cr2 nef arw dng svg ", "doc docx xls xlsx ppt pptx pdf txt rtf odt ods odp csv md msg epub ", "mp4 mov avi mkv wmv flv webm 3gp m4v mpg mpeg ts mts m2ts ", "mp3 wav flac ogg m4a aac wma opus mid ", "zip rar 7z gz tar bz2 xz iso jar apk ", "exe dll sys msi bat ps1 py js ", "sqlite db mdb accdb sql "};
static int category_of(const Item& it) { std::string e = " " + it.extn() + " "; if (e == "  ") return 8; for (int i = 1; i < 8; i++) if ((" " + std::string(CATEXT[i])).find(e) != std::string::npos) return i; return 8; }
#include "gui_preview.h"
#include "scanfile.h"
static void setStatus(const std::string& s) { setText(fStatus, s); }
static void setBusy(bool b) { busy = b; for (HWND h : {fQuick, fDeep, fRecSel, fRecAll, fPreview, fSave, fOpen}) EnableWindow(h, !b); EnableWindow(fStop, b); InvalidateRect(fQuick, 0, 1); InvalidateRect(fRecSel, 0, 1); }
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
    std::string p = it.path; if (it.source == "carve") p = "\\(varredura profunda)\\" + (it.extn().empty() ? std::string("other") : it.extn());
    while (p.size() > 1 && p.back() == '\\') p.pop_back(); if (p.empty() || p[0] != '\\') p = "\\" + p; if (p == "\\") p = ""; return p;
}
static void rebuildTree(const std::vector<const Item*>& base) {
    treeBusy = true; SendMessage(fTree, WM_SETREDRAW, FALSE, 0); TreeView_DeleteAllItems(fTree); treePaths.clear();
    std::map<std::string, std::pair<std::string, int>> cnt; // lowercase key -> (original name, files below)
    for (auto it : base) { std::string k = treeKey(*it); std::string cur; size_t pos = 0; while (pos < k.size()) { size_t e = k.find('\\', pos + 1); if (e == std::string::npos) e = k.size(); cur = k.substr(0, e); auto& c = cnt[lower(cur)]; if (c.first.empty()) c.first = cur; c.second++; pos = e; } }
    auto addNode = [](HTREEITEM par, const std::wstring& txt, const std::string& path) { treePaths.push_back(path); TVINSERTSTRUCTW t{}; t.hParent = par; t.hInsertAfter = TVI_LAST; t.item.mask = TVIF_TEXT | TVIF_PARAM; t.item.pszText = (LPWSTR)txt.c_str(); t.item.lParam = (LPARAM)(treePaths.size() - 1); return TreeView_InsertItem(fTree, &t); };
    std::unordered_map<std::string, HTREEITEM> nodes; HTREEITEM root = addNode(TVI_ROOT, W(tr("All folders") + "  (" + std::to_string(base.size()) + ")"), ""); nodes[""] = root; HTREEITEM want = root;
    for (auto& kv : cnt) { const std::string& orig = kv.second.first; size_t sl = orig.rfind('\\'); std::string par = lower(orig.substr(0, sl)), nm = orig.substr(sl + 1); auto pi = nodes.find(par); HTREEITEM ph = pi == nodes.end() ? root : pi->second;
        HTREEITEM h = addNode(ph, W(nm + "  (" + std::to_string(kv.second.second) + ")"), orig); nodes[kv.first] = h; if (treeChecked.count(kv.first)) TreeView_SetCheckState(fTree, h, TRUE); if (!treeSel.empty() && lower(orig) == lower(treeSel)) want = h; }
    TreeView_Expand(fTree, root, TVE_EXPAND); TreeView_SelectItem(fTree, want); if (want == root) treeSel.clear(); SendMessage(fTree, WM_SETREDRAW, TRUE, 0); treeBusy = false;
}
static void applyFilter(bool rebuild = true) {
    std::string q = lower(text(fSearch)); int cat = cursel(fCat), mc = cursel(fChance) * 25; bool hide = checked(fNoise) && trim_s(text(fFolder)).empty(); view.clear(); std::vector<const Item*> base;
    static const u64 SZ[] = {0, 100 * 1024ull, MB, 10 * MB, 100 * MB, 1024 * MB}; u64 minSz = SZ[std::max(0, std::min(5, cursel(fSize)))]; int srcSel = std::max(0, cursel(fSrc));
    for (auto& it : items) { if (it.chance < mc || (cat > 0 && category_of(it) != cat) || (hide && noisy(it)) || it.size < minSz) continue;
        if (srcSel == 1 && it.source != "mft" && it.source != "fat" && it.source != "exfat") continue; if (srcSel == 2 && it.source != "carve") continue; if (srcSel == 3 && it.source != "recycle") continue; if (srcSel == 4 && !it.live) continue; if (!q.empty() && lower(it.name).find(q) == std::string::npos && lower(it.path).find(q) == std::string::npos) continue; base.push_back(&it); }
    gBase = base; if (rebuild) rebuildTree(base);
    std::string sel = lower(treeSel); for (auto it : base) { if (!sel.empty()) { std::string k = lower(treeKey(*it)); if (k != sel && k.compare(0, sel.size() + 1, sel + "\\") != 0) continue; } view.push_back(it); }
    sortView(); ListView_SetItemCountEx(fList, view.size(), LVSICF_NOINVALIDATEALL); InvalidateRect(fList, 0, TRUE); if (!items.empty()) setStatus(std::to_string(view.size()) + " of " + std::to_string(items.size()) + " itens");
}
static void showInfo() {
    int i = ListView_GetNextItem(fList, -1, LVNI_FOCUSED); if (i < 0 || i >= (int)view.size()) { setText(fInfo, ""); return; } const Item& it = *view[i];
    std::string t = "Name: " + it.name + "\r\nFolder: " + (it.path.empty() ? "(unknown)" : it.path) + "\r\nSize: " + fmt_size(it.size) + "   Modified: " + fmt_time(it.mtime) + "   Chance: " + std::to_string(it.chance) + "%";
    if (it.live) t += "\r\nStatus: not deleted, still on the volume"; if (!it.note.empty()) t += "\r\nNotes: " + it.note; setText(fInfo, t);
}
static std::set<std::string> selectedExts() {
    if (checked(fAll)) return {}; std::set<std::string> ex; for (size_t i = 0; i < NGROUPS; i++) if (checked(fG[i])) { auto g = split_exts(GROUPS[i].exts); ex.insert(g.begin(), g.end()); }
    auto e = split_exts(text(fExtra)); ex.insert(e.begin(), e.end()); return ex;
}
static void addSource(const std::string& label, const std::string& spec) { comboAdd(fDrive, label); fSpecs.push_back(spec); SendMessage(fDrive, CB_SETCURSEL, fSpecs.size() - 1, 0); }
static void onSource() {
    std::string spec = cursel(fDrive) >= 0 ? fSpecs[cursel(fDrive)] : "", hint; char letter = 0;
    if (spec.size() == 1) letter = spec[0]; else if (spec.rfind("SH:", 0) == 0) { size_t c2 = spec.find(':', 3); letter = c2 != std::string::npos && c2 + 1 < spec.size() ? spec[c2 + 1] : 0; hint = "Shadow copy: shows the disk as it was when Windows created the snapshot. Files deleted after it are usually here, intact, even on SSDs."; } else if (spec.rfind("PD:", 0) == 0) { size_t a = 0; for (int k = 0; k < 4; k++) a = spec.find(':', a) + 1; letter = a < spec.size() ? spec[a] : 0; if (letter == ':') letter = 0; }
    for (auto& d : gDisks) if (letter) for (auto& l : d.letters) if (l.letter == letter && d.is_ssd() && hint.empty()) hint = std::string("⚠ SSD/NVMe detected") + (gTrim == 1 ? " with TRIM enabled" : "") + ": deleted files usually show up zeroed out. Run the quick scan right away, write nothing to this disk and save the results to another one.";
    setText(fHint, hint);
}
static void refreshSources() {
    SendMessage(fDrive, CB_RESETCONTENT, 0, 0); fSpecs.clear(); DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveTypeW(root); if (t != 2 && t != 3) continue;
        wchar_t lab[261] = {}, fsn[261] = {}; GetVolumeInformationW(root, lab, 261, 0, 0, 0, fsn, 261); ULARGE_INTEGER tot{}; GetDiskFreeSpaceExW(root, 0, &tot, 0);
        std::string s = std::string(1, (char)('A' + i)) + ":  " + (lab[0] ? U8(lab) : "(no label)") + " · " + (fsn[0] ? U8(fsn) : "?") + " · " + fmt_size(tot.QuadPart); comboAdd(fDrive, s); fSpecs.push_back(std::string(1, (char)('A' + i))); }
    size_t nd = fSpecs.size(); if (gAdmin) for (auto& sh : shadow_sources()) { comboAdd(fDrive, std::string("[shadow copy #") + std::to_string(sh.n) + "] " + (sh.letter ? std::string(1, sh.letter) + ": " : "") + "· old snapshot · " + fmt_size(sh.size)); fSpecs.push_back(sh.spec()); }
    if (!fSpecs.empty()) SendMessage(fDrive, CB_SETCURSEL, 0, 0); (void)nd; onSource();
}
struct ScanArgs { std::string spec, folder; bool deep, whole, sub; std::set<std::string> exts; bool existing; };
static void startScan(bool deep) {
    if (busy) return; int sel = cursel(fDrive); if (sel < 0) { info("Select a drive.", "Drive"); return; }
    auto a = std::make_shared<ScanArgs>(ScanArgs{fSpecs[sel], trim_s(text(fFolder)), deep, checked(fWhole), checked(fSub), selectedExts(), checked(fLive)});
    if (deep && !a->folder.empty()) info("Deep scan finds files by content and cannot know which folder they were in — the folder filter will be ignored (the type filter still applies).", "Deep scan");
    ctl = Control(); ctl.hook = [](u64 d, u64 t, const std::string& m) { postFn([=] { SendMessage(fProg, PBM_SETPOS, t ? (WPARAM)(100 * d / t) : 0, 0); setStatus(m); }); };
    if (!deep) { treeSel.clear(); treeChecked.clear(); items.clear(); view.clear(); ListView_SetItemCountEx(fList, 0, 0); }
    setBusy(true); setStatus("Starting…");
    thread([a] {
        try {
            if (!gfs || gspec != a->spec) { gfs.reset(); gvol = std::make_unique<Volume>(); std::string err; if (!gvol->open(a->spec, err)) { gvol.reset(); postFn([err] { setBusy(false); setStatus("Error."); warn(err, "Error"); }); return; } gfs = detect(*gvol, &ctl); gspec = a->spec; }
            std::vector<Item> found; std::string head = gfs->describe() + (gfs->error.empty() ? "" : " — " + gfs->error) + (gvol->boot_note.empty() ? "" : " — " + tr(gvol->boot_note));
            bool existing = a->existing || !gvol->boot_note.empty();      // RAW volume: the files that were never deleted are the point
            if (existing && !a->existing && !a->deep) postFn([] { setCheck(fLive, true); });
            if (!a->deep) quick_scan(*gfs, ctl, a->folder, a->exts, a->sub, found, existing); else deep_scan(*gfs, ctl, items, a->whole, a->exts, found);
            bool cancelled = ctl.cancel;
            postFn([=]() mutable { if (a->deep) for (auto& f : found) items.push_back(std::move(f)); else items = std::move(found); setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); applyFilter(); setStatus(std::to_string(items.size()) + " items found · " + head + (cancelled ? " — cancelled" : "")); });
        } catch (std::exception& e) { std::string m = e.what(); postFn([m] { setBusy(false); setStatus("Error."); warn(m, "Error"); }); }
    });
}
static void startRecover(bool onlySel) {
    if (busy || !gfs) return; std::vector<const Item*> sel;
    if (onlySel) { std::set<const Item*> seen; for (int i = ListView_GetNextItem(fList, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(fList, i, LVNI_SELECTED)) if (seen.insert(view[i]).second) sel.push_back(view[i]);
        if (!treeChecked.empty()) for (auto it : gBase) { std::string k = lower(treeKey(*it)); bool in = treeChecked.count("") > 0; for (auto& c : treeChecked) if (!c.empty() && (k == c || k.compare(0, c.size() + 1, c + "\\") == 0)) { in = true; break; } if (in && seen.insert(it).second) sel.push_back(it); } } else sel = view;
    if (sel.empty()) { info("No item selected.", "Recover"); return; }
    std::string d = trim_s(text(fDest)); if (d.empty()) { info("Choose the destination folder.", "Recover"); return; }
    fsys::path dest = fsys::absolute(fsys::u8path(d)); std::string drv = dest.root_name().string(); char dl = drv.empty() ? 0 : (char)toupper((u8)drv[0]);
    if (gvol->same_disk_letter(dl)) { warn(std::string("The destination is on the source drive/disk (") + dl + ":) — writing to it may destroy the data you want to recover.\nChoose another drive (another disk or USB stick).", "Invalid destination"); return; }
    std::error_code ec; fsys::create_directories(dest, ec); if (ec) { warn(ec.message(), "Destination"); return; }
    if (!ask("Recover " + std::to_string(sel.size()) + " file(s) to\n" + dest.u8string() + " ?", "Recover")) return;
    ctl = Control(); setBusy(true); bool keep = checked(fKeep);
    thread([sel, dest, keep] {
        int ok = 0, wn = 0, fail = 0, n = 0, np = 0; std::string probs;
        for (auto it : sel) { if (ctl.cancel) break; n++; Result r = recover_item(*gfs, *it, dest, keep, true); if (!r.ok) fail++; else if (!r.warn.empty()) wn++; else ok++;
            if ((!r.ok || !r.warn.empty()) && np < 12) { np++; probs += "\n" + it->name + ": "; for (size_t i = 0; i < r.warn.size(); i++) probs += (i ? "; " : "") + r.warn[i]; }
            postFn([=] { SendMessage(fProg, PBM_SETPOS, 100 * n / sel.size(), 0); setStatus("Recovering " + std::to_string(n) + "/" + std::to_string(sel.size()) + ": " + it->name); }); }
        std::string s = std::to_string(ok) + " intact, " + std::to_string(wn) + " with warnings, " + std::to_string(fail) + " failed.\nDestination: " + dest.u8string(); if (!probs.empty()) s += "\n\nWarnings:" + probs;
        postFn([=] { setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); setStatus("Recovery complete."); info(s, "Recovery complete"); ShellExecuteW(0, L"open", dest.c_str(), 0, 0, SW_SHOWNORMAL); });
    });
}
static void openPreview() {
    int i = ListView_GetNextItem(fList, -1, LVNI_FOCUSED); if (busy) return; if (!gfs || i < 0 || i >= (int)view.size()) { info("Select a file in the list.", "Preview"); return; }
    const Item* it = view[i]; setBusy(true); setStatus("Reading the file for the preview…");
    std::string name = it->name, note = it->fullpath() + " · " + fmt_size(it->size);
    int mw = GetSystemMetrics(SM_CXSCREEN), mh = GetSystemMetrics(SM_CYSCREEN);
    thread([it, name, note, mw, mh] {
        auto p = std::make_shared<pv::Preview>(); HBITMAP bmp = nullptr; int w = 0, h = 0;
        try { *p = pv::make(*gfs, *it); if (p->kind == "image") bmp = pvDecode(p->data, mw, mh, w, h); }
        catch (std::exception& e) { p->kind = "text"; p->text = e.what(); }
        postFn([=] { setBusy(false); setStatus(""); pvShow(name, note, *p, bmp, w, h); });
    });
}
static const wchar_t SCAN_FILTER[] = L"WhiteHats scan\0*.whscan\0All\0*.*\0";
static void saveScan() {
    if (busy) return; if (!gvol || items.empty()) { info("Scan a drive first.", "Save scan"); return; }
    std::string f = pickFile(true, SCAN_FILTER, L"whscan"); if (f.empty()) return;
    std::string drv = fsys::absolute(fsys::u8path(f)).root_name().string(); char dl = drv.empty() ? 0 : (char)toupper((u8)drv[0]);
    if (gvol->same_disk_letter(dl)) { warn("Save the scan on ANOTHER drive: writing to the source may destroy the data you want to recover.", "Save scan"); return; }
    sf::Scan s; s.spec = gspec; int sel = cursel(fDrive); s.label = sel >= 0 ? fSpecs[sel] : gspec; s.id = sf::identify(*gvol); s.items = items;
    if (!sf::save(wide(f), s)) { warn("The scan could not be saved (disk full?).", "Save scan"); return; }
    setStatus("Scan saved: " + f);
}
static void openScan() {
    if (busy) return; std::string f = pickFile(false, SCAN_FILTER); if (f.empty()) return;
    int sel = cursel(fDrive); std::string chosen = sel >= 0 ? fSpecs[sel] : "";
    ctl = Control(); ctl.hook = [](u64 d, u64 t, const std::string& m) { postFn([=] { SendMessage(fProg, PBM_SETPOS, t ? (WPARAM)(100 * d / t) : 0, 0); setStatus(m); }); };
    setBusy(true); setStatus("Opening the saved scan…");
    thread([f, chosen] {
        auto s = std::make_shared<sf::Scan>(); std::string err = sf::load(wide(f), *s);
        std::unique_ptr<Volume> v; std::string used;
        // the drive letter or disk number may have changed since it was saved: the source selected now is also tried
        if (err.empty()) for (const std::string& spec : {s->spec, chosen}) {
            if (spec.empty()) continue; auto c = std::make_unique<Volume>(); std::string e;
            if (c->open(spec, e) && sf::identify(*c) == s->id) { v = std::move(c); used = spec; break; }
        }
        if (err.empty() && !v) err = "The source of this scan was not found (other disk, or its content changed). Connect the same drive, select it in “Drive” and open the scan again.";
        std::unique_ptr<FS> fs; if (err.empty()) try { fs = detect(*v, &ctl); } catch (std::exception& e) { err = e.what(); }
        if (!err.empty()) { postFn([err] { setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); setStatus("Error."); warn(err, "Open scan"); }); return; }
        auto pv_ = std::make_shared<std::unique_ptr<Volume>>(std::move(v)); auto pf = std::make_shared<std::unique_ptr<FS>>(std::move(fs));
        postFn([s, used, pv_, pf] {
            gfs.reset(); gvol = std::move(*pv_); gfs = std::move(*pf); gspec = used;
            auto at = std::find(fSpecs.begin(), fSpecs.end(), used); if (at == fSpecs.end()) addSource("[saved] " + used, used); else SendMessage(fDrive, CB_SETCURSEL, at - fSpecs.begin(), 0);
            treeSel.clear(); treeChecked.clear(); view.clear(); ListView_SetItemCountEx(fList, 0, 0); items = std::move(s->items); setBusy(false); SendMessage(fProg, PBM_SETPOS, 0, 0); onSource(); applyFilter();
            setStatus(std::to_string(items.size()) + " items loaded from the saved scan");
        });
    });
}
static void buildFiles() {
    int p = PG_FILES; building = p; pg[p].title = L"File recovery"; pg[p].sub = L"Choose where and what to search for. Scanning only reads the disk — nothing is written to the source.";
    mkLbl(L"Drive:"); fDrive = mkCombo(F_DRIVE); mkBtn(L"↻", F_REFRESH); mkBtn(L"Open image…", F_IMAGE); mkLbl(L"Folder:"); fFolder = mkEdit(F_FOLDER); mkBtn(L"Browse…", F_PICKF); fSub = mkCheck(L"subfolders", F_SUB, true);
    fHint = mkLbl(L"", cWARN);
    fAll = mkCheck(L"All", F_ALL, true); for (size_t i = 0; i < NGROUPS; i++) fG[i] = mkCheck(W(GROUPS[i].name).c_str(), F_G0 + (int)i);
    mkLbl(L"Others:"); fExtra = mkEdit(F_EXTRA);
    fQuick = mkBtn(L"Quick scan", F_QUICK, 1); fDeep = mkBtn(L"Deep scan", F_DEEP); fStop = mkBtn(L"Stop", F_STOP); EnableWindow(fStop, FALSE); fWhole = mkCheck(L"deep scan on the whole volume", F_WHOLE); fProg = mk(PROGRESS_CLASSW, L"", 0, F_PROG);
    mkLbl(L"Quick: reads the file system records (original names and folders) and the Recycle Bin. Deep: searches by content — finds more, but without names or folders.", cMUTED);
    mkLbl(L"Search:"); fSearch = mkEdit(F_SEARCH); fCat = mkCombo(F_CAT); for (auto c : CATS) comboAdd(fCat, c); SendMessage(fCat, CB_SETCURSEL, 0, 0);
    mkLbl(L"Min. chance:"); fChance = mkCombo(F_CHANCE); for (auto c : {"0%", "25%", "50%", "75%", "100%"}) comboAdd(fChance, c); SendMessage(fChance, CB_SETCURSEL, 0, 0); fNoise = mkCheck(L"hide system/temporary", F_NOISE, true);
    fList = mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, F_LIST);
    lvInit(fList, {{L"Name", 240}, {L"Original folder", 280}, {L"Size", 80}, {L"Modified", 120}, {L"Type", 100}, {L"Chance", 64}, {L"Source", 90}}, {2, 5});
    fInfo = mkInfo(F_INFO); mkLbl(L"Save to:"); fDest = mkEdit(F_DEST); mkBtn(L"Browse…", F_PICK); fKeep = mkCheck(L"keep folders", F_KEEP, true);
    fRecSel = mkBtn(L"Recover selected", F_RECSEL, 1); fRecAll = mkBtn(L"Recover everything in list", F_RECALL); fStatus = mkLbl(L"Pick a drive and click “Quick scan”.", cMUTED, SS_ENDELLIPSIS);
    fTree = mk(WC_TREEVIEWW, L"", TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | TVS_CHECKBOXES | TVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, F_TREE);
    fSize = mkCombo(F_SIZE); for (auto c : {"Any size", "larger than 100 KB", "larger than 1 MB", "larger than 10 MB", "larger than 100 MB", "larger than 1 GB"}) comboAdd(fSize, c); SendMessage(fSize, CB_SETCURSEL, 0, 0);
    fSrc = mkCombo(F_SRC); for (auto c : {"All sources", "File system (name and folder)", "Signature (deep scan)", "Recycle Bin", "Not deleted"}) comboAdd(fSrc, c); SendMessage(fSrc, CB_SETCURSEL, 0, 0);
    fClear = mkBtn(L"Clear filters", F_CLEAR); fLbl[0] = mkLbl(L"Type", cMUTED); fLbl[1] = mkLbl(L"Size", cMUTED); fLbl[2] = mkLbl(L"Source", cMUTED);
    fLive = mkCheck(L"also files not deleted", F_LIVE); fPreview = mkBtn(L"Preview", F_PREVIEW); fSave = mkBtn(L"Save scan…", F_SAVE); fOpen = mkBtn(L"Open scan…", F_OPEN);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(fDest, (std::wstring(home) + L"\\Recuperados").c_str());
    pg[p].layout = [](int w, int h) {
        const int P = PG_FILES; pg[P].cards.clear(); int lw = (int)((w - 48) * 0.62) - 5, rx = 24 + lw + 10, rw = w - 24 - rx;
        card(P, 24, 78, lw, 150, L"Where to search", L"1"); card(P, rx, 78, rw, 150, L"What to search for", L"2"); card(P, 24, 236, w - 48, 108, L"Scan", L"3"); card(P, 24, 352, w - 48, h - 364, L"Results");
        auto& k = pg[P].kids; int x = 24 + 14, y = 78 + 38;
        at(k[0], x, y + 2, 66, 20); atc(fDrive, x + 70, y - 2, lw - 70 - 28 - 40 - 110); at(ctl_(P, F_REFRESH), 24 + lw - 14 - 108 - 40, y - 2, 34, 26); at(ctl_(P, F_IMAGE), 24 + lw - 14 - 104, y - 2, 104, 26);
        at(k[4], x, y + 36, 66, 20); at(fFolder, x + 70, y + 34, lw - 70 - 28 - 90 - 90, 24); at(ctl_(P, F_PICKF), 24 + lw - 14 - 86 - 86, y + 33, 80, 26); at(fSub, 24 + lw - 14 - 84, y + 34, 84, 24);
        at(fHint, x, y + 70, lw - 28, 40);
        int ry = 78 + 36, cw = (rw - 28) / 2; at(fAll, rx + 14, ry, cw, 20); for (size_t i = 0; i < NGROUPS; i++) at(fG[i], rx + 14 + ((int)(i + 1) % 2) * cw, ry + (int)((i + 1) / 2) * 24, cw, 20);
        at(k[15], rx + 14, ry + 82, 56, 20); at(fExtra, rx + 14 + 56, ry + 79, rw - 28 - 56, 22);
        int by = 236 + 36; at(fQuick, 24 + 14, by, 150, 30); at(fDeep, 24 + 14 + 158, by, 150, 30); at(fStop, 24 + 14 + 316, by, 70, 30); at(fWhole, 24 + 14 + 396, by - 4, 210, 20); at(fLive, 24 + 14 + 396, by + 17, 210, 20); at(fProg, w - 24 - 14 - 260, by + 6, 260, 16); at(k[22], 24 + 14, by + 40, w - 48 - 28, 34);
        at(fOpen, w - 24 - 14 - 130, 357, 130, 26); at(fSave, w - 24 - 14 - 266, 357, 130, 26); at(fPreview, w - 24 - 14 - 402, 357, 130, 26);
        int ry2 = 352 + 36; { int fx = 24 + 14, fy = ry2 - 2, fw = w - 48 - 28; setText(k[23], "Search"); setText(k[26], "Minimum chance"); int sw = std::max(160, fw - 150 - 100 - 130 - 190 - 120 - 5 * 8); int x = fx;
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
        case F_QUICK: startScan(false); break; case F_DEEP: startScan(true); break; case F_STOP: ctl.cancel = true; setStatus("Cancelling…"); break;
        case F_RECSEL: startRecover(true); break; case F_RECALL: startRecover(false); break; case F_REFRESH: refreshSources(); refreshDisks(); break;
        case F_PREVIEW: openPreview(); break; case F_SAVE: saveScan(); break; case F_OPEN: openScan(); break;
        case F_SEARCH: if (ev == EN_CHANGE) SetTimer(hMain, 1, 250, 0); break; case F_CAT: case F_CHANCE: case F_SIZE: case F_SRC: if (ev == CBN_SELCHANGE) applyFilter(); break;
        case F_CLEAR: setText(fSearch, ""); for (HWND c : {fCat, fChance, fSize, fSrc}) SendMessage(c, CB_SETCURSEL, 0, 0); setCheck(fNoise, true); treeSel.clear(); applyFilter(); break; case F_NOISE: applyFilter(); break; case F_DRIVE: if (ev == CBN_SELCHANGE) onSource(); break;
        case F_ALL: if (checked(fAll)) { for (auto g : fG) setCheck(g, false); setText(fExtra, ""); } else { bool any = false; for (auto g : fG) any |= checked(g); if (!any && trim_s(text(fExtra)).empty()) setCheck(fAll, true); } break;
        case F_G0: case F_G1: case F_G2: case F_G3: case F_G4: { bool any = false; for (auto g : fG) any |= checked(g); setCheck(fAll, !any && trim_s(text(fExtra)).empty()); break; }
        case F_EXTRA: if (ev == EN_CHANGE && !trim_s(text(fExtra)).empty()) setCheck(fAll, false); break;
        case F_IMAGE: { std::string f = pickFile(false, L"Disk images\0*.img;*.dd;*.raw;*.bin\0All\0*.*\0"); if (!f.empty()) { addSource("[image] " + f, f); onSource(); } break; }
        case F_PICK: { std::string d = pickFolder(L"Destination folder (on ANOTHER drive)"); if (!d.empty()) setText(fDest, d); break; }
        case F_PICKF: { std::string d = pickFolder(L"Folder where the files were"); if (d.empty()) break; int s = cursel(fDrive); std::string spec = s >= 0 ? fSpecs[s] : "";
            if (spec.size() == 1 && toupper(d[0]) != toupper(spec[0])) { warn(std::string("That folder is on ") + d[0] + ":, but the selected drive is " + spec + ":."); break; } setText(fFolder, d.size() > 3 ? d.substr(2) : ""); break; }
        } };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom == F_TREE && n->code == NM_CLICK) { POINT pt; GetCursorPos(&pt); ScreenToClient(fTree, &pt); TVHITTESTINFO ht{}; ht.pt = pt; HTREEITEM h = TreeView_HitTest(fTree, &ht);
            if (h && (ht.flags & TVHT_ONITEMSTATEICON)) { bool on = !TreeView_GetCheckState(fTree, h); std::function<void(HTREEITEM)> setAll = [&](HTREEITEM x) { TreeView_SetCheckState(fTree, x, on); TVITEMW tv{}; tv.mask = TVIF_PARAM; tv.hItem = x; TreeView_GetItem(fTree, &tv); size_t i = (size_t)tv.lParam; if (i < treePaths.size()) { std::string k = lower(treePaths[i]); if (on) treeChecked.insert(k); else treeChecked.erase(k); } for (HTREEITEM c = TreeView_GetChild(fTree, x); c; c = TreeView_GetNextSibling(fTree, c)) setAll(c); };
                setAll(h); size_t n2 = 0; for (auto it : gBase) { std::string k = lower(treeKey(*it)); bool in = treeChecked.count(""); for (auto& c : treeChecked) if (!c.empty() && (k == c || k.compare(0, c.size() + 1, c + "\\") == 0)) { in = true; break; } n2 += in; } setStatus(std::to_string(n2) + " file(s) in checked folders — use “Recover selected”."); return 1; } return 0; }
        if (n->idFrom == F_TREE) { if (n->code == TVN_SELCHANGEDW && !treeBusy) { auto* t = (NMTREEVIEWW*)n; size_t i = (size_t)t->itemNew.lParam; if (i < treePaths.size()) { treeSel = treePaths[i]; applyFilter(false); } } return 0; }
        if (n->idFrom != F_LIST) return 0;
        if (n->code == LVN_GETDISPINFOW) { auto* d = (NMLVDISPINFOW*)n; if (!(d->item.mask & LVIF_TEXT) || d->item.iItem >= (int)view.size()) return 0; const Item& it = *view[d->item.iItem]; static std::wstring buf[8]; static int bi = 0; std::string s;
            switch (d->item.iSubItem) { case 0: s = it.name; break; case 1: s = it.path; break; case 2: s = fmt_size(it.size); break; case 3: s = fmt_time(it.mtime); break; case 4: s = tr(CATS[category_of(it)]); break; case 5: s = std::to_string(it.chance) + "%"; break;
                default: s = it.source == "mft" ? "NTFS" : it.source == "fat" ? "FAT32" : it.source == "exfat" ? "exFAT" : it.source == "carve" ? "Signature" : "Recycle Bin"; s = it.live ? tr("Not deleted") : tr(s); }
            bi = (bi + 1) & 7; buf[bi] = W(s); d->item.pszText = buf[bi].data(); return 0; }
        if (n->code == LVN_COLUMNCLICK) { int c = ((NMLISTVIEW*)n)->iSubItem; sortAsc = c == sortCol ? !sortAsc : (c == 0 || c == 1 || c == 6); sortCol = c; sortView(); InvalidateRect(fList, 0, TRUE); return 0; }
        if (n->code == LVN_ITEMCHANGED) { showInfo(); return 0; }
        if (n->code == NM_DBLCLK) { openPreview(); return 0; }
        if (n->code == NM_CUSTOMDRAW) { auto* cd = (NMLVCUSTOMDRAW*)n; if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && cd->nmcd.dwItemSpec < view.size()) { int c = view[cd->nmcd.dwItemSpec]->chance; cd->clrText = c >= 80 ? RGB(10, 122, 47) : c >= 40 ? RGB(154, 103, 0) : RGB(179, 38, 30); return CDRF_NEWFONT; } }
        return 0; };
}
static void showPage(int i);
static void recoverFromPartition(const DiskInfo& d, const Partition& p) {
    if (p.fs == "vazio" || p.fs == "BitLocker" || p.fs == "ReFS" || p.fs == "ext2/3/4") warn("File system '" + p.fs + "': listing deleted files is not supported. Deep scan can still find files by signature.", "Partition");
    std::string others; for (auto& l : d.letters) others += l.letter; char letter = 0; for (auto& l : d.letters) if (l.offset == p.start) letter = l.letter;
    std::string spec = "PD:" + std::to_string(d.number) + ":" + std::to_string(p.start) + ":" + std::to_string(p.size) + ":" + (letter ? std::string(1, letter) : "") + ":" + others;
    gfs.reset(); gvol.reset(); gspec.clear(); addSource("[partition] Disk " + std::to_string(d.number) + " · " + (p.fs.empty() ? p.type_name : p.fs) + " · " + fmt_size(p.size) + " · start " + std::to_string(p.start / d.sector), spec); onSource(); showPage(PG_FILES);
}

// ================================================================== page: disks and partitions
enum { D_LIST = 200, D_REFRESH, D_BAR, D_PLIST, D_RECOVER, D_HEX, D_INFO, D_HELP, D_LETTER, D_RAWFIX };
static const char* GLOSSARY_PARTS =
    "ACTIVE PARTITION (bootable)\nIt is only a mark in the MBR telling an old BIOS to “start the system from this partition”. It does not mean “in use” or “the main one”. GPT/UEFI disks do not use it (they use the EFI partition).\n\n"
    "IN WINDOWS\n“In use (D:)” = has a letter and shows in Explorer. “No letter” = exists, but Windows does not show it. “Reserved/hidden” = EFI, recovery or Microsoft reserved (leave it alone). “Not used by Windows” = Linux/swap partition: Windows cannot read it, but this program reads ext2/3/4 in ‘Explore partitions’.\n\n"
    "HIDDEN\nThe partition does not get a letter automatically (EFI, recovery, reserved).\n\n"
    "FILE SYSTEM\nThe internal format: NTFS/exFAT/FAT32 (Windows), ext4/Btrfs/XFS (Linux), swap (Linux virtual memory), RAW = nothing recognized.\n\n"
    "EXTRA PARTITIONS FOUND (‘Lost partitions’ page)\nThese are partitions the program found by reading sectors, even if they are not in the table. “missing from table” = it was deleted or the table is damaged (you can recover its files or write it back). “already listed” = it exists normally. They can also be remains of old partitions, hence the Confidence column.";
static HWND dList, dHint, dBar, dPList, dInfo; static Layout dLayout; static const DiskInfo* dDisk = nullptr; static int dDiskNo = -1; static std::vector<int> dRows;
struct BarSeg { u64 start, size; std::wstring label; COLORREF color; int row; };
static std::vector<BarSeg> barSegs; static u64 barTotal = 1; static int barSel = -1;
static const COLORREF PALETTE[] = {RGB(59, 130, 246), RGB(16, 185, 129), RGB(245, 158, 11), RGB(139, 92, 246), RGB(236, 72, 153), RGB(20, 184, 166), RGB(249, 115, 22), RGB(99, 102, 241)};
static void segRect(const BarSeg& s, int W_, int& x0, int& x1) { x0 = (int)((double)s.start / barTotal * W_); x1 = std::max(x0 + 3, (int)((double)(s.start + s.size) / barTotal * W_)); }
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
    for (auto& d : gDisks) { std::vector<std::string> flags; if (d.boot || d.system) flags.push_back("Windows disk"); if (d.readonly) flags.push_back("read-only"); if (!d.size) flags.push_back("no media"); std::string fl; for (auto& f : flags) fl += (fl.empty() ? "" : ", ") + f;
        lvAddT(dList, {std::to_string(d.number), d.name, d.kind(), fmt_size(d.size), d.style, d.letters_str(), fl}); }
    if (sel >= 0 && sel < ListView_GetItemCount(dList)) ListView_SetItemState(dList, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    setText(dHint, gTrim < 0 ? "" : gTrim ? "Windows TRIM: ENABLED — on SSDs, deleted files are usually zeroed." : "Windows TRIM: disabled.");
}
static void showLayout(int diskNo, Layout L, std::string err, std::vector<fi::FsInfo> infos = {}) {
    if (dDiskNo != diskNo) return; dLayout = L; ListView_DeleteAllItems(dPList); dRows.clear(); barSegs.clear(); barSel = -1; const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == diskNo) d = &x; if (!d) return;
    std::string t = "Disk " + std::to_string(d->number) + ": " + (d->name.empty() ? "?" : d->name) + " — " + d->kind() + (d->serial.empty() ? "" : " — serial no. " + d->serial) + " — table " + d->style + " — " + fmt_size(d->size) + " — sector " + std::to_string(d->sector) + " B\r\n"; if (d->is_ssd()) t += "Type: SSD/NVMe — recovery works, but with TRIM deleted blocks are zeroed. Lost partitions (erased table) are usually intact — use 'Lost partitions'.\r\n";
    if (!err.empty()) { t += "⚠ " + err; setText(dInfo, t); return; } t += describe_layout(L); setText(dInfo, t);
    std::vector<int> order(L.parts.size()); for (size_t i = 0; i < order.size(); i++) order[i] = (int)i; std::sort(order.begin(), order.end(), [&](int a, int b) { return L.parts[a].start < L.parts[b].start; }); u64 pos = 0; int ci = 0;
    auto freeRow = [&](u64 sz) { lvAddT(dPList, {"", "", "(unallocated space)", "", "", "", fmt_size(sz), "", "", "", "", ""}); dRows.push_back(-1); };
    for (int i : order) { auto& p = L.parts[i]; if (p.start > pos && p.start - pos >= MB) freeRow(p.start - pos); std::string note; if ((p.fs == "vazio" || p.fs == "desconhecido" || p.fs.rfind("RAW", 0) == 0) && p.size > 10 * MB) note = "content not recognized — may be damaged or from another system"; if (p.fs == "BitLocker") note = "encrypted (BitLocker)"; if (p.fs == "Linux swap") note = "Linux swap area (no files)";
        std::string use = p.letter ? "In use (" + std::string(1, p.letter) + ":)" : p.hidden ? "Reserved/hidden" : (p.fs == "Linux swap" || p.fs.rfind("ext", 0) == 0 || p.fs == "Btrfs" || p.fs == "XFS") ? "Not used by Windows" : "No letter";
        std::string usage; if (i < (int)infos.size() && infos[i].hasUsage) usage = fmt_size(infos[i].used) + " / " + fmt_size(infos[i].free) + " free"; std::string where = (d->name.empty() ? "Disk " + std::to_string(d->number) : d->name) + " · " + d->kind();
        lvAddT(dPList, {std::to_string(p.index), where, p.type_name, p.fs, p.label, std::to_string(p.start / d->sector), fmt_size(p.size), usage, use, fi::clean_name(p.name), p.active ? (p.hidden ? "Active (bootable) · hidden" : "Active (bootable)") : p.hidden ? "Hidden" : "Normal", note}); dRows.push_back(i);
        barSegs.push_back({p.start, p.size, W(std::to_string(p.index) + ": " + (p.fs.empty() ? p.type_name : p.fs)), p.hidden ? RGB(148, 163, 184) : PALETTE[ci++ % 8], i}); pos = std::max(pos, p.end()); }
    if (d->size > pos && d->size - pos >= MB) freeRow(d->size - pos); barTotal = std::max<u64>(L.size ? L.size : d->size, 1); InvalidateRect(dBar, 0, TRUE);
}
static void onDiskSelected() {
    int i = lvSel(dList); if (i < 0 || i >= (int)gDisks.size()) return; DiskInfo d = gDisks[i]; dDiskNo = d.number; dDisk = &gDisks[i]; setText(dInfo, "Reading partition table…");
    thread([d] { Layout L; std::string err; std::vector<fi::FsInfo> infos; if (read_disk_layout(d, L, err)) { Device dv; std::string e2; if (dv.open(d.path(), d.sector, false, e2)) probeParts(dv, L, &infos); } postFn([=] { showLayout(d.number, L, err, infos); }); });
}
static bool selPart(const DiskInfo*& d, const Partition*& p) {
    int i = lvSel(dPList); if (i < 0 || i >= (int)dRows.size() || dRows[i] < 0 || !dDisk) { info("Select a partition in the list.", "Partition"); return false; } d = dDisk; p = &dLayout.parts[dRows[i]]; return true;
}
static void openLetters(int disk, u64 off);
static void repairRaw(const DiskInfo& d, const Partition& p);
static void buildDisks() {
    int p = PG_DISKS; building = p; pg[p].title = L"Disks and partitions"; pg[p].sub = L"HDDs, SSDs, M.2/NVMe and USB sticks, with the partition map — including hidden, letterless, EFI and recovery partitions.";
    dList = mkList(D_LIST); lvInit(dList, {{L"#", 40}, {L"Model", 250}, {L"Type", 120}, {L"Size", 90}, {L"Table", 70}, {L"Letters", 90}, {L"Notes", 200}}, {3}); mkBtn(L"↻ Refresh list", D_REFRESH); dHint = mkLbl(L"", cMUTED);
    dBar = mk(L"RcBar", L"", 0, D_BAR); dPList = mkList(D_PLIST); lvInit(dPList, {{L"#", 36}, {L"HDD / SSD", 210}, {L"Type", 170}, {L"File system", 80}, {L"Label", 110}, {L"Start (sector)", 100}, {L"Size", 80}, {L"Used / free", 170}, {L"In Windows", 120}, {L"Name", 110}, {L"Status", 140}, {L"Note", 260}}, {5, 6});
    mkBtn(L"Recover files from this partition", D_RECOVER, 1); mkBtn(L"View first sector (hex)", D_HEX); mkBtn(L"What do these terms mean?", D_HELP); mkBtn(L"Drive letter…", D_LETTER); mkBtn(L"Repair RAW partition…", D_RAWFIX); dInfo = mkInfo(D_INFO);
    pg[p].layout = [](int w, int h) { const int P = PG_DISKS; pg[P].cards.clear(); card(P, 24, 78, w - 48, 172, L"Connected disks"); card(P, 24, 258, w - 48, h - 270, L"Map and partitions of the selected disk");
        at(dList, 38, 112, w - 76, 100); at(ctl_(P, D_REFRESH), 38, 218, 130, 26); at(dHint, 180, 222, w - 230, 20);
        int y = 258 + 36; at(dBar, 38, y, w - 76, 52); int bh = h - 270; at(dPList, 38, y + 58, w - 76, std::max(60, bh - 36 - 58 - 150)); int by = 258 + bh - 140; at(ctl_(P, D_RECOVER), 38, by, 250, 30); at(ctl_(P, D_HEX), 298, by, 170, 30); at(ctl_(P, D_HELP), 476, by, 200, 30); at(ctl_(P, D_LETTER), 684, by, 140, 30); at(ctl_(P, D_RAWFIX), 832, by, 190, 30); at(dInfo, 38, by + 38, w - 76, 96); };
    pg[p].cmd = [](int id, int ev) { const DiskInfo* d; const Partition* q;
        if (id == D_HELP) info(GLOSSARY_PARTS, "Partitions: what each thing means"); else if (id == D_REFRESH) refreshDisks(); else if (id == D_RECOVER && selPart(d, q)) recoverFromPartition(*d, *q);
        else if (id == D_LETTER) openLetters(selPart(d, q) ? d->number : -1, selPart(d, q) ? q->start : 0);
        else if (id == D_RAWFIX && selPart(d, q)) repairRaw(*d, *q);
        else if (id == D_HEX && selPart(d, q)) { Device dv; std::string e; if (!dv.open(d->path(), d->sector, false, e)) { warn(e, "Read"); return; } setText(dInfo, "First sector of partition " + std::to_string(q->index) + " (offset " + std::to_string(q->start) + ") — " + q->fs + "\r\n\r\n" + hexdump(dv.read(q->start, 512), q->start)); } };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom == D_LIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) onDiskSelected();
        if (n->idFrom == D_PLIST && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) { int i = lvSel(dPList); barSel = -1; if (i >= 0 && i < (int)dRows.size()) for (size_t k = 0; k < barSegs.size(); k++) if (barSegs[k].row == dRows[i]) barSel = (int)k; InvalidateRect(dBar, 0, TRUE); } return 0; };
}

// ================================================================== page: lost partitions
enum { L_DISK = 300, L_REFRESH, L_FAST, L_FULL, L_START, L_STOP, L_PROG, L_LIST, L_RECOVER, L_STYLE, L_WRITE, L_HELP };
static HWND lDisk, lFast, lFull, lStart, lStop, lProg, lMsg, lList, lStyle; static std::vector<Partition> lFound; static Layout lLayout; static int lDiskNo = -1; static Control lctl;
static void buildLost() {
    int p = PG_LOST; building = p; pg[p].title = L"Lost partitions"; pg[p].sub = L"Finds deleted, accidentally formatted or damaged-table partitions through their boot sectors (NTFS, exFAT, FAT32, FAT16). The search is read-only.";
    mkLbl(L"Disk:"); lDisk = mkCombo(L_DISK); diskCombos.push_back(lDisk); mkBtn(L"↻ Refresh", L_REFRESH); lFast = mk(L"BUTTON", L"Fast (every 1 MiB — seconds on SSD; ideal for aligned partitions)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, L_FAST); setCheck(lFast, true);
    lFull = mk(L"BUTTON", L"Full (every sector — reads the whole disk)", BS_AUTORADIOBUTTON, L_FULL); lStart = mkBtn(L"Find partitions", L_START, 1); lStop = mkBtn(L"Stop", L_STOP); EnableWindow(lStop, FALSE); lProg = mk(PROGRESS_CLASSW, L"", 0, L_PROG); lMsg = mkLbl(L"", cMUTED);
    lList = mkList(L_LIST); lvInit(lList, {{L"#", 36}, {L"File system", 80}, {L"Start (sector)", 120}, {L"Size", 100}, {L"Label", 120}, {L"Confidence", 80}, {L"In table?", 90}, {L"Note", 320}}, {2, 3});
    mkBtn(L"Recover files from the selected partition", L_RECOVER, 1); mkLbl(L"Write to table:"); lStyle = mkCombo(L_STYLE); comboAdd(lStyle, "GPT"); comboAdd(lStyle, "MBR"); SendMessage(lStyle, CB_SETCURSEL, 0, 0); mkBtn(L"Write selected…", L_WRITE); mkBtn(L"What are the found ones?", L_HELP);
    mkLbl(L"Writing to the table modifies the disk (with automatic backup and confirmation). To just copy your files, prefer 'Recover files' — it writes nothing to the disk.", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_LOST; pg[P].cards.clear(); card(P, 24, 78, w - 48, 134, L"Search", L"1"); card(P, 24, 220, w - 48, h - 232, L"Partitions found", L"2"); auto& k = pg[P].kids;
        at(k[0], 38, 118, 50, 20); atc(lDisk, 90, 114, 520); at(ctl_(P, L_REFRESH), 620, 113, 110, 26); at(lFast, 38, 148, 470, 22); at(lFull, 520, 148, 340, 22); at(lStart, 38, 176, 170, 30); at(lStop, 216, 176, 70, 30); at(lProg, 296, 183, 240, 16); at(lMsg, 546, 182, w - 600, 20);
        int bh = h - 232; at(lList, 38, 256, w - 76, std::max(60, bh - 36 - 90)); int by = 220 + bh - 80; at(ctl_(P, L_RECOVER), 38, by, 320, 30); at(k[k.size() - 4 + 0 * 1], 380, by + 6, 120, 20); atc(lStyle, 500, by + 2, 70); at(ctl_(P, L_WRITE), 580, by, 170, 30); at(ctl_(P, L_HELP), 758, by, 220, 30); at(k.back(), 38, by + 38, w - 76, 34); };
    pg[p].cmd = [](int id, int ev) {
        if (id == L_HELP) info(GLOSSARY_PARTS, "Extra partitions found");
        else if (id == L_REFRESH) refreshDisks();
        else if (id == L_STOP) lctl.cancel = true;
        else if (id == L_START) { const DiskInfo* d = diskOf(lDisk); if (!d) return; if (!gAdmin) { warn("Run as administrator to read disks."); return; } DiskInfo dk = *d; bool full = checked(lFull); lctl = Control(); lctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(lProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(lMsg, m); }); };
            EnableWindow(lStart, FALSE); EnableWindow(lStop, TRUE); ListView_DeleteAllItems(lList); lFound.clear(); lDiskNo = dk.number;
            thread([dk, full] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { EnableWindow(lStart, TRUE); EnableWindow(lStop, FALSE); warn(e, "Disk"); }); return; }
                Layout L = parse_layout(dv.reader(), dv.size ? dv.size : dk.size, dk.sector); auto res = scan_partitions(dv.reader(), dv.size ? dv.size : dk.size, lctl, full, dk.sector); bool c = lctl.cancel;
                postFn([=] { lLayout = L; lFound = res; EnableWindow(lStart, TRUE); EnableWindow(lStop, FALSE); SendMessage(lProg, PBM_SETPOS, 0, 0);
                    for (auto& q : res) { bool in = false; for (auto& x : L.parts) if (x.start + 512 > q.start && x.start < q.start + 512) in = true; lvAddT(lList, {std::to_string(q.index), q.fs, std::to_string(q.start / dk.sector), fmt_size(q.size), q.label, q.confidence, in ? "already listed in the table" : "MISSING from the table", q.note}); }
                    setText(lMsg, std::to_string(res.size()) + " partition(s) found" + (c ? " (cancelled)" : "")); if (res.empty() && !c) info("No partitions found. Try the Full search.", "Partitions"); }); }); }
        else if (id == L_RECOVER) { int i = lvSel(lList); const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == lDiskNo) d = &x; if (i < 0 || i >= (int)lFound.size() || !d) { info("Select a partition from the list.", "Partition"); return; } recoverFromPartition(*d, lFound[i]); }
        else if (id == L_WRITE) { const DiskInfo* d = nullptr; for (auto& x : gDisks) if (x.number == lDiskNo) d = &x; std::vector<Partition> sel; for (int i = ListView_GetNextItem(lList, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(lList, i, LVNI_SELECTED)) sel.push_back(lFound[i]);
            if (!d || sel.empty()) { info("Select the partitions you want to write to the table.", "Partition"); return; } bool mbr = cursel(lStyle) == 1; Layout L = lLayout; std::string extra; if (L.style != "RAW" && !L.parts.empty() && L.style != (mbr ? "MBR" : "GPT")) extra = "WARNING: the disk uses " + L.style + "; it will be converted to " + (mbr ? "MBR" : "GPT") + ".\r\n\r\n";
            writeFlow(*d, [=](Device& dv) { std::vector<Partition> keep; for (auto& q : L.parts) { bool ov = false; for (auto& s : sel) if (q.start < s.end() && s.start < q.end()) ov = true; if (!ov && q.fs != "vazio") keep.push_back(q); }
                for (auto& s : sel) keep.push_back(s); std::sort(keep.begin(), keep.end(), [](auto& a, auto& b) { return a.start < b.start; }); int n = 1; for (auto& q : keep) q.index = n++; return mbr ? plan_write_mbr(dv, keep) : plan_write_gpt(dv, keep, L.style == "GPT" ? L.disk_guid : ""); }, extra); } };
}

// The partition may be mounted as RAW: lock and dismount it so Windows accepts the write.
static void repairRaw(const DiskInfo& d, const Partition& p) {
    if (!gAdmin) { warn("Run as administrator to repair partitions."); return; }
    auto lock = std::make_shared<HANDLE>(INVALID_HANDLE_VALUE); u64 start = p.start, size = p.size; int disk = d.number;
    writeFlow(d, [=](Device& dv) { return rawfix::plan_repair_boot(dv, start, size); }, "", [=] {
        std::wstring vn = find_volume(disk, start, 0); if (vn.empty()) return; if (vn.back() == L'\\') vn.pop_back();
        *lock = CreateFileW(vn.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); DWORD r;
        if (*lock == INVALID_HANDLE_VALUE || !DeviceIoControl(*lock, FSCTL_LOCK_VOLUME, 0, 0, 0, 0, &r, 0)) throw std::runtime_error("the partition is in use (close programs and windows using it)");
        DeviceIoControl(*lock, FSCTL_DISMOUNT_VOLUME, 0, 0, 0, 0, &r, 0); });
    if (*lock != INVALID_HANDLE_VALUE) CloseHandle(*lock);   // Windows mounts it again
}

// ================================================================== página: setor zero / tabelas
enum { S_DISK = 400, S_REFRESH, S_READ, S_BACKUP, S_REPAIR, S_RESTORE, S_OUT };
static HWND sDisk, sOut;
static void buildSector() {
    int p = PG_SECTOR; building = p; pg[p].title = L"Sector zero and partition tables"; pg[p].sub = L"View sector 0 (MBR) and the GPT, back up and restore. If the table is corrupted, repair the GPT from the copy at the end of the disk or rebuild it with the partition search.";
    mkLbl(L"Disk:"); sDisk = mkCombo(S_DISK); diskCombos.push_back(sDisk); mkBtn(L"↻ Refresh", S_REFRESH); mkBtn(L"Read sector 0 and diagnose", S_READ, 1); mkBtn(L"Back up (MBR + GPT)…", S_BACKUP);
    mkBtn(L"Repair GPT (use the good copy)", S_REPAIR); mkBtn(L"Restore from a backup…", S_RESTORE); mkLbl(L"Table erased completely? Use ‘Lost partitions’ to rebuild it.", cMUTED); sOut = mkInfo(S_OUT);
    pg[p].layout = [](int w, int h) { const int P = PG_SECTOR; pg[P].cards.clear(); card(P, 24, 78, w - 48, 108, L"Disk", L"1"); card(P, 24, 194, w - 48, 82, L"Repair (writes to the disk — automatic backup + confirmation)", L"2"); card(P, 24, 284, w - 48, h - 296, L"Diagnostics and sector 0"); auto& k = pg[P].kids;
        at(k[0], 38, 118, 50, 20); atc(sDisk, 90, 114, 560); at(ctl_(P, S_REFRESH), 660, 113, 110, 26); at(ctl_(P, S_READ), 38, 148, 220, 30); at(ctl_(P, S_BACKUP), 268, 148, 220, 30);
        at(ctl_(P, S_REPAIR), 38, 232, 230, 30); at(ctl_(P, S_RESTORE), 278, 232, 200, 30); at(k[k.size() - 2], 490, 238, w - 530, 20); at(sOut, 38, 322, w - 76, std::max(60, h - 296 - 50)); };
    pg[p].cmd = [](int id, int ev) { const DiskInfo* d;
        if (id == S_REFRESH) refreshDisks();
        else if (id == S_READ && (d = diskOf(sDisk))) { DiskInfo dk = *d; setText(sOut, "Reading…"); thread([dk] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { setText(sOut, "⚠ " + e + "\r\n\r\nRun as administrator to read disks."); }); return; }
            Bytes s0 = dv.read(0, 512); Layout L = parse_layout(dv.reader(), dv.size ? dv.size : dk.size, dk.sector); std::string t = "Disk " + std::to_string(dk.number) + " — " + dk.name + " — " + fmt_size(dv.size) + " — sector " + std::to_string(dk.sector) + " B\r\n\r\n" + describe_layout(L) + "\r\n";
            for (auto& q : L.parts) t += "  #" + std::to_string(q.index) + "  " + q.type_name + "  " + q.fs + "  start " + std::to_string(q.start / dk.sector) + "  " + fmt_size(q.size) + (q.hidden ? "  [oculta]" : "") + "\r\n"; t += "\r\nSector 0 (512 bytes):\r\n" + hexdump(s0); postFn([t] { setText(sOut, t); }); }); }
        else if (id == S_BACKUP && (d = diskOf(sDisk))) { std::string f = pickFile(true, L"Backup (*.frbk)\0*.frbk\0", L"frbk"); if (f.empty()) return; DiskInfo dk = *d; thread([dk, f] { Device dv; std::string e; if (!dv.open(dk.path(), dk.sector, false, e)) { postFn([e] { warn(e, "Disk"); }); return; } make_backup(dv, f); postFn([f] { info("Backup saved to:\n" + f); }); }); }
        else if (id == S_REPAIR && (d = diskOf(sDisk))) writeFlow(*d, [](Device& dv) { return plan_repair_gpt(dv); });
        else if (id == S_RESTORE && (d = diskOf(sDisk))) { std::string f = pickFile(false, L"Backup (*.frbk) or sector 0 (512 bytes)\0*.frbk;*.bin;*.img\0All\0*.*\0"); if (!f.empty()) writeFlow(*d, [f](Device& dv) { return plan_restore(dv, f); }); } };
}

#include "gui_storage.h"
#include "gui_winfix.h"
#include "gui_boot.h"
#include "gui_parts.h"
#include "gui_ptedit.h"
#include "gui_letters.h"
static void openLetters(int disk, u64 off) { wWantDisk = disk; wWantOff = off; setText(wMsg, ""); showPage(PG_LETTERS); }
#include "gui_optical.h"
#include "gui_floppy.h"
#include "filefix.h"
#include "isofix.h"
#include "mp4fix.h"
namespace fix_ui {   // corrupted files and videos (data-repair\)
#include "gui_files.h"
#include "gui_video.h"
}

// ================================================================== programa
struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"RECOVERY", -1}, {L"File recovery", PG_FILES}, {L"CD, DVD and Blu-ray", PG_OPTICAL}, {L"Floppy disks", PG_FLOPPY}, {L"DISKS AND PARTITIONS", -1}, {L"Disks and partitions", PG_DISKS}, {L"Lost partitions", PG_LOST}, {L"Sector zero / tables", PG_SECTOR}, {L"Explore partitions", PG_BROWSE}, {L"Backup & mirror", PG_CLONE}, {L"Partition converter", PG_CONV}, {L"Partitioner", PG_PART}, {L"Drive letters", PG_LETTERS}, {L"STORAGE HEALTH & REPAIR", -1}, {L"Health & diagnostics", PG_HEALTH}, {L"Disk rescue", PG_RESCUE}, {L"USB drives & cards", PG_USB}, {L"Bootable USB drive", PG_BOOT}, {L"Phones & tablets", PG_PHONE}, {L"REPAIR", -1}, {L"Repair files", PG_FIXF}, {L"Repair videos", PG_VREPAIR}, {L"Windows repair", PG_WINFIX}};
static const wchar_t* PAGE_NAMES[] = {L"files", L"optical", L"disks", L"lost", L"sector", L"browse", L"clone", L"conv", L"partitioner", L"letters", L"health", L"rescue", L"usb", L"boot", L"phone", L"floppy", L"fixfiles", L"vrepair", L"winfix"};
static void appInit(HINSTANCE hi);
static void appStart() { refreshDisks(); }
static void appPageShown(int i) { if (i == PG_LETTERS) lettersRefresh(); static bool phoneInit = false; if (i == PG_PHONE && !phoneInit) { phoneInit = true; phoneRefresh(); } }
static void appTimer(WPARAM w) { if (w == 1) { KillTimer(hMain, 1); applyFilter(); } }
static void appCancel() { if (busy) ctl.cancel = true; yctl.cancel = true; btctl.cancel = true; fix_ui::fxctl.cancel = true; fix_ui::vrctl.cancel = true; }
static void onDisksChanged() {
    for (HWND c : diskCombos) fillDiskCombo(c); storageDisksChanged(); bootDisksChanged(); partsDisksChanged(); fillDisksList(); onSource(); loadPartitioner(); opticalRefresh();
    if (lvSel(dList) < 0 && ListView_GetItemCount(dList) > 0) ListView_SetItemState(dList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}
static void appInit(HINSTANCE hi) { pe::Model::trfn = [](const std::string& s) { return tr(s); }; WNDCLASSEXW wc{sizeof wc}; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.lpfnWndProc = barProc; wc.lpszClassName = L"RcBar"; RegisterClassExW(&wc); wc.lpfnWndProc = pmapProc; wc.lpszClassName = L"RcPmap"; RegisterClassExW(&wc); registerStorageClasses(hi);
    buildFiles(); buildDisks(); buildLost(); buildSector(); buildBrowse(); buildClone(); buildConv(); buildOptical(); buildPart(); buildLetters(); buildHealth(); buildRescue(); buildUsb(); buildBoot(); buildPhone(); buildFloppy(); fix_ui::buildFixFiles(); fix_ui::buildVRepair(); buildWinFix(); refreshSources(); }
#include "ui_main.h"
