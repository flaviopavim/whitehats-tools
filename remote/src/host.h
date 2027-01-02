#pragma once
// Controlled side: answers requests, sends the screen and applies mouse and keyboard.
#include "session.h"
#include "video.h"
#include "lan.h"
#include <set>

class Host {
    struct Pending {
        std::shared_ptr<Link> link;
        std::vector<sockaddr_in6> cands;
        Blob passKey;
        double created;
        bool localOnly;  // session without password: only valid from a local network address
    };

    UdpSocket sock;
    std::thread netThread, videoThread, signalThread, lanThread;
    std::atomic<bool> running{ false }, endRequested{ false };
    Settings cfg;

    std::mutex m;
    std::vector<Pending> pending;
    std::shared_ptr<Link> active;
    Blob activePass;
    std::string publicAddr;
    int failures = 0;
    std::set<std::string> allowed, denied, asked;  // addresses, guarded by m
    double lockedUntil = 0;

    std::atomic<int> monitor{ 0 };
    RECT screen = {};  // monitor being sent, guarded by m

    std::mutex histLock;
    std::map<uint32_t, std::vector<Blob>> history;
    uint32_t frameId = 0;
    std::atomic<bool> wantKey{ false };
    std::atomic<uint32_t> bitrate{ 8000000 };

    // network thread only
    uint32_t mouseSeq = 0;
    std::map<uint16_t, std::pair<uint16_t, bool>> keysDown;  // scan|ext -> vk
    uint8_t buttonsDown = 0;

    void status(const std::wstring& s) {
        logLine("host: %s", narrow(s).c_str());
        if (onStatus) onStatus(s);
    }

