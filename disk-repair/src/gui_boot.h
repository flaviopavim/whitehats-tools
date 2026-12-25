#pragma once
// Page "Bootable USB drive": writes an ISO or IMG to a pen drive (engine in usbwriter.h).
// Include after gui_storage.h (thread_com).

enum { BT_IMG = 100, BT_PICK, BT_DRIVE, BT_REF, BT_METHOD, BT_GO, BT_STOP, BT_PROG, BT_LOG };
static HWND btL1, btL2, btL3, btImg, btDrive, btMethod, btProg, btMsg, btLog, btHint;
static std::vector<DiskInfo> btTargets; static bool btBusy = false, btClose = false; static Control btctl;

static void bootLog(const std::string& s) { int n = GetWindowTextLengthW(btLog); SendMessage(btLog, EM_SETSEL, n, n); SendMessageW(btLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void bootDisksChanged() {
    if (btBusy) return; int s = cursel(btDrive); SendMessage(btDrive, CB_RESETCONTENT, 0, 0); btTargets = usbw::targets(gDisks);
    for (auto& d : btTargets) comboAdd(btDrive, (d.letters.empty() ? std::string() : d.letters_str() + "  ·  ") + d.name + "  ·  " + fmt_size(d.size) + "  ·  " + d.kind());
    SendMessage(btDrive, CB_SETCURSEL, s >= 0 && s < (int)btTargets.size() ? s : (btTargets.size() == 1 ? 0 : -1), 0);
}
static void bootBusy(bool b) {
    btBusy = b; for (int id : {BT_IMG, BT_PICK, BT_DRIVE, BT_REF, BT_METHOD, BT_GO}) EnableWindow(ctl_(PG_BOOT, id), !b); EnableWindow(ctl_(PG_BOOT, BT_STOP), b);
    if (!b && btClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
// true = sector by sector
static bool bootRaw(const std::wstring& path) { int m = cursel(btMethod); return m == 1 || (m != 2 && usbw::prefers_raw(path, usbw::first_sector(path))); }
static void bootDescribe() {
    std::wstring p = W(text(btImg));
    if (p.empty() || GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) { setText(btHint, "Choose an ISO or IMG file: Linux, rescue disks or the Windows installer."); return; }
    setText(btHint, bootRaw(p) ? "Method: the image is written sector by sector and then compared byte by byte." : "Method: the drive is formatted as FAT32 and the files are copied (Windows installer). Boots in UEFI mode.");
}
static void bootStart() {
    if (btBusy || !needAdmin()) return;
    std::wstring img = W(text(btImg)); DWORD a = GetFileAttributesW(img.c_str());
    if (img.empty() || a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) { info("Choose the ISO or IMG file first.", "Bootable USB drive"); return; }
    int i = cursel(btDrive); if (i < 0 || i >= (int)btTargets.size()) { info("Select the pen drive that will be erased.", "Bootable USB drive"); return; }
    DiskInfo d = btTargets[i]; bool raw = bootRaw(img);
    std::string msg = "EVERYTHING on this drive will be ERASED:\r\n\r\nDisk " + std::to_string(d.number) + " — " + d.name + "\r\n" + fmt_size(d.size) + " · " + d.kind() + (d.letters.empty() ? "" : " · " + d.letters_str()) + "\r\n\r\nImage: " + text(btImg) + "\r\n\r\n";
    if (d.size > 256ull << 30) msg += "Attention: this is a large drive, check that it is not your backup or data disk.\r\n\r\n";
    if (!confirmDialog("Write bootable drive", msg, L"ERASE", "Erase and write")) return;
    bootBusy(true); btctl = Control(); SetWindowTextW(btLog, L""); bootLog(tr(std::string("Writing the image:")) + " " + text(btImg));
    btctl.hook = [](u64 done, u64 total, const std::string& m) { postFn([=] { SendMessage(btProg, PBM_SETPOS, total ? (WPARAM)(100 * done / total) : 0, 0); setText(btMsg, tr(m) + (total > 100 ? "  ·  " + fmt_size(done) + " / " + fmt_size(total) : "")); }); };
    thread_com([img, d, raw] {
        std::string err; usbw::FilesResult r;
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);      // the PC must not sleep halfway through
        try { if (raw) usbw::write_raw_to_drive(img, d, btctl); else r = usbw::write_files_to_drive(img, d, btctl); } catch (std::exception& e) { err = e.what(); }
        SetThreadExecutionState(ES_CONTINUOUS);
        postFn([err, raw, r] {
            SendMessage(btProg, PBM_SETPOS, 0, 0); setText(btMsg, "");
            if (!err.empty()) { bootLog(err); bootBusy(false); if (!btClose) warn(err, "Bootable USB drive"); }
            else {
                if (raw) bootLog("Done: the drive was read back and is identical to the image.");
                else { bootLog("Done: the files were copied and verified."); if (r.split) bootLog("install.wim was larger than 4 GB and was split into install.swm parts (checked by DISM)."); }
                bootLog("You can now remove the drive and boot the computer from it (boot menu, usually F12, F11, F8 or Esc).");
                bootBusy(false); if (!btClose) info("The bootable drive is ready.", "Bootable USB drive");
            }
            refreshDisks();
        });
    });
}
static LRESULT CALLBACK bootCloseProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_CLOSE && btBusy) { if (!btClose && ask("A drive is being written. Stop and close? The drive will not boot.", "Bootable USB drive")) { btClose = true; btctl.cancel = true; } return 0; }
    return DefSubclassProc(h, m, w, l);
}
static void buildBoot() {
    int p = PG_BOOT; building = p; pg[p].title = L"Bootable USB drive"; pg[p].sub = L"Turns a pen drive into an installer or rescue disk from an ISO or IMG file. Everything on the pen drive is erased.";
    btL1 = mkLbl(L"File:"); btImg = mkEdit(BT_IMG); mkBtn(L"Browse…", BT_PICK); btHint = mkLbl(L"", cMUTED);
    btL2 = mkLbl(L"Drive:"); btDrive = mkCombo(BT_DRIVE); mkBtn(L"↻ Refresh", BT_REF); btL3 = mkLbl(L"Only USB, SD and removable drives are listed. The Windows disk never appears here.", cMUTED);
    btMethod = mkCombo(BT_METHOD); for (auto m : {"Automatic (recommended)", "Sector by sector (IMG and Linux ISOs)", "Copy files (Windows installer)"}) comboAdd(btMethod, m); SendMessage(btMethod, CB_SETCURSEL, 0, 0);
    mkBtn(L"Write bootable drive", BT_GO, 2); mkBtn(L"Stop", BT_STOP); EnableWindow(ctl_(p, BT_STOP), FALSE); btProg = mk(PROGRESS_CLASSW, L"", 0, BT_PROG); btMsg = mkLbl(L"", cMUTED); btLog = mkInfo(BT_LOG);
    SetWindowSubclass(hMain, bootCloseProc, 7, 0); bootDescribe();
    pg[p].layout = [](int w, int h) { const int P = PG_BOOT; pg[P].cards.clear(); card(P, 24, 100, w - 48, 98, L"Image file", L"1"); card(P, 24, 208, w - 48, 98, L"Pen drive (will be erased)", L"2"); card(P, 24, 316, w - 48, 104, L"Write", L"3");
        at(btL1, 38, 138, 60, 20); at(btImg, 100, 135, w - 100 - 150, 24); at(ctl_(P, BT_PICK), w - 140, 134, 100, 26); at(btHint, 38, 168, w - 76, 20);
        at(btL2, 38, 246, 60, 20); atc(btDrive, 100, 242, w - 100 - 150); at(ctl_(P, BT_REF), w - 140, 241, 100, 26); at(btL3, 38, 276, w - 76, 20);
        atc(btMethod, 38, 352, 320); at(ctl_(P, BT_GO), 370, 350, 230, 28); at(ctl_(P, BT_STOP), 608, 350, 80, 28); at(btProg, 38, 388, 320, 14); at(btMsg, 370, 386, w - 370 - 40, 20);
        at(btLog, 24, 432, w - 48, std::max(80, h - 432 - 16)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == BT_REF) refreshDisks(); else if (id == BT_STOP) btctl.cancel = true; else if (id == BT_GO) bootStart();
        else if (id == BT_PICK) { std::string f = pickFile(false, L"Disk images (ISO, IMG)\0*.iso;*.img;*.raw;*.dd;*.bin\0All files\0*.*\0"); if (!f.empty()) { SetWindowTextW(btImg, W(f).c_str()); bootDescribe(); } }
        else if ((id == BT_IMG && ev == EN_CHANGE) || (id == BT_METHOD && ev == CBN_SELCHANGE)) bootDescribe();
    };
}
