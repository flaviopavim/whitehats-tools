// WhiteHats Remote — remote assistance: see and control another Windows computer, send files and keep folders in step.
// Video, keyboard and files travel directly between the two computers, encrypted; the meeting point on the internet
// only introduces one to the other. It talks the same protocol as the Ponte project.
#include "host.h"
#include "viewer.h"
#include <wincrypt.h>
#include <mfapi.h>
#include <mmsystem.h>

#define APP_NAME L"WhiteHats Remote"
#define APP_SHORT L"Remote"
#define APP_FOOTER L"Only access with permission."

enum { PG_ACCESS, PG_CONNECT, NPG };
#include "ui.h"

enum { A_ALLOW = 100, A_ID, A_PASS, A_COPY, A_NEWPASS, A_CONFIRM, A_OPENLAN, A_LANONLY, A_STARTUP, A_DROP,
       C_ID, C_PASS, C_REMEMBER, C_CONNECT, C_LIST, C_SEARCH, C_FORGET, C_SHORTCUT };
static const UINT WM_TRAY = WM_APP + 40, WM_SHOW_APP = WM_APP + 41;
static const wchar_t* const RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* const RUN_VALUE = L"WhiteHatsRemote";

struct Known { std::string id; std::wstring name; bool saved = false, online = false; };

static Host host;
static Settings settings;
static bool allowAccess = false, testMode = false, searching = false, quitting = false, inTray = false;
static std::vector<Known> known;
static HANDLE single = nullptr;
static NOTIFYICONDATAW nid{};
static HWND aAllow, aState, aId, aPass, aConfirm, aOpenLan, aLanOnly, aStartup, cId, cPass, cRemember, cList, cState;
static HWND banner = nullptr;  // small window on top while someone is inside

static std::wstring T2(const std::wstring& s) { return W(tr(U8(s))); }

// ------------------------------------------------------------------ settings (remote.ini, per user)
static std::wstring iniFile() { return dataDir() + L"remote.ini"; }
static std::wstring readIni(const wchar_t* section, const std::wstring& key) {
    wchar_t buf[2048];
    GetPrivateProfileStringW(section, key.c_str(), L"", buf, 2048, iniFile().c_str());
    return buf;
}
static void writeIni(const wchar_t* section, const std::wstring& key, const wchar_t* value) {
    WritePrivateProfileStringW(section, key.c_str(), value, iniFile().c_str());
}
static void writeFlag(const wchar_t* key, bool on) { writeIni(L"access", key, on ? L"1" : L"0"); }

