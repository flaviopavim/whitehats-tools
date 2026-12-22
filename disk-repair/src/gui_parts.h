#pragma once
// Partition pages (included by gui.cpp): Explore partitions, Backup and mirror, Converter.
#include "clone.h"

#include "mirror.h"

static std::string partLabel(const Partition& p, u32 sector, const std::string& disk = "") {
    (void)sector; std::string s = "#" + std::to_string(p.index) + " · " + (p.fs.empty() ? p.type_name : p.fs) + " · " + fmt_size(p.size); if (p.letter) s += std::string(" · ") + p.letter + ":"; if (!p.name.empty()) s += " · " + fi::clean_name(p.name); if (!p.label.empty()) s += " · “" + p.label + "”"; if (!disk.empty()) s += "  ⟶  " + disk; return s;
}
// ================================================================== explore partitions
enum { B_DISK = 1000, B_REFRESH, B_IMAGE, B_PLIST, B_INFO, B_FLIST, B_UP, B_EXSEL, B_EXALL, B_RECOVER, B_HEX, B_PATH, B_PROG };
static HWND bDisk, bPList, bInfo, bFList, bPath, bProg, bL0, bHint; static Control bctl;
static std::shared_ptr<Device> bDev; static Layout bL; static std::vector<fi::FsInfo> bI; static int bSel = -1; static std::shared_ptr<fi::ExtFs> bExt; static std::vector<u32> bStack; static std::vector<std::string> bNames; static std::vector<fi::ExtEntry> bEnt; static std::string bSrcName; static bool bBusy = false;
static void browseSetBusy(bool b) { bBusy = b; for (int id : {B_EXSEL, B_EXALL, B_UP}) EnableWindow(ctl_(PG_BROWSE, id), !b); }
static std::string fmtTime(i64 t) { if (t <= 0) return ""; time_t x = (time_t)t; struct tm m; localtime_s(&m, &x); char b[40]; strftime(b, sizeof b, "%Y-%m-%d %H:%M", &m); return b; }
static void browseList() {
    ListView_DeleteAllItems(bFList); bEnt.clear(); std::string path = "/"; for (auto& n : bNames) path += n + "/"; setText(bPath, bExt ? path : ""); if (!bExt) return;
    bEnt = bExt->list(bStack.empty() ? 2 : bStack.back()); for (auto& e : bEnt) lvAdd(bFList, {e.name, e.type == 2 ? tr("Folder") : e.type == 7 ? tr("Symbolic link") : tr("File"), e.type == 1 ? fmt_size(e.size) : "", fmtTime(e.mtime)});
    if (bEnt.empty()) setText(bPath, path + "   " + tr("(empty)"));
}
static void browseShowPart() {
    bExt.reset(); bStack.clear(); bNames.clear(); ListView_DeleteAllItems(bFList); bEnt.clear(); int i = lvSel(bPList); if (i < 0 || i >= (int)bL.parts.size() || !bDev) { setText(bInfo, ""); setText(bPath, ""); return; } bSel = i; const Partition& p = bL.parts[i]; const fi::FsInfo& r = bI[i]; std::string t;
    t += "File system: " + r.fs + "\r\n"; if (!r.label.empty()) t += "Label: " + r.label + "\r\n"; if (!r.uuid.empty()) t += "Identifier (UUID/serial): " + r.uuid + "\r\n";
    t += "Partition: starts at sector " + std::to_string(p.start / bL.sector) + " · size " + fmt_size(p.size) + " · table type: " + p.type_name + (p.name.empty() ? "" : " · name: " + fi::clean_name(p.name)) + "\r\n";
    if (r.size && r.size + 4 * MB < p.size) t += "The file system occupies " + fmt_size(r.size) + ", less than the partition (" + fmt_size(p.size - r.size) + " left over — not extended).\r\n"; else if (r.size > p.size + MB) t += "⚠ The file system declares " + fmt_size(r.size) + ", LARGER than the partition: wrong table or bad copy.\r\n";
    if (r.hasUsage) t += "Used: " + fmt_size(r.used) + " · free: " + fmt_size(r.free) + "\r\n"; if (r.entropy >= 0) t += "Content entropy: " + std::to_string(r.entropy).substr(0, 4) + " of 8\r\n"; if (!r.notes.empty()) t += "\r\n" + r.notes + "\r\n";
    if (r.browsable) { bExt = std::make_shared<fi::ExtFs>(); auto dev = bDev; u64 st = p.start, sz = p.size; std::string e; if (bExt->open([dev, st, sz](u64 o, u64 n) -> Bytes { if (o >= sz) return {}; return dev->read(st + o, std::min<u64>(n, sz - o)); }, e)) { t += "\r\nRead-only: browse the folders below (double-click) and extract to Windows.\r\n"; browseList(); } else { t += "\r\nCould not open as ext: " + e + "\r\n"; bExt.reset(); } }
    else if (r.family == "windows") t += "\r\nUse the “File recovery” page to read/recover (NTFS, FAT and exFAT have a full reader, including deleted files).\r\n";
    else if (r.family == "linux" || r.family == "raw") t += "\r\nTo try rescuing files even without a file system reader, use “File recovery” (deep signature scan).\r\n";
    setText(bInfo, t);
}
static void browseOpenSource(std::shared_ptr<Device> dev, const std::string& name) {
    thread_com([dev, name] { Layout L = parse_layout(dev->reader(), dev->size, dev->sector); if (L.parts.empty()) { Partition q; q.index = 1; q.start = 0; q.size = dev->size; q.type_name = L.style == "RAW" ? "(no table — image of a single partition)" : "(empty)"; if (L.style == "RAW") L.parts.push_back(q); }
        std::vector<fi::FsInfo> infos; probeParts(*dev, L, &infos); postFn([dev, L, infos, name] { bDev = dev; bL = L; bI = infos; bSrcName = name; ListView_DeleteAllItems(bPList); bExt.reset(); ListView_DeleteAllItems(bFList); setText(bPath, "");
            for (size_t i = 0; i < L.parts.size(); i++) { auto& p = L.parts[i]; auto& r = infos[i]; lvAdd(bPList, {std::to_string(p.index), fmt_size(p.size), p.type_name, r.fs, fi::clean_name(r.label.empty() ? p.name : r.label), r.hasUsage ? fmt_size(r.used) + " / " + fmt_size(r.size) : "", r.browsable ? tr("yes (read-only)") : ""}); }
            setText(bHint, name + " · " + L.style + " · " + std::to_string(L.parts.size()) + " partition(s)" + (L.issues.empty() ? "" : " · ⚠ " + L.issues[0])); if (!L.parts.empty()) { ListView_SetItemState(bPList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); } else setText(bInfo, "No partition found. Try “Lost partitions”."); }); });
}
static void browseLoadDisk() {
    const DiskInfo* d = diskOf(bDisk); if (!d) return; if (!gAdmin) { warn("Run as administrator to read disks."); return; } DiskInfo dk = *d; auto dev = std::make_shared<Device>(); std::string e; if (!dev->open(dk.path(), dk.sector, false, e)) { warn(e, "Disk"); return; } if (!dev->size) dev->size = dk.size; setText(bInfo, "Reading partitions…"); browseOpenSource(dev, dk.label());
}
static void buildBrowse() {
    int p = PG_BROWSE; building = p; pg[p].title = L"Explore partitions"; pg[p].sub = L"Reads whatever it can from each partition — Windows (NTFS, FAT, exFAT), Linux (ext2/3/4 with browsing and extraction; Btrfs, XFS, F2FS, swap, LVM, RAID, LUKS recognized) and RAW. Read-only.";
    bL0 = mkLbl(L"Disk:"); bDisk = mkCombo(B_DISK); diskCombos.push_back(bDisk); mkBtn(L"↻ Refresh", B_REFRESH); mkBtn(L"Read disk", B_PLIST, 1); mkBtn(L"Open image (.img/.vhd/.iso)…", B_IMAGE); bHint = mkLbl(L"", cMUTED);
    bPList = mkList(B_PLIST + 100); lvInit(bPList, {{L"#", 34}, {L"Size", 84}, {L"Table type", 190}, {L"File system", 150}, {L"Label", 120}, {L"Used / total", 150}, {L"Browsable", 110}}, {1}); bInfo = mkInfo(B_INFO);
    bFList = mkList(B_FLIST); lvInit(bFList, {{L"Name", 380}, {L"Type", 110}, {L"Size", 100}, {L"Modified", 140}}, {2}); bPath = mkLbl(L"", cMUTED); mkBtn(L"↑ Up", B_UP); mkBtn(L"Extract selected…", B_EXSEL, 1); mkBtn(L"Extract the whole partition…", B_EXALL); mkBtn(L"File recovery…", B_RECOVER); mkBtn(L"First sector (hex)", B_HEX); bProg = mkLbl(L"", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_BROWSE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 262, L"Partitions", L"1"); card(P, 24, 348, w - 48, h - 360, L"Selected partition contents", L"2");
        at(bL0, 38, 118, 50, 20); atc(bDisk, 90, 114, 420); at(ctl_(P, B_REFRESH), 520, 113, 100, 26); at(ctl_(P, B_PLIST), 628, 112, 110, 28); at(ctl_(P, B_IMAGE), 746, 113, 230, 26); at(bHint, 38, 146, w - 76, 20); at(bPList, 38, 170, w - 76, 160);
        int ih = 118; at(bInfo, 38, 388, w - 76, ih); at(bPath, 38, 388 + ih + 6, w - 76 - 20, 20); int ly = 388 + ih + 30; int lh = std::max(60, h - 12 - 70 - ly); at(bFList, 38, ly, w - 76, lh); int by = h - 12 - 60;
        at(ctl_(P, B_UP), 38, by, 80, 28); at(ctl_(P, B_EXSEL), 126, by, 190, 28); at(ctl_(P, B_EXALL), 324, by, 200, 28); at(ctl_(P, B_RECOVER), 532, by, 200, 28); at(ctl_(P, B_HEX), 740, by, 170, 28); at(bProg, 38, by + 34, w - 76, 20); };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom == B_PLIST + 100 && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) browseShowPart();
        if (n->idFrom == B_FLIST && n->code == NM_DBLCLK) { int i = lvSel(bFList); if (i >= 0 && i < (int)bEnt.size() && bEnt[i].type == 2 && !bBusy) { bStack.push_back(bEnt[i].ino); bNames.push_back(bEnt[i].name); browseList(); } } return 0; };
    pg[p].cmd = [](int id, int ev) {
        if (id == B_REFRESH) refreshDisks(); else if (id == B_PLIST) browseLoadDisk();
        else if (id == B_IMAGE) { std::string f = pickFile(false, L"Images (*.img;*.vhd;*.iso;*.bin;*.dd;*.raw)\0*.img;*.vhd;*.iso;*.bin;*.dd;*.raw\0All\0*.*\0"); if (f.empty()) return; auto dev = std::make_shared<Device>(); std::string e; if (!dev->open(f, 512, false, e)) { warn(e, "Image"); return; } u64 pay = cl::image_payload(f); if (pay) dev->size = pay; setText(bInfo, "Reading image…"); browseOpenSource(dev, f); }
        else if (id == B_UP) { if (!bStack.empty() && !bBusy) { bStack.pop_back(); bNames.pop_back(); browseList(); } }
        else if (id == B_RECOVER) showPage(PG_FILES);
        else if (id == B_HEX) { if (!bDev || bSel < 0 || bSel >= (int)bL.parts.size()) { info("Select a partition.", "Partition"); return; } auto& q = bL.parts[bSel]; setText(bInfo, "First sector of partition " + std::to_string(q.index) + " (offset " + std::to_string(q.start) + ")\r\n\r\n" + hexdump(bDev->read(q.start, 512), q.start, 512)); }
        else if (id == B_EXSEL || id == B_EXALL) { if (!bExt || bBusy) { info("Select an ext2/3/4 partition to extract files.", "Extract"); return; } std::vector<fi::ExtEntry> sel; bool all = id == B_EXALL;
            if (all) sel = bExt->list(2); else { for (int i = -1; (i = ListView_GetNextItem(bFList, i, LVNI_SELECTED)) >= 0;) if (i < (int)bEnt.size()) sel.push_back(bEnt[i]); if (sel.empty()) { info("No item selected.", "Extract"); return; } }
            std::string dst = pickFolder(L"Destination folder in Windows"); if (dst.empty()) return; bctl = Control(); bctl.hook = [](u64, u64, const std::string& m) { postFn([m] { setText(bProg, m); }); }; browseSetBusy(true); auto ext = bExt;
            thread_com([sel, dst, ext] { fi::ExtractStats st; for (auto& e : sel) fi::extract(*ext, e, fsys::u8path(dst), bctl, st); postFn([st, dst] { browseSetBusy(false); std::string t = std::to_string(st.files) + " files (" + fmt_size(st.bytes) + ") in " + std::to_string(st.dirs) + " folders" + (st.skipped ? " · skipped (links/devices/encrypted): " + std::to_string(st.skipped) : "") + (st.failed ? " · failures: " + std::to_string(st.failed) : ""); setText(bProg, t); for (auto& n : st.notes) t += "\n" + n; info(t + "\n\nDestination: " + dst, "Extraction finished"); }); }); }
    };
}

