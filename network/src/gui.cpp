// WhiteHats Network — everyday network and IT tools.
#include "net.h"
#include <fstream>

#define APP_NAME L"WhiteHats Network"
#define APP_SHORT L"Network"
#define APP_FOOTER L"Use it on networks you take care of."

enum { PG_DIAG, PG_DEVICES, PG_PORTS, PG_WAKE, PG_PC, NPG };
#include "ui.h"

enum { N_EDIT = 100, N_PING, N_TRACE, N_DNS, N_IP, N_RUN, N_STOP, N_SAVE, N_LIST, N_OUT, N_PROG };
static HWND dHost, dOut, vList, vStatus, vProg, pHost, pList, pStatus, wMac, wStatus, iOut; static bool nBusy = false; static Control nctl;

static std::string text_of(HWND h) { int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return utf8((const char16_t*)w.data(), w.size()); }
static void busy(bool b) {
    nBusy = b;
    for (int p = 0; p < NPG; p++) { for (int id : {N_PING, N_TRACE, N_DNS, N_IP, N_RUN}) if (ctl_(p, id)) EnableWindow(ctl_(p, id), !b); if (ctl_(p, N_STOP)) EnableWindow(ctl_(p, N_STOP), b); }
}
static void append(HWND box, const std::string& text) {
    std::wstring w = W(text), crlf; for (wchar_t c : w) { if (c == L'\r') continue; if (c == L'\n') crlf += L'\r'; crlf += c; }
    int n = GetWindowTextLengthW(box); SendMessage(box, EM_SETSEL, n, n); SendMessageW(box, EM_REPLACESEL, FALSE, (LPARAM)crlf.c_str());
}
static void runInto(HWND box, const std::wstring& exe, const std::wstring& args) {
    if (nBusy) return; SetWindowTextW(box, L""); nctl = Control(); busy(true);
    thread([box, exe, args] {
        std::string err; try { net::run_command(exe, args, nctl, [box](const std::string& s) { postFn([box, s] { append(box, s); }); }); } catch (std::exception& e) { err = e.what(); }
        postFn([err] { busy(false); if (!err.empty()) warn(err, "Error"); });
    });
}
static void diagnose(int id) {
    if (id == N_IP) return runInto(dOut, L"ipconfig.exe", L"/all");
    std::string t = text_of(dHost); if (!net::valid_target(t)) { warn("Type a host name or an IP address."); return; }
    if (id == N_PING) runInto(dOut, L"PING.EXE", L"-n 5 " + W(t)); else if (id == N_TRACE) runInto(dOut, L"TRACERT.EXE", L"-w 1500 " + W(t)); else runInto(dOut, L"nslookup.exe", W(t));
}
static void findDevices() {
    if (nBusy) return; ListView_DeleteAllItems(vList); nctl = Control(); busy(true); setText(vStatus, "Searching the network…");
    nctl.hook = [](u64 a, u64 t, const std::string&) { postFn([=] { SendMessage(vProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); }); };
    thread([] {
        auto v = net::devices(nctl);
        postFn([v] { for (auto& d : v) lvAddT(vList, {d.ip, d.mac, d.name}); SendMessage(vProg, PBM_SETPOS, 100, 0); setText(vStatus, std::to_string(v.size()) + " device(s) found."); busy(false); });
    });
}
static void scanPorts() {
    if (nBusy) return; std::string host = text_of(pHost); u32 ip = 0;
    if (!net::valid_target(host) || !net::resolve(host, ip)) { warn("Type a host name or an IP address."); return; }
    if (!net::is_local(ip)) { warn("Only addresses of your own local network can be scanned."); return; }
    ListView_DeleteAllItems(pList); nctl = Control(); busy(true); setText(pStatus, "Checking the ports…");
    thread([ip] {
        std::vector<net::Port> v; std::string err; try { v = net::open_ports(ip, nctl); } catch (std::exception& e) { err = e.what(); }
        postFn([v, err] { for (auto& p : v) lvAddT(pList, {std::to_string(p.number), p.service}); setText(pStatus, err.empty() ? std::to_string(v.size()) + " open port(s)." : err); busy(false); });
    });
}
static void savePc() {
    std::string d = pickFolder(L"Folder"); if (d.empty()) return;
    std::ofstream f(std::filesystem::path(W(d)) / L"computer-inventory.txt", std::ios::binary); f << text_of(iOut);
    if (f) info("Report saved.", "Network"); else warn("Could not write the result.");
}

