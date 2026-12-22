#pragma once
// Página "Disquetes".
#include "floppy.h"

enum { Y_DRIVE = 1800, Y_REFRESH, Y_IMG, Y_PIMG, Y_RETRY, Y_OUT, Y_POUT, Y_RUN, Y_ANALYZE, Y_STOP, Y_PROG, Y_LOG };
static HWND yDrive, yImg, yRetry, yOut, yProg, yLog, yL[5]; static Control yctl; static bool yBusy = false; static std::vector<char> yLetters;
static void yLogAdd(const std::string& s) { int n = GetWindowTextLengthW(yLog); SendMessage(yLog, EM_SETSEL, n, n); SendMessageW(yLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void yBusySet(bool b) { yBusy = b; for (int id : {Y_RUN, Y_ANALYZE, Y_REFRESH, Y_PIMG, Y_POUT}) EnableWindow(ctl_(PG_FLOPPY, id), !b); EnableWindow(ctl_(PG_FLOPPY, Y_STOP), b); }
static void yRefresh() {
    SendMessage(yDrive, CB_RESETCONTENT, 0, 0); yLetters.clear(); DWORD mask = GetLogicalDrives();
    comboAdd(yDrive, "(use an image file)"); yLetters.push_back(0);
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; if (GetDriveTypeW(root) != DRIVE_REMOVABLE) continue; yLetters.push_back((char)('A' + i)); comboAdd(yDrive, std::string(1, (char)('A' + i)) + ":"); }
    int sel = 0; for (size_t k = 1; k < yLetters.size() && !sel; k++) if (yLetters[k] == 'A' || yLetters[k] == 'B') sel = (int)k;   // a USB stick is never selected automatically
    SendMessage(yDrive, CB_SETCURSEL, sel, 0);
}
static void yStart(bool save) {
    if (yBusy) return;
    int i = cursel(yDrive); char letter = i >= 0 && i < (int)yLetters.size() ? yLetters[i] : 0;
    std::string in = trim_s(text(yImg)), out = trim_s(text(yOut));
    if (!letter && (in.empty() || !fsys::is_regular_file(fsys::u8path(in)))) { info("Choose the floppy drive or an image file.", "Floppy disks"); return; }
    if (save) {
        if (out.empty()) { info("Choose the destination folder.", "Floppy disks"); return; }
        if (letter && !out.empty() && toupper((u8)out[0]) == letter) { warn("Save to another drive, never onto the floppy itself.", "Floppy disks"); return; }
    }
    static const int RETRIES[] = {1, 3, 8, 20}; int retries = RETRIES[std::max(0, std::min(3, cursel(yRetry)))];
    yctl = Control(); yctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(yProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(yL[3], m); }); };
    yBusySet(true); yLogAdd(letter ? std::string("Reading drive ") + letter + ":" : "Opening: " + in);
    thread([letter, in, out, retries, save] {
        flp::Image img; std::string err; std::string log; bool ok = letter ? flp::read_drive(letter, retries, img, yctl, err) : flp::load_file(fsys::u8path(in), img, err);
        if (ok) {
            Bytes fixedImg; flp::Report r = flp::analyze(img, &fixedImg); ok = r.ok; err = r.err;
            if (ok) {
                u32 files = 0, hurt = 0; for (auto& f : r.files) { if (!f.dir) files++; if (f.damaged) hurt++; }
                log = tr("Format:") + " " + (r.layout.g.name[0] ? r.layout.g.name : "?") + " · " + tr("unreadable sectors:") + " " + std::to_string(r.badSectors) + " · " + tr("files:") + " " + std::to_string(files) + " · " + tr("damaged:") + " " + std::to_string(hurt);
                for (auto& n : r.notes) log += "\r\n  • " + tr(n);
                for (auto& f : r.files) log += "\r\n  " + std::string(f.damaged ? "⚠ " : "✔ ") + f.path + (f.dir ? "\\" : "  (" + fmt_size(f.size) + ")") + (f.damaged ? " — " + tr("unreadable parts were filled with zeros") : "") + (f.guessed ? " — " + tr("cluster chain rebuilt") : "");
                if (save) {
                    fsys::path dir = fsys::u8path(out); std::error_code ec; fsys::create_directories(dir, ec);
                    for (int n = 2; fsys::exists(dir / "floppy_repaired.img", ec); n++) dir = fsys::u8path(out) / ("copy_" + std::to_string(n));   // never overwrite an earlier rescue
                    fsys::create_directories(dir, ec);
                    bool w = (!letter || flp::save_file(dir / "floppy_raw.img", img.data)) && flp::save_file(dir / "floppy_repaired.img", fixedImg);
                    u32 done = flp::extract(img, r, dir / "files", yctl);
                    if (!w || done != files) { ok = false; err = "Not everything could be written. Check free space and permissions."; }
                    log += "\r\n" + tr("Saved to:") + " " + dir.u8string() + " (" + std::to_string(done) + "/" + std::to_string(files) + ")";
                }
            }
        }
        postFn([=] { yBusySet(false); SendMessage(yProg, PBM_SETPOS, 0, 0); setText(yL[3], ""); if (!log.empty()) yLogAdd(log); if (!ok) { yLogAdd("✖ " + err); warn(err, "Floppy disks"); } });
    });
}
static void buildFloppy() {
    int p = PG_FLOPPY; building = p; pg[p].title = L"Floppy disks"; pg[p].sub = L"Recovers faulty floppies: retries bad sectors, rebuilds the boot sector and FAT and extracts the files. The floppy is only read, never written.";
    yL[0] = mkLbl(L"Drive:"); yDrive = mkCombo(Y_DRIVE); mkBtn(L"↻ Refresh", Y_REFRESH); yL[1] = mkLbl(L"Or image:"); yImg = mkEdit(Y_IMG); mkBtn(L"Browse…", Y_PIMG);
    yL[2] = mkLbl(L"Retries:"); yRetry = mkCombo(Y_RETRY); for (auto s : {"quick", "normal", "high", "maximum (slow)"}) comboAdd(yRetry, s); SendMessage(yRetry, CB_SETCURSEL, 1, 0);
    yL[4] = mkLbl(L"Save to:"); yOut = mkEdit(Y_OUT); mkBtn(L"Browse…", Y_POUT);
    mkBtn(L"Recover and repair", Y_RUN, 1); mkBtn(L"Analyze only (does not save)", Y_ANALYZE); mkBtn(L"Stop", Y_STOP); EnableWindow(ctl_(p, Y_STOP), FALSE); yProg = mk(PROGRESS_CLASSW, L"", 0, Y_PROG); yL[3] = mkLbl(L"", cMUTED); yLog = mkInfo(Y_LOG);
    wchar_t home[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathW(0, CSIDL_PROFILE, 0, 0, home))) SetWindowTextW(yOut, (std::wstring(home) + L"\\Recovered floppies").c_str());
    pg[p].layout = [](int w, int h) { const int P = PG_FLOPPY; pg[P].cards.clear(); card(P, 24, 78, w - 48, 138, L"Source", L"1"); card(P, 24, 224, w - 48, 138, L"Recover", L"2"); card(P, 24, 370, w - 48, h - 382, L"Result", L"3");
        int bx = w - 24 - 14 - 100; at(yL[0], 38, 118, 80, 20); atc(yDrive, 130, 114, 280); at(ctl_(P, Y_REFRESH), 420, 113, 110, 26); at(yL[2], 550, 118, 90, 20); atc(yRetry, 644, 114, std::min(200, w - 690));
        at(yL[1], 38, 160, 90, 20); at(yImg, 130, 156, w - 130 - 150, 24); at(ctl_(P, Y_PIMG), bx, 155, 100, 26);
        at(yL[4], 38, 268, 90, 20); at(yOut, 130, 264, w - 130 - 150, 24); at(ctl_(P, Y_POUT), bx, 263, 100, 26);
        at(ctl_(P, Y_RUN), 38, 304, 200, 32); at(ctl_(P, Y_ANALYZE), 246, 304, 200, 32); at(ctl_(P, Y_STOP), 454, 304, 80, 32); at(yProg, 546, 312, std::max(80, w - 546 - 38), 16); at(yL[3], 38, 340, w - 76, 18);
        at(yLog, 38, 406, w - 76, std::max(60, h - 406 - 24)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == Y_REFRESH) yRefresh(); else if (id == Y_STOP) yctl.cancel = true; else if (id == Y_RUN) yStart(true); else if (id == Y_ANALYZE) yStart(false);
        else if (id == Y_PIMG) { std::string f = pickFile(false, L"Floppy images\0*.img;*.ima;*.flp;*.vfd;*.dsk\0All\0*.*\0"); if (!f.empty()) { setText(yImg, f); SendMessage(yDrive, CB_SETCURSEL, 0, 0); } }
        else if (id == Y_POUT) { std::string f = pickFolder(L"Destination folder"); if (!f.empty()) setText(yOut, f); }
        (void)ev; };
    yRefresh();
}