// Passwords are stored encrypted by Windows: only this user, on this computer, can read them.
static std::wstring protect(const std::string& plain) {
    if (plain.empty()) return L"";
    DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()}, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return L"";
    std::string hex = toHex(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return widen(hex);
}
static std::string unprotect(const std::wstring& hex) {
    Blob raw = fromHex(narrow(hex));
    if (raw.empty()) return "";
    DATA_BLOB in{(DWORD)raw.size(), raw.data()}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
    std::string plain((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return plain;
}

static std::string randomText(const char* alphabet, int n) {
    std::string s;
    size_t len = strlen(alphabet);
    while ((int)s.size() < n) {
        uint8_t b;
        randomBytes(&b, 1);
        if (b < 256 - 256 % len) s += alphabet[b % len];
    }
    return s;
}
static std::string newId() { return randomText("123456789", 1) + randomText("0123456789", 8); }
static std::string newPassword() { return randomText("abcdefghjkmnpqrstuvwxyz23456789", 8); }  // no letters that look alike

static void loadSettings() {
    std::wstring server = readIni(L"access", L"server");
    if (readIni(L"access", L"lan_only") == L"1") server = L"off";
    settings.server = signalUrl(server);
    settings.id = narrow(readIni(L"access", L"id"));
    settings.token = narrow(readIni(L"access", L"token"));
    settings.password = unprotect(readIni(L"access", L"password"));
    settings.lanPassword = readIni(L"access", L"open_lan") != L"1";
    settings.confirm = readIni(L"access", L"confirm") != L"0";
    allowAccess = readIni(L"access", L"allow") == L"1";
    if (settings.id.size() != 9) { settings.id = newId(); writeIni(L"access", L"id", widen(settings.id).c_str()); }
    if (settings.token.size() != 64) { settings.token = randomText("0123456789abcdef", 64); writeIni(L"access", L"token", widen(settings.token).c_str()); }
    if (settings.password.empty()) { settings.password = newPassword(); writeIni(L"access", L"password", protect(settings.password).c_str()); }
}

static std::string formatId(const std::string& id) { return id.size() == 9 ? id.substr(0, 3) + " " + id.substr(3, 3) + " " + id.substr(6) : id; }
static std::string digits(const std::string& s) { std::string r; for (char c : s) if (c >= '0' && c <= '9') r += c; return r; }

// ------------------------------------------------------------------ this computer
static void trayIcon(DWORD action, const std::wstring& balloon = L"") {
    if (shotMode || testMode) return;
    nid.cbSize = sizeof nid; nid.hWnd = hMain; nid.uID = 1; nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; nid.uCallbackMessage = WM_TRAY;
    if (!nid.hIcon) nid.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wcsncpy_s(nid.szTip, L"WhiteHats Remote", _TRUNCATE);
    NOTIFYICONDATAW n = nid;
    if (!balloon.empty()) { n.uFlags |= NIF_INFO; wcsncpy_s(n.szInfoTitle, L"WhiteHats Remote", _TRUNCATE); wcsncpy_s(n.szInfo, balloon.c_str(), _TRUNCATE); }
    Shell_NotifyIconW(action, &n);
}
static void showTray(bool on) {
    if (on && !inTray) { trayIcon(NIM_ADD); inTray = true; }
    else if (!on && inTray) { trayIcon(NIM_DELETE); inTray = false; }
}

static void endAccess() { host.disconnect(); }
static LRESULT CALLBACK bannerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND && LOWORD(w) == 1) { endAccess(); return 0; }
    if (m == WM_CLOSE) return 0;
    if (m == WM_CTLCOLORSTATIC) { SetBkMode((HDC)w, TRANSPARENT); SetTextColor((HDC)w, RGB(255, 255, 255)); static HBRUSH red = CreateSolidBrush(RGB(153, 27, 27)); return (LRESULT)red; }
    return DefWindowProcW(h, m, w, l);
}
// Always visible while someone is connected, with the way to end it.
static void showBanner(bool on) {
    if (!on) { if (banner) DestroyWindow(banner); banner = nullptr; return; }
    if (banner || testMode) return;
    static bool registered = false;
    if (!registered) {
        WNDCLASSW c{}; c.hInstance = hInst; c.lpfnWndProc = bannerProc; c.lpszClassName = L"WhrBanner"; c.hbrBackground = CreateSolidBrush(RGB(153, 27, 27)); c.hCursor = LoadCursor(0, IDC_ARROW);
        RegisterClassW(&c); registered = true;
    }
    int w = S(460), h = S(40);
    banner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"WhrBanner", L"", WS_POPUP, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, 0, w, h, nullptr, nullptr, hInst, nullptr);
    HWND label = CreateWindowExW(0, L"STATIC", tr(L"Someone is accessing this computer").c_str(), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, S(14), 0, S(300), h, banner, nullptr, hInst, nullptr);
    HWND button = CreateWindowExW(0, L"BUTTON", tr(L"Disconnect").c_str(), WS_CHILD | WS_VISIBLE, w - S(130), S(7), S(118), S(26), banner, (HMENU)1, hInst, nullptr);
    SendMessage(label, WM_SETFONT, (WPARAM)fB, TRUE); SendMessage(button, WM_SETFONT, (WPARAM)fN, TRUE);
    ShowWindow(banner, SW_SHOWNOACTIVATE);
}

static void showAccess() {
    SetWindowTextW(aId, allowAccess ? W(formatId(settings.id)).c_str() : L"— — —");
    SetWindowTextW(aPass, allowAccess ? W(settings.password).c_str() : L"— — —");
    for (int id : {A_COPY, A_NEWPASS}) EnableWindow(ctl_(PG_ACCESS, id), allowAccess);
    EnableWindow(ctl_(PG_ACCESS, A_DROP), host.connected());
    if (!allowAccess) setText(aState, "Nobody can access this computer.");
}

