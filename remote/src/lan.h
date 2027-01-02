#pragma once
// Local network: find other computers and agree on the connection without the internet meeting point.
// Text messages over UDP:
// "RA1 FIND [id]"                 ->  "RA1 HERE <id> <name>"
// "RA1 CONN <id> <sid> <pub> <cands>"  ->  "RA1 ANS <sid> <pub> <cands>"
// Only public keys travel; the password is still checked when connecting.
#include "net.h"

// The second port is for a computer where another program (Ponte, for one) already holds the first.
const u_short LAN_PORT = 45821, LAN_PORT_2 = 45822;

struct LanPeer {
    std::string id;
    std::wstring name;
    sockaddr_in addr;
};

class LanSocket {
public:
    SOCKET s = INVALID_SOCKET;
    ~LanSocket() { if (s != INVALID_SOCKET) closesocket(s); }

    bool open(u_short port) {
        s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return false;
        BOOL on = TRUE;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char*)&on, sizeof(on));
        BOOL reset = FALSE;
        DWORD bytes = 0;
        WSAIoctl(s, SIO_UDP_CONNRESET, &reset, sizeof(reset), nullptr, 0, &bytes, nullptr, nullptr);
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        return bind(s, (sockaddr*)&a, sizeof(a)) == 0;
    }
    bool reopen(u_short port) {
        if (s != INVALID_SOCKET) closesocket(s);
        s = INVALID_SOCKET;
        return open(port);
    }
    void sendTo(const std::string& msg, const sockaddr_in& to) {
        sendto(s, msg.data(), (int)msg.size(), 0, (const sockaddr*)&to, sizeof(to));
    }
    // Sends to the broadcast address of every network card.
    void broadcast(const std::string& msg) {
        std::vector<uint32_t> targets = { INADDR_BROADCAST };
        ULONG size = 32 * 1024;
        Blob buf(size);
        ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        if (!GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &size))
            for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
                if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
                for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                    if (u->OnLinkPrefixLength == 0 || u->OnLinkPrefixLength >= 31) continue;
                    uint32_t ip = ((sockaddr_in*)u->Address.lpSockaddr)->sin_addr.s_addr;
                    uint32_t mask = htonl(0xFFFFFFFFu << (32 - u->OnLinkPrefixLength));
                    targets.push_back(ip | ~mask);
                }
            }
        for (uint32_t t : targets)
            for (u_short port : { LAN_PORT, LAN_PORT_2 }) {
                sockaddr_in a = {};
                a.sin_family = AF_INET;
                a.sin_port = htons(port);
                a.sin_addr.s_addr = t;
                sendTo(msg, a);
            }
    }
    bool recv(int timeoutMs, std::string& msg, sockaddr_in& from) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval tv = { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
        if (select(0, &r, nullptr, nullptr, &tv) <= 0) return false;
        char buf[1600];
        int len = sizeof(from);
        int n = recvfrom(s, buf, sizeof(buf), 0, (sockaddr*)&from, &len);
        if (n <= 0) return false;
        msg.assign(buf, n);
        return true;
    }
};

inline std::vector<std::string> words(const std::string& s, size_t maxCount) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size() && out.size() < maxCount) {
        // the last word takes the rest of the line (names with spaces)
        size_t j = out.size() + 1 == maxCount ? std::string::npos : s.find(' ', i);
        if (j == std::string::npos) j = s.size();
        out.push_back(s.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

// Looks for computers with the program open. With wantId, stops as soon as it is found.
inline std::vector<LanPeer> lanSearch(int ms, const std::string& wantId = "") {
    std::vector<LanPeer> found;
    LanSocket sock;
    if (!sock.open(0)) return found;
    double end = nowMs() + ms, lastSend = 0;
    while (nowMs() < end) {
        if (nowMs() - lastSend > 150) {
            lastSend = nowMs();
            sock.broadcast(wantId.empty() ? "RA1 FIND" : "RA1 FIND " + wantId);
        }
        std::string msg;
        sockaddr_in from;
        if (!sock.recv(30, msg, from)) continue;
        auto w = words(msg, 4);
        if (w.size() < 4 || w[0] != "RA1" || w[1] != "HERE" || w[2].size() != 9) continue;
        if (!wantId.empty() && w[2] != wantId) continue;
        bool known = false;
        for (auto& p : found) known |= p.id == w[2];
        if (!known && found.size() < 100) found.push_back({ w[2], widen(w[3]), from });
        if (!wantId.empty()) break;
    }
    return found;
}
