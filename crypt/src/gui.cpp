// WhiteHats Crypt — encrypts and opens .wh files.
#include "whcrypt.h"

#define APP_NAME L"WhiteHats Crypt"
#define APP_SHORT L"Crypt"
#define APP_FOOTER L"No password, no recovery."

enum { PG_ENC, PG_DEC, PG_HIDE, PG_REVEAL, PG_SIGN, PG_HASH, PG_CODES, NPG };
#include "ui.h"
#include "files_ui.h"

enum { X_ADD = 100, X_DIR, X_DEL, X_CLR, X_LIST, X_P1, X_P2, X_SHOW, X_GZ, X_TRASH, X_RUN, X_STOP, X_PROG };
struct CryptPage { PathList files; HWND p1, p2, show, gz, trash, prog, status; };
static CryptPage cp[2]; static bool cBusy = false, cClose = false; static Control cctl;

static void busy(bool b) {
    cBusy = b;
    for (int p = 0; p < 2; p++) { for (int id : {X_ADD, X_DIR, X_DEL, X_CLR, X_RUN, X_P1, X_P2}) if (ctl_(p, id)) EnableWindow(ctl_(p, id), !b); EnableWindow(ctl_(p, X_STOP), b); }
    if (!b && cClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
static std::wstring take(HWND edit) { int n = GetWindowTextLengthW(edit); std::wstring w(n + 1, 0); GetWindowTextW(edit, w.data(), n + 1); w.resize(n); return w; }
static void wipe(std::wstring& s) { if (!s.empty()) SecureZeroMemory(s.data(), s.size() * 2); s.clear(); }
static void recycle(const std::vector<std::wstring>& paths) {
    std::wstring from; for (auto& p : paths) { from += p; from += L'\0'; } from += L'\0';
    SHFILEOPSTRUCTW o{}; o.hwnd = hMain; o.wFunc = FO_DELETE; o.pFrom = from.c_str(); o.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING; SHFileOperationW(&o);
}
static void hookProgress(int p) {
    cctl = Control(); HWND pr = cp[p].prog, st = cp[p].status;
    cctl.hook = [pr, st](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(pr, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); SetWindowTextW(st, W(m).c_str()); }); };
}

// The result goes next to the originals; when that folder refuses new files, another one is chosen.
static bool destinationFor(const std::wstring& item, std::wstring& outDir) {
    std::wstring dir = whc::parent_of(whc::full_path(item)); if (whc::can_write(dir)) return true;
    if (!outDir.empty()) return true;   // already chosen for an earlier item
    warn("Windows does not allow creating files in " + whc::u8s(dir) + ". Choose another folder for the result.");
    std::string d = pickFolder(L"Destination folder"); if (d.empty()) return false; outDir = W(d);
    if (!whc::can_write(outDir)) { warn("That folder does not accept new files either."); outDir.clear(); return false; }
    return true;
}

