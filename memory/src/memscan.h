#pragma once
// Process memory scanning: first search by value, successive filters and writing to the chosen address.
#include "core.h"
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>

namespace ms {

enum Type { T_I8, T_I16, T_I32, T_I64, T_F32, T_F64, T_TEXT, T_TEXT16 };
static const char* TYPE_NAMES[] = {"1-byte integer", "2-byte integer", "4-byte integer", "8-byte integer", "Decimal (float)", "Decimal (double)", "Text (UTF-8)", "Text (UTF-16)"};
static size_t type_size(Type t) { static const size_t s[] = {1, 2, 4, 8, 4, 8, 0, 0}; return s[t]; }

enum Cmp { C_EXACT, C_UNKNOWN, C_CHANGED, C_UNCHANGED, C_UP, C_DOWN };

// turns the typed text into the bytes of the type; false if it does not fit
static bool encode(Type t, const std::string& in, Bytes& out) {
    std::string s = in; if (t != T_TEXT && t != T_TEXT16) { while (!s.empty() && s.back() == ' ') s.pop_back(); while (!s.empty() && s[0] == ' ') s.erase(0, 1); }
    if (s.empty()) return false;
    if (t == T_TEXT) { out = s; return true; }
    if (t == T_TEXT16) { std::wstring w = wide(s); out.assign((const char*)w.data(), w.size() * 2); return true; }
    char* end = nullptr; errno = 0;
    if (t == T_F32 || t == T_F64) {
        for (auto& c : s) if (c == ',') c = '.';
        double v = strtod(s.c_str(), &end); if (*end || errno) return false;
        if (t == T_F32) { float f = (float)v; out.assign((const char*)&f, 4); } else out.assign((const char*)&v, 8);
        return true;
    }
    long long v; unsigned long long u = 0; bool neg = s[0] == '-';
    if (neg) v = strtoll(s.c_str(), &end, 10); else { u = strtoull(s.c_str(), &end, 10); v = (long long)u; }
    if (*end || errno) return false;
    size_t n = type_size(t);
    if (n < 8) { long long lo = -(1LL << (n * 8 - 1)); unsigned long long hi = (1ULL << (n * 8)) - 1; if (neg ? v < lo : u > hi) return false; }
    out.assign((const char*)&v, n); return true;
}
static std::string decode(Type t, const u8* p, size_t n) {
    char b[64];
    switch (t) {
    case T_I8: snprintf(b, sizeof b, "%d", (int)(int8_t)p[0]); break;
    case T_I16: { int16_t v; memcpy(&v, p, 2); snprintf(b, sizeof b, "%d", v); } break;
    case T_I32: { int32_t v; memcpy(&v, p, 4); snprintf(b, sizeof b, "%d", v); } break;
    case T_I64: { long long v; memcpy(&v, p, 8); snprintf(b, sizeof b, "%lld", v); } break;
    case T_F32: { float v; memcpy(&v, p, 4); snprintf(b, sizeof b, "%.7g", v); } break;
    case T_F64: { double v; memcpy(&v, p, 8); snprintf(b, sizeof b, "%.15g", v); } break;
    case T_TEXT: return std::string((const char*)p, n);
    case T_TEXT16: return utf8((const char16_t*)p, n / 2);
    }
    return b;
}
static double number(Type t, const u8* p) {
    switch (t) {
    case T_I8: return (int8_t)p[0];
    case T_I16: { int16_t v; memcpy(&v, p, 2); return v; }
    case T_I32: { int32_t v; memcpy(&v, p, 4); return v; }
    case T_I64: { long long v; memcpy(&v, p, 8); return (double)v; }
    case T_F32: { float v; memcpy(&v, p, 4); return v; }
    case T_F64: { double v; memcpy(&v, p, 8); return v; }
    default: return 0;
    }
}

struct Proc { DWORD pid; std::string name, title; u64 mem = 0; bool open = false; };

static std::vector<Proc> list_processes() {
    std::vector<Proc> out; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (s == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{}; e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(s, &e); ok; ok = Process32NextW(s, &e)) {
        if (e.th32ProcessID <= 4 || e.th32ProcessID == GetCurrentProcessId()) continue;
        Proc p; p.pid = e.th32ProcessID; p.name = utf8((const char16_t*)e.szExeFile, wcslen(e.szExeFile));
        HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, p.pid);
        if (h) { p.open = true; PROCESS_MEMORY_COUNTERS pm{}; if (GetProcessMemoryInfo(h, &pm, sizeof pm)) p.mem = pm.WorkingSetSize; CloseHandle(h); }
        if (p.open) out.push_back(p);
    }
    CloseHandle(s);
    struct Ctx { std::vector<Proc>* v; } ctx{&out};
    EnumWindows([](HWND w, LPARAM l) -> BOOL { if (!IsWindowVisible(w)) return TRUE; wchar_t t[200]; int n = GetWindowTextW(w, t, 200); if (!n) return TRUE; DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
        for (auto& p : *((Ctx*)l)->v) if (p.pid == pid && p.title.empty()) p.title = utf8((const char16_t*)t, n); return TRUE; }, (LPARAM)&ctx);
    std::sort(out.begin(), out.end(), [](const Proc& a, const Proc& b) { if (a.title.empty() != b.title.empty()) return !a.title.empty(); return a.mem > b.mem; });
    return out;
}

