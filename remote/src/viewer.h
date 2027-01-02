#pragma once
// Connecting side: connects (and reconnects), shows the video and sends mouse, keyboard and files.
#include "session.h"
#include "video.h"
#include "lan.h"
#include "flat.h"

const UINT WM_VIEW_STATE = WM_APP + 1, WM_VIEW_LIST = WM_APP + 2;
enum { IDM_SEND = 100, IDM_BROWSE, IDM_MONITOR, IDM_FULL, IDM_QUIT, IDM_SYNC };
enum { IDB_LIST = 200, IDB_UP, IDB_GET, IDB_PUT, IDB_SYNC };

struct Listing { std::wstring path; std::vector<DirEntry> entries; };

inline std::vector<std::wstring> chooseFiles(HWND owner) {
    std::vector<wchar_t> buf(32768, 0);
    OPENFILENAMEW o = { sizeof(o) };
    o.hwndOwner = owner;
    o.lpstrFile = buf.data();
    o.nMaxFile = (DWORD)buf.size();
    o.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    std::vector<std::wstring> files;
    if (!GetOpenFileNameW(&o)) return files;
    std::wstring first = buf.data();
    wchar_t* p = buf.data() + first.size() + 1;
    if (!*p) files.push_back(first);
    for (; *p; p += wcslen(p) + 1) files.push_back(first + L"\\" + p);
    return files;
}

// Returns the chosen folder ending in a backslash, or empty when cancelled.
inline std::wstring chooseFolder(HWND owner, const wchar_t* title) {
    BROWSEINFOW b = {};
    b.hwndOwner = owner;
    b.lpszTitle = title;
    b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE item = SHBrowseForFolderW(&b);
    wchar_t path[MAX_PATH] = {};
    if (!item || !SHGetPathFromIDListW(item, path)) path[0] = 0;
    CoTaskMemFree(item);
    std::wstring s = path;
    if (!s.empty() && s.back() != L'\\') s += L'\\';
    return s;
}

class Viewer {
    struct Unit { Blob data; UINT w, h; bool key; };
    struct Partial {
        std::vector<Blob> parts;
        size_t got = 0;
        UINT w = 0, h = 0;
        bool key = false;
    };

    Settings cfg;  // server, id and password of the remote computer
    bool headless;
    HWND hwnd = nullptr, view = nullptr, browser = nullptr;
    UdpSocket sock;
    std::thread netThread, renderThread;
    std::atomic<bool> running{ true };

    std::mutex m;
    std::shared_ptr<Link> link;  // only set while connected
    std::wstring state = L"Connecting...", transfer;
    std::wstring syncLocal, syncRemote;  // pair of folders, guarded by m

    // video
    std::mutex unitLock;
    std::deque<Unit> units;
    HANDLE unitEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<UINT> vw{ 0 }, vh{ 0 };
    std::atomic<bool> decodeFailed{ false };

    // frame assembly (network thread)
    std::map<uint32_t, Partial> partial;
    uint32_t nextFrame = 0;
    bool needKey = true;
    double gapSince = 0, lastNack = 0, lastKeyReq = 0, lastStats = 0;
    uint32_t statRecv = 0, statLost = 0, statFrames = 0;
    uint64_t statBytes = 0;

    // input (window thread)
    uint32_t mouseSeq = 0;
    std::map<uint16_t, std::pair<uint16_t, bool>> keysDown;  // scan|ext -> vk
    uint8_t buttonsDown = 0, cursor = 0;
    bool fullscreen = false;
    int hot = -1;  // toolbar button under the mouse
    WINDOWPLACEMENT placement = { sizeof(placement) };

    std::wstring browsePath;
    std::vector<DirEntry> browseEntries;

    static int& windows() { static int n = 0; return n; }
    static HHOOK& hook() { static HHOOK h = nullptr; return h; }

    std::shared_ptr<Link> current() {
        std::lock_guard<std::mutex> lock(m);
        return link;
    }
    void setState(const std::wstring& s) {
        { std::lock_guard<std::mutex> lock(m); if (state == s) return; state = s; }
        logLine("viewer: %s", narrow(s).c_str());
        PostMessageW(hwnd, WM_VIEW_STATE, 0, 0);
    }
    void pause(int ms) {
        for (; ms > 0 && running; ms -= 50) Sleep(50);
    }