static void askToEnter(const std::string& who) {
    std::wstring text = tr(L"Someone with the ID and password of this computer asks to get in, from the address ") + W(who) +
        tr(L".\n\nWhoever gets in sees your screen, controls mouse and keyboard and reads and writes your files.\n\nAllow it?");
    bool yes = MessageBoxW(nullptr, text.c_str(), L"WhiteHats Remote", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SYSTEMMODAL | MB_SETFOREGROUND) == IDYES;
    host.answer(who, yes);
}

// Starts or stops listening, according to the switch.
static void applyAccess() {
    if (testMode || shotMode) { showAccess(); return; }
    showBanner(false);
    if (allowAccess) {
        setText(aState, "Starting…");
        if (!host.startHost(settings)) setText(aState, "Could not open the network.");
        showTray(true);
    } else { host.stop(); showTray(false); }
    showAccess();
}

static bool startsWithWindows() { return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
static void setStartup(bool on) {
    if (!on) { RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE); return; }
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" /tray";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
}

static void copyText(const std::wstring& s) {
    if (!OpenClipboard(hMain)) return;
    EmptyClipboard();
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * 2)) {
        memcpy(GlobalLock(h), s.c_str(), (s.size() + 1) * 2); GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
}

static void accessCommand(int id) {
    if (id == A_ALLOW) {
        allowAccess = checked(aAllow);
        writeFlag(L"allow", allowAccess);
        if (!allowAccess && checked(aStartup)) { setCheck(aStartup, false); setStartup(false); }
        applyAccess();
    } else if (id == A_COPY) copyText(L"ID: " + W(formatId(settings.id)) + L"\r\n" + tr(L"Password: ") + W(settings.password));
    else if (id == A_NEWPASS) { settings.password = newPassword(); writeIni(L"access", L"password", protect(settings.password).c_str()); applyAccess(); }
    else if (id == A_CONFIRM) {
        if (!checked(aConfirm) && !ask("Without asking, anyone who has the ID and the password gets in, even with nobody at this computer.\n\nTurn the question off?")) { setCheck(aConfirm, true); return; }
        settings.confirm = checked(aConfirm); writeFlag(L"confirm", settings.confirm); applyAccess();
    } else if (id == A_OPENLAN) {
        if (checked(aOpenLan) && !ask("Any computer or phone on the same network will be able to ask for access without the password.\n\nUse this only on a network where you trust everyone. Turn it on?")) { setCheck(aOpenLan, false); return; }
        settings.lanPassword = !checked(aOpenLan); writeFlag(L"open_lan", !settings.lanPassword); applyAccess();
    } else if (id == A_LANONLY) { writeFlag(L"lan_only", checked(aLanOnly)); loadSettings(); applyAccess(); }
    else if (id == A_STARTUP) {
        if (checked(aStartup) && !allowAccess) { setCheck(aAllow, true); accessCommand(A_ALLOW); }
        setStartup(checked(aStartup));
    } else if (id == A_DROP) endAccess();
}

// ------------------------------------------------------------------ the other computer
static void fillList() {
    ListView_DeleteAllItems(cList);
    for (auto& k : known) lvAdd(cList, {U8(k.name), formatId(k.id), tr(std::string(k.online ? "on your network" : "saved"))});
}
static void loadSaved() {
    wchar_t keys[8192] = {};
    GetPrivateProfileStringW(L"saved", nullptr, L"", keys, 8192, iniFile().c_str());
    known.clear();
    for (const wchar_t* p = keys; *p; p += wcslen(p) + 1) {
        std::wstring v = readIni(L"saved", p);
        known.push_back({narrow(p), v.substr(0, v.find(L'|')), true, false});
    }
}
static std::string savedPassword(const std::string& id) {
    std::wstring v = readIni(L"saved", widen(id));
    size_t bar = v.find(L'|');
    return bar == std::wstring::npos ? "" : unprotect(v.substr(bar + 1));
}
static void save(const std::string& id, std::wstring name, const std::string& password) {
    for (auto& c : name) if (c == L'|') c = L'-';
    writeIni(L"saved", widen(id), (name + L"|" + protect(password)).c_str());
}

