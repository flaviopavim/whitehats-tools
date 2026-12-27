// Pages "Hashes", "Codes and ciphers" and "Signatures".
#pragma once
#include "sign.h"

enum { C_EDIT = 300, C_FILE, C_PICK, C_RUN, C_METHOD, C_KEY, C_IN, C_OUT, C_ENC, C_DEC, C_SWAP, C_NAME, C_PASS, C_NEW, C_SIGN, C_KEYFILE, C_PICKKEY, C_FILE2, C_PICK2, C_SIG, C_PICKSIG, C_PUB, C_PICKPUB, C_VERIFY };
static HWND hText, hFile, hKey, hCompare, hOut, hStatus;
static HWND kMethod, kKey, kIn, kOut, kNote;
static HWND gName, gPass, gKeyFile, gSignPass, gFile, gCheck, gSig, gPub, gStatus;

static HWND mkArea(int id, bool readOnly = false) { return mk(L"EDIT", L"", WS_BORDER | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN | (readOnly ? ES_READONLY : 0), id); }
static std::wstring crlf(const std::wstring& s) { std::wstring o; for (wchar_t c : s) { if (c == L'\r') continue; if (c == L'\n') o += L'\r'; o += c; } return o; }
static void pickFileInto(HWND edit, const wchar_t* filter) { auto f = pickFiles(filter); if (!f.empty()) SetWindowTextW(edit, f[0].c_str()); }

static void runHash() {
    if (cBusy) return; std::wstring file = take(hFile), text = take(hText), key = take(hKey), expected = take(hCompare);
    cBusy = true; setText(hStatus, "Calculating…");
    thread([file, text, key, expected] {
        std::wstring out; std::string err; bool match = false;
        try {
            cdc::Bytes data = cdc::bytes_of(text);
            std::function<std::function<size_t(u8*, size_t)>()> source = [&] { return cdc::mem_reader(data); };
            if (!file.empty()) source = [&]() -> std::function<size_t(u8*, size_t)> {
                auto f = std::make_shared<std::ifstream>(std::filesystem::path(file), std::ios::binary); if (!*f) throw std::runtime_error("Could not read the file.");
                return [f](u8* b, size_t n) { f->read((char*)b, (std::streamsize)n); return (size_t)f->gcount(); };
            };
            std::wstring want; for (wchar_t c : expected) if (!iswspace(c)) want += (wchar_t)towlower(c);
            for (auto& d : cdc::digests(source, cdc::bytes_of(key))) { std::wstring name = W(d.name); name.resize(10, L' '); out += name + d.value + L"\r\n"; match |= !want.empty() && d.value == want; }
        } catch (std::exception& e) { err = e.what(); }
        bool compare = !expected.empty();
        postFn([out, err, match, compare] { cBusy = false; SetWindowTextW(hOut, out.c_str()); setText(hStatus, !err.empty() ? err : !compare ? std::string("Done.") : match ? std::string("The value matches.") : std::string("The value does NOT match.")); });
    });
}
static void buildHashes() {
    int p = PG_HASH; building = p; pg[p].title = L"Hashes"; pg[p].sub = L"A hash is the fingerprint of a text or file: if a single byte changes, the result changes. Use it to check a download.";
    HWND l1 = mkLbl(L"Text:"); hText = mkArea(C_IN); HWND l2 = mkLbl(L"or a file:"); hFile = mkEdit(C_FILE, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICK);
    HWND l3 = mkLbl(L"HMAC key:"); hKey = mkEdit(C_KEY); SendMessageW(hKey, EM_SETCUEBANNER, TRUE, (LPARAM)tr(L"advanced, optional").c_str()); HWND l4 = mkLbl(L"Compare with:"); hCompare = mkEdit(C_NAME);
    mkBtn(L"Calculate", C_RUN, 1); hOut = mkInfo(C_OUT); hStatus = mkLbl(L"", cMUTED);
    HWND note = mkLbl(L"MD5 and SHA-1 are only good to detect accidental damage: both can be forged.", cWARN);
    pg[p].layout = [=](int w, int h) {
        const int P = PG_HASH; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"Input", L"1");
        at(l1, 38, 123, 120, 20); at(hText, 170, 120, w - 208, 70); at(l2, 38, 201, 120, 20); at(hFile, 170, 198, w - 334, 24); at(ctl_(P, C_PICK), w - 154, 196, 116, 28);
        at(l3, 38, 233, 132, 20); at(hKey, 170, 230, 320, 24); at(l4, 38, 265, 130, 20); at(hCompare, 170, 262, w - 208, 24);
        at(ctl_(P, C_RUN), 38, 296, 160, 32); at(hStatus, 210, 304, w - 248, 20); at(hOut, 38, 338, w - 76, std::max(80, h - 392)); at(note, 38, h - 44, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) { if (id == C_PICK) pickFileInto(hFile, L"All files\0*.*\0"); else if (id == C_RUN) runHash(); };
}