static void buildDiag() {
    int p = PG_DIAG; building = p; pg[p].title = L"Network diagnostics"; pg[p].sub = L"Is it reachable? Which way does the traffic go? What does the name resolve to?";
    HWND l = mkLbl(L"Host or IP:"); dHost = mkEdit(N_EDIT); SetWindowTextW(dHost, L"1.1.1.1");
    mkBtn(L"Ping", N_PING, 1); mkBtn(L"Trace route", N_TRACE); mkBtn(L"DNS lookup", N_DNS); mkBtn(L"My network settings", N_IP); mkBtn(L"Stop", N_STOP); EnableWindow(ctl_(p, N_STOP), FALSE);
    dOut = mkInfo(N_OUT);
    pg[p].layout = [l](int w, int h) {
        const int P = PG_DIAG; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"Test", L"1");
        at(l, 38, 123, 90, 20); at(dHost, 132, 120, 300, 24);
        at(ctl_(P, N_PING), 38, 156, 110, 30); at(ctl_(P, N_TRACE), 156, 156, 130, 30); at(ctl_(P, N_DNS), 294, 156, 130, 30); at(ctl_(P, N_IP), 432, 156, 190, 30); at(ctl_(P, N_STOP), 630, 156, 80, 30);
        at(dOut, 38, 196, w - 76, std::max(80, h - 224));
    };
    pg[p].cmd = [](int id, int) { if (id == N_STOP) nctl.cancel = true; else if (id == N_PING || id == N_TRACE || id == N_DNS || id == N_IP) diagnose(id); };
}
static void buildDevices() {
    int p = PG_DEVICES; building = p; pg[p].title = L"Devices on my network"; pg[p].sub = L"Who is connected: computers, phones, printers, cameras and anything you did not expect.";
    mkBtn(L"Search", N_RUN, 1); mkBtn(L"Stop", N_STOP); EnableWindow(ctl_(p, N_STOP), FALSE);
    vProg = mk(PROGRESS_CLASSW, L"", 0, N_PROG); vList = mkList(N_LIST); lvInit(vList, {{L"IP address", 160}, {L"MAC address", 170}, {L"Name", 380}}); vStatus = mkLbl(L"", cMUTED);
    pg[p].layout = [](int w, int h) {
        const int P = PG_DEVICES; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"Local network", L"1");
        at(ctl_(P, N_RUN), 38, 118, 160, 30); at(ctl_(P, N_STOP), 206, 118, 80, 30); at(vProg, 300, 125, w - 338, 16);
        at(vList, 38, 158, w - 76, std::max(80, h - 214)); at(vStatus, 38, h - 46, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) { if (id == N_RUN) findDevices(); else if (id == N_STOP) nctl.cancel = true; };
}
static void buildPorts() {
    int p = PG_PORTS; building = p; pg[p].title = L"Open ports"; pg[p].sub = L"Which services a device of your network is offering (router, camera, printer, NAS, this PC).";
    HWND l = mkLbl(L"Host or IP:"); pHost = mkEdit(N_EDIT); SetWindowTextW(pHost, L"127.0.0.1"); mkBtn(L"Check", N_RUN, 1);
    pList = mkList(N_LIST); lvInit(pList, {{L"Port", 100}, {L"Usual service", 300}}); pStatus = mkLbl(L"", cMUTED);
    pg[p].layout = [l](int w, int h) {
        const int P = PG_PORTS; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"Device", L"1");
        at(l, 38, 123, 90, 20); at(pHost, 132, 120, 300, 24); at(ctl_(P, N_RUN), 440, 117, 120, 30);
        at(pList, 38, 158, w - 76, std::max(80, h - 214)); at(pStatus, 38, h - 46, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) { if (id == N_RUN) scanPorts(); };
}
static void buildWake() {
    int p = PG_WAKE; building = p; pg[p].title = L"Wake on LAN"; pg[p].sub = L"Turns on a computer of your network. Wake on LAN must be enabled on it (BIOS and network card).";
    HWND l = mkLbl(L"MAC address:"); wMac = mkEdit(N_EDIT); mkBtn(L"Wake", N_RUN, 1); wStatus = mkLbl(L"", cMUTED);
    pg[p].layout = [l](int w, int) {
        const int P = PG_WAKE; pg[P].cards.clear(); card(P, 24, 82, w - 48, 130, L"Computer to turn on", L"1");
        at(l, 38, 123, 100, 20); at(wMac, 142, 120, 250, 24); at(ctl_(P, N_RUN), 400, 117, 120, 30); at(wStatus, 38, 168, w - 76, 20);
    };
    pg[p].cmd = [](int id, int) { if (id == N_RUN) { if (net::wake(text_of(wMac))) setText(wStatus, "Wake-up signal sent."); else warn("Type the MAC address like AA:BB:CC:DD:EE:FF."); } };
}
static void buildPc() {
    int p = PG_PC; building = p; pg[p].title = L"Computer inventory"; pg[p].sub = L"Model, serial number, Windows, processor, memory, disks and network adapters, ready to file away.";
    mkBtn(L"Collect", N_RUN, 1); mkBtn(L"Save report…", N_SAVE); iOut = mkInfo(N_OUT);
    pg[p].layout = [](int w, int h) {
        const int P = PG_PC; pg[P].cards.clear(); card(P, 24, 82, w - 48, h - 94, L"This computer", L"1");
        at(ctl_(P, N_RUN), 38, 118, 160, 30); at(ctl_(P, N_SAVE), 206, 118, 170, 30); at(iOut, 38, 158, w - 76, std::max(80, h - 186));
    };
    pg[p].cmd = [](int id, int) { if (id == N_RUN) runInto(iOut, L"WindowsPowerShell\\v1.0\\powershell.exe", net::INVENTORY); else if (id == N_SAVE) savePc(); };
}

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"NETWORK", -1}, {L"Diagnostics", PG_DIAG}, {L"Devices on my network", PG_DEVICES}, {L"Open ports", PG_PORTS}, {L"Wake on LAN", PG_WAKE}, {L"IT", -1}, {L"Computer inventory", PG_PC}};
static const wchar_t* PAGE_NAMES[] = {L"diag", L"devices", L"ports", L"wake", L"pc"};
static void appInit(HINSTANCE) { buildDiag(); buildDevices(); buildPorts(); buildWake(); buildPc(); }
static void appStart() {}
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { nctl.cancel = true; }
#include "ui_main.h"
