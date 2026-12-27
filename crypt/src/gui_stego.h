// Pages "Hide" and "Reveal" (steganography).
#pragma once
#include "stego.h"

enum { S_CARRIER = 200, S_PICK, S_MODE, S_ADD, S_DIR, S_DEL, S_LIST, S_MSG, S_P1, S_P2, S_RUN };
struct HidePage { PathList files; HWND carrier, mode, msg, p1, p2, status; };
static HidePage hp; static HWND rvFile, rvPass, rvStatus;

static void stegoBusy(bool b) { cBusy = b; EnableWindow(ctl_(PG_HIDE, S_RUN), !b); EnableWindow(ctl_(PG_REVEAL, S_RUN), !b); if (!b && cClose) PostMessage(hMain, WM_CLOSE, 0, 0); }

static void runHide() {
    if (cBusy) return;
    std::wstring carrier = take(hp.carrier), a = take(hp.p1), b = take(hp.p2), message = take(hp.msg);
    if (carrier.empty()) { warn("Choose the file that will carry the secret."); return; }
    if (hp.files.items.empty() && message.empty()) { warn("Add a file or type a message."); return; }
    if (a.size() < 8) { warn("The password needs at least 8 characters."); return; }
    if (a != b) { warn("The two passwords differ."); return; }
    bool pixels = cursel(hp.mode) == 0;
    if (pixels && !stg::is_image(carrier)) { warn("Only images can hide data in the pixels. Choose the \"end of the file\" method."); return; }
    std::wstring outDir; if (!destinationFor(carrier, outDir)) return;
    wipe(b); SetWindowTextW(hp.p1, L""); SetWindowTextW(hp.p2, L"");
    auto files = hp.files.items; std::string text = whc::u8s(message); cctl = Control(); stegoBusy(true); setText(hp.status, "Preparing…");
    thread([carrier, files, text, a, pixels, outDir]() mutable {
        std::wstring out; std::string err;
        try { out = stg::hide(carrier, files, text, a, pixels, outDir, cctl); } catch (std::exception& e) { err = e.what(); }
        wipe(a);
        postFn([out, err] {
            stegoBusy(false); if (!err.empty()) { setText(hp.status, err); warn(err, "Error"); return; }
            setText(hp.status, "Created: " + whc::u8s(out)); SetWindowTextW(hp.msg, L"");
        });
    });
}
static void runReveal() {
    if (cBusy) return;
    std::wstring file = take(rvFile), a = take(rvPass);
    if (file.empty()) { warn("Choose the file."); return; }
    if (a.empty()) { warn("Type the password."); return; }
    std::wstring outDir; if (!destinationFor(file, outDir)) return;
    SetWindowTextW(rvPass, L""); cctl = Control(); stegoBusy(true); setText(rvStatus, "Preparing…");
    thread([file, a, outDir]() mutable {
        std::wstring out; std::string err;
        try { out = stg::reveal(file, a, outDir, cctl); } catch (std::exception& e) { err = e.what(); }
        wipe(a);
        postFn([out, err] {
            stegoBusy(false); if (!err.empty()) { setText(rvStatus, err); warn(err, "Error"); return; }
            setText(rvStatus, "Opened in: " + whc::u8s(out));
        });
    });
}
static void pickInto(HWND edit) { auto f = pickFiles(L"All files\0*.*\0"); if (!f.empty()) SetWindowTextW(edit, f[0].c_str()); }

