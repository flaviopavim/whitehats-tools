#pragma once
// Network: UDP socket (IPv4+IPv6), STUN, HTTP signaling, encrypted channel and reliable stream.
#include "crypto.h"

// Packet types.
enum : uint8_t {
    P_PING = 1, P_PONG, P_AUTH, P_AUTH_OK, P_AUTH_FAIL, P_BYE,
    P_VIDEO, P_NACK, P_KEYREQ, P_STATS, P_MOUSEMOVE, P_CURSOR,
    P_REL, P_ACK
};
enum : uint8_t { BYE_CLOSED = 0, BYE_REPLACED = 1 };

// Messages of the control stream (stream 0).
enum : uint8_t { C_BUTTON = 1, C_WHEEL, C_KEY, C_CLIP, C_MONITOR, C_TEXT };
// Messages of the file stream (stream 1).
enum : uint8_t { F_LIST = 1, F_ENTRY, F_LISTEND, F_GET, F_BEGIN, F_DATA, F_END, F_ERROR, F_DONE,
                 F_SCAN, F_STAT, F_SCANEND, F_PULL, F_PUT, F_DELETE };

const size_t MAX_DGRAM = 1232;
const size_t CHUNK = 1100;

inline std::string addrToString(const sockaddr_in6& a) {
    char ip[INET6_ADDRSTRLEN] = {};
    if (IN6_IS_ADDR_V4MAPPED(&a.sin6_addr)) inet_ntop(AF_INET, a.sin6_addr.s6_addr + 12, ip, sizeof(ip));
    else inet_ntop(AF_INET6, &a.sin6_addr, ip, sizeof(ip));
    return std::string(ip) + "/" + std::to_string(ntohs(a.sin6_port));
}

inline bool parseAddr(const std::string& s, sockaddr_in6& a) {
    size_t slash = s.find('/');
    if (slash == std::string::npos) return false;
    std::string ip = s.substr(0, slash);
    if (ip.find(':') == std::string::npos) ip = "::ffff:" + ip;
    a = {};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons((u_short)atoi(s.c_str() + slash + 1));
    return a.sin6_port && inet_pton(AF_INET6, ip.c_str(), &a.sin6_addr) == 1;
}

inline std::vector<sockaddr_in6> parseCandidates(const std::string& s) {
    std::vector<sockaddr_in6> v;
    size_t i = 0;
    while (i < s.size() && v.size() < 24) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        sockaddr_in6 a;
        if (parseAddr(s.substr(i, j - i), a)) v.push_back(a);
        i = j + 1;
    }
    return v;
}

// Lower is better: 0 local network, 1 IPv6, 2 internet.
inline int addrRank(const sockaddr_in6& a) {
    if (!IN6_IS_ADDR_V4MAPPED(&a.sin6_addr)) return 1;
    const uint8_t* p = a.sin6_addr.s6_addr + 12;
    bool local = p[0] == 10 || p[0] == 127 || (p[0] == 192 && p[1] == 168) || (p[0] == 172 && (p[1] & 0xF0) == 16) ||
                 (p[0] == 169 && p[1] == 254);
    return local ? 0 : 2;
}

class UdpSocket {
public:
    SOCKET s = INVALID_SOCKET;
    uint16_t port = 0;