// ================================================================== backup e espelho
enum { K_MODE = 1100, K_REFRESH, K_SDISK, K_SPART, K_SIMG, K_SPICK, K_DDISK, K_DPART, K_DIMG, K_DPICK, K_FMT, K_VERIFY, K_NEWID, K_START, K_STOP, K_PROG, K_LOG, K_FSRC, K_FSPICK, K_FSDRV, K_FDST, K_FDPICK, K_FDDRV, K_FMIRROR, K_FSKIP, K_FTOL };
static HWND kMode, kSDisk, kSPart, kSImg, kDDisk, kDPart, kDImg, kFmt, kVerify, kNewId, kProg, kLog, kSum, kL[8], kFSrc, kFDst, kFSDrv, kFDDrv, kFL[2], kFMirror, kFSkip, kFTol; static Control kctl; static bool kBusy = false; static std::vector<Partition> kSParts, kDParts; static int kSNo = -1, kDNo = -1;
static void kLogAdd(const std::string& s) { int n = GetWindowTextLengthW(kLog); SendMessage(kLog, EM_SETSEL, n, n); SendMessageW(kLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void kLoadParts(HWND diskCombo, HWND partCombo, std::vector<Partition>* out, int* noOut) {
    SendMessage(partCombo, CB_RESETCONTENT, 0, 0); out->clear(); int i = cursel(diskCombo); if (i < 0 || i >= (int)gDisks.size() || !gAdmin) return; DiskInfo d = gDisks[i]; *noOut = d.number; bool src = partCombo == kSPart;
    thread([d, out, partCombo, src] { Layout L; std::string e; if (!read_disk_layout(d, L, e)) return; Device dv; if (dv.open(d.path(), d.sector, false, e)) probeParts(dv, L); std::sort(L.parts.begin(), L.parts.end(), [](auto& a, auto& b) { return a.start < b.start; });
        postFn([=] { HWND dc = src ? kSDisk : kDDisk; int ci = cursel(dc); if (ci < 0 || ci >= (int)gDisks.size() || gDisks[ci].number != d.number) return; *out = L.parts; SendMessage(partCombo, CB_RESETCONTENT, 0, 0); for (auto& p : *out) comboAdd(partCombo, partLabel(p, d.sector, (d.name.empty() ? "?" : d.name) + " (" + d.kind() + ")")); SendMessage(partCombo, CB_SETCURSEL, 0, 0); }); });
}
static int kModeIdx() { return std::max(0, cursel(kMode)); }
static void kUpdateUi() {
    int m = kModeIdx(); bool sImg = m == 2 || m == 3, dImg = m == 0 || m == 1, sPart = m == 0 || m == 4, dPart = m == 2 || m == 4; bool fm = m == 6, sDisk = !sImg && !fm, dDisk = !dImg && !fm; sPart = sPart && !fm; dPart = dPart && !fm;
    auto vis = [](HWND h, bool v) { ShowWindow(h, v ? SW_SHOW : SW_HIDE); };
    vis(kL[0], sDisk); vis(kSDisk, sDisk); vis(kL[1], sPart); vis(kSPart, sPart); vis(kL[2], sImg); vis(kSImg, sImg); vis(ctl_(PG_CLONE, K_SPICK), sImg);
    vis(kL[3], dDisk); vis(kDDisk, dDisk); vis(kL[4], dPart); vis(kDPart, dPart); vis(kL[5], dImg); vis(kDImg, dImg); vis(ctl_(PG_CLONE, K_DPICK), dImg); vis(kL[6], dImg); vis(kFmt, dImg); vis(kNewId, m == 3 || m == 5); vis(kFL[0], fm); vis(kFSrc, fm); vis(ctl_(PG_CLONE, K_FSPICK), fm); vis(kFSDrv, fm); vis(kFL[1], fm); vis(kFDst, fm); vis(ctl_(PG_CLONE, K_FDPICK), fm); vis(kFDDrv, fm); vis(kFMirror, fm); vis(kFSkip, fm); vis(kFTol, fm);
    setText(kSum, m == 0 ? "Creates an image file (backup) of ONE partition. The source is only read." : m == 1 ? "Creates an image file (backup) of the WHOLE disk, with its table and all partitions. The source is only read." : m == 2 ? "Writes an image over a partition (restore). The current contents of the destination are ERASED." : m == 3 ? "Writes an image to the whole disk (restore). Everything on the destination is ERASED." : m == 6 ? "Copies a folder, or a whole partition by its letter (e.g. D:\\), to another folder/drive, only what changed. Nothing is deleted: what is left over in the destination goes to _removed_." : m == 4 ? "Copies a partition straight to another (mirror) with no intermediate file. The destination is ERASED and must be the same size or larger." : "Mirrors the WHOLE disk onto another disk (clone). The destination disk is ERASED and must be the same size or larger.");
}
static void kBusySet(bool b) { kBusy = b; EnableWindow(ctl_(PG_CLONE, K_START), !b); EnableWindow(ctl_(PG_CLONE, K_STOP), b); }
struct KJob { int mode; DiskInfo sd, dd; Partition sp, dp; std::string img; bool vhd, verify, newIds; };
static void kRun(KJob j) {
    kctl = Control(); kctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(kProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(kSum, m); }); }; kBusySet(true); kLogAdd("Starting…");
    thread_com([j] { std::string result, err; try {
            bool srcImg = j.mode == 2 || j.mode == 3, dstImg = j.mode == 0 || j.mode == 1; Device src, dst; std::string e; u64 soff = 0, slen = 0, doff = 0, dlen = 0;
            if (srcImg) { u32 sec = j.dd.sector; if (!src.open(j.img, sec, false, e)) throw std::runtime_error(e); slen = cl::image_payload(j.img); src.size = slen; }
            else { if (!src.open(j.sd.path(), j.sd.sector, false, e)) throw std::runtime_error(e); if (!src.size) src.size = j.sd.size; if (j.mode == 0 || j.mode == 4) { soff = j.sp.start; slen = j.sp.size; } else slen = src.size / src.sector * src.sector; }
            if (!dstImg) { if (!dst.open(j.dd.path(), j.dd.sector, true, e)) throw std::runtime_error(e); if (!dst.size) dst.size = j.dd.size; if (j.mode == 2 || j.mode == 4) { doff = j.dp.start; dlen = j.dp.size; } else dlen = dst.size / dst.sector * dst.sector; if (dlen < slen) throw std::runtime_error("the destination (" + fmt_size(dlen) + ") is smaller than the source (" + fmt_size(slen) + ")"); }
            if (dstImg) { auto r = cl::to_image(src, soff, slen, j.img, j.vhd, kctl); if (r.cancelled) result = "Cancelled (partial file removed)."; else result = "Image created: " + j.img + "\nSize: " + fmt_size(slen) + " · SHA-256: " + r.sha256 + (r.badBlocks ? "\n⚠ Blocks with unreadable sectors (written as zero): " + std::to_string(r.badBlocks) : "") + (j.vhd ? "\nFixed .vhd file: mount it in Disk Management › Action › Attach VHD." : ""); }
            else { cl::VolLocks locks; locks.lock(j.dd.number, doff, slen); auto r = cl::copy_range(src, soff, dst, doff, slen, kctl, j.verify);
                if (r.cancelled) result = "Cancelled — the destination is incomplete/inconsistent. Redo the copy before using it."; else { result = "Copy finished: " + fmt_size(slen) + " · SHA-256: " + r.sha256 + (r.badBlocks ? "\n⚠ Unreadable source blocks (zeroed): " + std::to_string(r.badBlocks) : "") + (j.verify ? (r.verified ? "\n✔ Verification: the destination is identical to what was read." : "\n✖ Verification FAILED: the destination differs from the source.") : "");
                    if (j.mode == 3 || j.mode == 5) { std::string f = cl::fix_ids_after_disk_clone(dst, j.newIds); if (!f.empty()) result += "\n" + f; } dst.refresh(); } }
        } catch (std::exception& ex) { err = ex.what(); }
        postFn([result, err] { kBusySet(false); SendMessage(kProg, PBM_SETPOS, 0, 0); kUpdateUi(); if (!err.empty()) { kLogAdd("Failed: " + err); warn(err, "Failed"); } else { kLogAdd(result); info(result, "Done"); } refreshDisks(); }); });
}
static void kFillDrives(HWND c) {
    SendMessage(c, CB_RESETCONTENT, 0, 0); comboAdd(c, "Choose drive…"); DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveType(root); if (t == DRIVE_NO_ROOT_DIR || t == DRIVE_UNKNOWN) continue; wchar_t fs[32] = {}, lab[64] = {}; GetVolumeInformationW(root, lab, 64, 0, 0, 0, fs, 32); ULARGE_INTEGER tot{}, fr{}; GetDiskFreeSpaceExW(root, 0, &tot, &fr);
        comboAdd(c, std::string(1, (char)('A' + i)) + ":\\  ·  " + (fs[0] ? U8(fs) : "?") + "  ·  " + (lab[0] ? U8(lab) : std::string("(no label)")) + "  ·  " + fmt_size(tot.QuadPart) + (t == DRIVE_REMOVABLE ? "  ·  removable" : t == DRIVE_REMOTE ? "  ·  network" : "")); }
    SendMessage(c, CB_SETCURSEL, 0, 0);
}
static void kMirrorRun(const std::string& src, const std::string& dst, mr::Opts o) {
    kctl = Control(); kctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(kProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(kSum, m); }); }; kBusySet(true); kLogAdd("Mirroring " + src + " → " + dst);
    thread_com([src, dst, o] { std::string err, out; try { auto r = mr::run(fsys::u8path(src), fsys::u8path(dst), o, kctl);
            out = std::string(r.cancelled ? "Cancelled. " : "Done. ") + "Copied: " + std::to_string(r.files) + " (" + fmt_size(r.bytes) + ") · iguais (ignorados): " + std::to_string(r.skipped) + (o.mirror ? " · removed from the destination: " + std::to_string(r.removed) : "") + (r.failed ? " · FAILURES: " + std::to_string(r.failed) : "") + (r.bad ? " · unreadable sectors zeroed: " + std::to_string(r.bad) : "");
            if (!r.removedDir.empty() && r.removed) out += "\nWhat no longer exists in the source was MOVED (not deleted) to:\n" + r.removedDir; for (size_t i = 0; i < r.errors.size() && i < 15; i++) out += "\n⚠ " + r.errors[i]; if (r.errors.size() > 15) out += "\n… +" + std::to_string(r.errors.size() - 15) + " warnings"; } catch (std::exception& e) { err = e.what(); }
        postFn([out, err] { kBusySet(false); SendMessage(kProg, PBM_SETPOS, 0, 0); kUpdateUi(); if (!err.empty()) { kLogAdd("Failed: " + err); warn(err, "Failed"); } else { kLogAdd(out); info(out, "File mirror"); } }); });
}
static void buildClone() {
    int p = PG_CLONE; building = p; pg[p].title = L"Partition/disk backup and mirror"; pg[p].sub = L"Saves a partition or disk to an image file (.img / .vhd), restores it, or mirrors directly from one partition/disk to another. The source is only read; the destination is verified by SHA-256.";
    kL[7] = mkLbl(L"Operation:"); kMode = mkCombo(K_MODE); for (auto s : {"Partition → image file (backup)", "Whole disk → image file (backup)", "Image file → partition (restore)", "Image file → whole disk (restore)", "Partition → another partition (direct mirror)", "Disk → another disk (direct mirror/clone)", "Folder or drive → another folder or drive (file mirror)"}) comboAdd(kMode, s); SendMessage(kMode, CB_SETCURSEL, 0, 0); mkBtn(L"↻ Refresh disks", K_REFRESH); kSum = mkLbl(L"", cMUTED);
    kL[0] = mkLbl(L"Disk:"); kSDisk = mkCombo(K_SDISK); diskCombos.push_back(kSDisk); kL[1] = mkLbl(L"Partition:"); kSPart = mkCombo(K_SPART); kL[2] = mkLbl(L"Image file:"); kSImg = mkEdit(K_SIMG); mkBtn(L"Browse…", K_SPICK);
    kL[3] = mkLbl(L"Disk:"); kDDisk = mkCombo(K_DDISK); diskCombos.push_back(kDDisk); kL[4] = mkLbl(L"Partition:"); kDPart = mkCombo(K_DPART); kL[5] = mkLbl(L"Image file:"); kDImg = mkEdit(K_DIMG); mkBtn(L"Browse…", K_DPICK); kL[6] = mkLbl(L"Format:"); kFmt = mkCombo(K_FMT); comboAdd(kFmt, "Raw image (.img) — any tool can read it"); comboAdd(kFmt, "Fixed VHD (.vhd) — Windows mounts it directly"); SendMessage(kFmt, CB_SETCURSEL, 0, 0);
    kVerify = mkCheck(L"Verify the destination after copying (recommended; doubles the time)", K_VERIFY, true); kNewId = mkCheck(L"Generate new disk identifiers (avoids the “duplicate disk” conflict in Windows)", K_NEWID, true); mkBtn(L"Start", K_START, 2); mkBtn(L"Stop", K_STOP); EnableWindow(ctl_(p, K_STOP), FALSE); kProg = mk(PROGRESS_CLASSW, L"", 0, K_PROG); kLog = mkInfo(K_LOG);
    kFL[0] = mkLbl(L"Folder or drive:"); kFSrc = mkEdit(K_FSRC); kFSDrv = mkCombo(K_FSDRV); mkBtn(L"Folder…", K_FSPICK); kFL[1] = mkLbl(L"Folder or drive:"); kFDst = mkEdit(K_FDST); kFDDrv = mkCombo(K_FDDRV); mkBtn(L"Folder…", K_FDPICK);
    kFMirror = mkCheck(L"Mirror: what no longer exists in the source leaves the destination (moved to the _removed_ folder, never deleted)", K_FMIRROR, true); kFSkip = mkCheck(L"Skip identical files (same size and date)", K_FSKIP, true); kFTol = mkCheck(L"Continue if there are unreadable sectors (writes zeros)", K_FTOL, true); kFillDrives(kFSDrv); kFillDrives(kFDDrv);
    pg[p].layout = [](int w, int h) { const int P = PG_CLONE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 96, L"Operation", L"1"); card(P, 24, 182, w - 48, 74, L"Source", L"2"); card(P, 24, 264, w - 48, 106, L"Destination", L"3"); card(P, 24, 378, w - 48, h - 390, L"Run", L"4");
        at(kL[7], 38, 118, 80, 20); atc(kMode, 120, 114, 430); at(ctl_(P, K_REFRESH), 560, 113, 150, 26); at(kSum, 38, 140, w - 76, 20);
        at(kL[0], 38, 218, 50, 20); atc(kSDisk, 90, 214, 430); at(kL[1], 540, 218, 70, 20); atc(kSPart, 612, 214, w - 48 - 612 - 4); at(kL[2], 38, 218, 130, 20); at(kSImg, 170, 214, w - 48 - 170 - 120, 24); at(ctl_(P, K_SPICK), w - 24 - 14 - 90, 213, 90, 26);
        at(kL[3], 38, 300, 50, 20); atc(kDDisk, 90, 296, 430); at(kL[4], 540, 300, 70, 20); atc(kDPart, 612, 296, w - 48 - 612 - 4); at(kL[5], 38, 300, 130, 20); at(kDImg, 170, 296, w - 48 - 170 - 120, 24); at(ctl_(P, K_DPICK), w - 24 - 14 - 90, 295, 90, 26); at(kL[6], 38, 336, 70, 20); atc(kFmt, 110, 332, 400);
        at(kVerify, 38, 416, w - 76, 20); at(kNewId, 38, 440, w - 76, 20); at(kFMirror, 38, 440, w - 76, 20); at(kFSkip, 38, 464, (w - 76) / 2, 20); at(kFTol, 38 + (w - 76) / 2, 464, (w - 76) / 2, 20); at(ctl_(P, K_START), 38, 494, 160, 34); at(ctl_(P, K_STOP), 206, 494, 80, 34); at(kProg, 300, 504, w - 48 - 300 - 14, 16); at(kLog, 38, 540, w - 76, std::max(50, h - 540 - 24));
        at(kFL[0], 38, 218, 130, 20); at(kFSrc, 170, 214, w - 48 - 170 - 240, 24); atc(kFSDrv, w - 24 - 14 - 90 - 8 - 130, 214, 130); at(ctl_(P, K_FSPICK), w - 24 - 14 - 90, 213, 90, 26);
        at(kFL[1], 38, 300, 130, 20); at(kFDst, 170, 296, w - 48 - 170 - 240, 24); atc(kFDDrv, w - 24 - 14 - 90 - 8 - 130, 296, 130); at(ctl_(P, K_FDPICK), w - 24 - 14 - 90, 295, 90, 26); };
    pg[p].cmd = [](int id, int ev) {
        if (id == K_REFRESH) refreshDisks(); else if (id == K_STOP) kctl.cancel = true; else if (id == K_MODE && ev == CBN_SELCHANGE) kUpdateUi();
        else if (id == K_SDISK && ev == CBN_SELCHANGE) kLoadParts(kSDisk, kSPart, &kSParts, &kSNo); else if (id == K_DDISK && ev == CBN_SELCHANGE) kLoadParts(kDDisk, kDPart, &kDParts, &kDNo);
        else if (id == K_SPICK) { std::string f = pickFile(false, L"Images (*.img;*.vhd;*.bin;*.dd;*.raw)\0*.img;*.vhd;*.bin;*.dd;*.raw\0All\0*.*\0"); if (!f.empty()) setText(kSImg, f); }
        else if (id == K_DPICK) { bool vhd = cursel(kFmt) == 1; std::string f = pickFile(true, vhd ? L"VHD (*.vhd)\0*.vhd\0" : L"Image (*.img)\0*.img\0", vhd ? L"vhd" : L"img"); if (!f.empty()) setText(kDImg, f); }
        else if (id == K_FMT && ev == CBN_SELCHANGE) { std::string f = trim_s(text(kDImg)); bool vhd = cursel(kFmt) == 1; auto dot = f.rfind('.'); if (!f.empty() && dot != std::string::npos && f.size() - dot <= 5) setText(kDImg, f.substr(0, dot) + (vhd ? ".vhd" : ".img")); }
        else if ((id == K_FSDRV || id == K_FDDRV) && ev == CBN_SELCHANGE) { HWND c = id == K_FSDRV ? kFSDrv : kFDDrv; if (cursel(c) > 0) setText(id == K_FSDRV ? kFSrc : kFDst, text(c).substr(0, 3)); }
        else if (id == K_FSPICK || id == K_FDPICK) { std::string f = pickFolder(id == K_FSPICK ? L"Source folder" : L"Destination folder"); if (!f.empty()) setText(id == K_FSPICK ? kFSrc : kFDst, f); }
        else if (id == K_START && kModeIdx() == 6) {
            if (kBusy) return; std::string s = trim_s(text(kFSrc)), d = trim_s(text(kFDst)); while (s.size() > 3 && (s.back() == '\\' || s.back() == '/')) s.pop_back(); while (d.size() > 3 && (d.back() == '\\' || d.back() == '/')) d.pop_back();
            if (s.empty() || !fsys::is_directory(fsys::u8path(s))) { warn("Choose the source folder or drive (it must exist).", "File mirror"); return; } if (d.empty()) { warn("Choose the destination folder or drive.", "File mirror"); return; }
            try { mr::check_paths(fsys::u8path(s), fsys::u8path(d)); } catch (std::exception& e) { warn(e.what(), "File mirror"); return; }
            mr::Opts o; o.mirror = checked(kFMirror); o.skipSame = checked(kFSkip); o.tolerant = checked(kFTol); o.verify = checked(kVerify);
            if (!ask("Mirror\n\n  " + s + "\n  ⟶  " + d + "\n\n" + (o.mirror ? "Files in the destination that do not exist in the source will be MOVED to the _removed_ subfolder (nothing is deleted).\n\n" : "Nothing will be removed from the destination.\n\n") + "The source is only read. Continue?", "File mirror")) return;
            kMirrorRun(s, d, o); }
        else if (id == K_START) {
            if (kBusy) return; if (!gAdmin) { warn("Run as administrator to read disks."); return; } int m = kModeIdx(); KJob j{}; j.mode = m; j.vhd = cursel(kFmt) == 1; j.verify = checked(kVerify); j.newIds = checked(kNewId); bool sImg = m == 2 || m == 3, dImg = m == 0 || m == 1;
            try {
                if (!sImg) { int i = cursel(kSDisk); if (i < 0 || i >= (int)gDisks.size()) throw std::runtime_error("Select the source disk."); j.sd = gDisks[i]; if (m == 0 || m == 4) { int pi = cursel(kSPart); if (pi < 0 || pi >= (int)kSParts.size() || kSNo != j.sd.number) throw std::runtime_error("Select the source partition (wait for the list to load)."); j.sp = kSParts[pi]; } }
                else { j.img = trim_s(text(kSImg)); if (j.img.empty() || !fsys::is_regular_file(fsys::u8path(j.img))) throw std::runtime_error("Choose the source image file."); }
                if (!dImg) { int i = cursel(kDDisk); if (i < 0 || i >= (int)gDisks.size()) throw std::runtime_error("Select the destination disk."); j.dd = gDisks[i]; guard_disk(j.dd); if (m == 2 || m == 4) { int pi = cursel(kDPart); if (pi < 0 || pi >= (int)kDParts.size() || kDNo != j.dd.number) throw std::runtime_error("Select the destination partition (wait for the list to load)."); j.dp = kDParts[pi]; } }
                else { std::string o = trim_s(text(kDImg)); if (o.empty()) throw std::runtime_error("Choose where to save the image file."); j.img = o; }
                u64 slen = 0, dlen = 0; if (sImg) slen = cl::image_payload(j.img); else if (m == 0 || m == 4) slen = j.sp.size; else slen = j.sd.size; if (!dImg) dlen = (m == 2 || m == 4) ? j.dp.size : j.dd.size;
                if (!slen) throw std::runtime_error("The source is empty or unreadable."); if (!dImg && dlen < slen) throw std::runtime_error("O destino (" + fmt_size(dlen) + ") is smaller than the source (" + fmt_size(slen) + ").");
                if (!dImg && !sImg && j.sd.number == j.dd.number) { if (m == 5) throw std::runtime_error("Source and destination are the same disk."); if (j.sp.start < j.dp.end() && j.dp.start < j.sp.end()) throw std::runtime_error("Source and destination are the same partition (or overlap)."); }
                if (dImg) { std::string lets; if (m == 0) { if (j.sp.letter) lets += j.sp.letter; } else for (auto& l : j.sd.letters) lets += l.letter; check_image_dest(j.img, slen + (j.vhd ? 512 : 0) + MB, lets); if (fsys::exists(fsys::u8path(j.img)) && !confirmDialog("Overwrite", "The file already exists and will be replaced:\n" + j.img, L"YES", "Replace")) return; }
                else { std::string what = (m == 2 || m == 4) ? "the partition " + partLabel(j.dp, j.dd.sector) + " of disk " + std::to_string(j.dd.number) : "the WHOLE disk " + j.dd.label();
                    std::string msg = "This will write " + fmt_size(slen) + " and ERASE the current contents of " + what + ".\n\nSource: " + (sImg ? j.img : (m == 0 || m == 4 ? partLabel(j.sp, j.sd.sector) + " of disk " + std::to_string(j.sd.number) : j.sd.label())) + "\n\n" + (j.dd.letters.empty() ? "" : "Destination letters (will be dismounted): " + j.dd.letters_str() + "\n\n") + "This CANNOT be undone. Double-check the destination.";
                    if (!confirmDialog(m >= 4 ? "Mirror" : "Restore", msg, m >= 4 ? L"MIRROR" : L"RESTORE", "Write")) return; }
            } catch (std::exception& e) { warn(e.what(), "Backup & mirror"); return; }
            kRun(j); }
    };
    kUpdateUi();
}