// Looks for computers of the local network without freezing the window.
static void search() {
    if (searching || testMode || shotMode) return;
    searching = true;
    setText(cState, "Searching the local network…");
    std::thread([mine = settings.id] {
        auto list = lanSearch(900);
        postFn([list, mine] {
            searching = false;
            loadSaved();
            for (auto& p : list) {
                if (p.id == mine) continue;
                bool found = false;
                for (auto& k : known) if (k.id == p.id) { k.online = true; found = true; }
                if (!found) known.push_back({p.id, p.name, false, true});
            }
            fillList();
            setText(cState, known.empty() ? "No computer found on this network. Over the internet, type the ID and the password." : "Double-click a computer to connect.");
        });
    }).detach();
}

static void connect() {
    Settings remote;
    remote.server = settings.server;
    remote.id = digits(text(cId));
    remote.password = text(cPass);
    if (remote.id.size() != 9) { info("Type the ID of the other computer (9 digits)."); return; }
    if (remote.id == settings.id) { info("That is the ID of this computer."); return; }
    if (remote.password.empty()) remote.password = savedPassword(remote.id);
    else if (checked(cRemember)) {
        std::wstring name = widen(formatId(remote.id));
        for (auto& k : known) if (k.id == remote.id) name = k.name;
        save(remote.id, name, remote.password);
        loadSaved(); fillList(); search();
    }
    writeIni(L"access", L"last", widen(remote.id).c_str());
    new Viewer(remote);
}

static void shortcut(const std::string& id, std::wstring name) {
    for (wchar_t& c : name) if (wcschr(L"\\/:*?\"<>|", c)) c = L'-';
    PWSTR desktop = nullptr;
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    bool ok = false;
    IShellLinkW* link = nullptr; IPersistFile* file = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) && SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&link))) {
        link->SetPath(exe);
        link->SetArguments((L"--connect " + widen(id)).c_str());  // the password stays in the saved list, never in the shortcut
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&file))) {
            ok = SUCCEEDED(file->Save((std::wstring(desktop) + L"\\WhiteHats Remote - " + name + L".lnk").c_str(), TRUE));
            file->Release();
        }
        link->Release();
    }
    CoTaskMemFree(desktop);
    setText(cState, ok ? "Shortcut created on the desktop." : "Could not create the shortcut.");
}

static void connectCommand(int id) {
    int i = lvSel(cList);
    bool picked = i >= 0 && i < (int)known.size();
    if (id == C_CONNECT) connect();
    else if (id == C_SEARCH) search();
    else if (id == C_FORGET) {
        if (!picked || !known[i].saved) { setText(cState, "Choose a saved computer in the list."); return; }
        writeIni(L"saved", widen(known[i].id), nullptr);
        loadSaved(); fillList(); search();
    } else if (id == C_SHORTCUT) {
        if (!picked) { setText(cState, "Choose a computer in the list."); return; }
        if (!known[i].saved) {
            std::string password = text(cPass);
            save(known[i].id, known[i].name, password);
            known[i].saved = true;
        }
        shortcut(known[i].id, known[i].name);
    }
}