    bool open() {
        s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return false;
        DWORD off = 0;
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (char*)&off, sizeof(off));
        int rcv = 8 << 20, snd = 4 << 20;
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char*)&rcv, sizeof(rcv));
        setsockopt(s, SOL_SOCKET, SO_SNDBUF, (char*)&snd, sizeof(snd));
        // Without this Windows breaks recvfrom when a candidate answers "port closed".
        BOOL reset = FALSE;
        DWORD bytes = 0;
        WSAIoctl(s, SIO_UDP_CONNRESET, &reset, sizeof(reset), nullptr, 0, &bytes, nullptr, nullptr);
        sockaddr_in6 a = {};
        a.sin6_family = AF_INET6;
        if (bind(s, (sockaddr*)&a, sizeof(a))) return false;
        int len = sizeof(a);
        getsockname(s, (sockaddr*)&a, &len);
        port = ntohs(a.sin6_port);
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        return true;
    }
    void close() {
        if (s != INVALID_SOCKET) closesocket(s);
        s = INVALID_SOCKET;
    }
    ~UdpSocket() { close(); }

    void sendTo(const void* p, size_t n, const sockaddr_in6& to) {
        sendto(s, (const char*)p, (int)n, 0, (const sockaddr*)&to, sizeof(to));
    }
    // Waits up to timeoutUs for a datagram.
    void wait(int timeoutUs) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval tv = { 0, timeoutUs };
        select(0, &r, nullptr, nullptr, &tv);
    }
    int recv(uint8_t* p, size_t n, sockaddr_in6& from) {
        int len = sizeof(from);
        return recvfrom(s, (char*)p, (int)n, 0, (sockaddr*)&from, &len);
    }

    // Asks a public STUN server which address of ours is seen from outside.
    void sendStun() {
        uint8_t req[20] = { 0x00, 0x01, 0x00, 0x00, 0x21, 0x12, 0xA4, 0x42 };
        randomBytes(req + 8, 12);
        static std::mutex m;
        static sockaddr_in6 server = {};
        std::lock_guard<std::mutex> lock(m);
        if (!server.sin6_port) {
            addrinfo hints = {}, *res = nullptr;
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            if (getaddrinfo("stun.l.google.com", "19302", &hints, &res) || !res) return;
            sockaddr_in* v4 = (sockaddr_in*)res->ai_addr;
            server.sin6_family = AF_INET6;
            server.sin6_port = v4->sin_port;
            server.sin6_addr.s6_addr[10] = server.sin6_addr.s6_addr[11] = 0xff;
            memcpy(server.sin6_addr.s6_addr + 12, &v4->sin_addr, 4);
            freeaddrinfo(res);
        }
        sendTo(req, sizeof(req), server);
    }

    static bool parseStun(const uint8_t* p, int n, std::string& out) {
        static const uint8_t cookie[4] = { 0x21, 0x12, 0xA4, 0x42 };
        if (n < 20 || p[0] != 0x01 || p[1] != 0x01 || memcmp(p + 4, cookie, 4)) return false;
        for (int i = 20; i + 4 <= n;) {
            int type = p[i] << 8 | p[i + 1], len = p[i + 2] << 8 | p[i + 3];
            if (type == 0x0020 && len >= 8 && i + 12 <= n && p[i + 5] == 1) {
                int port = (p[i + 6] << 8 | p[i + 7]) ^ 0x2112;
                char s[64];
                sprintf_s(s, "%d.%d.%d.%d/%d", p[i + 8] ^ cookie[0], p[i + 9] ^ cookie[1],
                          p[i + 10] ^ cookie[2], p[i + 11] ^ cookie[3], port);
                out = s;
                return true;
            }
            i += 4 + ((len + 3) & ~3);
        }
        return false;
    }

    // Addresses of the local network cards, plus the public one (if known).
    std::string candidates(const std::string& publicAddr) {
        std::string out = publicAddr;
        ULONG size = 32 * 1024;
        Blob buf(size);
        ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG r = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
        if (r == ERROR_BUFFER_OVERFLOW) {
            buf.resize(size);
            r = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
        }
        int count = 0;
        for (auto* a = r ? nullptr : (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (auto* u = a->FirstUnicastAddress; u && count < 16; u = u->Next) {
                char ip[INET6_ADDRSTRLEN] = {};
                sockaddr* sa = u->Address.lpSockaddr;
                if (sa->sa_family == AF_INET) {
                    inet_ntop(AF_INET, &((sockaddr_in*)sa)->sin_addr, ip, sizeof(ip));
                    if (!strncmp(ip, "169.254.", 8)) continue;
                } else {
                    in6_addr& v6 = ((sockaddr_in6*)sa)->sin6_addr;
                    if (IN6_IS_ADDR_LINKLOCAL(&v6) || IN6_IS_ADDR_LOOPBACK(&v6)) continue;
                    inet_ntop(AF_INET6, &v6, ip, sizeof(ip));
                }
                if (!out.empty()) out += ",";
                out += std::string(ip) + "/" + std::to_string(port);
                count++;
            }
        }
        return out;
    }
};