// ================================================================== conversor
enum { V_DISK = 1200, V_REFRESH, V_STYLE, V_TOGPT, V_TOMBR, V_VOL, V_FAT, V_LOG, V_IN, V_INPICK, V_TOVHD, V_TORAW, V_PROG, V_MSG };
static HWND vDisk, vStyle, vVol, vLog, vIn, vMsg, vProg, vL[6]; static Control vctl; static bool vBusy = false;
static void convUpdate() { int i = cursel(vDisk); if (i >= 0 && i < (int)gDisks.size()) { auto& d = gDisks[i]; setText(vStyle, "Current style: " + d.style + (d.boot || d.system ? "  ·  Windows disk: cannot be converted here" : "")); } else setText(vStyle, ""); }
static void convVolumes() { SendMessage(vVol, CB_RESETCONTENT, 0, 0); for (auto& d : gDisks) for (auto& l : d.letters) { wchar_t root[] = {(wchar_t)l.letter, L':', L'\\', 0}; wchar_t fs[32] = {}; wchar_t lab[64] = {}; GetVolumeInformationW(root, lab, 64, 0, 0, 0, fs, 32); comboAdd(vVol, std::string(1, l.letter) + ":  ·  " + (fs[0] ? U8(fs) : "?") + "  ·  " + U8(lab) + "  ·  " + fmt_size(l.size)); } SendMessage(vVol, CB_SETCURSEL, 0, 0); }
static char convVolLetter() { std::string t = text(vVol); return t.empty() ? 0 : t[0]; }
static void vBusySet(bool b) { vBusy = b; for (int id : {V_TOGPT, V_TOMBR, V_FAT, V_TOVHD, V_TORAW}) EnableWindow(ctl_(PG_CONV, id), !b); }
static void buildConv() {
    int p = PG_CONV; building = p; pg[p].title = L"Partition converter"; pg[p].sub = L"Converts the table type (MBR ⇄ GPT), FAT/FAT32 → NTFS and image files (.img ⇄ .vhd), always preserving the data.";
    vL[0] = mkLbl(L"Disk:"); vDisk = mkCombo(V_DISK); diskCombos.push_back(vDisk); mkBtn(L"↻ Refresh", V_REFRESH); vStyle = mkLbl(L"", cMUTED); mkBtn(L"Convert to GPT…", V_TOGPT, 1); mkBtn(L"Convert to MBR…", V_TOMBR); vL[1] = mkLbl(L"Only the table is rewritten — partition data does not change. A backup of the start/end of the disk is saved first (can be undone in Sector zero › Restore). Does not alter the Windows disk.", cMUTED);
    vL[2] = mkLbl(L"Volume:"); vVol = mkCombo(V_VOL); mkBtn(L"Convert FAT/FAT32 → NTFS…", V_FAT, 1); vL[3] = mkLbl(L"Uses Windows' own converter (convert.exe), without losing files. NTFS → FAT32/exFAT and other formats have no safe conversion: make a Backup, format in the Partitioner and copy back.", cMUTED);
    vL[4] = mkLbl(L"File:"); vIn = mkEdit(V_IN); mkBtn(L"Browse…", V_INPICK); mkBtn(L"Convert .img → .vhd", V_TOVHD); mkBtn(L"Convert .vhd → .img", V_TORAW); vL[5] = mkLbl(L"A fixed VHD is the raw image plus a 512-byte footer; Windows mounts it in Disk Management › Attach VHD. The conversion creates a new file next to the original.", cMUTED);
    vProg = mk(PROGRESS_CLASSW, L"", 0, V_PROG); vMsg = mkLbl(L"", cMUTED); vLog = mkInfo(V_LOG);
    pg[p].layout = [](int w, int h) { const int P = PG_CONV; pg[P].cards.clear(); card(P, 24, 78, w - 48, 138, L"Partition table: MBR ⇄ GPT", L"1"); card(P, 24, 224, w - 48, 128, L"File system: FAT/FAT32 → NTFS", L"2"); card(P, 24, 360, w - 48, 132, L"Image files: .img ⇄ .vhd", L"3");
        at(vL[0], 38, 118, 50, 20); atc(vDisk, 90, 114, 470); at(ctl_(P, V_REFRESH), 570, 113, 100, 26); at(vStyle, 690, 118, w - 730, 20); at(ctl_(P, V_TOGPT), 38, 150, 190, 30); at(ctl_(P, V_TOMBR), 236, 150, 190, 30); at(vL[1], 38, 184, w - 76, 28);
        at(vL[2], 38, 264, 60, 20); atc(vVol, 100, 260, 470); at(ctl_(P, V_FAT), 580, 258, 250, 30); at(vL[3], 38, 296, w - 76, 44);
        at(vL[4], 38, 402, 60, 20); at(vIn, 100, 398, w - 48 - 100 - 120, 24); at(ctl_(P, V_INPICK), w - 24 - 14 - 90, 397, 90, 26); at(ctl_(P, V_TOVHD), 38, 430, 200, 28); at(ctl_(P, V_TORAW), 246, 430, 200, 28); at(vProg, 456, 437, w - 48 - 456 - 14, 14); at(vL[5], 38, 462, w - 76, 28);
        at(vMsg, 24, 500, w - 48, 20); at(vLog, 24, 524, w - 48, std::max(40, h - 524 - 16)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == V_REFRESH) refreshDisks(); else if (id == V_DISK && ev == CBN_SELCHANGE) convUpdate();
        else if (id == V_TOGPT || id == V_TOMBR) { const DiskInfo* d = diskOf(vDisk); if (!d || !gAdmin) { if (d) warn("Run as administrator to read disks."); return; } if (vBusy) return; bool toGpt = id == V_TOGPT; writeFlow(*d, [toGpt](Device& dv) { return toGpt ? cl::plan_mbr_to_gpt(dv) : cl::plan_gpt_to_mbr(dv); }); }
        else if (id == V_INPICK) { std::string f = pickFile(false, L"Images (*.img;*.vhd)\0*.img;*.vhd\0All\0*.*\0"); if (!f.empty()) setText(vIn, f); }
        else if (id == V_FAT) { char c = convVolLetter(); if (!c || vBusy) { info("Select a volume."); return; } if (!gAdmin) { warn("Run as administrator to read disks."); return; } wchar_t root[] = {(wchar_t)c, L':', L'\\', 0}; wchar_t fs[32] = {}; GetVolumeInformationW(root, 0, 0, 0, 0, 0, fs, 32); std::string f = U8(fs);
            if (f != "FAT32" && f != "FAT") { warn("The volume " + std::string(1, c) + ": is " + (f.empty() ? "?" : f) + ". Only FAT/FAT32 can be converted to NTFS (exFAT is not supported by Windows)."); return; } wchar_t wd[MAX_PATH]; GetWindowsDirectoryW(wd, MAX_PATH); if (towupper(wd[0]) == towupper(c)) { warn("We do not convert the Windows volume from here.", "Not allowed"); return; }
            if (!confirmDialog("Convert to NTFS", std::string("The volume ") + c + ": will be converted from " + f + " to NTFS without deleting files. The conversion is NOT reversible (NTFS cannot go back to FAT without formatting). Back up anything important first. Old devices (cameras, TVs, consoles, stereos) may not read NTFS.", L"CONVERTER", "Converter")) return;
            vBusySet(true); vctl = Control(); setText(vLog, ""); thread_com([c] { std::wstring cmd = L"convert.exe "; cmd += (wchar_t)c; cmd += L": /fs:ntfs /x"; std::string out = ut::run_capture(cmd, vctl, [](const std::string& l) { postFn([l] { setText(vMsg, l); }); }); postFn([out, c] { vBusySet(false); setText(vLog, out); setText(vMsg, ""); wchar_t root[] = {(wchar_t)c, L':', L'\\', 0}; wchar_t fs[32] = {}; GetVolumeInformationW(root, 0, 0, 0, 0, 0, fs, 32); info(std::string(U8(fs) == "NTFS" ? "Finished: " : "It finished, but the volume is still ") + std::string(1, c) + ": — " + U8(fs) + "."); refreshDisks(); convVolumes(); }); }); }
        else if (id == V_TOVHD || id == V_TORAW) { std::string in = trim_s(text(vIn)); if (in.empty() || !fsys::is_regular_file(fsys::u8path(in)) || vBusy) { info("Choose the image file."); return; } bool toVhd = id == V_TOVHD; u64 pay = cl::image_payload(in);
            fsys::path ip = fsys::u8path(in); bool isVhd = pay + 512 == (u64)fsys::file_size(ip); if (toVhd && isVhd) { info("That file is already a fixed VHD."); return; } if (!toVhd && !isVhd) { info("That file is not a fixed VHD."); return; }
            fsys::path op = ip; op.replace_extension(toVhd ? ".vhd" : ".img"); if (op == ip) op.replace_extension(toVhd ? ".copy.vhd" : ".copy.img"); u64 need = toVhd ? pay + 512 : pay; std::string out = op.u8string();
            try { check_image_dest(out, need + MB, ""); } catch (std::exception& e) { warn(e.what(), "Converter"); return; } if (fsys::exists(op) && !confirmDialog("Overwrite", "Already exists:\n" + out, L"YES", "Replace")) return;
            vBusySet(true); vctl = Control(); vctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(vProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(vMsg, m); }); };
            thread([in, out, pay, toVhd] { std::string err; try { FILE* f = _wfopen(wide(in).c_str(), L"rb"); FILE* o = _wfopen(wide(out).c_str(), L"wb"); if (!f || !o) { if (f) fclose(f); if (o) fclose(o); throw std::runtime_error("could not open the files"); }
                    std::vector<char> buf(4 * MB); u64 done = 0; while (done < pay && !vctl.cancel) { size_t n = (size_t)std::min<u64>(buf.size(), pay - done); if (fread(buf.data(), 1, n, f) != n || fwrite(buf.data(), 1, n, o) != n) { fclose(f); fclose(o); throw std::runtime_error("read/write failure"); } done += n; vctl.progress(done, pay, "Converting " + fmt_size(done) + " / " + fmt_size(pay)); }
                    if (toVhd) { Bytes ft = cl::vhd_footer(pay); fwrite(ft.data(), 1, ft.size(), o); } fclose(f); fclose(o); } catch (std::exception& e) { err = e.what(); }
                postFn([err, out] { vBusySet(false); SendMessage(vProg, PBM_SETPOS, 0, 0); setText(vMsg, err.empty() ? "Created: " + out : ""); if (err.empty()) info("File created:\n" + out + "\n\nThe original was kept."); else warn(err, "Converter"); }); }); }
    };
}
static void partsDisksChanged() { if (kFSDrv) { kFillDrives(kFSDrv); kFillDrives(kFDDrv); } if (kSDisk) { kLoadParts(kSDisk, kSPart, &kSParts, &kSNo); kLoadParts(kDDisk, kDPart, &kDParts, &kDNo); } if (vDisk) { convUpdate(); convVolumes(); } }