// ------------------------------------------------------------------ pages
static void buildAccess() {
    building = PG_ACCESS;
    pg[PG_ACCESS].title = L"This computer";
    pg[PG_ACCESS].sub = L"Lets someone you trust see and control this computer. It is off until you turn it on.";
    aAllow = mkCheck(L"Allow access to this computer", A_ALLOW, allowAccess);
    aState = mkLbl(L"", cMUTED, SS_NOPREFIX);
    HWND idl = mkLbl(L"Your ID", cMUTED), pwl = mkLbl(L"Password", cMUTED);
    aId = mkEdit(A_ID, ES_READONLY); aPass = mkEdit(A_PASS, ES_READONLY);
    for (HWND h : {aId, aPass}) SendMessage(h, WM_SETFONT, (WPARAM)fT, TRUE);
    mkBtn(L"Copy", A_COPY); mkBtn(L"New password", A_NEWPASS);
    aConfirm = mkCheck(L"Ask me before letting someone in", A_CONFIRM, settings.confirm);
    aOpenLan = mkCheck(L"No password for computers of my local network", A_OPENLAN, !settings.lanPassword);
    aLanOnly = mkCheck(L"Local network only: never use the internet", A_LANONLY, settings.server.empty());
    aStartup = mkCheck(L"Start with Windows, hidden near the clock", A_STARTUP, startsWithWindows());
    HWND warning = mkLbl(L"Only give your ID and password to someone you trust and called yourself. Nobody from a bank or from support asks for them out of nowhere.", cWARN);
    HWND files = mkLbl(L"To send a file to whoever is connected, drop it on this window. Closing the window keeps access on, near the clock.", cMUTED);
    mkBtn(L"Disconnect", A_DROP, 2);
    pg[PG_ACCESS].layout = [idl, pwl, warning, files](int w, int) {
        const int P = PG_ACCESS;
        pg[P].cards.clear();
        card(P, 24, 82, w - 48, 200, L"Access"); card(P, 24, 292, w - 48, 166, L"Options", L""); card(P, 24, 468, w - 48, 150, L"Safety", L"");
        at(aAllow, 38, 118, w - 76, 22); at(aState, 38, 146, w - 76, 20);
        at(idl, 38, 176, 220, 18); at(pwl, 278, 176, 220, 18);
        at(aId, 38, 198, 220, 38); at(aPass, 278, 198, 220, 38);
        at(ctl_(P, A_COPY), 510, 202, 110, 30); at(ctl_(P, A_NEWPASS), 628, 202, 150, 30);
        at(aConfirm, 38, 328, w - 76, 22); at(aOpenLan, 38, 358, w - 76, 22); at(aLanOnly, 38, 388, w - 76, 22); at(aStartup, 38, 418, w - 76, 22);
        at(warning, 38, 504, w - 76, 36); at(files, 38, 544, w - 76, 20); at(ctl_(P, A_DROP), 38, 574, 160, 32);
    };
    pg[PG_ACCESS].cmd = [](int id, int code) { if (code == BN_CLICKED) accessCommand(id); };
}

static void buildConnect() {
    building = PG_CONNECT;
    pg[PG_CONNECT].title = L"Access another computer";
    pg[PG_CONNECT].sub = L"The other computer needs WhiteHats Remote open with access turned on.";
    HWND idl = mkLbl(L"ID of the other computer", cMUTED), pwl = mkLbl(L"Password", cMUTED);
    cId = mkEdit(C_ID); cPass = mkEdit(C_PASS, ES_PASSWORD);
    cRemember = mkCheck(L"Remember the password", C_REMEMBER);
    mkBtn(L"Connect", C_CONNECT, 1);
    cList = mkList(C_LIST); SetWindowLongW(cList, GWL_STYLE, GetWindowLongW(cList, GWL_STYLE) | LVS_SINGLESEL);
    lvInit(cList, {{L"Name", 300}, {L"ID", 160}, {L"Where", 180}});
    mkBtn(L"Search", C_SEARCH); mkBtn(L"Forget", C_FORGET); mkBtn(L"Create desktop shortcut", C_SHORTCUT);
    cState = mkLbl(L"", cMUTED, SS_NOPREFIX);
    HWND tips = mkLbl(L"In the access window: send files, browse the remote files, keep two folders in step, change monitor and full screen (Ctrl+Alt+Enter).", cMUTED);
    pg[PG_CONNECT].layout = [idl, pwl, tips](int w, int h) {
        const int P = PG_CONNECT;
        pg[P].cards.clear();
        card(P, 24, 82, w - 48, 150, L"Connect"); card(P, 24, 242, w - 48, std::max(240, h - 262), L"On your network and saved", L"");
        at(idl, 38, 118, 220, 18); at(pwl, 278, 118, 220, 18);
        at(cId, 38, 138, 220, 26); at(cPass, 278, 138, 220, 26); at(ctl_(P, C_CONNECT), 512, 135, 130, 32);
        at(cRemember, 278, 172, 260, 22); at(tips, 38, 202, w - 76, 20);
        int listH = std::max(100, h - 262 - 128);
        at(cList, 38, 278, w - 76, listH);
        int y = 278 + listH + 10;
        at(ctl_(P, C_SEARCH), 38, y, 110, 28); at(ctl_(P, C_FORGET), 156, y, 110, 28); at(ctl_(P, C_SHORTCUT), 274, y, 220, 28);
        at(cState, 38, y + 38, w - 76, 20);
    };
    pg[PG_CONNECT].cmd = [](int id, int code) { if (code == BN_CLICKED) connectCommand(id); };
    pg[PG_CONNECT].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom != C_LIST) return 0;
        int i = lvSel(cList);
        if (i < 0 || i >= (int)known.size()) return 0;
        if (n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) { SetWindowTextW(cId, W(formatId(known[i].id)).c_str()); SetWindowTextW(cPass, L""); }
        else if (n->code == NM_DBLCLK) connect();
        return 0;
    };
}

