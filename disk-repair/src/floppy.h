#pragma once
// Floppy disk repair (FAT12): reads with retries, rebuilds the boot sector, merges the two FAT copies
// and extracts the files. Never writes to the source floppy: everything comes out as an image and new files.
#include "core.h"
#include <windows.h>
#include <winioctl.h>
#include <set>

namespace flp {

struct Geometry { u32 sectors; u16 spc, rootEntries, spf, spt, heads; u8 media; const char* name; };
static const Geometry GEOS[] = {
    {320, 1, 64, 1, 8, 1, 0xFE, "160 KB"},    {360, 1, 64, 2, 9, 1, 0xFC, "180 KB"},    {640, 2, 112, 1, 8, 2, 0xFF, "320 KB"},
    {720, 2, 112, 2, 9, 2, 0xFD, "360 KB"},   {1440, 2, 112, 3, 9, 2, 0xF9, "720 KB"},  {2400, 1, 224, 7, 15, 2, 0xF9, "1.2 MB"},
    {2880, 1, 224, 9, 18, 2, 0xF0, "1.44 MB"}, {5760, 2, 240, 9, 36, 2, 0xF0, "2.88 MB"}};
static const u32 SEC = 512;

struct Image { Bytes data; std::set<u32> bad; };
struct Layout { Geometry g{}; u32 reserved = 1, fats = 2; bool bootRebuilt = false;
    u32 fatStart(u32 n) const { return reserved + n * g.spf; }
    u32 rootStart() const { return reserved + fats * g.spf; }
    u32 rootSectors() const { return (g.rootEntries * 32u + SEC - 1) / SEC; }
    u32 dataStart() const { return rootStart() + rootSectors(); }
    u32 clusters() const { return (g.sectors - dataStart()) / g.spc; } };
struct FileInfo { std::string path; u32 size = 0; u16 first = 0; bool dir = false; u32 damaged = 0; bool guessed = false; };
struct Report { bool ok = false; std::string err; Layout layout; std::vector<FileInfo> files; u32 fatFixed = 0, badSectors = 0; std::vector<std::string> notes; };

static u16 rd16(const Bytes& b, size_t o) { return (u16)((u8)b[o] | ((u8)b[o + 1] << 8)); }
static u32 rd32(const Bytes& b, size_t o) { return rd16(b, o) | ((u32)rd16(b, o + 2) << 16); }
static void wr16(Bytes& b, size_t o, u32 v) { b[o] = (char)(v & 255); b[o + 1] = (char)((v >> 8) & 255); }

// ------------------------------------------------------------------ leitura
static bool read_at(HANDLE h, u64 off, char* buf, DWORD n) {
    LARGE_INTEGER p; p.QuadPart = (LONGLONG)off; DWORD got = 0;
    return SetFilePointerEx(h, p, nullptr, FILE_BEGIN) && ReadFile(h, buf, n, &got, nullptr) && got == n;
}
// reads the whole floppy track by track; a track with errors is read again sector by sector with retries
static bool read_drive(char letter, int retries, Image& img, Control& ctl, std::string& err) {
    std::string dev = std::string("\\\\.\\") + letter + ":";
    HANDLE h = CreateFileA(dev.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, nullptr);
    if (h == INVALID_HANDLE_VALUE) { err = "Could not open the drive. Check that a floppy disk is inserted and try as administrator."; return false; }
    DISK_GEOMETRY dg{}; DWORD ret = 0; u64 total = 0;
    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY, nullptr, 0, &dg, sizeof dg, &ret, nullptr) && dg.BytesPerSector == SEC) total = (u64)dg.Cylinders.QuadPart * dg.TracksPerCylinder * dg.SectorsPerTrack;
    u32 spt = total ? dg.SectorsPerTrack : 18;
    if (!total) total = 2880;
    if (total > 5760) { CloseHandle(h); err = "This drive is larger than a floppy. For USB drives and disks use WhiteHats Disk Repair."; return false; }
    img.data.assign((size_t)total * SEC, (char)0xF6); img.bad.clear();
    char* buf = (char*)VirtualAlloc(nullptr, 64 * SEC, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);   // aligned, required for unbuffered reads
    for (u32 s = 0; s < total && !ctl.cancel; s += spt) {
        u32 n = (u32)std::min<u64>(spt, total - s);
        if (read_at(h, (u64)s * SEC, buf, n * SEC)) memcpy(&img.data[(size_t)s * SEC], buf, (size_t)n * SEC);
        else for (u32 i = 0; i < n && !ctl.cancel; i++) {
            bool ok = false;
            for (int t = 0; t <= retries && !ok && !ctl.cancel; t++) ok = read_at(h, (u64)(s + i) * SEC, buf, SEC);
            if (ok) memcpy(&img.data[(size_t)(s + i) * SEC], buf, SEC); else img.bad.insert(s + i);
        }
        if (ctl.hook) ctl.hook(s + n, total, "Reading the floppy… bad sectors: " + std::to_string(img.bad.size()));
    }
    VirtualFree(buf, 0, MEM_RELEASE); CloseHandle(h);
    if (ctl.cancel) { err = "Cancelled."; return false; }
    if (img.bad.size() == total) { err = "No sector could be read. The floppy is missing, unformatted or the drive failed."; return false; }
    return true;
}
static bool load_file(const fsys::path& p, Image& img, std::string& err) {
    std::error_code ec; u64 n = (u64)fsys::file_size(p, ec);
    if (ec) { err = "Could not open the image."; return false; }
    if (n < 64 * SEC || n > 5760 * SEC + SEC) { err = "The size is not that of a floppy disk (up to 2.88 MB)."; return false; }
    FILE* f = _wfopen(p.c_str(), L"rb"); if (!f) { err = "Could not open the image."; return false; }
    img.data.assign((size_t)n, 0); size_t got = fread(img.data.data(), 1, (size_t)n, f); fclose(f);
    if (got != n) { err = "Could not read the whole image."; return false; }
    img.data.resize((size_t)((n + SEC - 1) / SEC * SEC), (char)0xF6); img.bad.clear(); return true;
}
static bool save_file(const fsys::path& p, const Bytes& d) {
    FILE* f = _wfopen(p.c_str(), L"wb"); if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return fclose(f) == 0 && ok;
}

