#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <windows.h>
#include <windowsx.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <commctrl.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <share.h>
#include <io.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "advapi32.lib")

using Blob = std::vector<uint8_t>;

inline double nowMs() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart * 1000.0 / freq.QuadPart;
}

// Sleep() goes back to 15 ms steps when Windows 11 considers the window
// hidden; this timer keeps the precision.
inline void preciseSleep(double ms) {
    if (ms <= 0) return;
    thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)(ms * 10000);
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
    else Sleep((DWORD)ms);
}

inline std::wstring exeDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s = p;
    return s.substr(0, s.find_last_of(L'\\') + 1);
}

// Settings, records and the log are kept per user: the program folder is read-only.
inline std::wstring dataDir() {
    static const std::wstring dir = [] {
        wchar_t test[MAX_PATH] = {};  // tests point this somewhere else
        if (GetEnvironmentVariableW(L"WHREMOTE_DIR", test, MAX_PATH)) {
            CreateDirectoryW(test, nullptr);
            return std::wstring(test) + L"\\";
        }
        wchar_t base[MAX_PATH] = {};
        SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, base);
        std::wstring d = std::wstring(base) + L"\\WhiteHatsTools";
        CreateDirectoryW(d.c_str(), nullptr);
        d += L"\\Remote";
        CreateDirectoryW(d.c_str(), nullptr);
        return d + L"\\";
    }();
    return dir;
}

// The program sets this to translate what the engine shows on screen.
inline std::wstring (*gTranslate)(const std::wstring&) = nullptr;
inline std::wstring T(const std::wstring& s) { return gTranslate ? gTranslate(s) : s; }

inline void logLine(const char* fmt, ...) {
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    static FILE* f = _wfsopen((dataDir() + L"remote.log").c_str(), L"a", _SH_DENYNO);
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d [%lu] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId());
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fflush(f);
}

inline std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline std::string toHex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}

inline Blob fromHex(const std::string& s) {
    Blob b;
    auto v = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    for (size_t i = 0; i + 1 < s.size(); i += 2) b.push_back((uint8_t)(v(s[i]) << 4 | v(s[i + 1])));
    return b;
}

// Little-endian serialization.
struct Writer {
    Blob b;
    Writer() = default;
    explicit Writer(uint8_t type) { u8(type); }
    Writer& u8(uint8_t v) { b.push_back(v); return *this; }
    Writer& u16(uint16_t v) { return raw(&v, 2); }
    Writer& u32(uint32_t v) { return raw(&v, 4); }
    Writer& u64(uint64_t v) { return raw(&v, 8); }
    Writer& raw(const void* p, size_t n) {
        const uint8_t* c = (const uint8_t*)p;
        b.insert(b.end(), c, c + n);
        return *this;
    }
    Writer& str(const std::string& s) { return raw(s.data(), s.size()); }
};

struct Reader {
    const uint8_t* p;
    size_t n;
    bool ok = true;
    Reader(const uint8_t* d, size_t len) : p(d), n(len) {}
    template <class T> T get() {
        T v{};
        if (n < sizeof(T)) { ok = false; n = 0; return v; }
        memcpy(&v, p, sizeof(T));
        p += sizeof(T);
        n -= sizeof(T);
        return v;
    }
    uint8_t u8() { return get<uint8_t>(); }
    uint16_t u16() { return get<uint16_t>(); }
    uint32_t u32() { return get<uint32_t>(); }
    uint64_t u64() { return get<uint64_t>(); }
    std::string rest() {
        std::string s((const char*)p, n);
        p += n;
        n = 0;
        return s;
    }
};
