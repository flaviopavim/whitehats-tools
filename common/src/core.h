#pragma once
// Deleted file recovery (Windows) - NTFS, FAT32, exFAT, signature carving, Recycle Bin.
// The source disk is only read. To build, see build.bat
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <winioctl.h>
#include <stdexcept>
#include <memory>
#include <algorithm>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsys = std::filesystem;
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t; using i64 = int64_t;
using Bytes = std::string;
static const u64 MB = 1ull << 20;

// ------------------------------------------------------------------ util
static u16 R16(const u8* p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 R32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 R64(const u8* p) { u64 v; memcpy(&v, p, 8); return v; }
static u32 B32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static const u8* U(const Bytes& b) { return (const u8*)b.data(); }

static std::string utf8(const char16_t* s, size_t n) {
    std::wstring w((const wchar_t*)s, n);
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0);
    std::string out(len, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), len, 0, 0);
    return out;
}
static std::string utf8(const u8* p, size_t nchars) { return utf8((const char16_t*)p, nchars); }
static std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0);
    std::wstring w(len, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
    return w;
}
static double ft_epoch(u64 ft) {
    if (!ft) return 0;
    double t = ((double)ft - 116444736000000000.0) / 1e7;
    return (t < 0 || t > 4102444800.0) ? 0 : t;
}
static double dos_epoch(u32 date, u32 tm) {
    SYSTEMTIME st{}; st.wYear = 1980 + (date >> 9); st.wMonth = (date >> 5) & 15; st.wDay = date & 31;
    st.wHour = tm >> 11; st.wMinute = (tm >> 5) & 63; st.wSecond = std::min<u32>((tm & 31) * 2, 59);
    FILETIME f; if (!SystemTimeToFileTime(&st, &f)) return 0;
    return ft_epoch(((u64)f.dwHighDateTime << 32) | f.dwLowDateTime);
}
static std::string fmt_size(u64 n) {
    char b[48]; double f = (double)n; const char* u[] = {"B", "KB", "MB", "GB", "TB"}; int i = 0;
    while (f >= 1024 && i < 4) { f /= 1024; i++; }
    if (i == 0) snprintf(b, sizeof b, "%llu B", (unsigned long long)n); else snprintf(b, sizeof b, "%.1f %s", f, u[i]);
    return b;
}
static std::string fmt_time(double t) {
    if (t <= 0) return "";
    u64 ft = (u64)(t * 1e7 + 116444736000000000.0); FILETIME f{(DWORD)ft, (DWORD)(ft >> 32)}, l; SYSTEMTIME s;
    FileTimeToLocalFileTime(&f, &l); FileTimeToSystemTime(&l, &s);
    char b[32]; snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute); return b;
}
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((u8)c); return s; }
static u32 crc32(const u8* p, size_t n) {
    static u32 T[256]; static bool init = false;
    if (!init) { for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; T[i] = c; } init = true; }
    u32 c = 0xFFFFFFFFu; while (n--) c = T[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}

struct Control { volatile bool cancel = false; bool quiet = false; std::function<void(u64, u64, const std::string&)> hook;
    void progress(u64 d, u64 t, const std::string& m) {
        static DWORD last = 0; DWORD now = GetTickCount();
        if (now - last < 120 && d < t) return; last = now;
        if (hook) { hook(d, t, m); return; }
        if (quiet) return;
        fprintf(stderr, "\r%-60s [%3d%%]", m.c_str(), t ? (int)(100 * d / t) : 0); fflush(stderr); } };

// ------------------------------------------------------------------ itens
struct Extent { i64 off; u64 len; };   // off<0 = esparso
struct Item {
    std::string source, name, path, note; u64 size = 0, ref = 0; double mtime = 0;
    std::vector<Extent> ext; bool has_inline = false; Bytes inl; std::string src_path;
    int chance = 100; bool raw = false, unsupported = false;
    bool live = false;          // the file was not deleted: it is still on the volume
    std::string fullpath() const { return path.empty() ? name : (path.back() == '\\' ? path : path + "\\") + name; }
    std::string extn() const { auto p = name.rfind('.'); return p == std::string::npos ? "" : lower(name.substr(p + 1)); }
};