// ------------------------------------------------------------------ window: tray, clipboard and dropped files
static void showMain() { ShowWindow(hMain, IsIconic(hMain) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(hMain); }

static LRESULT CALLBACK remoteProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    static bool told = false;
    if (m == taskbarCreated && inTray) { inTray = false; showTray(true); }
    if (m == WM_SHOW_APP) { showMain(); return 0; }
    if (m == WM_CLOSE && !quitting && allowAccess && !shotMode) {  // access stays on, near the clock
        ShowWindow(h, SW_HIDE);
        if (!told) { told = true; trayIcon(NIM_MODIFY, tr(L"Access is still on. To end it, right-click this icon and choose Exit.")); }
        return 0;
    }
    if (m == WM_DESTROY) { showTray(false); showBanner(false); }
    if (m == WM_TRAY) {
        if (LOWORD(l) == WM_LBUTTONUP) showMain();
        else if (LOWORD(l) == WM_RBUTTONUP) {
            HMENU mn = CreatePopupMenu();
            AppendMenuW(mn, MF_STRING, 1, tr(L"Open WhiteHats Remote").c_str());
            if (host.connected()) AppendMenuW(mn, MF_STRING, 2, tr(L"Disconnect").c_str());
            AppendMenuW(mn, MF_SEPARATOR, 0, 0);
            AppendMenuW(mn, MF_STRING, 3, tr(L"Exit (nobody gets in anymore)").c_str());
            POINT p; GetCursorPos(&p); SetForegroundWindow(h);
            int c = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, p.x, p.y, 0, h, 0); PostMessage(h, WM_NULL, 0, 0); DestroyMenu(mn);
            if (c == 1) showMain(); else if (c == 2) endAccess(); else if (c == 3) { quitting = true; PostMessage(h, WM_CLOSE, 0, 0); }
        }
        return 0;
    }
    if (m == WM_CLIPBOARDUPDATE) { if (auto link = host.link()) host.clipboard.localChanged(h, link->ctrl); return 0; }
    if (m == WM_DROPFILES) {
        HDROP drop = (HDROP)w;
        auto link = host.link();
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; link && i < n; i++) {
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(drop, i, path, MAX_PATH) && !(GetFileAttributesW(path) & FILE_ATTRIBUTE_DIRECTORY)) link->files.send(path, L"");
        }
        DragFinish(drop);
        if (!link) setText(aState, "Nobody is connected to receive the file.");
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"REMOTE ASSISTANCE", -1}, {L"This computer", PG_ACCESS}, {L"Access another computer", PG_CONNECT}};
static const wchar_t* PAGE_NAMES[] = {L"access", L"connect"};

static std::vector<std::wstring> args() {
    int n = 0; LPWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::wstring> r(v, v + n);
    LocalFree(v);
    return r;
}

