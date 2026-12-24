// WhiteHats Devices — controls ESP32, ESP8266, computers and other devices through the WhiteHats API.
#include "api.h"

#define APP_NAME L"WhiteHats Devices"
#define APP_SHORT L"Devices"
#define APP_FOOTER L"Only control what is yours."

enum { PG_DEVICES, PG_BOARD, PG_ACCOUNT, NPG };
#include "ui.h"

enum { D_LIST = 100, D_REFRESH, D_AUTO, D_REMOVE, D_OUTS, D_ON, D_OFF, D_TOGGLE, D_PULSE, D_CMD, D_SEND, D_STATUS, D_REBOOT, D_HIST,
       B_LABEL, B_SSID, B_WPASS, B_OUTS, B_KEY, B_MKKEY, B_CERT, B_GETCERT, B_SAVE,
       A_SERVER, A_EMAIL, A_PASS, A_LOGIN, A_CODE, A_CONFIRM, A_KEY, A_USEKEY, A_LOGOUT };

static dv::Session ses;
static std::string challenge;            // two-step verification in progress
static dv::Json devices, history;        // last answers of the server
static std::string selected, shownOuts;  // uid of the selected device
static bool refreshing = false, filling = false, working = false;
static unsigned generation = 0;          // changes on sign in/out, so late answers are dropped

static HWND dList, dAuto, dOuts, dMs, dCmd, dReadings, dHist, dStatus;
static HWND bLabel, bSsid, bWpass, bOuts, bKey, bCert, bStatus;
static HWND aServer, aEmail, aPass, aCode, aKey, aStatus;

static std::filesystem::path sessionFile() { wchar_t p[MAX_PATH] = {}; SHGetFolderPathW(0, CSIDL_APPDATA, 0, 0, p); return std::filesystem::path(p) / L"WhiteHatsTools" / L"devices.dat"; }
static std::wstring take(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return w; }
static std::string field(HWND h) { std::string s = U8(take(h)); while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); while (!s.empty() && isspace((unsigned char)s.front())) s.erase(0, 1); return s; }
static void raw(HWND h, const std::string& s) { SetWindowTextW(h, W(s).c_str()); }   // data from the server is never translated

