// Network and IT helpers: devices on the local network, open ports, Wake-on-LAN and command output.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "core.h"
#include <atomic>
#include <thread>

namespace net {
struct Device { std::string ip, mac, name; };
struct Port { int number; const char* service; };
static const Port PORTS[] = {{21, "FTP"}, {22, "SSH"}, {23, "Telnet"}, {25, "SMTP"}, {53, "DNS"}, {80, "HTTP"}, {110, "POP3"}, {135, "RPC"}, {139, "NetBIOS"}, {143, "IMAP"}, {443, "HTTPS"}, {445, "SMB"}, {515, "Printer"}, {554, "RTSP (cameras)"}, {631, "IPP printer"}, {993, "IMAPS"}, {995, "POP3S"}, {1433, "SQL Server"}, {1883, "MQTT"}, {3306, "MySQL"}, {3389, "Remote Desktop"}, {5000, "UPnP / web"}, {5432, "PostgreSQL"}, {5900, "VNC"}, {6379, "Redis"}, {8000, "Web"}, {8080, "Web / proxy"}, {8443, "HTTPS alt"}, {9100, "Printer raw"}, {27017, "MongoDB"}};

static void start() { static bool done = false; if (!done) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); done = true; } }
static std::string ip_text(u32 netOrder) { char b[INET_ADDRSTRLEN] = {}; in_addr a; a.s_addr = netOrder; inet_ntop(AF_INET, &a, b, sizeof b); return b; }
// Loopback, private and link-local addresses: the only ones this tool scans.
static bool is_local(u32 netOrder) { u32 a = ntohl(netOrder), x = a >> 24; return x == 127 || x == 10 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8 || (a >> 16) == 0xA9FE; }
static bool resolve(const std::string& host, u32& out) {
    start(); addrinfo hints{}, *res = nullptr; hints.ai_family = AF_INET;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) || !res) return false;
    out = ((sockaddr_in*)res->ai_addr)->sin_addr.s_addr; freeaddrinfo(res); return true;
}
// A host name or address that is safe to hand to ping/tracert/nslookup.
static bool valid_target(const std::string& t) {
    if (t.empty() || t.size() > 253 || t[0] == '-' || t[0] == '/') return false;
    for (char c : t) if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != ':' && c != '_') return false;
    return true;
}

// Local IPv4 addresses of the adapters that have a gateway (the networks worth sweeping).
static std::vector<u32> local_addresses() {
    std::vector<u32> v; ULONG size = 0; GetAdaptersInfo(nullptr, &size); if (!size) return v;
    std::vector<u8> buf(size); auto* a = (IP_ADAPTER_INFO*)buf.data(); if (GetAdaptersInfo(a, &size) != NO_ERROR) return v;
    for (; a; a = a->Next) { u32 ip = inet_addr(a->IpAddressList.IpAddress.String), gw = inet_addr(a->GatewayList.IpAddress.String); if (ip && gw && ip != INADDR_NONE && is_local(ip)) v.push_back(ip); }
    return v;
}

template <class F> static void parallel(size_t n, int threads, Control& ctl, F f) {
    std::atomic<size_t> next{0}; std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back([&] { for (size_t i; (i = next++) < n && !ctl.cancel;) f(i); });
    for (auto& t : pool) t.join();
}