static void methodChanged() {
    int m = cursel(kMethod), s = cdc::strength(m); const char* key = cdc::METHODS[m].key;
    EnableWindow(kKey, key != nullptr); SendMessageW(kKey, EM_SETCUEBANNER, TRUE, (LPARAM)(key ? W(tr(std::string(key))).c_str() : L""));
    setText(kNote, s == 0 ? "Encoding only: anyone can read it back. It protects nothing." : s == 1 ? "Classic or obsolete cipher: for study and games, it can be broken." : "Real encryption: safe as long as the password is strong.");
}
static void runCode(bool dec) {
    if (cBusy) return; int m = cursel(kMethod); std::wstring in = take(kIn), key = take(kKey);
    // edit boxes use CR LF; the methods work on LF, like the website
    std::wstring text; for (wchar_t c : in) if (c != L'\r') text += c;
    cBusy = true;
    thread([m, text, key, dec] {
        std::wstring out; std::string err; try { out = cdc::run(m, text, key, dec); } catch (std::exception& e) { err = e.what(); }
        postFn([out, err] { cBusy = false; if (!err.empty()) warn(err, "Error"); else SetWindowTextW(kOut, crlf(out).c_str()); });
    });
}
static void buildCodes() {
    int p = PG_CODES; building = p; pg[p].title = L"Codes and ciphers"; pg[p].sub = L"Encodings, classic ciphers and real text encryption, compatible with the tools on the WhiteHats website.";
    HWND l1 = mkLbl(L"Method:"); kMethod = mkCombo(C_METHOD); for (auto& m : cdc::METHODS) comboAdd(kMethod, m.name); SendMessage(kMethod, CB_SETCURSEL, cdc::M_MODERN, 0);
    HWND l2 = mkLbl(L"Key:"); kKey = mkEdit(C_KEY); kNote = mkLbl(L"", cWARN); HWND l3 = mkLbl(L"Text:"); kIn = mkArea(C_IN); HWND l4 = mkLbl(L"Result:"); kOut = mkArea(C_OUT, true);
    mkBtn(L"Encode / encrypt", C_ENC, 1); mkBtn(L"Decode / decrypt", C_DEC); mkBtn(L"Result → Text", C_SWAP); methodChanged();
    pg[p].layout = [=](int w, int h) {
        const int P = PG_CODES; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"Text", L"1");
        at(l1, 38, 123, 80, 20); atc(kMethod, 130, 120, 300); at(l2, 446, 123, 50, 20); at(kKey, 500, 120, w - 538, 24); at(kNote, 38, 154, w - 76, 20);
        int area = std::max(60, (h - 290) / 2); at(l3, 38, 182, 200, 20); at(kIn, 38, 204, w - 76, area);
        int y = 212 + area; at(ctl_(P, C_ENC), 38, y, 170, 32); at(ctl_(P, C_DEC), 216, y, 170, 32); at(ctl_(P, C_SWAP), 394, y, 150, 32);
        at(l4, 38, y + 40, 200, 20); at(kOut, 38, y + 62, w - 76, std::max(60, h - y - 86));
    };
    pg[p].cmd = [](int id, int code) {
        if (id == C_METHOD && code == CBN_SELCHANGE) methodChanged(); else if (id == C_ENC) runCode(false); else if (id == C_DEC) runCode(true);
        else if (id == C_SWAP) SetWindowTextW(kIn, take(kOut).c_str());
    };
}