static void runEncrypt() {
    CryptPage& c = cp[PG_ENC]; if (cBusy) return;
    if (c.files.items.empty()) { warn("Add the files or folders."); return; }
    std::wstring a = take(c.p1), b = take(c.p2);
    if (a.size() < 8) { warn("The password needs at least 8 characters."); return; }
    if (a != b) { warn("The two passwords differ."); return; }
    auto paths = c.files.items; std::wstring outDir;
    if (!destinationFor(paths[0], outDir)) { wipe(a); wipe(b); return; }
    wipe(b); SetWindowTextW(c.p1, L""); SetWindowTextW(c.p2, L""); bool gz = checked(c.gz), trash = checked(c.trash);
    busy(true); hookProgress(PG_ENC); setText(c.status, "Preparing…");
    thread([paths, a, gz, trash, outDir]() mutable {
        whc::Result r; std::string err;
        try { r = whc::encrypt(paths, a, gz, cctl, 16, outDir); } catch (std::exception& e) { err = e.what(); }
        wipe(a);
        postFn([r, err, paths, trash] {
            CryptPage& c = cp[PG_ENC]; SendMessage(c.prog, PBM_SETPOS, err.empty() ? 100 : 0, 0);
            if (!err.empty()) { setText(c.status, err); if (!cctl.cancel) warn(err, "Error"); busy(false); return; }
            bool clean = r.errors.empty() && !r.skipped;
            std::string msg = "Created: " + whc::u8s(r.output) + "  (" + std::to_string(r.files) + " file(s), " + fmt_size(r.bytes) + ")";
            std::string extra; if (r.skipped) extra += std::to_string(r.skipped) + " link(s) skipped.\r\n";
            for (size_t i = 0; i < r.errors.size() && i < 15; i++) extra += r.errors[i] + "\r\n";
            if (trash && clean) { recycle(paths); c.files.clear(); msg += " Originals sent to the Recycle Bin."; }
            else if (trash) extra += "The originals were kept because not everything went into the file.\r\n";
            setText(c.status, msg); if (!extra.empty()) warn(extra);
            busy(false);
        });
    });
}
static void runDecrypt() {
    CryptPage& c = cp[PG_DEC]; if (cBusy) return;
    if (c.files.items.empty()) { warn("Add the .wh files."); return; }
    std::wstring a = take(c.p1); if (a.empty()) { warn("Type the password."); return; }
    auto paths = c.files.items; std::wstring outDir;
    for (auto& p : paths) if (!destinationFor(p, outDir)) { wipe(a); return; }
    SetWindowTextW(c.p1, L"");
    busy(true); hookProgress(PG_DEC); setText(c.status, "Preparing…");
    thread([paths, a, outDir]() mutable {
        std::vector<std::wstring> done; std::string errors, last;
        for (auto& p : paths) {
            if (cctl.cancel) break;
            try { auto r = whc::decrypt(p, a, cctl, whc::can_write(whc::parent_of(whc::full_path(p))) ? L"" : outDir); done.push_back(p); last = whc::u8s(r.output); }
            catch (std::exception& e) { errors += whc::u8s(whc::name_of(p)) + ": " + e.what() + "\r\n"; }
        }
        wipe(a);
        postFn([done, errors, last] {
            CryptPage& c = cp[PG_DEC]; SendMessage(c.prog, PBM_SETPOS, errors.empty() ? 100 : 0, 0);
            for (int i = (int)c.files.items.size() - 1; i >= 0; i--) if (std::find(done.begin(), done.end(), c.files.items[i]) != done.end()) { ListView_DeleteItem(c.files.list, i); c.files.items.erase(c.files.items.begin() + i); }
            setText(c.status, done.empty() ? std::string("Nothing was opened.") : "Opened in: " + last);
            if (!errors.empty() && !cctl.cancel) warn(errors, "Error");
            busy(false);
        });
    });
}