    // ---- input ----
    void moveMouse(uint16_t x, uint16_t y) {
        RECT r;
        { std::lock_guard<std::mutex> lock(m); r = screen; }
        if (r.right <= r.left) r = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        // position on the sent monitor -> position on the whole desktop
        double px = r.left + x / 65535.0 * (r.right - r.left - 1) - GetSystemMetrics(SM_XVIRTUALSCREEN);
        double py = r.top + y / 65535.0 * (r.bottom - r.top - 1) - GetSystemMetrics(SM_YVIRTUALSCREEN);
        INPUT in = {};
        in.type = INPUT_MOUSE;
        in.mi.dx = (LONG)((px + 0.5) * 65535 / (GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1));
        in.mi.dy = (LONG)((py + 0.5) * 65535 / (GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1));
        in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
        SendInput(1, &in, sizeof(in));
    }
    static void mouseButton(uint8_t button, bool down) {
        static const DWORD flags[5][2] = {
            { MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN }, { MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN },
            { MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN }, { MOUSEEVENTF_XUP, MOUSEEVENTF_XDOWN },
            { MOUSEEVENTF_XUP, MOUSEEVENTF_XDOWN } };
        if (button > 4) return;
        INPUT in = {};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = flags[button][down];
        if (button >= 3) in.mi.mouseData = button == 3 ? XBUTTON1 : XBUTTON2;
        SendInput(1, &in, sizeof(in));
    }
    static void key(uint16_t scan, uint16_t vk, bool ext, bool down) {
        INPUT in = {};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = scan;
        in.ki.wVk = scan ? 0 : vk;
        in.ki.dwFlags = (scan ? KEYEVENTF_SCANCODE : 0) | (ext ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
        SendInput(1, &in, sizeof(in));
    }
    // Ready-made text (phone keyboard): does not depend on this keyboard's layout.
    static void typeText(const std::wstring& s) {
        for (wchar_t c : s) {
            INPUT in[2] = {};
            in[0].type = in[1].type = INPUT_KEYBOARD;
            in[0].ki.wScan = in[1].ki.wScan = c;
            in[0].ki.dwFlags = KEYEVENTF_UNICODE;
            in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            SendInput(2, in, sizeof(INPUT));
        }
    }
    void releaseAll() {
        for (auto& k : keysDown) key(k.first & 0x7fff, k.second.first, k.second.second, false);
        keysDown.clear();
        for (uint8_t b = 0; b < 5; b++)
            if (buttonsDown >> b & 1) mouseButton(b, false);
        buttonsDown = 0;
    }

    void control(const Blob& msg) {
        Reader r(msg.data(), msg.size());
        uint8_t type = r.u8();
        if (type == C_BUTTON) {
            uint32_t seq = r.u32();
            uint8_t button = r.u8(), down = r.u8();
            uint16_t x = r.u16(), y = r.u16();
            if (!r.ok || button > 4) return;
            if (seq > mouseSeq) mouseSeq = seq;
            moveMouse(x, y);
            mouseButton(button, down != 0);
            if (down) buttonsDown |= 1 << button;
            else buttonsDown &= ~(1 << button);
        } else if (type == C_WHEEL) {
            uint8_t horizontal = r.u8();
            int16_t delta = (int16_t)r.u16();
            INPUT in = {};
            in.type = INPUT_MOUSE;
            in.mi.dwFlags = horizontal ? MOUSEEVENTF_HWHEEL : MOUSEEVENTF_WHEEL;
            in.mi.mouseData = (DWORD)(int)delta;
            SendInput(1, &in, sizeof(in));
        } else if (type == C_KEY) {
            uint8_t down = r.u8(), ext = r.u8();
            uint16_t scan = r.u16(), vk = r.u16();
            if (!r.ok) return;
            uint16_t code = (uint16_t)((scan ? scan : vk) | (ext ? 0x8000 : 0));
            if (down) keysDown[code] = { vk, ext != 0 };
            else keysDown.erase(code);
            key(scan, vk, ext != 0, down != 0);
        } else if (type == C_CLIP) clipboard.remote(r);
        else if (type == C_MONITOR) monitor++;
        else if (type == C_TEXT) typeText(widen(r.rest()));
    }

    // ---- signaling ----
    std::string post(const std::string& body) {
        std::string reply;
        if (!httpPost(cfg.server, body, reply)) return "";
        return reply;
    }

    // Creates the pending session and returns "<host key> <candidates>".
    std::string prepare(const std::string& sid, const std::string& viewerPub, const std::string& cands,
                        const std::string& myPublic, const std::string& password, bool localOnly) {
        Ecdh ecdh;
        Blob secret;
        if (!ecdh.derive(fromHex(viewerPub), secret)) return "";
        std::string hostPub = toHex(ecdh.pub.data(), ecdh.pub.size());
        SessionKeys keys(secret, cfg.id, sid, viewerPub, hostPub, password);
        std::lock_guard<std::mutex> lock(m);
        if (pending.size() >= 8) return "";
        auto link = std::make_shared<Link>(&sock, keys.h2c, keys.c2h);
        pending.push_back({ link, parseCandidates(cands), keys.pass, nowMs(), localOnly });
        logLine("access request, remote candidates: %s", cands.c_str());
        return hostPub + " " + sock.candidates(myPublic);
    }

    void accept(const std::string& sid, const std::string& viewerPub, const std::string& cands) {
        { std::lock_guard<std::mutex> lock(m); publicAddr.clear(); }
        sock.sendStun();
        std::string pub;
        for (int i = 0; i < 35 && pub.empty() && running; i++) {
            Sleep(20);
            std::lock_guard<std::mutex> lock(m);
            pub = publicAddr;
        }
        auto w = words(prepare(sid, viewerPub, cands, pub, cfg.password, false), 2);
        if (w.size() == 2) post("a=answer&id=" + cfg.id + "&token=" + cfg.token + "&sid=" + sid + "&pub=" + w[0] + "&cand=" + w[1]);
    }

    // Requests made directly over the local network.
    void lanLoop() {
        LanSocket lan;
        if (!lan.open(LAN_PORT) && !lan.reopen(LAN_PORT_2)) {
            logLine("ports %u and %u in use: no local network search", LAN_PORT, LAN_PORT_2);
            return;
        }
        wchar_t name[64] = L"computer";
        DWORD len = 64;
        GetComputerNameW(name, &len);
        std::string lastSid, lastReply;
        while (running) {
            std::string msg;
            sockaddr_in from;
            if (!lan.recv(200, msg, from)) continue;
            auto w = words(msg, 6);
            if (w.size() < 2 || w[0] != "RA1") continue;
            if (w[1] == "FIND" && (w.size() < 3 || w[2] == cfg.id))
                lan.sendTo("RA1 HERE " + cfg.id + " " + narrow(name), from);
            else if (w[1] == "CONN" && w.size() == 6 && w[2] == cfg.id && w[3].size() == 32) {
                // without password only for who really is on the local network
                sockaddr_in6 sender;
                char ip[INET_ADDRSTRLEN] = {};
                inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
                bool open = !cfg.lanPassword;
                if (!parseAddr(std::string(ip) + "/1", sender) || addrRank(sender) != 0) continue;
                if (w[3] != lastSid) {  // the viewer repeats the request until it gets an answer
                    lastSid = w[3];
                    lastReply = prepare(w[3], w[4], w[5], "", open ? "" : cfg.password, open);
                }
                if (!lastReply.empty())
                    lan.sendTo("RA1 ANS " + w[3] + (open ? " livre " : " senha ") + lastReply, from);
            }
        }
    }

    void signalLoop() {
        bool wasOk = false, first = true;
        while (running) {
            std::string reply = post("a=poll&id=" + cfg.id + "&token=" + cfg.token);
            bool ok = reply.rfind("OK", 0) == 0;
            if (reply.rfind("TAKEN", 0) == 0) {
                if (onIdTaken) onIdTaken();
                return;
            }
            if (first || ok != wasOk) {
                bool busy;
                { std::lock_guard<std::mutex> lock(m); busy = active != nullptr; }
                if (!busy) status(ok ? L"Ready to be accessed" : L"No internet connection, trying again...");
                wasOk = ok;
                first = false;
            }
            size_t i = 0;
            while (ok && (i = reply.find("\nREQ ", i)) != std::string::npos) {
                i += 5;
                std::string line = reply.substr(i, reply.find('\n', i) - i);
                size_t a = line.find(' '), b = line.find(' ', a + 1);
                if (a == std::string::npos || b == std::string::npos) continue;
                std::string cands = line.substr(b + 1);
                while (!cands.empty() && (cands.back() == '\r' || cands.back() == ' ')) cands.pop_back();
                accept(line.substr(0, a), line.substr(a + 1, b - a - 1), cands);
            }
            for (int t = 0; t < 10 && running; t++) Sleep(100);
        }
    }

    // ---- network ----
    void packet(const uint8_t* data, int n, const sockaddr_in6& from) {
        std::string stun;
        if (UdpSocket::parseStun(data, n, stun)) {
            std::lock_guard<std::mutex> lock(m);
            publicAddr = stun;
            return;
        }
        Blob plain;
        std::shared_ptr<Link> link;
        { std::lock_guard<std::mutex> lock(m); link = active; }
        if (link && link->ch.open(data, n, from, plain)) {
            activePacket(*link, plain, from);
            return;
        }
        std::lock_guard<std::mutex> lock(m);
        for (size_t i = 0; i < pending.size(); i++) {
            Pending& p = pending[i];
            if (!p.link->ch.open(data, n, from, plain) || plain.empty()) continue;
            Reader r(plain.data() + 1, plain.size() - 1);
            if (p.link->common(plain[0], r, from) || plain[0] != P_AUTH || r.n != 32) return;
            if (p.localOnly && addrRank(from) != 0) return;
            Blob proof = hmac256(p.passKey, "viewer");
            if (nowMs() < lockedUntil || !equalConstTime(proof.data(), r.p, 32)) {
                p.link->ch.sendTo(Blob{ P_AUTH_FAIL }, from);
                logLine("wrong password from %s", addrToString(from).c_str());
                if (++failures >= 5) {
                    lockedUntil = nowMs() + 60000;
                    failures = 0;
                }
                pending.erase(pending.begin() + i);
                return;
            }
            failures = 0;
            if (cfg.confirm) {
                // no answer until the person decides: the viewer keeps trying meanwhile
                std::string who = ipOnly(from);
                if (denied.count(who)) {
                    p.link->ch.sendTo(Blob{ P_AUTH_FAIL }, from);
                    pending.erase(pending.begin() + i);
                    return;
                }
                if (!allowed.count(who)) {
                    if (asked.insert(who).second && onRequest) onRequest(who);
                    return;
                }
            }
            if (active) {
                for (int k = 0; k < 3; k++) active->ch.send(Writer(P_BYE).u8(BYE_REPLACED).b);
                releaseAll();
            }
            active = p.link;
            activePass = p.passKey;
            pending.erase(pending.begin() + i);
            start(*active);
            authOk(*active);
            status(L"Connected: " + widen(addrToString(from)));
            return;
        }
    }

    void start(Link& l) {
        l.onCtrl = [this](const Blob& b) { control(b); };
        l.files.controlled = true;
        l.files.onStatus = [this](const std::wstring& s) { status(s); };
        mouseSeq = 0;
        monitor = 0;
        bitrate = 8000000;
        wantKey = true;
        std::lock_guard<std::mutex> lock(histLock);
        history.clear();
    }

    void authOk(Link& l) {
        Blob proof = hmac256(activePass, "host");
        l.ch.send(Writer(P_AUTH_OK).raw(proof.data(), proof.size()).b);
    }

    void activePacket(Link& l, const Blob& plain, const sockaddr_in6& from) {
        if (plain.empty()) return;
        Reader r(plain.data() + 1, plain.size() - 1);
        uint8_t type = plain[0];
        if (l.common(type, r, from)) return;
        if (type == P_AUTH) authOk(l);
        else if (type == P_MOUSEMOVE) {
            uint32_t seq = r.u32();
            uint16_t x = r.u16(), y = r.u16();
            if (r.ok && seq > mouseSeq) {
                mouseSeq = seq;
                moveMouse(x, y);
            }
        } else if (type == P_NACK) {
            uint32_t id = r.u32();
            uint16_t count = r.u16();
            std::lock_guard<std::mutex> lock(histLock);
            auto it = history.find(id);
            if (it == history.end()) wantKey = true;
            else if (!count)
                for (auto& p : it->second) l.ch.send(p);
            else
                while (count-- && r.ok) {
                    uint16_t idx = r.u16();
                    if (r.ok && idx < it->second.size()) l.ch.send(it->second[idx]);
                }
        } else if (type == P_KEYREQ) wantKey = true;
        else if (type == P_STATS) {
            uint16_t loss = r.u16();
            double b = bitrate;
            if (loss > 30) b *= 0.75;
            else if (loss < 5) b *= 1.08;
            bitrate = (uint32_t)std::min(30000000.0, std::max(1500000.0, b));
        } else if (type == P_BYE) drop(L"The other side disconnected");
    }

    static std::string ipOnly(const sockaddr_in6& a) {
        std::string s = addrToString(a);
        return s.substr(0, s.find('/'));
    }

    void drop(const std::wstring& why) {
        { std::lock_guard<std::mutex> lock(m); active.reset(); }
        releaseAll();
        status(why + L". Waiting for a connection...");
    }

    void netLoop() {
        uint8_t buf[2048];
        double lastPunch = 0;
        while (running) {
            sock.wait(2000);
            sockaddr_in6 from;
            int n, budget = 512;
            while (budget-- && (n = sock.recv(buf, sizeof(buf), from)) > 0) packet(buf, n, from);

            if (endRequested.exchange(false)) releaseAll();
            double now = nowMs();
            std::shared_ptr<Link> link;
            {
                std::lock_guard<std::mutex> lock(m);
                link = active;
                pending.erase(std::remove_if(pending.begin(), pending.end(),
                              [&](const Pending& p) { return now - p.created > 15000; }), pending.end());
                if (now - lastPunch > 100) {
                    lastPunch = now;
                    Blob ping = Link::ping();
                    for (auto& p : pending)
                        for (auto& c : p.cands) p.link->ch.sendTo(ping, c);
                }
            }
            if (link) {
                if (now - link->ch.lastRecv > 6000) drop(L"Connection lost");
                else link->tick();
            }
        }
        std::shared_ptr<Link> link;
        { std::lock_guard<std::mutex> lock(m); link = active; }
        if (link)
            for (int k = 0; k < 3; k++) link->ch.send(Writer(P_BYE).u8(BYE_CLOSED).b);
        releaseAll();
    }

    // ---- video ----
    void sendFrame(Link& l, const EncodedFrame& f, UINT w, UINT h) {
        size_t count = (f.data.size() + CHUNK - 1) / CHUNK;
        if (!count || count > 4000) return;
        uint32_t id = ++frameId;
        std::vector<Blob> packets;
        for (size_t i = 0; i < count; i++) {
            size_t off = i * CHUNK, len = std::min(CHUNK, f.data.size() - off);
            packets.push_back(Writer(P_VIDEO).u32(id).u16((uint16_t)i).u16((uint16_t)count).u8(f.key)
                              .u16((uint16_t)w).u16((uint16_t)h).raw(f.data.data() + off, len).b);
        }
        {
            std::lock_guard<std::mutex> lock(histLock);
            history[id] = packets;
            while (history.size() > 90) history.erase(history.begin());
        }
        for (size_t i = 0; i < count; i++) {
            l.ch.send(packets[i]);
            if (count > 32 && i % 16 == 15) preciseSleep(0.5);  // spreads large frames
        }
    }

    static uint8_t cursorId() {
        static const LPCWSTR ids[] = { IDC_ARROW, IDC_IBEAM, IDC_HAND, IDC_WAIT, IDC_APPSTARTING, IDC_CROSS,
                                       IDC_SIZEALL, IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEWE, IDC_SIZENS, IDC_NO };
        CURSORINFO ci = { sizeof(ci) };
        if (!GetCursorInfo(&ci) || !(ci.flags & CURSOR_SHOWING)) return 0;
        for (uint8_t i = 0; i < 12; i++)
            if (ci.hCursor == LoadCursorW(nullptr, ids[i])) return i;
        return 0;
    }

    void videoLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Capture cap;
        Encoder enc;
        bool isOpen = false, allowHardware = true;
        Link* current = nullptr;
        int shown = 0;
        double lastEncode = 0, lastCursor = 0, lastKey = 0;
        uint32_t rate = 0;
        int refine = 0;
        while (running) {
            std::shared_ptr<Link> link;
            { std::lock_guard<std::mutex> lock(m); link = active; }
            if (!link) {
                if (isOpen) {
                    enc.close();
                    cap.close();
                    isOpen = false;
                    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
                }
                current = nullptr;
                Sleep(30);
                continue;
            }
            if (link.get() != current) {
                current = link.get();
                SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
                wantKey = true;
            }
            if (shown != monitor) {
                shown = monitor;
                isOpen = false;
            }
            if (!isOpen) {
                enc.close();
                if (!cap.open(shown)) {
                    Sleep(300);
                    continue;
                }
                rate = bitrate;
                if (!enc.open(cap.gpu, cap.width, cap.height, rate, allowHardware)) {
                    status(L"Could not start the video encoder");
                    Sleep(1000);
                    continue;
                }
                logLine("video %ux%u at (%ld,%ld), %s encoder", cap.width, cap.height, cap.rect.left, cap.rect.top, enc.hardware ? "hardware" : "software");
                isOpen = true;
                wantKey = true;
                { std::lock_guard<std::mutex> lock(m); screen = cap.rect; }
            }
            double since = nowMs() - lastEncode;
            preciseSleep(16.0 - since);  // ceiling of 60 frames per second
            int got = cap.grab(refine > 0 ? 10 : 30);
            if (got < 0) {
                isOpen = false;
                Sleep(100);
                continue;
            }
            if (nowMs() - lastCursor > 50) {
                lastCursor = nowMs();
                link->ch.send(Writer(P_CURSOR).u8(cursorId()).b);
            }
            bool key = cap.hasImage && wantKey && nowMs() - lastKey > 200;
            if (got == 1) refine = 8;  // a few extra frames make still text sharp
            else if (!key && (refine <= 0 || !cap.hasImage)) continue;
            else refine--;
            if (rate != bitrate) {
                rate = bitrate;
                enc.setBitrate(rate);
            }
            if (key) {
                wantKey = false;
                lastKey = nowMs();
            }
            std::vector<EncodedFrame> frames;
            lastEncode = nowMs();
            if (!enc.encode(cap, key, frames)) {
                logLine("encoder failure, opening again");
                if (enc.hardware) allowHardware = false;
                isOpen = false;
                continue;
            }
            for (auto& f : frames) sendFrame(*link, f, enc.width(), enc.height());
        }
        enc.close();
        cap.close();
        CoUninitialize();
    }

public:
    ClipboardSync clipboard;
    std::function<void(const std::wstring&)> onStatus;
    std::function<void()> onIdTaken;