// Windows' own processes: changing their memory crashes the system
static bool is_critical(const std::string& name) {
    std::string n = lower(name);
    for (auto s : {"csrss.exe", "wininit.exe", "winlogon.exe", "services.exe", "lsass.exe", "smss.exe", "svchost.exe", "dwm.exe", "fontdrvhost.exe", "msmpeng.exe"}) if (n == s) return true;
    return false;
}

struct Hit { u64 addr; u64 value; };   // value = up to 8 bytes read in the last pass

class Scanner {
public:
    static const size_t MAX_HITS = 4000000;
    HANDLE h = nullptr; DWORD pid = 0; Type type = T_I32; size_t len = 4; std::vector<Hit> hits; bool truncated = false, scanned = false;
    ~Scanner() { close(); }
    void close() { if (h) CloseHandle(h); h = nullptr; pid = 0; reset(); }
    void reset() { hits.clear(); hits.shrink_to_fit(); truncated = false; scanned = false; }
    bool open(DWORD id, std::string& err) {
        close();
        h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION, FALSE, id);
        if (!h) { err = "Windows did not allow opening this process (protected or owned by another user)."; return false; }
        pid = id; return true;
    }
    bool alive() const { DWORD c = 0; return h && GetExitCodeProcess(h, &c) && c == STILL_ACTIVE; }
    // Memory can be freed while we scan: a whole-block read then fails, so read page by page up to the first gap.
    size_t read(u64 addr, void* buf, size_t n) const {
        SIZE_T got = 0; if (ReadProcessMemory(h, (LPCVOID)(uintptr_t)addr, buf, n, &got)) return got;
        size_t done = 0; while (done < n) { size_t part = std::min<size_t>(n - done, 4096 - (size_t)((addr + done) & 4095)); if (!ReadProcessMemory(h, (LPCVOID)(uintptr_t)(addr + done), (u8*)buf + done, part, &got) || got != part) break; done += part; }
        return done;
    }

    // first search. C_EXACT uses needle; C_UNKNOWN keeps every aligned value
    bool first(Type t, Cmp mode, const Bytes& needle, bool aligned, Control& ctl) {
        reset(); type = t; len = type_size(t) ? type_size(t) : needle.size();
        if (mode != C_EXACT && mode != C_UNKNOWN) return false;
        if (mode == C_UNKNOWN && !type_size(t)) return false;
        if (mode == C_EXACT && needle.size() != len) return false;
        std::vector<MEMORY_BASIC_INFORMATION> regs; u64 total = 0, done = 0;
        MEMORY_BASIC_INFORMATION mi{};
        for (u64 a = 0; VirtualQueryEx(h, (LPCVOID)(uintptr_t)a, &mi, sizeof mi) == sizeof mi;) {
            DWORD pr = mi.Protect & 0xFF;
            bool writable = pr == PAGE_READWRITE || pr == PAGE_WRITECOPY || pr == PAGE_EXECUTE_READWRITE || pr == PAGE_EXECUTE_WRITECOPY;
            if (mi.State == MEM_COMMIT && writable && !(mi.Protect & PAGE_GUARD)) { regs.push_back(mi); total += mi.RegionSize; }
            u64 next = (u64)(uintptr_t)mi.BaseAddress + mi.RegionSize; if (next <= a) break; a = next;
        }
        size_t step = (aligned && type_size(t)) ? len : 1;
        std::vector<u8> buf; const size_t CHUNK = 1 << 20;
        for (auto& r : regs) {
            u64 base = (u64)(uintptr_t)r.BaseAddress;
            for (u64 off = 0; off < r.RegionSize; off += CHUNK) {
                if (ctl.cancel) { scanned = true; return false; }
                size_t want = (size_t)std::min<u64>(CHUNK + len - 1, r.RegionSize - off); buf.resize(want);
                for (size_t from = 0; from < want;) {            // a page freed meanwhile is skipped, not the rest of the block
                    size_t got = read(base + off + from, buf.data() + from, want - from);
                    for (size_t i = from; i < CHUNK && i + len <= from + got; i += step) {
                        if (mode == C_EXACT && memcmp(&buf[i], needle.data(), len)) continue;
                        if (hits.size() >= MAX_HITS) { truncated = true; scanned = true; return true; }
                        Hit x{base + off + i, 0}; memcpy(&x.value, &buf[i], std::min<size_t>(len, 8)); hits.push_back(x);
                    }
                    if ((from += got) < want) from = (size_t)(((base + off + from) | 4095) + 1 - (base + off));
                }
                done += std::min<u64>(CHUNK, r.RegionSize - off);
                if (ctl.hook) ctl.hook(done, total, "Scanning memory…");
            }
        }
        scanned = true; return true;
    }
    // next search: reads again only the remaining addresses
    bool next(Cmp mode, const Bytes& needle, Control& ctl) {
        if (!scanned || mode == C_UNKNOWN) return false;
        if (mode == C_EXACT && needle.size() != len) return false;
        if (!type_size(type) && (mode == C_UP || mode == C_DOWN)) return false;
        std::vector<Hit> keep; std::vector<u8> page(std::max<size_t>(1 << 16, len)), now(len); u64 pageAt = ~0ull; size_t pageLen = 0;
        for (size_t i = 0; i < hits.size(); i++) {
            if (ctl.cancel) return false;   // keeps the previous list
            const Hit& x = hits[i];
            if (x.addr < pageAt || x.addr + len > pageAt + pageLen) { pageAt = x.addr; pageLen = read(pageAt, page.data(), page.size()); }
            if (x.addr + len <= pageAt + pageLen) memcpy(now.data(), &page[(size_t)(x.addr - pageAt)], len);
            else if (read(x.addr, now.data(), len) != len) { pageLen = 0; continue; }
            u64 v = 0; memcpy(&v, now.data(), std::min<size_t>(len, 8));
            bool ok = false;
            switch (mode) {
            case C_EXACT: ok = !memcmp(now.data(), needle.data(), len); break;
            case C_CHANGED: ok = v != x.value; break;
            case C_UNCHANGED: ok = v == x.value; break;
            case C_UP: ok = number(type, now.data()) > number(type, (const u8*)&x.value); break;
            case C_DOWN: ok = number(type, now.data()) < number(type, (const u8*)&x.value); break;
            default: break;
            }
            if (ok) keep.push_back({x.addr, v});
            if (ctl.hook && (i & 0xFFFF) == 0) ctl.hook(i, hits.size(), "Filtering…");
        }
        hits.swap(keep); truncated = false; return true;
    }
    bool current(u64 addr, std::string& out, size_t n) const { std::vector<u8> b(n); if (read(addr, b.data(), n) != n) return false; out = decode(type, b.data(), n); return true; }
    bool write(u64 addr, const Bytes& v) const { SIZE_T w = 0; return h && WriteProcessMemory(h, (LPVOID)(uintptr_t)addr, v.data(), v.size(), &w) && w == v.size(); }
};

}  // namespace ms