// WhiteHatsRemote.exe --test <id> <password> <seconds> [--send file] [--get path]
// Connects without a window, sends no input and writes the numbers to remote.log. Used to check a build.
static int runTest(const std::vector<std::wstring>& a) {
    Settings s;
    s.server = signalUrl(L"off");
    s.id = narrow(a[2]);
    s.password = narrow(a[3]);
    std::wstring sendPath, getPath;
    for (size_t i = 5; i + 1 < a.size(); i++) { if (a[i] == L"--send") sendPath = a[i + 1]; if (a[i] == L"--get") getPath = a[i + 1]; }
    Viewer* v = new Viewer(s, true);
    bool sent = false;
    v->onConnected = [&](Link& l) { if (sent) return; sent = true; if (!sendPath.empty()) l.files.send(sendPath, L""); if (!getPath.empty()) l.files.requestFile(getPath); };
    UINT_PTR timer = SetTimer(nullptr, 0, _wtoi(a[4].c_str()) * 1000, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == timer) break;
        DispatchMessageW(&msg);
    }
    UINT decoded = v->decodedTotal;
    DestroyWindow(v->window());
    logLine("test finished, %u frames decoded", decoded);
    return decoded ? 0 : 1;
}

static void appInit(HINSTANCE) {
    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
    MFStartup(MF_VERSION);
    timeBeginPeriod(1);
    // asks Windows to keep the precise timer even with the window covered
    PROCESS_POWER_THROTTLING_STATE power = {PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &power, sizeof(power));
    ui::startup();
    gTranslate = T2;
    Viewer::registerClasses();

    std::vector<std::wstring> a = args();
    if (a.size() >= 5 && a[1] == L"--test") { testMode = true; ExitProcess(runTest(a)); }
    loadSettings();
    // desktop shortcut: only the access window, without the main one
    if (a.size() >= 3 && a[1] == L"--connect") {
        Settings remote;
        remote.server = settings.server;
        remote.id = narrow(a[2]);
        remote.password = savedPassword(remote.id);
        if (remote.id == settings.id) ExitProcess(0);  // accessing yourself would repeat the keyboard forever
        testMode = true;                               // this copy does not listen or sit in the tray
        gStartHidden = true;
        Viewer::quitWhenClosed = true;
        new Viewer(remote);
    } else if (!shotMode) {
        single = CreateMutexW(nullptr, TRUE, L"WhiteHatsRemote.single");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {  // already open, maybe only near the clock
            for (HWND other = nullptr; (other = FindWindowExW(nullptr, other, L"RcMain", nullptr)) != nullptr;)
                if (GetPropW(other, L"WhiteHatsRemote")) { DWORD pid = 0; GetWindowThreadProcessId(other, &pid); AllowSetForegroundWindow(pid); PostMessageW(other, WM_SHOW_APP, 0, 0); break; }
            ExitProcess(0);
        }
        SetPropW(hMain, L"WhiteHatsRemote", (HANDLE)1);
    }
    buildAccess();
    buildConnect();
    SetWindowTextW(cId, W(formatId(narrow(readIni(L"access", L"last")))).c_str());
}

static void appStart() {
    SetWindowSubclass(hMain, remoteProc, 1, 0);
    DragAcceptFiles(hMain, TRUE);
    host.onStatus = [](const std::wstring& s) {
        postFn([s] {
            bool in = host.connected();
            setText(aState, U8(s));
            EnableWindow(ctl_(PG_ACCESS, A_DROP), in);
            if (in && !banner) trayIcon(NIM_MODIFY, tr(L"Someone is accessing this computer"));
            showBanner(in);
        });
    };
    host.onRequest = [](const std::string& who) { postFn([who] { askToEnter(who); }); };
    host.onIdTaken = [] { postFn([] { settings.id = newId(); writeIni(L"access", L"id", widen(settings.id).c_str()); applyAccess(); }); };
    host.clipboard.owner = hMain;
    AddClipboardFormatListener(hMain);
    loadSaved();
    fillList();
    if (testMode) { showAccess(); return; }
    applyAccess();
    // started with Windows and access has been turned off since: nothing to do
    if (gStartHidden && !allowAccess) PostQuitMessage(0);
}
static void appPageShown(int i) { if (i == PG_CONNECT) search(); }
static void appTimer(WPARAM) {}
static void appCancel() {
    host.stop();
    if (single) { CloseHandle(single); single = nullptr; }
}
#include "ui_main.h"