// ------------------------------------------------------------------ boot sector
static bool parse_boot(const Bytes& d, Layout& L) {
    if (d.size() < SEC || rd16(d, 11) != SEC) return false;
    u32 spc = (u8)d[13], res = rd16(d, 14), fats = (u8)d[16], root = rd16(d, 17), total = rd16(d, 19), spf = rd16(d, 22);
    if (!spc || (spc & (spc - 1)) || !res || res > 32 || !fats || fats > 2 || !root || root > 512 || !total || total > 5760 || !spf || spf > 32) return false;
    L.g = {total, (u16)spc, (u16)root, (u16)spf, rd16(d, 24), rd16(d, 26), (u8)d[21], ""};
    L.reserved = res; L.fats = fats;
    for (auto& g : GEOS) if (g.sectors == total) L.g.name = g.name;
    return L.dataStart() + spc <= total;
}
// picks the format by size; if the image came truncated, the FAT media byte breaks the tie
static Layout guess_layout(const Bytes& d) {
    u32 sectors = (u32)(d.size() / SEC); const Geometry* best = nullptr;
    for (auto& g : GEOS) if (g.sectors == sectors) best = &g;
    if (!best && d.size() > SEC) { u8 media = (u8)d[SEC]; for (auto& g : GEOS) if (g.media == media && g.sectors >= sectors) { best = &g; break; } }
    if (!best) for (auto& g : GEOS) if (g.sectors >= sectors) { best = &g; break; }
    if (!best) best = &GEOS[7];
    Layout L; L.g = *best; L.bootRebuilt = true; return L;
}
static void write_boot(Bytes& d, const Layout& L) {
    Bytes b(SEC, 0);
    memcpy(&b[0], "\xEB\x3C\x90WHITEHAT", 11);
    wr16(b, 11, SEC); b[13] = (char)L.g.spc; wr16(b, 14, L.reserved); b[16] = (char)L.fats; wr16(b, 17, L.g.rootEntries);
    wr16(b, 19, L.g.sectors); b[21] = (char)L.g.media; wr16(b, 22, L.g.spf); wr16(b, 24, L.g.spt); wr16(b, 26, L.g.heads);
    b[38] = 0x29; memcpy(&b[39], "WHTS", 4); memcpy(&b[43], "NO NAME    FAT12   ", 19);
    b[510] = 0x55; b[511] = (char)0xAA;
    d.replace(0, SEC, b);
}

// ------------------------------------------------------------------ FAT12
static u16 fat_get(const Bytes& fat, u32 c) { size_t o = c + c / 2; if (o + 1 >= fat.size()) return 0; u16 v = rd16(fat, o); return (c & 1) ? (u16)(v >> 4) : (u16)(v & 0xFFF); }
static void fat_set(Bytes& fat, u32 c, u16 val) { size_t o = c + c / 2; if (o + 1 >= fat.size()) return; u16 v = rd16(fat, o); v = (c & 1) ? (u16)((v & 0x000F) | (val << 4)) : (u16)((v & 0xF000) | (val & 0xFFF)); wr16(fat, o, v); }