// ------------------------------------------------------------------ volume
// Volume = letter (D), image file, physical disk (\\.\PhysicalDriveN) or partition inside a disk ("PD:n:start:size:letter:others").
struct Volume {
    HANDLE h = INVALID_HANDLE_VALUE; std::string path; char letter = 0; u64 size_ = 0; u64 bad = 0;
    u64 base = 0, length = 0; std::string extra;
    Bytes boot_overlay;       // rebuilt boot sector shown in place of the damaged one (memory only)
    std::string boot_note;       // partition: offset/size; extra = other letters of the same disk
    bool open(const std::string& spec, std::string& err) {
        std::string s = spec; if (s.size() && s.front() == '"') s = s.substr(1, s.size() - 2);
        std::wstring p; bool dev = false; path = s;
        if (s.rfind("PD:", 0) == 0) {
            std::vector<std::string> f; size_t a = 3;
            for (;;) { size_t e = s.find(':', a); f.push_back(s.substr(a, e == std::string::npos ? e : e - a)); if (e == std::string::npos) break; a = e + 1; }
            while (f.size() < 5) f.push_back("");
            base = _strtoui64(f[1].c_str(), 0, 10); length = _strtoui64(f[2].c_str(), 0, 10); letter = f[3].empty() ? 0 : (char)toupper(f[3][0]); extra = f[4];
            p = L"\\\\.\\PhysicalDrive" + wide(f[0]);
        } else if (s.rfind("SH:", 0) == 0) {     // shadow copy (VSS): SH:<n>:<letter>
            size_t c2 = s.find(':', 3); std::string n = s.substr(3, c2 == std::string::npos ? c2 : c2 - 3); letter = (c2 != std::string::npos && c2 + 1 < s.size()) ? (char)toupper(s[c2 + 1]) : 0; dev = true;
            p = L"\\\\?\\GLOBALROOT\\Device\\HarddiskVolumeShadowCopy" + wide(n);
        } else {
            bool isimg = fsys::exists(fsys::u8path(s)) && fsys::is_regular_file(fsys::u8path(s));
            if (!isimg && s.size() <= 3 && isalpha((u8)s[0])) { letter = (char)toupper(s[0]); p = L"\\\\.\\"; p += (wchar_t)letter; p += L":"; dev = true; }
            else { p = wide(s); dev = p.rfind(L"\\\\.\\", 0) == 0; }
        }
        h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
        if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "access denied (run as Administrator)" : "could not open " + s; return false; }
        if (length) size_ = length;
        else if (dev || base) { GET_LENGTH_INFORMATION li; DWORD r; if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &r, 0)) size_ = li.Length.QuadPart; }
        else { LARGE_INTEGER li; GetFileSizeEx(h, &li); size_ = li.QuadPart; }
        return true;
    }
    ~Volume() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    u64 size() const { return size_; }
    bool same_disk_letter(char c) const { c = (char)toupper(c); return c && (c == letter || extra.find(c) != std::string::npos); }
    Bytes read(u64 off, u64 n) {
        if (length) { if (off >= length) return {}; n = std::min(n, length - off); }
        off += base;
        if (!n) return {};
        const u64 A = 4096; u64 a = off & ~(A - 1), e = (off + n + A - 1) & ~(A - 1);
        Bytes buf(e - a, 0); size_t got = 0;
        auto rd = [&](u64 pos, u8* dst, DWORD len) -> DWORD {
            LARGE_INTEGER li; li.QuadPart = pos; SetFilePointerEx(h, li, 0, FILE_BEGIN);
            DWORD r = 0; if (!ReadFile(h, dst, len, &r, 0)) return (DWORD)-1; return r; };
        while (got < buf.size()) {                                   // reads in blocks of up to 8 MB
            DWORD len = (DWORD)std::min<u64>(buf.size() - got, 8 * MB);
            DWORD r = rd(a + got, (u8*)&buf[got], len);
            if (r == (DWORD)-1) {                                    // bad sector: retry 4K at a time, zero what fails
                for (DWORD o = 0; o < len; o += 4096) { DWORD rr = rd(a + got + o, (u8*)&buf[got + o], 4096); if (rr == (DWORD)-1) bad++; else if (!rr) { len = o; break; } }
                got += len; continue; }
            if (!r) break; got += r;
        }
        buf.resize(got);
        if (off - a >= buf.size()) return {};
        Bytes out = buf.substr(off - a, std::min<u64>(n, buf.size() - (off - a)));
        u64 rel = off - base; for (u64 i = 0; rel + i < boot_overlay.size() && i < out.size(); i++) out[i] = boot_overlay[rel + i];
        return out;
    }
};