    std::function<void(const std::string&)> onRequest;  // someone with the right password asks to come in
    void answer(const std::string& who, bool yes) {
        std::lock_guard<std::mutex> lock(m);
        (yes ? allowed : denied).insert(who);
        asked.erase(who);
    }
    // Ends the current access. The viewer does not reconnect by itself after this.
    void disconnect() {
        std::shared_ptr<Link> l;
        {
            std::lock_guard<std::mutex> lock(m);
            l = active;
            active.reset();
            pending.clear();
            allowed.clear();
        }
        if (!l) return;
        for (int k = 0; k < 3; k++) l->ch.send(Writer(P_BYE).u8(BYE_REPLACED).b);
        endRequested = true;
        status(L"Access ended. Waiting for a connection...");
    }
    bool connected() {
        std::lock_guard<std::mutex> lock(m);
        return active != nullptr;
    }
    bool startHost(const Settings& s) {
        stop();
        cfg = s;
        if (!sock.open()) return false;
        running = true;
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // do not sleep while access is allowed
        netThread = std::thread([this] { netLoop(); });
        videoThread = std::thread([this] { videoLoop(); });
        lanThread = std::thread([this] { lanLoop(); });
        if (!cfg.server.empty()) signalThread = std::thread([this] { signalLoop(); });
        else status(L"Ready on the local network");
        return true;
    }
    void stop() {
        running = false;
        if (signalThread.joinable()) signalThread.join();
        if (lanThread.joinable()) lanThread.join();
        if (videoThread.joinable()) videoThread.join();
        if (netThread.joinable()) netThread.join();
        std::lock_guard<std::mutex> lock(m);
        active.reset();
        pending.clear();
        allowed.clear();
        denied.clear();
        asked.clear();
        sock.close();
    }
    std::shared_ptr<Link> link() {
        std::lock_guard<std::mutex> lock(m);
        return active;
    }
    ~Host() { stop(); }
};