static void runSignJob(std::function<std::string()> job) {
    if (cBusy) return; cBusy = true; setText(gStatus, "Working…");
    thread([job] {
        std::string msg, err; try { msg = job(); } catch (std::exception& e) { err = e.what(); }
        postFn([msg, err] { cBusy = false; setText(gStatus, err.empty() ? msg : err); if (!err.empty()) warn(err, "Error"); });
    });
}
static void newKeys() {
    std::wstring name = take(gName), pw = take(gPass); if (name.empty() || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) { warn("Type a name for the keys."); return; }
    std::string dir = pickFolder(L"Folder for the new keys"); if (dir.empty()) return; std::wstring d = W(dir); SetWindowTextW(gPass, L"");
    runSignJob([d, name, pw] { std::string fp = sig::create_keys(d, name, pw); return tr(std::string("Keys created. Fingerprint: ")) + fp; });
}
static void signFile() {
    std::wstring file = take(gFile), key = take(gKeyFile), pw = take(gSignPass); if (file.empty() || key.empty() || pw.empty()) { warn("Choose the file and the private key and type its password."); return; }
    std::wstring outDir; if (!destinationFor(file, outDir)) return; SetWindowTextW(gSignPass, L"");
    runSignJob([file, key, pw, outDir] { return tr(std::string("Signature created: ")) + whc::u8s(sig::sign(file, key, pw, outDir)); });
}
static void checkFile() {
    std::wstring file = take(gCheck), s = take(gSig), pub = take(gPub); if (file.empty()) { warn("Choose the file."); return; }
    if (s.empty()) s = file + L".whsig";
    runSignJob([file, s, pub] {
        auto c = sig::verify(file, s, pub);
        std::string who = c.signer + " · " + c.when;
        if (!c.intact) return tr(std::string("INVALID: the file is not the one that was signed.")) + " " + who;
        if (c.trusted) return tr(std::string("VALID: signed by the public key you chose.")) + " " + who;
        if (!pub.empty()) return tr(std::string("The file is intact, but it was signed by ANOTHER key.")) + " " + who;
        return tr(std::string("The file is intact. Check that this fingerprint really belongs to the sender:")) + " " + who;
    });
}
static void buildSign() {
    int p = PG_SIGN; building = p; pg[p].title = L"Signatures"; pg[p].sub = L"Proves who signed a file and that it did not change. Keep the private key to yourself and give the public key to others. Not PGP.";
    HWND a1 = mkLbl(L"Key name:"); gName = mkEdit(C_NAME); HWND a2 = mkLbl(L"Password:"); gPass = mkEdit(C_PASS, ES_PASSWORD); mkBtn(L"Create keys…", C_NEW);
    HWND b1 = mkLbl(L"File:"); gFile = mkEdit(C_FILE, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICK); HWND b2 = mkLbl(L"Private key:"); gKeyFile = mkEdit(C_KEYFILE, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICKKEY);
    HWND b3 = mkLbl(L"Password:"); gSignPass = mkEdit(C_KEY, ES_PASSWORD); mkBtn(L"Sign", C_SIGN, 1);
    HWND c1 = mkLbl(L"File:"); gCheck = mkEdit(C_FILE2, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICK2); HWND c2 = mkLbl(L"Signature:"); gSig = mkEdit(C_SIG, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICKSIG);
    HWND c3 = mkLbl(L"Public key:"); gPub = mkEdit(C_PUB, ES_AUTOHSCROLL); mkBtn(L"Choose…", C_PICKPUB); mkBtn(L"Verify", C_VERIFY, 1); gStatus = mkLbl(L"", cMUTED, SS_NOPREFIX);
    pg[p].layout = [=](int w, int h) {
        const int P = PG_SIGN; pg[P].cards.clear();
        card(P, 24, 82, w - 48, 82, L"My keys", L"1"); card(P, 24, 172, w - 48, 150, L"Sign a file", L"2"); card(P, 24, 330, w - 48, std::max(190, h - 342), L"Verify a signature", L"3");
        at(a1, 38, 123, 90, 20); at(gName, 132, 120, 200, 24); at(a2, 348, 123, 80, 20); at(gPass, 432, 120, 200, 24); at(ctl_(P, C_NEW), 648, 117, 150, 30);
        auto row = [&](HWND l, HWND e, int id, int y) { at(l, 38, y + 3, 110, 20); at(e, 156, y, w - 320, 24); at(ctl_(P, id), w - 154, y - 2, 116, 28); };
        row(b1, gFile, C_PICK, 210); row(b2, gKeyFile, C_PICKKEY, 244); at(b3, 38, 283, 110, 20); at(gSignPass, 156, 280, 240, 24); at(ctl_(P, C_SIGN), 410, 276, 130, 32);
        row(c1, gCheck, C_PICK2, 368); row(c2, gSig, C_PICKSIG, 402); row(c3, gPub, C_PICKPUB, 436); at(ctl_(P, C_VERIFY), 38, 470, 160, 32); at(gStatus, 38, 510, w - 76, 40);
    };
    pg[p].cmd = [](int id, int) {
        if (id == C_NEW) newKeys(); else if (id == C_SIGN) signFile(); else if (id == C_VERIFY) checkFile();
        else if (id == C_PICK) pickFileInto(gFile, L"All files\0*.*\0"); else if (id == C_PICKKEY) pickFileInto(gKeyFile, L"Private key (*.whkey)\0*.whkey\0");
        else if (id == C_PICK2) pickFileInto(gCheck, L"All files\0*.*\0"); else if (id == C_PICKSIG) pickFileInto(gSig, L"Signature (*.whsig)\0*.whsig\0"); else if (id == C_PICKPUB) pickFileInto(gPub, L"Public key (*.whpub)\0*.whpub\0");
    };
}