// ------------------------------------------------------------------ bitmaps
static u64 count_set(const Bytes& bm, u64 i, u64 j) {
    u64 n = 0; j = std::min<u64>(j, bm.size() * 8);
    while (i < j && (i & 7)) { n += (U(bm)[i >> 3] >> (i & 7)) & 1; i++; }
    while (i + 8 <= j) { n += __builtin_popcount((unsigned)U(bm)[i >> 3]); i += 8; }
    while (i < j) { n += (U(bm)[i >> 3] >> (i & 7)) & 1; i++; }
    return n;
}
static std::vector<std::pair<u64, u64>> free_runs(const Bytes& bm, u64 nbits) {
    std::vector<std::pair<u64, u64>> out;
    auto add = [&](u64 s, u64 e) { e = std::min(e, nbits); if (e <= s) return; if (!out.empty() && out.back().second == s) out.back().second = e; else out.push_back({s, e}); };
    for (size_t i = 0; i < bm.size(); i++) {
        u8 v = U(bm)[i]; if (v == 0xFF) continue;
        if (v == 0) { add(i * 8, i * 8 + 8); continue; }
        for (int b = 0; b < 8; b++) if (!((v >> b) & 1)) add(i * 8 + b, i * 8 + b + 1);
    }
    return out;
}

// ------------------------------------------------------------------ base FS
struct FS {
    Volume& vol; std::string name = "?", error; u64 cs = 4096, data_start = 0, nclusters = 0; Bytes bitmap; bool has_bitmap = false;
    bool list_existing = false; // the quick scan also lists files that were not deleted (browse a RAW or damaged volume)
    explicit FS(Volume& v) : vol(v) {}
    virtual ~FS() {}
    virtual void scan(Control&, std::vector<Item>&) {}
    u64 alloc_count(u64 off, u64 n) const {
        if (!has_bitmap || !n) return 0;
        u64 i = off > data_start ? (off - data_start) / cs : 0, j = (off + n - data_start + cs - 1) / cs;
        return count_set(bitmap, i, std::min(j, nclusters));
    }
    std::vector<Extent> unallocated() {
        if (!has_bitmap) return {{0, vol.size()}};
        std::vector<Extent> r; for (auto [s, e] : free_runs(bitmap, nclusters)) r.push_back({(i64)(data_start + s * cs), (e - s) * cs}); return r;
    }
    std::string describe() const { char b[128]; snprintf(b, sizeof b, "%s | cluster %llu B | %.1f GB", name.c_str(), (unsigned long long)cs, vol.size() / 1e9); return b; }
};
struct RawFS : FS { explicit RawFS(Volume& v) : FS(v) { name = "RAW"; cs = 512; nclusters = v.size() / 512; } };

// ---- text and extension groups
static std::string trim_s(std::string s) { while (!s.empty() && isspace((u8)s.back())) s.pop_back(); size_t a = 0; while (a < s.size() && isspace((u8)s[a])) a++; return s.substr(a); }
struct TypeGroup { const char* name; const char* key; const char* exts; const char* hint; };
static const TypeGroup GROUPS[] = {
    {"Images", "images", "jpg jpeg png gif bmp webp heic heif tif tiff ico psd raw cr2 nef arw dng svg", "jpg, png, gif, raw…"},
    {"Videos", "videos", "mp4 mov avi mkv wmv flv webm 3gp m4v mpg mpeg ts mts m2ts", "mp4, mov, avi, mkv…"},
    {"Documents", "documents", "pdf doc docx xls xlsx ppt pptx txt rtf odt ods odp csv md msg epub", "pdf, doc, docx, xls, txt…"},
    {"Audio", "audio", "mp3 wav flac ogg m4a aac wma opus mid aiff", "mp3, wav, flac…"},
    {"Archives", "archives", "zip rar 7z gz tar bz2 xz iso jar apk cab", "zip, rar, 7z…"},
};
static const size_t NGROUPS = sizeof GROUPS / sizeof *GROUPS;

static std::set<std::string> split_exts(const std::string& s) {
    std::set<std::string> out; std::string cur;
    for (size_t i = 0; i <= s.size(); i++) {
        char c = i < s.size() ? s[i] : ' ';
        if (c == ' ' || c == ',' || c == ';' || c == '*') { if (!cur.empty()) { out.insert(lower(cur[0] == '.' ? cur.substr(1) : cur)); cur.clear(); } } else cur += c;
    }
    out.erase(""); return out;
}
static std::set<std::string> group_exts(const std::string& keyOrName) {
    for (auto& g : GROUPS) if (keyOrName == g.key || lower(keyOrName) == g.key || keyOrName == g.name) return split_exts(g.exts);
    return {};
}