static void buildHide() {
    int p = PG_HIDE; building = p; pg[p].title = L"Hide inside a file";
    pg[p].sub = L"Steganography: encrypts files or a message and hides them inside an image, video, audio or any other file.";
    HWND l1 = mkLbl(L"File used as cover:"); hp.carrier = mkEdit(S_CARRIER, ES_AUTOHSCROLL); mkBtn(L"Choose…", S_PICK);
    HWND l2 = mkLbl(L"Method:"); hp.mode = mkCombo(S_MODE); comboAdd(hp.mode, "Inside the image pixels (saves a PNG)"); comboAdd(hp.mode, "At the end of the file (any type)"); SendMessage(hp.mode, CB_SETCURSEL, 1, 0);
    hp.files.list = mkList(S_LIST); lvInit(hp.files.list, {{L"Path", 620}, {L"Type", 100}}); mkBtn(L"Add files…", S_ADD); mkBtn(L"Add folder…", S_DIR); mkBtn(L"Remove", S_DEL);
    HWND l3 = mkLbl(L"Secret message (optional):"); hp.msg = mk(L"EDIT", L"", WS_BORDER | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN, S_MSG);
    HWND l4 = mkLbl(L"Password:"); hp.p1 = mkEdit(S_P1, ES_PASSWORD); HWND l5 = mkLbl(L"Repeat it:"); hp.p2 = mkEdit(S_P2, ES_PASSWORD);
    HWND note = mkLbl(L"Send the result as a file: apps that recompress photos and videos destroy what is hidden. A forensic analysis can tell that something is there.", cWARN);
    mkBtn(L"Hide", S_RUN, 1); hp.status = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX);
    pg[p].layout = [=](int w, int h) {
        const int P = PG_HIDE; pg[P].cards.clear(); int bottom = 200, top = h - bottom - 12;
        card(P, 24, 82, w - 48, top - 90, L"What to hide, and where", L"1"); card(P, 24, top, w - 48, bottom, L"Password", L"2");
        at(l1, 38, 123, 110, 20); at(hp.carrier, 156, 120, w - 320, 24); at(ctl_(P, S_PICK), w - 154, 118, 116, 28);
        at(l2, 38, 157, 110, 20); atc(hp.mode, 156, 154, 320);
        int rest = std::max(150, top - 92 - 190), lh = rest * 55 / 100; at(hp.files.list, 38, 188, w - 76, lh);
        int y = 188 + lh + 8; at(ctl_(P, S_ADD), 38, y, 160, 28); at(ctl_(P, S_DIR), 206, y, 150, 28); at(ctl_(P, S_DEL), 364, y, 100, 28);
        y += 36; at(l3, 38, y, 300, 20); at(hp.msg, 38, y + 22, w - 76, std::max(40, top - y - 40));
        y = top + 42; at(l4, 38, y + 3, 100, 20); at(hp.p1, 140, y, 220, 24); at(l5, 378, y + 3, 90, 20); at(hp.p2, 470, y, 220, 24);
        at(note, 38, y + 34, w - 76, 36); at(ctl_(P, S_RUN), 38, y + 74, 200, 34); at(hp.status, 38, y + 118, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) {
        if (id == S_PICK) pickInto(hp.carrier);
        else if (id == S_ADD) for (auto& f : pickFiles(L"All files\0*.*\0")) hp.files.add(f);
        else if (id == S_DIR) { std::string d = pickFolder(L"Folder"); if (!d.empty()) hp.files.add(W(d)); }
        else if (id == S_DEL) hp.files.removeSelected(); else if (id == S_RUN) runHide();
    };
}
static void buildReveal() {
    int p = PG_REVEAL; building = p; pg[p].title = L"Reveal hidden content";
    pg[p].sub = L"Recovers what was hidden with WhiteHats Crypt, into a new folder. Nothing is overwritten.";
    HWND l1 = mkLbl(L"File:"); rvFile = mkEdit(S_CARRIER, ES_AUTOHSCROLL); mkBtn(L"Choose…", S_PICK);
    HWND l2 = mkLbl(L"Password:"); rvPass = mkEdit(S_P1, ES_PASSWORD); mkBtn(L"Reveal", S_RUN, 1); rvStatus = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX);
    pg[p].layout = [=](int w, int) {
        const int P = PG_REVEAL; pg[P].cards.clear(); card(P, 24, 82, w - 48, 200, L"File with hidden content", L"1");
        at(l1, 38, 123, 110, 20); at(rvFile, 156, 120, w - 320, 24); at(ctl_(P, S_PICK), w - 154, 118, 116, 28);
        at(l2, 38, 159, 110, 20); at(rvPass, 156, 156, 300, 24); at(ctl_(P, S_RUN), 38, 196, 200, 34); at(rvStatus, 38, 244, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) { if (id == S_PICK) pickInto(rvFile); else if (id == S_RUN) runReveal(); };
}