static void buildPage(int p) {
    bool enc = p == PG_ENC; CryptPage& c = cp[p]; building = p;
    pg[p].title = enc ? L"Encrypt" : L"Decrypt";
    pg[p].sub = enc ? L"Puts files and folders into a single password-protected .wh file (AES-256). Names and folders are encrypted too."
                    : L"Opens .wh files into a new folder next to each one. Nothing is overwritten.";
    c.files.list = mkList(X_LIST); lvInit(c.files.list, {{L"Path", 620}, {L"Type", 100}});
    mkBtn(L"Add files…", X_ADD); if (enc) mkBtn(L"Add folder…", X_DIR); mkBtn(L"Remove", X_DEL); mkBtn(L"Clear list", X_CLR);
    HWND l1 = mkLbl(L"Password:"); c.p1 = mkEdit(X_P1, ES_PASSWORD);
    HWND l2 = nullptr; if (enc) { l2 = mkLbl(L"Repeat it:"); c.p2 = mkEdit(X_P2, ES_PASSWORD); }
    c.show = mkCheck(L"show password", X_SHOW);
    if (enc) { c.gz = mkCheck(L"compress", X_GZ, true); c.trash = mkCheck(L"then send the originals to the Recycle Bin", X_TRASH); }
    HWND warnLbl = enc ? mkLbl(L"Keep the password safe: without it the files cannot be recovered. Use at least 8 characters.", cWARN) : nullptr;
    mkBtn(enc ? L"Encrypt" : L"Decrypt", X_RUN, 1); mkBtn(L"Stop", X_STOP); EnableWindow(ctl_(p, X_STOP), FALSE);
    c.prog = mk(PROGRESS_CLASSW, L"", 0, X_PROG); c.status = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX);
    pg[p].layout = [p, enc, l1, l2, warnLbl](int w, int h) {
        CryptPage& c = cp[p]; pg[p].cards.clear(); int bottom = enc ? 290 : 210, top = h - bottom - 12;
        card(p, 24, 82, w - 48, top - 90, enc ? L"What to encrypt" : L".wh files", L"1"); card(p, 24, top, w - 48, bottom, L"Password", L"2");
        at(c.files.list, 38, 120, w - 76, std::max(80, top - 176)); int by = top - 46, x = 38;
        at(ctl_(p, X_ADD), x, by, 160, 28); x += 168; if (enc) { at(ctl_(p, X_DIR), x, by, 150, 28); x += 158; } at(ctl_(p, X_DEL), x, by, 100, 28); at(ctl_(p, X_CLR), x + 108, by, 90, 28);
        int y = top + 44; at(l1, 38, y + 3, 110, 20); at(c.p1, 156, y, 300, 24); at(c.show, 470, y + 1, 180, 22); y += 34;
        if (enc) { at(l2, 38, y + 3, 110, 20); at(c.p2, 156, y, 300, 24); y += 34; at(c.gz, 156, y, 120, 22); at(c.trash, 290, y, w - 340, 22); y += 28; at(warnLbl, 38, y, w - 76, 20); y += 28; }
        at(ctl_(p, X_RUN), 38, y, 200, 34); at(ctl_(p, X_STOP), 246, y, 80, 34); at(c.prog, 340, y + 9, w - 378, 16); at(c.status, 38, y + 44, w - 76, 20);
    };
    pg[p].cmd = [p, enc](int id, int) {
        CryptPage& c = cp[p];
        if (id == X_ADD) for (auto& f : pickFiles(enc ? L"All files\0*.*\0" : L"WhiteHats (*.wh)\0*.wh\0")) c.files.add(f);
        else if (id == X_DIR) { std::string d = pickFolder(L"Folder"); if (!d.empty()) c.files.add(W(d)); }
        else if (id == X_DEL) c.files.removeSelected(); else if (id == X_CLR) c.files.clear();
        else if (id == X_SHOW) { for (HWND e : {c.p1, enc ? c.p2 : nullptr}) if (e) { SendMessage(e, EM_SETPASSWORDCHAR, checked(c.show) ? 0 : 0x25CF, 0); InvalidateRect(e, 0, TRUE); } }
        else if (id == X_RUN) enc ? runEncrypt() : runDecrypt(); else if (id == X_STOP) cctl.cancel = true;
    };
}

#include "gui_stego.h"
#include "gui_codes.h"

// --encrypt <item> | --decrypt <item> | <file.wh>
static void takeArgs(const std::vector<std::wstring>& a) {
    int page = -1;
    for (size_t i = 0; i < a.size(); i++) {
        int p = -1; std::wstring item;
        if ((a[i] == L"--encrypt" || a[i] == L"--decrypt") && i + 1 < a.size()) { p = a[i] == L"--encrypt" ? PG_ENC : PG_DEC; item = a[++i]; }
        else if (a[i].size() > 3 && !_wcsicmp(a[i].c_str() + a[i].size() - 3, L".wh")) { p = PG_DEC; item = a[i]; }
        if (p >= 0 && !cBusy) { cp[p].files.add(item); page = p; }
    }
    if (page >= 0) { showPage(page); SetFocus(cp[page].p1); }
}

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L".WH FILES", -1}, {L"Encrypt", PG_ENC}, {L"Decrypt", PG_DEC}, {L"STEGANOGRAPHY", -1}, {L"Hide in a file", PG_HIDE}, {L"Reveal", PG_REVEAL}, {L"SIGNATURES AND CODES", -1}, {L"Signatures", PG_SIGN}, {L"Hashes", PG_HASH}, {L"Codes and ciphers", PG_CODES}};
static const wchar_t* PAGE_NAMES[] = {L"encrypt", L"decrypt", L"hide", L"reveal", L"sign", L"hash", L"codes"};
static void appInit(HINSTANCE) {
    singleStart(L"WhiteHatsCrypt.single"); buildPage(PG_ENC); buildPage(PG_DEC); buildHide(); buildReveal(); buildSign(); buildHashes(); buildCodes();
    gOnArgs = takeArgs; gCanClose = [] { if (!cBusy) return true; cClose = true; cctl.cancel = true; return false; };
}
static void appStart() { takeArgs(argvW()); }
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { cctl.cancel = true; }
#include "ui_main.h"