// "2026-12-04T12:00:00+00:00" (UTC) to local time
static std::string when(const std::string& iso) {
    SYSTEMTIME u{}; int y, mo, d, h, mi, s;
    if (sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return "";
    u.wYear = y; u.wMonth = mo; u.wDay = d; u.wHour = h; u.wMinute = mi; u.wSecond = s;
    SYSTEMTIME l{}; SystemTimeToTzSpecificLocalTime(nullptr, &u, &l);
    char b[32]; snprintf(b, sizeof b, "%02d/%02d %02d:%02d:%02d", l.wDay, l.wMonth, l.wHour, l.wMinute, l.wSecond); return b;
}

// Runs a request in the background; "done" gets the answer on the window thread.
static void background(HWND status, std::function<dv::Json()> job, std::function<void(const dv::Json&)> done) {
    unsigned gen = generation;
    thread([=] {
        dv::Json r; std::string err; int code = 0;
        try { r = job(); } catch (dv::ApiError& e) { err = e.what(); code = e.status; } catch (std::exception& e) { err = e.what(); }
        postFn([=] {
            if (gen != generation) return;
            working = false;
            if (err.empty()) { done(r); return; }
            setText(status, err);
            if (code == 401 && !ses.token.empty()) { generation++; refreshing = false; ses.token.clear(); std::error_code ec; std::filesystem::remove(sessionFile(), ec); setText(aStatus, "The session expired. Sign in again."); showPage(PG_ACCOUNT); }
        });
    });
}

// ------------------------------------------------------------------ devices
static const dv::Json* current() { for (auto& d : devices["data"].arr) if (d["uid"].str() == selected) return &d; return nullptr; }

static void showDevice() {
    const dv::Json* d = current();
    std::vector<std::pair<std::string, bool>> outs; std::string readings;
    if (d) for (auto& kv : (*d)["reported"].obj) {
        if (kv.second.type == dv::Json::BOOL) outs.push_back({kv.first, kv.second.b});
        else readings += (readings.empty() ? "" : "    ") + kv.first + ": " + kv.second.str();
    }
    // the list is only rebuilt when something changed, to keep the selection
    std::string sig = selected; for (auto& o : outs) sig += "|" + o.first + (o.second ? "1" : "0");
    if (sig != shownOuts) {
        shownOuts = sig; filling = true;
        int sel = lvSel(dOuts); ListView_DeleteAllItems(dOuts);
        for (auto& o : outs) lvAdd(dOuts, {o.first, tr(std::string(o.second ? "on" : "off"))});
        if (sel >= 0) ListView_SetItemState(dOuts, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        filling = false;
    }
    raw(dReadings, readings);
    for (int id : {D_ON, D_OFF, D_TOGGLE, D_PULSE, D_SEND, D_STATUS, D_REBOOT, D_REMOVE}) EnableWindow(ctl_(PG_DEVICES, id), d != nullptr);
}
static void showHistory() {
    filling = true; ListView_DeleteAllItems(dHist);
    for (auto& c : history["data"].arr) {
        if (c["uid"].str() != selected) continue;
        lvAdd(dHist, {when(c["created_at"].str()), c["command"].str(), tr(c["status"].str()), c["result"].str(), c["sent_by"].str()});
    }
    filling = false;
}
static void showDevices() {
    filling = true;
    int top = ListView_GetTopIndex(dList); ListView_DeleteAllItems(dList); bool found = false; int i = 0;
    for (auto& d : devices["data"].arr) {
        lvAdd(dList, {d["name"].str(), d["type"].str(), tr(std::string(d["online"].b ? "online" : "offline")), when(d["last_seen_at"].str()), d["room"].str(), d["firmware"].str()});
        if (d["uid"].str() == selected) { ListView_SetItemState(dList, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); found = true; }
        i++;
    }
    if (top > 0) ListView_EnsureVisible(dList, std::min(i - 1, top + ListView_GetCountPerPage(dList) - 1), FALSE);
    if (!found) { selected.clear(); history = dv::Json(); shownOuts.clear(); auto& a = devices["data"].arr; if (!a.empty()) { selected = a[0]["uid"].str(); ListView_SetItemState(dList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); } }
    filling = false;
    showDevice();
}

static void refresh() {
    if (refreshing || ses.token.empty()) return;
    refreshing = true;
    dv::Session s = ses; std::string uid = selected; unsigned gen = generation;
    thread([s, uid, gen] {
        dv::Json d, h; std::string err; int code = 0;
        try {
            d = dv::call(s.server, "GET", "v1/devices", s.token);
            if (!uid.empty()) h = dv::call(s.server, "GET", "v1/commands?limit=30&uid=" + uid, s.token);
        } catch (dv::ApiError& e) { err = e.what(); code = e.status; } catch (std::exception& e) { err = e.what(); }
        postFn([=] {
            if (gen != generation) return;
            refreshing = false;
            if (code == 401) { generation++; ses.token.clear(); std::error_code ec; std::filesystem::remove(sessionFile(), ec); setText(aStatus, "The session expired. Sign in again."); showPage(PG_ACCOUNT); return; }
            if (!err.empty()) { setText(dStatus, err); return; }
            devices = d; history = h; showDevices(); showHistory();
            setText(dStatus, devices["data"].arr.empty() ? std::string("No device yet. A board appears here the first time it connects: see \"New board\".") : std::string());
            if (uid != selected) refresh();
        });
    });
}

static void send(const std::string& command) {
    if (selected.empty() || command.empty()) return;
    dv::Session s = ses; std::string body = "{\"uid\":" + dv::quote(selected) + ",\"command\":" + dv::quote(command) + "}";
    setText(dStatus, "Sending…");
    background(dStatus, [s, body] { return dv::call(s.server, "POST", "v1/commands", s.token, body); },
               [](const dv::Json&) { setText(dStatus, "Sent. The device runs it on its next check."); refresh(); });
}
static std::string chosenOutput() {
    int i = lvSel(dOuts); if (i < 0) { setText(dStatus, "Choose an output in the list."); return ""; }
    wchar_t b[64] = {}; ListView_GetItemText(dOuts, i, 0, b, 63); return U8(b);
}

static void removeDevice() {
    const dv::Json* d = current(); if (!d) return;
    if (!confirmDialog("Remove device", "The device \"" + (*d)["name"].str() + "\" and its history will be removed from your account.\r\nIf it is still on, it appears again when it connects.", L"REMOVE", "Remove")) return;
    if (selected.empty()) return;
    dv::Session s = ses; std::string uid = selected;
    background(dStatus, [s, uid] { return dv::call(s.server, "DELETE", "iot/devices/" + uid, s.token); }, [](const dv::Json&) { selected.clear(); refresh(); });
}

static void buildDevices() {
    building = PG_DEVICES;
    pg[PG_DEVICES].title = L"My devices"; pg[PG_DEVICES].sub = L"Boards and computers connected to your WhiteHats account. Commands travel through the WhiteHats server, so it works from anywhere.";
    dList = mkList(D_LIST); SetWindowLongW(dList, GWL_STYLE, GetWindowLongW(dList, GWL_STYLE) | LVS_SINGLESEL);
    lvInit(dList, {{L"Name", 250}, {L"Type", 100}, {L"State", 90}, {L"Last seen", 140}, {L"Room", 110}, {L"Firmware", 190}});
    mkBtn(L"Refresh", D_REFRESH); dAuto = mkCheck(L"refresh every 5 seconds", D_AUTO, true); mkBtn(L"Remove device…", D_REMOVE);
    dOuts = mkList(D_OUTS); SetWindowLongW(dOuts, GWL_STYLE, GetWindowLongW(dOuts, GWL_STYLE) | LVS_SINGLESEL); lvInit(dOuts, {{L"Output", 170}, {L"State", 90}});
    mkBtn(L"Turn on", D_ON, 1); mkBtn(L"Turn off", D_OFF, 1); mkBtn(L"Toggle", D_TOGGLE); mkBtn(L"Pulse", D_PULSE);
    HWND msl = mkLbl(L"ms"); dMs = mkEdit(0, ES_NUMBER); SetWindowTextW(dMs, L"500");
    HWND cl = mkLbl(L"Command:"); dCmd = mkEdit(D_CMD); SendMessage(dCmd, EM_SETLIMITTEXT, 500, 0);
    mkBtn(L"Send", D_SEND); mkBtn(L"Ask status", D_STATUS); mkBtn(L"Restart", D_REBOOT);
    dReadings = mkLbl(L"", cMUTED, SS_NOPREFIX); dStatus = mkLbl(L"", cMUTED, SS_NOPREFIX);
    dHist = mkList(D_HIST); lvInit(dHist, {{L"Sent", 130}, {L"Command", 200}, {L"State", 90}, {L"Answer", 420}, {L"By", 120}});
    pg[PG_DEVICES].layout = [msl, cl](int w, int h) {
        pg[PG_DEVICES].cards.clear();
        card(PG_DEVICES, 24, 82, w - 48, 230, L"Devices"); card(PG_DEVICES, 24, 320, w - 48, 250, L"Control"); card(PG_DEVICES, 24, 578, w - 48, h - 590, L"History");
        at(dList, 38, 118, w - 76, 150); at(ctl_(PG_DEVICES, D_REFRESH), 38, 274, 110, 28); at(dAuto, 160, 277, 230, 22); at(ctl_(PG_DEVICES, D_REMOVE), w - 38 - 160, 274, 160, 28);
        at(dOuts, 38, 356, 290, 140);
        int x = 342; at(ctl_(PG_DEVICES, D_ON), x, 356, 120, 32); at(ctl_(PG_DEVICES, D_OFF), x + 128, 356, 120, 32); at(ctl_(PG_DEVICES, D_TOGGLE), x + 256, 356, 100, 32);
        at(ctl_(PG_DEVICES, D_PULSE), x, 396, 120, 28); at(dMs, x + 128, 398, 70, 24); at(msl, x + 204, 401, 30, 20);
        at(cl, x, 437, 90, 20); at(dCmd, x + 94, 434, w - 38 - (x + 94) - 90, 24); at(ctl_(PG_DEVICES, D_SEND), w - 38 - 80, 432, 80, 28);
        at(ctl_(PG_DEVICES, D_STATUS), x, 468, 140, 28); at(ctl_(PG_DEVICES, D_REBOOT), x + 148, 468, 120, 28);
        at(dReadings, 38, 506, w - 76, 34); at(dStatus, 38, 544, w - 76, 20);
        at(dHist, 38, 614, w - 76, std::max(60, h - 640));
    };
    pg[PG_DEVICES].cmd = [](int id, int) {
        if (id == D_REFRESH) refresh();
        else if (id == D_ON || id == D_OFF || id == D_TOGGLE) { std::string o = chosenOutput(); if (!o.empty()) send(dv::outputCommand(o, id == D_ON ? "on" : id == D_OFF ? "off" : "toggle")); }
        else if (id == D_PULSE) { std::string o = chosenOutput(); int ms = atoi(field(dMs).c_str()); if (o.empty()) return; if (ms < 1 || ms > 10000) { setText(dStatus, "The pulse goes from 1 to 10000 ms."); return; } send("pulse " + o + " " + std::to_string(ms)); }
        else if (id == D_SEND) send(field(dCmd));
        else if (id == D_STATUS) send("status");
        else if (id == D_REBOOT) { if (ask("Restart the selected device?")) send("reboot"); }
        else if (id == D_REMOVE) removeDevice();
    };
    pg[PG_DEVICES].notify = [](NMHDR* n) -> LRESULT {
        if (filling || n->idFrom != D_LIST || n->code != LVN_ITEMCHANGED || !(((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) return 0;
        int i = ((NMLISTVIEW*)n)->iItem; auto& a = devices["data"].arr;
        if (i >= 0 && i < (int)a.size() && a[i]["uid"].str() != selected) { selected = a[i]["uid"].str(); history = dv::Json(); shownOuts.clear(); showDevice(); showHistory(); refresh(); }
        return 0;
    };
}

// ------------------------------------------------------------------ new board
static std::string resource(int id) { return i18n::slurp_res(id); }

static void createKey() {
    if (working) return;   // one key per click
    std::string label = field(bLabel);
    if (label.size() < 2) { setText(bStatus, "Type the name of the device first."); return; }
    if (ses.token.empty() || ses.token.rfind("whk_", 0) == 0) { setText(bStatus, "Creating keys needs a sign in with e-mail and password. Or paste a key made on the site."); return; }
    dv::Session s = ses;
    // only the "devices" permission: a stolen board cannot send commands to the others
    std::string body = "{\"name\":" + dv::quote(label) + ",\"device_label\":" + dv::quote(label) + ",\"scopes\":[\"devices\"]}";
    setText(bStatus, "Creating the key…"); working = true;
    background(bStatus, [s, body] { return dv::call(s.server, "POST", "iot/keys", s.token, body); }, [](const dv::Json& r) {
        raw(bKey, r["data"]["key"].str());
        setText(bStatus, "Key created. It works only for this device; you can revoke it on the site.");
    });
}
static void getCertificate() {
    std::string server = ses.server; setText(bStatus, "Reading the certificate…");
    background(bStatus, [server] { dv::Json j; j.type = dv::Json::STR; j.s = dv::rootCertificate(server); return j; }, [](const dv::Json& r) {
        std::string crlf; for (char c : r.s) { if (c == '\n') crlf += '\r'; crlf += c; }
        raw(bCert, crlf); setText(bStatus, "Root certificate ready.");
    });
}
static void saveSketch() {
    try {
        dv::Board b{field(bSsid), U8(take(bWpass)), ses.server, field(bLabel), field(bKey), U8(take(bCert)), dv::parseOutputs(U8(take(bOuts)))};
        std::string secrets = dv::secretsHeader(b);
        std::string base = pickFolder(L"Where to save the sketch"); if (base.empty()) return;
        std::filesystem::path dir = std::filesystem::path(W(base)) / L"WhiteHatsDevice";   // the Arduino IDE wants the folder named like the sketch
        if (std::filesystem::exists(dir / L"secrets.h") && !ask("This folder already has a sketch. Replace it?")) return;
        std::filesystem::create_directories(dir);
        auto write = [&](const wchar_t* name, const std::string& data) { std::ofstream f(dir / name, std::ios::binary | std::ios::trunc); f.write(data.data(), data.size()); if (!f.flush()) throw std::runtime_error("Could not write the files."); };
        write(L"WhiteHatsDevice.ino", resource(20)); write(L"secrets.h", secrets);
        setText(bStatus, "Sketch saved. Open WhiteHatsDevice.ino in the Arduino IDE and upload it.");
        ShellExecuteW(hMain, L"open", dir.c_str(), 0, 0, SW_SHOWNORMAL);
    } catch (std::exception& e) { setText(bStatus, e.what()); }
}

static void buildBoard() {
    building = PG_BOARD;
    pg[PG_BOARD].title = L"New board"; pg[PG_BOARD].sub = L"Writes the program of an ESP32 or ESP8266, already set up for your account. Upload it with the Arduino IDE.";
    HWND l1 = mkLbl(L"Device name:"); bLabel = mkEdit(B_LABEL); SetWindowTextW(bLabel, L"ESP32 Garage");
    HWND l2 = mkLbl(L"Wi-Fi network:"); bSsid = mkEdit(B_SSID);
    HWND l3 = mkLbl(L"Wi-Fi password:"); bWpass = mkEdit(B_WPASS, ES_PASSWORD);
    HWND l4 = mkLbl(L"Outputs, one per line: name pin [low] [pwm]. \"low\" is for relays that switch on with a low level.");
    bOuts = mk(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL, B_OUTS, WS_EX_CLIENTEDGE);
    SetWindowTextW(bOuts, L"light01 2\r\nrelay1 21 low\r\nrelay2 22 low\r\ndoor 23 low");
    HWND l5 = mkLbl(L"API key of the device:"); bKey = mkEdit(B_KEY); mkBtn(L"Create a key", B_MKKEY);
    HWND l6 = mkLbl(L"Root certificate of the server:"); mkBtn(L"Get from the server", B_GETCERT);
    bCert = mkInfo(B_CERT);
    mkBtn(L"Save sketch…", B_SAVE, 1);
    HWND help = mkLbl(L"In the Arduino IDE: install the \"esp32\" or \"esp8266\" board package and the ArduinoJson 7 library, open the sketch and upload it.", cMUTED);
    bStatus = mkLbl(L"", cMUTED, SS_NOPREFIX);
    pg[PG_BOARD].layout = [=](int w, int h) {
        pg[PG_BOARD].cards.clear();
        card(PG_BOARD, 24, 82, w - 48, 290, L"The board", L"1"); card(PG_BOARD, 24, 380, w - 48, h - 500, L"Access", L"2"); card(PG_BOARD, 24, h - 112, w - 48, 100, L"Sketch", L"3");
        at(l1, 38, 121, 150, 20); at(bLabel, 196, 118, 320, 24); at(l2, 38, 153, 150, 20); at(bSsid, 196, 150, 320, 24); at(l3, 38, 185, 150, 20); at(bWpass, 196, 182, 320, 24);
        at(l4, 38, 218, w - 76, 20); at(bOuts, 38, 240, 478, 118);
        at(l5, 38, 421, 170, 20); at(bKey, 214, 418, w - 414, 24); at(ctl_(PG_BOARD, B_MKKEY), w - 188, 416, 150, 28);
        at(l6, 38, 455, 220, 20); at(ctl_(PG_BOARD, B_GETCERT), w - 198, 450, 160, 28); at(bCert, 38, 484, w - 76, std::max(40, h - 616));
        at(ctl_(PG_BOARD, B_SAVE), 38, h - 80, 160, 32); at(help, 212, h - 78, w - 250, 34); at(bStatus, 38, h - 40, w - 76, 20);
    };
    pg[PG_BOARD].cmd = [](int id, int) {
        if (id == B_MKKEY) createKey();
        else if (id == B_GETCERT) getCertificate();
        else if (id == B_SAVE) saveSketch();
    };
}

// ------------------------------------------------------------------ account
static void showAccount() {
    bool in = !ses.token.empty();
    EnableWindow(ctl_(PG_ACCOUNT, A_LOGOUT), in);
    EnableWindow(ctl_(PG_ACCOUNT, A_CONFIRM), !challenge.empty()); EnableWindow(aCode, !challenge.empty());
    if (in) setText(aStatus, "Connected as " + ses.who + ".");
}
static void signedIn(const std::string& server, const std::string& token, const std::string& who) {
    generation++; refreshing = false; challenge.clear(); devices = history = dv::Json(); selected.clear(); shownOuts.clear();
    ses = {server, token, who};
    SetWindowTextW(aPass, L""); SetWindowTextW(aCode, L""); SetWindowTextW(aKey, L"");
    if (!dv::saveSession(sessionFile(), ses)) warn("Could not save the session; you will have to sign in again next time.");
    showAccount(); showDevices(); showHistory(); showPage(PG_DEVICES);
}
static std::string serverField() { std::string s = field(aServer); dv::parseServer(s); while (!s.empty() && s.back() == '/') s.pop_back(); if (s.rfind("http", 0) != 0) s = "https://" + s; return s; }
static void answerLogin(const std::string& server, const dv::Json& r) {
    if (r["two_factor"].b) { challenge = r["challenge"].str(); showAccount(); setText(aStatus, "Type the code sent to " + r["email"].str() + "."); SetFocus(aCode); return; }
    std::string token = r["token"].str(); if (token.empty()) { setText(aStatus, "The server did not return a session."); return; }
    std::string who = r["user"]["name"].str(); if (who.empty()) who = r["user"]["username"].str();
    signedIn(server, token, who);
}

static void buildAccount() {
    building = PG_ACCOUNT;
    pg[PG_ACCOUNT].title = L"Account"; pg[PG_ACCOUNT].sub = L"Your WhiteHats account. The password is never stored: only the session, encrypted by Windows.";
    HWND l0 = mkLbl(L"Server:"); aServer = mkEdit(A_SERVER);
    HWND l1 = mkLbl(L"E-mail:"); aEmail = mkEdit(A_EMAIL);
    HWND l2 = mkLbl(L"Password:"); aPass = mkEdit(A_PASS, ES_PASSWORD); mkBtn(L"Sign in", A_LOGIN, 1);
    HWND l3 = mkLbl(L"Code from the e-mail:"); aCode = mkEdit(A_CODE); mkBtn(L"Confirm code", A_CONFIRM);
    HWND l4 = mkLbl(L"API key (whk_…):"); aKey = mkEdit(A_KEY, ES_PASSWORD); mkBtn(L"Use this key", A_USEKEY);
    mkBtn(L"Sign out", A_LOGOUT); aStatus = mkLbl(L"", cMUTED, SS_NOPREFIX);
    pg[PG_ACCOUNT].layout = [=](int w, int) {
        pg[PG_ACCOUNT].cards.clear();
        card(PG_ACCOUNT, 24, 82, w - 48, 240, L"Sign in"); card(PG_ACCOUNT, 24, 330, w - 48, 180, L"Or use an API key created on the site (Devices → API keys)");
        auto row = [&](HWND l, HWND e, int y) { at(l, 38, y + 3, 170, 20); at(e, 214, y, 320, 24); };
        row(l0, aServer, 118); row(l1, aEmail, 150); row(l2, aPass, 182); at(ctl_(PG_ACCOUNT, A_LOGIN), 214, 216, 150, 32);
        row(l3, aCode, 268); at(ctl_(PG_ACCOUNT, A_CONFIRM), 546, 266, 140, 28);
        row(l4, aKey, 374); at(ctl_(PG_ACCOUNT, A_USEKEY), 546, 372, 140, 28);
        at(aStatus, 38, 418, w - 76, 40); at(ctl_(PG_ACCOUNT, A_LOGOUT), 38, 466, 120, 28);
    };
    pg[PG_ACCOUNT].cmd = [](int id, int) {
        try {
            if (id == A_LOGIN) {
                std::string server = serverField(), email = field(aEmail), pass = U8(take(aPass));
                if (email.empty() || pass.empty()) { setText(aStatus, "Type the e-mail and the password."); return; }
                std::string body = "{\"email\":" + dv::quote(email) + ",\"password\":" + dv::quote(pass) + ",\"remember\":true,\"device_name\":\"WhiteHats Devices\"}";
                generation++; setText(aStatus, "Signing in…");
                background(aStatus, [server, body] { return dv::call(server, "POST", "auth/login", "", body); }, [server](const dv::Json& r) { answerLogin(server, r); });
            } else if (id == A_CONFIRM && !challenge.empty()) {
                std::string server = serverField(), body = "{\"challenge\":" + dv::quote(challenge) + ",\"code\":" + dv::quote(field(aCode)) + "}";
                setText(aStatus, "Signing in…");
                background(aStatus, [server, body] { return dv::call(server, "POST", "auth/2fa/verify", "", body); }, [server](const dv::Json& r) { answerLogin(server, r); });
            } else if (id == A_USEKEY) {
                std::string server = serverField(), key = field(aKey);
                if (key.rfind("whk_", 0) != 0) { setText(aStatus, "API keys start with whk_."); return; }
                generation++; setText(aStatus, "Checking the key…");
                background(aStatus, [server, key] { return dv::call(server, "GET", "v1/me", key); }, [server, key](const dv::Json& r) { signedIn(server, key, r["data"]["user"]["name"].str()); });
            } else if (id == A_LOGOUT) {
                dv::Session s = ses;
                generation++; refreshing = false; ses.token.clear(); devices = history = dv::Json(); selected.clear(); shownOuts.clear();
                std::error_code ec; std::filesystem::remove(sessionFile(), ec);
                showAccount(); showDevices(); showHistory(); setText(aStatus, "Signed out.");
                if (s.token.rfind("whk_", 0) != 0) thread([s] { try { dv::call(s.server, "POST", "auth/logout", s.token); } catch (std::exception&) {} });
            }
        } catch (std::exception& e) { setText(aStatus, e.what()); }
    };
}

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"DEVICES", -1}, {L"My devices", PG_DEVICES}, {L"New board", PG_BOARD}, {L"SETTINGS", -1}, {L"Account", PG_ACCOUNT}};
static const wchar_t* PAGE_NAMES[] = {L"devices", L"board", L"account"};
static void appInit(HINSTANCE) { buildDevices(); buildBoard(); buildAccount(); }
static void appStart() {
    dv::loadSession(sessionFile(), ses);
    raw(aServer, ses.server); showAccount(); showDevice();
    if (ses.token.empty()) showPage(PG_ACCOUNT); else refresh();
    SetTimer(hMain, 1, 5000, 0);
}
static void appPageShown(int) {}
static void appTimer(WPARAM t) { if (t == 1 && curPage == PG_DEVICES && checked(dAuto) && !IsIconic(hMain)) refresh(); }
static void appCancel() {}
#include "ui_main.h"