// for each entry, use the copy that makes sense (within limits and outside bad sectors)
static Bytes merge_fats(const Image& img, const Layout& L, u32& fixed) {
    size_t len = (size_t)L.g.spf * SEC;
    auto copy = [&](u32 n) { Bytes b = img.data.substr(std::min(img.data.size(), (size_t)L.fatStart(n) * SEC), len); b.resize(len, 0); return b; };
    Bytes a = copy(0); fixed = 0;
    if (L.fats < 2) return a;
    Bytes b = copy(1), out = a; u32 last = L.clusters() + 1;
    auto valid = [&](u16 v) { return v == 0 || (v >= 2 && v <= last) || v >= 0xFF0; };
    auto bad = [&](u32 n, u32 c) { u32 o = c + c / 2; return img.bad.count(L.fatStart(n) + o / SEC) || img.bad.count(L.fatStart(n) + (o + 1) / SEC); };
    for (u32 c = 2; c <= last; c++) {
        u16 va = fat_get(a, c), vb = fat_get(b, c);
        bool ba = bad(0, c), bb = bad(1, c);
        if (va == vb && !ba) continue;
        bool useB = !bb && valid(vb) && (ba || !valid(va) || (va == 0 && vb != 0));
        if (useB) { fat_set(out, c, vb); fixed++; }
        else if (ba || !valid(va)) fat_set(out, c, 0);
    }
    fat_set(out, 0, (u16)(0xF00 | L.g.media)); fat_set(out, 1, 0xFFF);
    return out;
}

// follow the chain; where it is broken, assume a contiguous file (the common case on floppies)
static std::vector<u32> chain(const Bytes& fat, const Layout& L, u32 first, u32 need, bool& guessed) {
    std::vector<u32> out; std::set<u32> seen; u32 last = L.clusters() + 1, c = first;
    while (c >= 2 && c <= last && (!need || out.size() < need)) {
        if (!seen.insert(c).second) break;
        out.push_back(c);
        u32 n = fat_get(fat, c);
        if (n >= 0xFF8 && (!need || out.size() >= need)) break;
        if (n < 2 || n > last || seen.count(n)) { if (!need || out.size() >= need) break; guessed = true; n = c + 1; }
        c = n;
    }
    return out;
}

// ------------------------------------------------------------------ directories
static std::string oem(const std::string& s) {
    if (s.empty()) return s;
    wchar_t w[64]; int n = MultiByteToWideChar(850, 0, s.data(), (int)s.size(), w, 64);
    return utf8((const char16_t*)w, n);
}
static std::string safe_name(std::string s) {
    for (auto& c : s) if ((u8)c < 32 || strchr("\\/:*?\"<>|", c)) c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    return s.empty() ? "_" : s;
}
static void walk_dir(const Image& img, const Layout& L, const Bytes& fat, const Bytes& entries, const std::string& prefix, int depth, std::set<u32>& visited, std::vector<FileInfo>& out) {
    std::u16string lfn; std::set<std::string> used;
    for (size_t o = 0; o + 32 <= entries.size() && out.size() < 4000; o += 32) {
        u8 f = (u8)entries[o], attr = (u8)entries[o + 11];
        if (f == 0) break;
        if (f == 0xE5) { lfn.clear(); continue; }
        if (attr == 0x0F) {
            static const int pos[] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
            std::u16string part; for (int p : pos) { char16_t c = (char16_t)rd16(entries, o + p); if (!c || c == 0xFFFF) break; part += c; }
            lfn = (f & 0x40) ? part : part + lfn; continue;
        }
        if (attr & 0x08) { lfn.clear(); continue; }   // volume label
        std::string base = entries.substr(o, 8), ext = entries.substr(o + 8, 3);
        if ((u8)base[0] == 0x05) base[0] = (char)0xE5;
        while (!base.empty() && base.back() == ' ') base.pop_back();
        while (!ext.empty() && ext.back() == ' ') ext.pop_back();
        std::string name = lfn.empty() ? oem(base + (ext.empty() ? "" : "." + ext)) : utf8(lfn.data(), lfn.size());
        lfn.clear();
        if (base == "." || base == ".." || base.empty()) continue;
        bool junk = false; for (char c : entries.substr(o, 11)) if ((u8)c < 32) junk = true;
        FileInfo fi; fi.dir = (attr & 0x10) != 0; fi.first = rd16(entries, o + 26); fi.size = rd32(entries, o + 28);
        if (junk || (attr & 0xC0) || (!fi.dir && fi.size > L.g.sectors * SEC) || fi.first > L.clusters() + 1) continue;   // entrada corrompida
        name = safe_name(name);
        std::string unique = name; for (int i = 2; !used.insert(lower(unique)).second; i++) unique = std::to_string(i) + "_" + name;
        fi.path = prefix + unique;
        u32 csize = L.g.spc * SEC, need = fi.dir ? 0 : (fi.size + csize - 1) / csize;
        std::vector<u32> cl = (fi.dir || need) ? chain(fat, L, fi.first, need, fi.guessed) : std::vector<u32>();
        Bytes content;
        for (u32 c : cl) { u32 s = L.dataStart() + (c - 2) * L.g.spc; for (u32 k = 0; k < L.g.spc; k++) if (img.bad.count(s + k) || (size_t)(s + k + 1) * SEC > img.data.size()) fi.damaged++; if (fi.dir && (size_t)s * SEC < img.data.size()) content += img.data.substr((size_t)s * SEC, csize); }
        if (!fi.dir && cl.size() < need) fi.damaged += (need - (u32)cl.size()) * L.g.spc;
        out.push_back(fi);
        if (fi.dir && depth < 8 && fi.first >= 2 && visited.insert(fi.first).second) walk_dir(img, L, fat, content, fi.path + "\\", depth + 1, visited, out);
    }
}