// ARP sweep of the /24 around each local address: finds devices even when they ignore ping.
static std::vector<Device> devices(Control& ctl) {
    start(); std::vector<u32> targets; for (u32 ip : local_addresses()) for (u32 i = 1; i < 255; i++) targets.push_back(htonl((ntohl(ip) & 0xFFFFFF00) | i));
    std::vector<Device> found(targets.size()); std::atomic<size_t> done{0};
    parallel(targets.size(), 64, ctl, [&](size_t i) {
        u8 mac[8] = {}; ULONG len = 6;
        if (SendARP(targets[i], 0, (ULONG*)mac, &len) == NO_ERROR && len == 6) {
            char text[18]; snprintf(text, sizeof text, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            sockaddr_in sa{}; sa.sin_family = AF_INET; sa.sin_addr.s_addr = targets[i]; char name[NI_MAXHOST] = {};
            getnameinfo((sockaddr*)&sa, sizeof sa, name, sizeof name, nullptr, 0, NI_NAMEREQD);
            found[i] = {ip_text(targets[i]), text, name};
        }
        size_t d = ++done; if (ctl.hook && d % 8 == 0) ctl.hook(d, targets.size(), "Searching the network…");
    });
    std::vector<Device> v; for (auto& d : found) if (!d.ip.empty()) v.push_back(d); return v;
}

static bool port_open(u32 ip, int port, int timeoutMs = 600) {
    start(); SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return false;
    u_long nb = 1; ioctlsocket(s, FIONBIO, &nb); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = ip;
    connect(s, (sockaddr*)&a, sizeof a); fd_set w, e; FD_ZERO(&w); FD_ZERO(&e); FD_SET(s, &w); FD_SET(s, &e); timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    bool open = select(0, nullptr, &w, &e, &tv) > 0 && FD_ISSET(s, &w) && !FD_ISSET(s, &e); closesocket(s); return open;
}
// Common service ports of one device of the local network.
static std::vector<Port> open_ports(u32 ip, Control& ctl) {
    if (!is_local(ip)) throw std::runtime_error("Only addresses of your own local network can be scanned.");
    const size_t n = sizeof PORTS / sizeof *PORTS; std::vector<char> open(n);
    parallel(n, 16, ctl, [&](size_t i) { open[i] = port_open(ip, PORTS[i].number); });
    std::vector<Port> v; for (size_t i = 0; i < n; i++) if (open[i]) v.push_back(PORTS[i]); return v;
}

// "AA:BB:CC:DD:EE:FF" (or with '-') to the 102-byte magic packet.
static bool magic_packet(const std::string& mac, std::vector<u8>& out) {
    std::string hex; for (char c : mac) { if (isxdigit((unsigned char)c)) hex += c; else if (c != ':' && c != '-' && c != ' ') return false; }
    if (hex.size() != 12) return false;
    u8 m[6]; for (int i = 0; i < 6; i++) m[i] = (u8)strtoul(hex.substr(i * 2, 2).c_str(), nullptr, 16);
    out.assign(6, 0xFF); for (int i = 0; i < 16; i++) out.insert(out.end(), m, m + 6); return true;
}
static bool wake(const std::string& mac) {
    start(); std::vector<u8> p; if (!magic_packet(mac, p)) return false;
    std::vector<u32> to; for (u32 ip : local_addresses()) to.push_back(htonl(ntohl(ip) | 0xFF)); to.push_back(INADDR_BROADCAST);
    bool sent = false; SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); BOOL yes = TRUE; setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char*)&yes, sizeof yes);
    for (u32 ip : to) { sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(9); a.sin_addr.s_addr = ip; sent |= sendto(s, (const char*)p.data(), (int)p.size(), 0, (sockaddr*)&a, sizeof a) == (int)p.size(); }
    closesocket(s); return sent;
}

// Runs a Windows command without a console and hands over its output as it arrives (UTF-8).
static void run_command(const std::wstring& exe, const std::wstring& args, Control& ctl, const std::function<void(const std::string&)>& out) {
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\" + exe + L"\" " + args;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 0)) return; SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = wr; PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi); CloseHandle(wr);
    if (!ok) { CloseHandle(rd); throw std::runtime_error("Could not run the Windows command."); }
    for (;;) {
        DWORD n = 0; if (ctl.cancel) { TerminateProcess(pi.hProcess, 1); break; }
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &n, nullptr)) break;
        if (!n) { if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0 && PeekNamedPipe(rd, nullptr, 0, nullptr, &n, nullptr) && !n) break; continue; }
        std::string chunk(n, 0); if (!ReadFile(rd, chunk.data(), n, &n, nullptr) || !n) break; chunk.resize(n);
        int w = MultiByteToWideChar(CP_OEMCP, 0, chunk.data(), (int)n, nullptr, 0); std::wstring wide(w, 0); MultiByteToWideChar(CP_OEMCP, 0, chunk.data(), (int)n, wide.data(), w);
        out(utf8((const char16_t*)wide.data(), wide.size()));
    }
    CloseHandle(rd); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
}

static const wchar_t* INVENTORY =
    L"-NoProfile -NonInteractive -Command \"$o=Get-CimInstance Win32_OperatingSystem;$c=Get-CimInstance Win32_ComputerSystem;$b=Get-CimInstance Win32_BIOS;"
    L"'Computer: '+$env:COMPUTERNAME;'Maker / model: '+$c.Manufacturer+' '+$c.Model;'Serial number: '+$b.SerialNumber;'BIOS: '+$b.SMBIOSBIOSVersion;"
    L"'Windows: '+$o.Caption+' '+$o.Version+' '+$o.OSArchitecture;'Installed on: '+$o.InstallDate;'Running since: '+$o.LastBootUpTime;"
    L"'Processor: '+(Get-CimInstance Win32_Processor).Name;'Memory: '+[math]::Round($c.TotalPhysicalMemory/1GB,1)+' GB';"
    L"'';'Video:';Get-CimInstance Win32_VideoController|%{'  '+$_.Name};"
    L"'';'Disks:';Get-CimInstance Win32_DiskDrive|%{'  '+$_.Model+' - '+[math]::Round($_.Size/1GB)+' GB'};"
    L"'';'Drives:';Get-CimInstance Win32_LogicalDisk|%{'  '+$_.DeviceID+' '+$_.FileSystem+' '+[math]::Round($_.FreeSpace/1GB)+' GB free of '+[math]::Round($_.Size/1GB)+' GB'};"
    L"'';'Network adapters:';Get-CimInstance Win32_NetworkAdapterConfiguration -Filter 'IPEnabled=true'|%{'  '+$_.Description+' | '+($_.IPAddress -join ', ')+' | '+$_.MACAddress}\"";
}