    // ---- network ----
    void netLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        int attempt = 0;
        while (running) {
            int result = session();
            { std::lock_guard<std::mutex> lock(m); link.reset(); }
            PostMessageW(hwnd, WM_VIEW_STATE, 0, 0);
            sock.close();
            if (result < 0) break;  // no point in trying again
            attempt = result > 0 ? 0 : attempt + 1;
            pause(std::min(3000, 300 * attempt));
        }
        CoUninitialize();
    }

    // 1 = connected and dropped, 0 = did not connect, -1 = give up.
    int session() {
        if (!sock.open()) return 0;
        Ecdh ecdh;
        uint8_t raw[16];
        randomBytes(raw, sizeof(raw));
        std::string sid = toHex(raw, sizeof(raw));
        std::string myPub = toHex(ecdh.pub.data(), ecdh.pub.size());

        uint8_t buf[2048];
        sockaddr_in6 from;
        std::string hostPub, cands, reply;
        bool open = false;  // local network without password
        // local network first: no meeting point needed
        auto hits = lanSearch(cfg.server.empty() ? 1500 : 400, cfg.id);
        if (!hits.empty()) {
            LanSocket lan;
            std::string request = "RA1 CONN " + cfg.id + " " + sid + " " + myPub + " " + sock.candidates("");
            if (!lan.open(0)) return 0;
            for (int i = 0; i < 10 && running && hostPub.empty(); i++) {
                lan.sendTo(request, hits[0].addr);
                sockaddr_in peer;
                if (!lan.recv(300, reply, peer)) continue;
                auto w = words(reply, 6);
                if (w.size() == 6 && w[0] == "RA1" && w[1] == "ANS" && w[2] == sid) {
                    open = w[3] == "livre";
                    hostPub = w[4];
                    cands = w[5];
                }
            }
        } else if (cfg.server.empty()) {
            setState(L"Computer not found on the local network. Trying again...");
            pause(1000);
            return 0;
        } else if (cfg.password.empty()) {
            setState(L"Not found on the local network. Over the internet the password is needed.");
            pause(1500);
            return 0;
        } else {
            std::string publicAddr;
            sock.sendStun();
            for (double end = nowMs() + 700; nowMs() < end && publicAddr.empty() && running;) {
                sock.wait(20000);
                int n = sock.recv(buf, sizeof(buf), from);
                if (n > 0) UdpSocket::parseStun(buf, n, publicAddr);
            }
            if (!httpPost(cfg.server, "a=connect&id=" + cfg.id + "&sid=" + sid + "&pub=" + myPub + "&cand=" + sock.candidates(publicAddr), reply)) {
                setState(L"No internet connection. Trying again...");
                return 0;
            }
            if (reply.rfind("OK", 0) != 0) {
                setState(reply.rfind("OFFLINE", 0) == 0 ? L"The remote computer is offline. Trying again..."
                         : L"The server refused the request. Trying again...");
                pause(1500);
                return 0;
            }
            for (double end = nowMs() + 10000; nowMs() < end && running;) {
                pause(250);
                if (httpPost(cfg.server, "a=wait&id=" + cfg.id + "&sid=" + sid, reply) && reply.rfind("ANS ", 0) == 0) {
                    size_t a = reply.find(' ', 4);
                    if (a == std::string::npos) break;
                    hostPub = reply.substr(4, a - 4);
                    cands = reply.substr(a + 1);
                    while (!cands.empty() && (cands.back() == '\n' || cands.back() == '\r')) cands.pop_back();
                    break;
                }
            }
        }
        Blob secret;
        if (hostPub.empty() || !ecdh.derive(fromHex(hostPub), secret)) return 0;
        SessionKeys keys(secret, cfg.id, sid, myPub, hostPub, open ? "" : cfg.password);
        auto l = std::make_shared<Link>(&sock, keys.c2h, keys.h2c);
        std::vector<sockaddr_in6> targets = parseCandidates(cands);
        logLine("remote candidates: %s", cands.c_str());

        // punches through the NAT and authenticates
        Blob proof = hmac256(keys.pass, "viewer"), expect = hmac256(keys.pass, "host"), plain;
        double end = nowMs() + 8000, lastSend = 0, firstReply = 0;
        sockaddr_in6 best = {};
        int bestRank = 9;
        bool connected = false;
        while (running && !connected && nowMs() < end) {
            // waits a moment after the first answer to prefer the local network
            bool chosen = firstReply && nowMs() - firstReply > 150;
            if (nowMs() - lastSend > (chosen ? 100 : 50)) {
                lastSend = nowMs();
                Blob ping = Link::ping();
                if (chosen) l->ch.sendTo(Writer(P_AUTH).raw(proof.data(), 32).b, best);
                else for (auto& t : targets) l->ch.sendTo(ping, t);
            }
            sock.wait(10000);
            int n;
            while (!connected && (n = sock.recv(buf, sizeof(buf), from)) > 0) {
                if (!l->ch.open(buf, n, from, plain) || plain.empty()) continue;
                if (!firstReply) firstReply = nowMs();
                if (addrRank(from) < bestRank) {
                    bestRank = addrRank(from);
                    best = from;
                }
                Reader r(plain.data() + 1, plain.size() - 1);
                if (l->common(plain[0], r, from)) continue;
                if (plain[0] == P_AUTH_FAIL) {
                    setState(cfg.password.empty() ? L"That computer asks for a password. Close this window, type it and connect again." : L"Wrong password, access refused, or blocked for 1 minute. Close this window and try again.");
                    return -1;
                }
                if (plain[0] == P_AUTH_OK && r.n == 32 && equalConstTime(expect.data(), r.p, 32)) connected = true;
            }
        }
        if (!connected) {
            setState(L"Could not open a direct path to the computer. Trying again...");
            return 0;
        }

        partial.clear();
        nextFrame = 0;
        needKey = true;
        gapSince = 0;
        { std::lock_guard<std::mutex> lock(unitLock); units.clear(); }
        l->onCtrl = [this](const Blob& b) {
            Reader r(b.data(), b.size());
            if (r.u8() == C_CLIP) clipboard.remote(r);
        };
        l->files.onStatus = [this](const std::wstring& s) {
            { std::lock_guard<std::mutex> lock(m); transfer = s; }
            logLine("viewer: %s", narrow(s).c_str());
            PostMessageW(hwnd, WM_VIEW_STATE, 0, 0);
        };
        l->files.onListing = [this](const std::wstring& path, const std::vector<DirEntry>& e) {
            Listing* list = new Listing{ path, e };
            if (!PostMessageW(hwnd, WM_VIEW_LIST, 0, (LPARAM)list)) delete list;
        };
        {
            std::lock_guard<std::mutex> lock(m);
            l->files.setSync(syncLocal, syncRemote, record());
            link = l;
        }
        setState(L"Connected");
        if (onConnected) onConnected(*l);

        while (running) {
            sock.wait(2000);
            int n, budget = 1024;
            while (budget-- && (n = sock.recv(buf, sizeof(buf), from)) > 0) {
                if (!l->ch.open(buf, n, from, plain) || plain.empty()) continue;
                Reader r(plain.data() + 1, plain.size() - 1);
                uint8_t type = plain[0];
                if (l->common(type, r, from)) continue;
                if (type == P_VIDEO) video(r);
                else if (type == P_CURSOR) cursor = r.u8();
                else if (type == P_BYE) {
                    if (r.u8() == BYE_REPLACED) {
                        setState(L"The other side ended the access, or another computer took over.");
                        return -1;
                    }
                    setState(L"The remote computer stopped allowing access. Waiting for it to come back...");
                    return 1;
                }
            }
            if (nowMs() - l->ch.lastRecv > 4000) {
                setState(L"Connection lost. Reconnecting...");
                return 1;
            }
            assemble(*l);
            l->tick();
        }
        for (int k = 0; k < 3; k++) l->ch.send(Writer(P_BYE).u8(BYE_CLOSED).b);
        return -1;
    }

    void video(Reader& r) {
        uint32_t id = r.u32();
        uint16_t idx = r.u16(), count = r.u16();
        uint8_t key = r.u8();
        uint16_t w = r.u16(), h = r.u16();
        if (!r.ok || !count || count > 4000 || idx >= count || !r.n || !w || !h) return;
        if (nextFrame && id < nextFrame) return;
        if (partial.size() > 120) partial.erase(partial.begin());
        Partial& p = partial[id];
        if (p.parts.empty()) {
            p.parts.resize(count);
            p.w = w;
            p.h = h;
            p.key = key != 0;
        }
        if (idx >= p.parts.size() || !p.parts[idx].empty()) return;
        p.parts[idx].assign(r.p, r.p + r.n);
        p.got++;
        statRecv++;
        statBytes += r.n;
    }

    // Delivers frames in order; asks again for what is missing; as a last resort, a key frame.
    void assemble(Link& l) {
        double now = nowMs();
        // a complete key frame makes everything before it unnecessary
        for (auto it = partial.rbegin(); it != partial.rend(); ++it)
            if (it->second.key && it->second.got == it->second.parts.size() && (needKey || it->first > nextFrame)) {
                nextFrame = it->first;
                needKey = false;
                partial.erase(partial.begin(), partial.find(nextFrame));
                break;
            }
        while (!needKey) {
            auto it = partial.find(nextFrame);
            if (it == partial.end() || it->second.got != it->second.parts.size()) break;
            Unit u;
            for (auto& part : it->second.parts) u.data.insert(u.data.end(), part.begin(), part.end());
            u.w = it->second.w;
            u.h = it->second.h;
            u.key = it->second.key;
            partial.erase(it);
            nextFrame++;
            gapSince = 0;
            statFrames++;
            vw = u.w;
            vh = u.h;
            std::lock_guard<std::mutex> lock(unitLock);
            units.push_back(std::move(u));
            SetEvent(unitEvent);
        }
        if (decodeFailed.exchange(false)) needKey = true;

        auto it = partial.find(nextFrame);
        bool newer = !partial.empty() && partial.rbegin()->first > nextFrame;
        bool stuck = !needKey && (newer || it != partial.end());
        if (stuck) {
            if (!gapSince) gapSince = now;
            double wait = newer ? 4 : 25 + l.rtt / 2;
            if (now - gapSince > 250 + l.rtt * 2) needKey = true;
            else if (now - gapSince > wait && now - lastNack > std::max(12.0, l.rtt * 1.1)) {
                lastNack = now;
                std::vector<uint16_t> missing;
                if (it != partial.end())
                    for (size_t i = 0; i < it->second.parts.size() && missing.size() < 500; i++)
                        if (it->second.parts[i].empty()) missing.push_back((uint16_t)i);
                Writer w(P_NACK);
                w.u32(nextFrame).u16((uint16_t)missing.size());
                for (uint16_t i : missing) w.u16(i);
                l.ch.send(w.b);
                statLost += std::max<uint32_t>(1, (uint32_t)missing.size());
            }
        }
        if (needKey && now - lastKeyReq > 250 + l.rtt) {
            lastKeyReq = now;
            gapSince = 0;
            l.ch.send(Blob{ P_KEYREQ });
        }
        if (now - lastStats > 1000) {
            lastStats = now;
            uint32_t loss = statRecv + statLost ? statLost * 1000 / (statRecv + statLost) : 0;
            l.ch.send(Writer(P_STATS).u16((uint16_t)loss).b);
            if (headless)
                logLine("test: %u fps, %llu kbit/s, rtt %.1f ms, loss %u/1000, decoded %u",
                        statFrames, statBytes * 8 / 1000, (double)l.rtt, loss, decodedTotal.load());
            statRecv = statLost = statFrames = 0;
            statBytes = 0;
        }
    }

    void renderLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Display display;
        if (!display.init(view)) setState(L"Could not start Direct3D");
        RECT last = {};
        while (running) {
            WaitForSingleObject(unitEvent, 30);
            std::deque<Unit> batch;
            { std::lock_guard<std::mutex> lock(unitLock); batch.swap(units); }
            bool fresh = false;
            for (auto& u : batch) {
                if (u.key && batch.size() > 30) display.resetDecoder();
                if (display.decode(u.data, u.w, u.h)) fresh = true;
                else {
                    decodeFailed = true;
                    break;
                }
            }
            decodedTotal = display.decoded;
            RECT rc;
            GetClientRect(view, &rc);
            if (!headless && (fresh || !EqualRect(&rc, &last))) display.present();
            last = rc;
        }
        if (!shotPath.empty()) display.snapshot(shotPath);
        CoUninitialize();
    }

    // ---- window ----
    struct Tool { int id, width; const wchar_t* label; COLORREF color; };
    static const int TOOLS = 6;
    static const Tool* tools() {
        static const Tool t[] = { { IDM_SEND, 130, L"Send file", ui::TEAL }, { IDM_BROWSE, 140, L"Remote files", ui::VIOLET },
                                  { IDM_SYNC, 120, L"Synchronize", ui::GREEN },
                                  { IDM_MONITOR, 120, L"Next monitor", ui::BLUE }, { IDM_FULL, 100, L"Full screen", ui::ORANGE },
                                  { IDM_QUIT, 110, L"Disconnect", ui::PINK } };
        return t;
    }
    int barHeight() { return fullscreen ? 0 : ui::scale(hwnd, 52); }
    RECT videoArea() {
        RECT rc;
        GetClientRect(hwnd, &rc);
        rc.top = std::min<LONG>(barHeight(), rc.bottom);
        return rc;
    }
    RECT toolRect(int i) {
        int x = 10;
        for (int k = 0; k < i; k++) x += tools()[k].width + 8;
        return { ui::scale(hwnd, x), ui::scale(hwnd, 9), ui::scale(hwnd, x + tools()[i].width), ui::scale(hwnd, 43) };
    }
    int toolAt(LPARAM lp) {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (p.y >= barHeight()) return -1;
        for (int i = 0; i < TOOLS; i++) {
            RECT r = toolRect(i);
            if (PtInRect(&r, p)) return i;
        }
        return -1;
    }
    void repaintBar() {
        RECT rc;
        GetClientRect(hwnd, &rc);
        rc.bottom = barHeight();
        InvalidateRect(hwnd, &rc, FALSE);
    }
    void paint() {
        ui::Paint p(hwnd);
        std::wstring s, t;
        bool up;
        {
            std::lock_guard<std::mutex> lock(m);
            s = state;
            t = transfer;
            up = link != nullptr;
        }
        ui::fill(p.dc, p.rc, ui::NIGHT);
        if (barHeight()) {
            ui::fill(p.dc, { 0, 0, p.rc.right, barHeight() }, ui::INDIGO);
            for (int i = 0; i < TOOLS; i++) {
                COLORREF c = up || tools()[i].id == IDM_FULL || tools()[i].id == IDM_QUIT ? tools()[i].color : ui::shade(ui::INDIGO, 25);
                ui::round(p.dc, toolRect(i), ui::scale(hwnd, 8), hot == i ? ui::shade(c, -15) : c);
                ui::text(p.dc, T(tools()[i].label), toolRect(i), ui::font(ui::scale(hwnd, 13), FW_SEMIBOLD), ui::WHITE,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            RECT info = { toolRect(TOOLS - 1).right + ui::scale(hwnd, 14), 0, p.rc.right - ui::scale(hwnd, 14), barHeight() };
            if (info.right > info.left)
                ui::text(p.dc, T(up && !t.empty() ? t : s), info, ui::font(ui::scale(hwnd, 13)), ui::WHITE,
                         DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        if (up) return;
        // no connection: card explaining what is going on
        RECT area = videoArea();
        int cx = (area.left + area.right) / 2, cy = (area.top + area.bottom) / 2;
        int hw = ui::scale(hwnd, 270), hh = ui::scale(hwnd, 90);
        ui::round(p.dc, { cx - hw, cy - hh, cx + hw, cy + hh }, ui::scale(hwnd, 18), ui::CARD);
        static const COLORREF dots[] = { ui::TEAL, ui::VIOLET, ui::ORANGE };
        for (int i = 0; i < 3; i++) {
            int x = cx + ui::scale(hwnd, (i - 1) * 30), y = cy - ui::scale(hwnd, 46), r = ui::scale(hwnd, 9);
            ui::round(p.dc, { x - r, y - r, x + r, y + r }, r, dots[i]);
        }
        ui::text(p.dc, widen(cfg.id), { cx - hw, cy - ui::scale(hwnd, 20), cx + hw, cy + ui::scale(hwnd, 10) },
                 ui::font(ui::scale(hwnd, 20), FW_BOLD), ui::INK, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ui::text(p.dc, T(s), { cx - hw + ui::scale(hwnd, 20), cy + ui::scale(hwnd, 20), cx + hw - ui::scale(hwnd, 20), cy + hh },
                 ui::font(ui::scale(hwnd, 14)), ui::MUTED, DT_CENTER | DT_WORDBREAK);
    }

    bool mapPoint(LPARAM lp, uint16_t& x, uint16_t& y, bool clamp) {
        RECT area = videoArea();
        int aw = area.right, ah = area.bottom - area.top;
        if (!vw || !vh || aw <= 0 || ah <= 0) return false;
        RECT v = Display::videoRect(aw, ah, vw, vh);
        double fx = (GET_X_LPARAM(lp) - v.left + 0.5) / (v.right - v.left);
        double fy = (GET_Y_LPARAM(lp) - area.top - v.top + 0.5) / (v.bottom - v.top);
        if (!clamp && (fx < 0 || fx > 1 || fy < 0 || fy > 1)) return false;
        x = (uint16_t)(std::min(1.0, std::max(0.0, fx)) * 65535);
        y = (uint16_t)(std::min(1.0, std::max(0.0, fy)) * 65535);
        return true;
    }

    void button(uint8_t b, bool down, LPARAM lp) {
        auto l = current();
        uint16_t x, y;
        if (!l || !mapPoint(lp, x, y, !down || buttonsDown)) return;
        if (down) {
            buttonsDown |= 1 << b;
            SetCapture(hwnd);
        } else {
            if (!(buttonsDown >> b & 1)) return;
            buttonsDown &= ~(1 << b);
            if (!buttonsDown) ReleaseCapture();
        }
        l->ctrl.push(Writer(C_BUTTON).u32(++mouseSeq).u8(b).u8(down).u16(x).u16(y).b);
    }

    void sendKey(Link& l, uint16_t scan, uint16_t vk, bool ext, bool down) {
        l.ctrl.push(Writer(C_KEY).u8(down).u8(ext).u16(scan).u16(vk).b);
    }
    void releaseInput() {
        auto l = current();
        if (l)
            for (auto& k : keysDown) sendKey(*l, k.first & 0x7fff, k.second.first, k.second.second, false);
        keysDown.clear();
    }

    // Also captures Win, Alt+Tab and so on while the remote window has the focus.
    static LRESULT CALLBACK keyboard(int code, WPARAM wp, LPARAM lp) {
        HWND fg = GetForegroundWindow();
        wchar_t cls[32] = {};
        if (code == HC_ACTION && fg && GetClassNameW(fg, cls, 32) && !wcscmp(cls, L"WhrViewer")) {
            Viewer* v = (Viewer*)GetWindowLongPtrW(fg, GWLP_USERDATA);
            KBDLLHOOKSTRUCT* k = (KBDLLHOOKSTRUCT*)lp;
            auto l = v ? v->current() : nullptr;
            if (l) {
                bool down = !(k->flags & LLKHF_UP), ext = (k->flags & LLKHF_EXTENDED) != 0;
                if (down && k->vkCode == VK_RETURN && GetAsyncKeyState(VK_LCONTROL) < 0 && GetAsyncKeyState(VK_LMENU) < 0) {
                    v->releaseInput();
                    PostMessageW(fg, WM_COMMAND, IDM_FULL, 0);
                    return 1;
                }
                // Pause and Num Lock share scan code 0x45: the virtual key goes instead
                uint16_t scan = k->vkCode == VK_PAUSE ? 0 : (uint16_t)k->scanCode;
                uint16_t id = (uint16_t)((scan ? scan : k->vkCode) | (ext ? 0x8000 : 0));
                if (down) v->keysDown[id] = { (uint16_t)k->vkCode, ext };
                else v->keysDown.erase(id);
                v->sendKey(*l, scan, (uint16_t)k->vkCode, ext, down);
                // Ctrl/Shift/Alt also reach the local Windows so that its state stays right
                switch (k->vkCode) {
                case VK_LCONTROL: case VK_RCONTROL: case VK_LSHIFT: case VK_RSHIFT: case VK_LMENU:
                    break;
                default:
                    return 1;
                }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }

    void toggleFullscreen() {
        DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
        fullscreen = !fullscreen;
        if (fullscreen) {
            MONITORINFO mi = { sizeof(mi) };
            GetWindowPlacement(hwnd, &placement);
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowLongW(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
            placeView();
        } else {
            SetWindowLongW(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
            SetWindowPlacement(hwnd, &placement);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            placeView();
        }
    }
    void placeView() {
        RECT a = videoArea();
        MoveWindow(view, 0, a.top, a.right, a.bottom - a.top, TRUE);
        InvalidateRect(hwnd, nullptr, FALSE);
        SetEvent(unitEvent);
    }

    void sendFiles(const std::vector<std::wstring>& files, const std::wstring& dir) {
        auto l = current();
        if (!l) return;
        for (auto& f : files) {
            if (GetFileAttributesW(f.c_str()) & FILE_ATTRIBUTE_DIRECTORY) continue;
            l->files.send(f, dir);
        }
    }

    // ---- synchronized folder ----
    // Kept in remote.ini per remote computer and resumed on every connection.
    static std::wstring ini() { return dataDir() + L"remote.ini"; }
    std::wstring record() const { return dataDir() + L"sync-" + widen(cfg.id) + L".dat"; }
    void loadSync() {
        wchar_t buf[2 * MAX_PATH + 2];
        GetPrivateProfileStringW(L"sync", widen(cfg.id).c_str(), L"", buf, 2 * MAX_PATH + 2, ini().c_str());
        std::wstring s = buf;
        size_t cut = s.find(L'|');
        if (cut == std::wstring::npos) return;
        syncLocal = s.substr(0, cut);
        syncRemote = s.substr(cut + 1);
    }
    void setSync(const std::wstring& local, const std::wstring& remote) {
        std::wstring value = local + L"|" + remote;
        WritePrivateProfileStringW(L"sync", widen(cfg.id).c_str(), local.empty() ? nullptr : value.c_str(), ini().c_str());
        std::lock_guard<std::mutex> lock(m);
        // new pair or turned off: forget the record, so that nothing is deleted by mistake later
        if (local != syncLocal || remote != syncRemote) DeleteFileW(record().c_str());
        syncLocal = local;
        syncRemote = remote;
        transfer.clear();
        if (link) link->files.setSync(local, remote, record());
    }
    void syncClicked() {
        std::wstring local, remote;
        {
            std::lock_guard<std::mutex> lock(m);
            local = syncLocal;
            remote = syncRemote;
        }
        if (local.empty()) {
            MessageBoxW(hwnd, T(L"Open the folder of the remote computer and click \"Synchronize this folder\".").c_str(), L"WhiteHats Remote", MB_ICONINFORMATION);
            openBrowser();
        } else if (MessageBoxW(hwnd, (T(L"Synchronizing:\n\nHere: ") + local + T(L"\nRemote: ") + remote + T(L"\n\nStop synchronizing?")).c_str(),
                               L"WhiteHats Remote", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
            setSync(L"", L"");
    }

    // ---- remote file browser ----
    void openBrowser() {
        if (!browser) {
            auto s = [&](int v) { return ui::scale(hwnd, v); };
            DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
            RECT r = { 0, 0, s(640), s(520) };
            AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForWindow(hwnd));
            browser = CreateWindowExW(0, L"WhrBrowser", T(L"Remote files").c_str(), style | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                      r.right - r.left, r.bottom - r.top, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
            SetWindowLongPtrW(browser, GWLP_USERDATA, (LONG_PTR)this);
            HWND box = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED |
                                       LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, s(16), s(72), s(608), s(380), browser,
                                       (HMENU)IDB_LIST, nullptr, nullptr);
            SendMessageW(box, LB_SETITEMHEIGHT, 0, s(36));
            MoveWindow(ui::makeButton(browser, IDB_UP, T(L"Back").c_str()), s(16), s(466), s(90), s(38), FALSE);
            MoveWindow(ui::makeButton(browser, IDB_GET, T(L"Download").c_str()), s(114), s(466), s(100), s(38), FALSE);
            MoveWindow(ui::makeButton(browser, IDB_SYNC, T(L"Synchronize this folder").c_str()), s(222), s(466), s(196), s(38), FALSE);
            MoveWindow(ui::makeButton(browser, IDB_PUT, T(L"Send to this folder").c_str()), s(426), s(466), s(198), s(38), FALSE);
        }
        list(browsePath);
    }
    void paintBrowser() {
        ui::Paint p(browser);
        auto s = [&](int v) { return ui::scale(browser, v); };
        ui::fill(p.dc, p.rc, ui::BG);
        ui::fill(p.dc, { 0, 0, p.rc.right, s(58) }, ui::VIOLET);
        ui::text(p.dc, browsePath.empty() ? T(L"Remote computer") : browsePath, { s(18), 0, p.rc.right - s(18), s(58) },
                 ui::font(s(17), FW_BOLD), ui::WHITE, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS);
    }
    void drawEntry(const DRAWITEMSTRUCT& d) {
        auto s = [&](int v) { return ui::scale(browser, v); };
        RECT r = d.rcItem;
        bool selected = (d.itemState & ODS_SELECTED) != 0;
        ui::fill(d.hDC, r, selected ? ui::shade(ui::VIOLET, 84) : ui::CARD);
        int i = (int)d.itemID;
        if (i < 0 || i >= (int)browseEntries.size()) return;
        const DirEntry& e = browseEntries[i];
        int mid = (r.top + r.bottom) / 2;
        if (e.dir) {
            ui::round(d.hDC, { r.left + s(10), mid - s(10), r.left + s(22), mid - s(2) }, s(2), ui::AMBER);
            ui::round(d.hDC, { r.left + s(10), mid - s(6), r.left + s(34), mid + s(10) }, s(3), ui::AMBER);
        } else {
            ui::round(d.hDC, { r.left + s(13), mid - s(11), r.left + s(31), mid + s(11) }, s(3), ui::BLUE);
            ui::fill(d.hDC, { r.left + s(17), mid - s(3), r.left + s(27), mid - s(1) }, ui::WHITE);
            ui::fill(d.hDC, { r.left + s(17), mid + s(3), r.left + s(27), mid + s(5) }, ui::WHITE);
        }
        ui::text(d.hDC, e.name, { r.left + s(46), r.top, r.right - s(110), r.bottom }, ui::font(s(14), e.dir ? FW_SEMIBOLD : FW_NORMAL),
                 ui::INK, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!e.dir)
            ui::text(d.hDC, std::to_wstring((e.size + 1023) / 1024) + L" KB", { r.right - s(104), r.top, r.right - s(12), r.bottom },
                     ui::font(s(12)), ui::MUTED, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    void list(const std::wstring& path) {
        auto l = current();
        if (l) l->files.requestList(path);
    }
    void showListing(Listing& in) {
        if (!browser) return;
        browsePath = in.path;
        browseEntries = std::move(in.entries);
        std::sort(browseEntries.begin(), browseEntries.end(), [](const DirEntry& a, const DirEntry& b) {
            return a.dir != b.dir ? a.dir : _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
        });
        HWND box = GetDlgItem(browser, IDB_LIST);
        SendMessageW(box, LB_RESETCONTENT, 0, 0);
        for (auto& e : browseEntries) SendMessageW(box, LB_ADDSTRING, 0, (LPARAM)e.name.c_str());
        InvalidateRect(browser, nullptr, FALSE);
    }
    void browserCommand(int id, int code) {
        int sel = (int)SendDlgItemMessageW(browser, IDB_LIST, LB_GETCURSEL, 0, 0);
        bool picked = sel >= 0 && sel < (int)browseEntries.size();
        if (id == IDB_UP && !browsePath.empty()) {
            size_t cut = browsePath.find_last_of(L'\\', browsePath.size() - 2);
            list(cut == std::wstring::npos ? L"" : browsePath.substr(0, cut + 1));
        } else if ((id == IDB_GET || (id == IDB_LIST && code == LBN_DBLCLK)) && picked) {
            DirEntry& e = browseEntries[sel];
            std::wstring full = browsePath + e.name;
            if (e.dir) list(full.back() == L'\\' ? full : full + L"\\");
            else if (auto l = current()) l->files.requestFile(full);
        } else if (id == IDB_PUT && !browsePath.empty()) sendFiles(chooseFiles(browser), browsePath);
        else if (id == IDB_SYNC && !browsePath.empty()) {
            std::wstring remote = browsePath;
            std::wstring local = chooseFolder(browser, T(L"Choose the folder of THIS computer. Files with the same name keep the newer version.").c_str());
            if (!local.empty()) setSync(local, remote);
        }
    }
    static LRESULT CALLBACK browserProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        Viewer* v = (Viewer*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (v && msg == WM_COMMAND) v->browserCommand(LOWORD(wp), HIWORD(wp));
        if (v && msg == WM_DESTROY) v->browser = nullptr;
        if (v && v->browser == h) {
            if (msg == WM_PAINT) { v->paintBrowser(); return 0; }
            if (msg == WM_ERASEBKGND) return 1;
            if (msg == WM_DRAWITEM) {
                const DRAWITEMSTRUCT& d = *(DRAWITEMSTRUCT*)lp;
                if (d.CtlID == IDB_LIST) v->drawEntry(d);
                else ui::drawButton(d, d.CtlID == IDB_UP ? ui::MUTED : d.CtlID == IDB_GET ? ui::TEAL : d.CtlID == IDB_SYNC ? ui::BLUE : ui::ORANGE, ui::WHITE, ui::BG);
                return TRUE;
            }
            if (msg == WM_CTLCOLORLISTBOX) {
                SetDCBrushColor((HDC)wp, ui::CARD);
                return (LRESULT)GetStockObject(DC_BRUSH);
            }
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    void updateState() {
        std::wstring s, t;
        bool up;
        {
            std::lock_guard<std::mutex> lock(m);
            s = state;
            t = transfer;
            up = link != nullptr;
        }
        std::wstring title = widen(cfg.id) + L" - " + T(s) + (up && !t.empty() ? L" - " + T(t) : L"");
        SetWindowTextW(hwnd, title.c_str());
        // no connection: hide the video and show why
        if (!up) {
            releaseInput();
            buttonsDown = 0;
        }
        ShowWindow(view, up ? SW_SHOWNA : SW_HIDE);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    LRESULT proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_SIZE:
            placeView();
            return 0;
        case WM_PAINT:
            paint();
            return 0;
        case WM_DPICHANGED: {
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            placeView();
            return 0;
        }
        case WM_MOUSELEAVE:
            hot = -1;
            repaintBar();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            auto l = current();
            uint16_t x, y;
            int over = buttonsDown ? -1 : toolAt(lp);
            if (over != hot) {
                hot = over;
                repaintBar();
                TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&t);
            }
            if (l && mapPoint(lp, x, y, buttonsDown != 0)) l->ch.send(Writer(P_MOUSEMOVE).u32(++mouseSeq).u16(x).u16(y).b);
            return 0;
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
            int tool = toolAt(lp);
            if (tool >= 0) PostMessageW(hwnd, WM_COMMAND, tools()[tool].id, 0);
            else button(0, true, lp);
            return 0;
        }
        case WM_LBUTTONUP: button(0, false, lp); return 0;
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: button(1, true, lp); return 0;
        case WM_RBUTTONUP: button(1, false, lp); return 0;
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: button(2, true, lp); return 0;
        case WM_MBUTTONUP: button(2, false, lp); return 0;
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4, true, lp); return TRUE;
        case WM_XBUTTONUP: button(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4, false, lp); return TRUE;
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
            if (auto l = current())
                l->ctrl.push(Writer(C_WHEEL).u8(msg == WM_MOUSEHWHEEL).u16((uint16_t)GET_WHEEL_DELTA_WPARAM(wp)).b);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && current()) {
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(hwnd, &at);
                if (at.y < barHeight()) break;
                static const LPCWSTR ids[] = { IDC_ARROW, IDC_IBEAM, IDC_HAND, IDC_WAIT, IDC_APPSTARTING, IDC_CROSS,
                                               IDC_SIZEALL, IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEWE, IDC_SIZENS, IDC_NO };
                SetCursor(LoadCursorW(nullptr, ids[cursor < 12 ? cursor : 0]));
                return TRUE;
            }
            break;
        case WM_KILLFOCUS:
            releaseInput();
            break;
        case WM_CLIPBOARDUPDATE:
            if (auto l = current()) clipboard.localChanged(hwnd, l->ctrl);
            return 0;
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wp;
            std::vector<std::wstring> files;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n; i++) {
                wchar_t path[MAX_PATH];
                if (DragQueryFileW(drop, i, path, MAX_PATH)) files.push_back(path);
            }
            DragFinish(drop);
            sendFiles(files, L"");
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDM_SEND) sendFiles(chooseFiles(hwnd), L"");
            else if (LOWORD(wp) == IDM_BROWSE) openBrowser();
            else if (LOWORD(wp) == IDM_SYNC) syncClicked();
            else if (LOWORD(wp) == IDM_FULL) toggleFullscreen();
            else if (LOWORD(wp) == IDM_MONITOR) { if (auto l = current()) l->ctrl.push(Blob{ C_MONITOR }); }
            else if (LOWORD(wp) == IDM_QUIT) DestroyWindow(hwnd);
            return 0;
        case WM_VIEW_STATE:
            updateState();
            return 0;
        case WM_VIEW_LIST: {
            std::unique_ptr<Listing> list((Listing*)lp);
            showListing(*list);
            return 0;
        }
        case WM_DESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete this;
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        Viewer* v = (Viewer*)GetWindowLongPtrW(h, GWLP_USERDATA);
        return v ? v->proc(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
    }

    ~Viewer() {
        running = false;
        SetEvent(unitEvent);
        if (netThread.joinable()) netThread.join();
        if (renderThread.joinable()) renderThread.join();
        CloseHandle(unitEvent);
        if (--windows() == 0) {
            if (hook()) UnhookWindowsHookEx(hook());
            hook() = nullptr;
            if (quitWhenClosed) PostQuitMessage(0);
        }
    }

public:
    ClipboardSync clipboard;
    std::atomic<UINT> decodedTotal{ 0 };
    std::function<void(Link&)> onConnected;  // used by the test mode
    std::wstring shotPath;                   // same
    static inline bool quitWhenClosed = false;  // opened by a shortcut

    static void registerClasses() {
        WNDCLASSW c = {};
        c.hInstance = GetModuleHandleW(nullptr);
        c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        c.lpfnWndProc = wndProc;
        c.lpszClassName = L"WhrViewer";
        c.hIcon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(2));
        c.style = CS_DBLCLKS;
        RegisterClassW(&c);
        c.lpfnWndProc = browserProc;
        c.lpszClassName = L"WhrBrowser";
        c.style = 0;
        c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        RegisterClassW(&c);
    }

    // The window owns the object: it destroys itself when the window closes.
    Viewer(const Settings& s, bool test = false, bool visible = false) : cfg(s), headless(test && !visible) {
        hwnd = CreateWindowExW(0, L"WhrViewer", T(L"Connecting...").c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT, 1296, 800, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        // disabled child: the mouse goes to the main window
        view = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_DISABLED, 0, 0, 1280, 720, hwnd, nullptr, nullptr, nullptr);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
        placeView();
        windows()++;
        clipboard.owner = hwnd;
        if (!test) loadSync();
        if (test && visible) ShowWindow(hwnd, SW_SHOWNOACTIVATE);  // without capturing input
        if (!test) {
            if (!hook()) hook() = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, GetModuleHandleW(nullptr), 0);
            DragAcceptFiles(hwnd, TRUE);
            AddClipboardFormatListener(hwnd);
            ShowWindow(hwnd, SW_SHOW);
        }
        netThread = std::thread([this] { netLoop(); });
        renderThread = std::thread([this] { renderLoop(); });
    }
    HWND window() const { return hwnd; }
};