// ------------------------------------------------------------------ analysis, repair and extraction
static Report analyze(const Image& img, Bytes* repaired = nullptr) {
    Report R; R.badSectors = (u32)img.bad.size();
    if (img.data.size() < 64 * SEC) { R.err = "Image too small to be a floppy disk."; return R; }
    Layout L;
    if (img.bad.count(0) || !parse_boot(img.data, L)) { L = guess_layout(img.data); R.notes.push_back("Boot sector unreadable or invalid: rebuilt from the floppy size."); }
    R.layout = L;
    Bytes fat = merge_fats(img, L, R.fatFixed);
    if (R.fatFixed) R.notes.push_back("FAT entries recovered from the second copy: " + std::to_string(R.fatFixed));
    Bytes root = img.data.substr(std::min(img.data.size(), (size_t)L.rootStart() * SEC), (size_t)L.rootSectors() * SEC);
    std::set<u32> visited; walk_dir(img, L, fat, root, "", 0, visited, R.files);
    if (R.files.empty()) R.notes.push_back("No files in the directory. For deleted files use WhiteHats Disk Repair recovery on the image.");
    if (repaired) {
        *repaired = img.data; repaired->resize((size_t)L.g.sectors * SEC, (char)0xF6);
        if (L.bootRebuilt) write_boot(*repaired, L);
        for (u32 n = 0; n < L.fats; n++) repaired->replace((size_t)L.fatStart(n) * SEC, fat.size(), fat);
    }
    R.ok = true; return R;
}
static u32 extract(const Image& img, const Report& R, const fsys::path& dest, Control& ctl) {
    const Layout& L = R.layout; u32 fixed = 0, done = 0; Bytes fat = merge_fats(img, L, fixed); std::error_code ec;
    fsys::create_directories(dest, ec);
    for (auto& f : R.files) {
        if (ctl.cancel) break;
        fsys::path p = dest / fsys::u8path(f.path);
        if (f.dir) { fsys::create_directories(p, ec); continue; }
        fsys::create_directories(p.parent_path(), ec);
        bool g = false; u32 csize = L.g.spc * SEC; std::vector<u32> cl = f.size ? chain(fat, L, f.first, (f.size + csize - 1) / csize, g) : std::vector<u32>();
        Bytes data;
        for (u32 c : cl) { size_t o = (size_t)(L.dataStart() + (c - 2) * L.g.spc) * SEC; Bytes part = o < img.data.size() ? img.data.substr(o, csize) : Bytes(); part.resize(csize, 0); data += part; }
        data.resize(f.size, 0);
        if (save_file(p, data)) done++;
    }
    return done;
}

// disquete vazio formatado (usado nos testes)
static Bytes blank(u32 sectors) {
    Bytes d((size_t)sectors * SEC, 0); Layout L = guess_layout(d); write_boot(d, L);
    Bytes fat((size_t)L.g.spf * SEC, 0); fat_set(fat, 0, (u16)(0xF00 | L.g.media)); fat_set(fat, 1, 0xFFF);
    for (u32 n = 0; n < L.fats; n++) d.replace((size_t)L.fatStart(n) * SEC, fat.size(), fat);
    return d;
}

}  // namespace flp