// POST application/x-www-form-urlencoded. Returns false when there is no 200 answer.
inline bool httpPost(const std::wstring& url, const std::string& body, std::string& response) {
    URL_COMPONENTS u = { sizeof(u) };
    wchar_t host[256] = {}, path[1024] = {};
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
    static HINTERNET session = WinHttpOpen(L"WhiteHatsRemote/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                           WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET con = WinHttpConnect(session, host, u.nPort, 0);
    if (!con) return false;
    HINTERNET req = WinHttpOpenRequest(con, L"POST", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    bool ok = false;
    if (req) {
        WinHttpSetTimeouts(req, 5000, 5000, 5000, 8000);
        const wchar_t* hdr = L"Content-Type: application/x-www-form-urlencoded\r\n";
        if (WinHttpSendRequest(req, hdr, (DWORD)-1, (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD status = 0, len = sizeof(status);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
            response.clear();
            char buf[4096];
            DWORD got = 0;
            while (WinHttpReadData(req, buf, sizeof(buf), &got) && got && response.size() < 65536)
                response.append(buf, got);
            ok = status == 200;
        }
        WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(con);
    return ok;
}

// Encrypted channel with one peer. On the wire: "RA" | counter(8) | ciphertext | tag(16).
class Channel {
    UdpSocket* sock;
    Aead tx, rx;
    std::mutex sendLock;
    uint64_t counter = 0;
    uint64_t highest = 0;
    std::vector<bool> seen = std::vector<bool>(8192);
public:
    sockaddr_in6 peer = {};
    bool hasPeer = false;
    double lastRecv = 0;
    std::atomic<uint64_t> bytesSent{ 0 };

    Channel(UdpSocket* s, const Blob& txKey, const Blob& rxKey) : sock(s), tx(txKey), rx(rxKey) {}

    void sendTo(const Blob& plain, const sockaddr_in6& to) {
        if (plain.size() + 26 > MAX_DGRAM) return;
        uint8_t pkt[MAX_DGRAM];
        std::lock_guard<std::mutex> lock(sendLock);
        uint64_t c = ++counter;
        pkt[0] = 'R';
        pkt[1] = 'A';
        memcpy(pkt + 2, &c, 8);
        if (!tx.run(true, c, plain.data(), plain.size(), pkt + 10)) return;
        sock->sendTo(pkt, plain.size() + 26, to);
        bytesSent += plain.size() + 26;
    }
    void send(const Blob& plain) {
        sockaddr_in6 to;
        {
            std::lock_guard<std::mutex> lock(sendLock);
            if (!hasPeer) return;
            to = peer;
        }
        sendTo(plain, to);
    }
    // Authenticates, decrypts and refuses replays. Updates the peer address.
    bool open(const uint8_t* p, int n, const sockaddr_in6& from, Blob& plain) {
        if (n < 27 || p[0] != 'R' || p[1] != 'A') return false;
        uint64_t c;
        memcpy(&c, p + 2, 8);
        plain.resize(n - 26);
        if (!rx.run(false, c, p + 10, plain.size(), plain.data())) return false;
        if (c + seen.size() <= highest) return false;
        if (c > highest) {
            if (c - highest >= seen.size()) std::fill(seen.begin(), seen.end(), false);
            else for (uint64_t i = highest + 1; i <= c; i++) seen[i % seen.size()] = false;
            highest = c;
        } else if (seen[c % seen.size()]) return false;
        seen[c % seen.size()] = true;
        {
            std::lock_guard<std::mutex> lock(sendLock);
            // a change of address is only followed from a newer packet
            if (!hasPeer || c == highest) { peer = from; hasPeer = true; }
        }
        lastRecv = nowMs();
        return true;
    }
};

// Reliable, ordered stream over the channel, with a sliding window.
class Reliable {
    struct Out { uint32_t seq; Blob data; double sentAt = 0; bool acked = false; };
    std::mutex m;
    std::deque<Out> out;
    uint32_t nextSeq = 1, expected = 1;
    std::map<uint32_t, Blob> pending;
    double cwnd = 32, lastCut = 0;
    bool ackDue = false;
    uint8_t id;
public:
    explicit Reliable(uint8_t streamId) : id(streamId) {}

    void push(const Blob& msg) {
        std::lock_guard<std::mutex> lock(m);
        out.push_back({ nextSeq++, msg });
    }
    size_t queued() {
        std::lock_guard<std::mutex> lock(m);
        return out.size();
    }
    void tick(Channel& ch, double rtt) {
        double now = nowMs(), rto = std::max(60.0, rtt * 1.5 + 25);
        std::lock_guard<std::mutex> lock(m);
        int burst = 48;
        size_t window = std::min(out.size(), (size_t)cwnd);
        for (size_t i = 0; i < window && burst; i++) {
            Out& o = out[i];
            if (o.acked || (o.sentAt && now - o.sentAt < rto)) continue;
            if (o.sentAt && now - lastCut > rto) { cwnd = std::max(16.0, cwnd * 0.7); lastCut = now; }
            o.sentAt = now;
            ch.send(Writer(P_REL).u8(id).u32(o.seq).raw(o.data.data(), o.data.size()).b);
            burst--;
        }
        if (ackDue) {
            uint64_t bits = 0;
            for (auto& kv : pending) {
                uint32_t d = kv.first - expected;
                if (d >= 1 && d <= 64) bits |= 1ull << (d - 1);
            }
            ch.send(Writer(P_ACK).u8(id).u32(expected).u64(bits).b);
            ackDue = false;
        }
    }
    void onData(uint32_t seq, const std::string& data, const std::function<void(const Blob&)>& deliver) {
        std::vector<Blob> ready;
        {
            std::lock_guard<std::mutex> lock(m);
            ackDue = true;
            if (seq - expected < 4096) pending.emplace(seq, Blob(data.begin(), data.end()));
            for (auto it = pending.find(expected); it != pending.end(); it = pending.find(expected)) {
                ready.push_back(std::move(it->second));
                pending.erase(it);
                expected++;
            }
        }
        for (auto& b : ready) deliver(b);
    }
    void onAck(uint32_t upTo, uint64_t bits) {
        std::lock_guard<std::mutex> lock(m);
        int newly = 0;
        for (Out& o : out) {
            if (o.seq >= upTo + 65) break;
            bool hit = o.seq < upTo || (o.seq > upTo && (bits >> (o.seq - upTo - 1) & 1));
            if (hit && !o.acked) { o.acked = true; newly++; }
        }
        while (!out.empty() && out.front().acked) out.pop_front();
        cwnd = std::min(1024.0, cwnd + newly * (cwnd < 256 ? 0.5 : 0.1));
    }
};
