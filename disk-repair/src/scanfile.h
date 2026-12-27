#pragma once
// Saves the result of a scan and opens it again, so hours of reading are not repeated.
// The file keeps the list of files and where their data is, not the data itself: the same source is still needed.
#include "core.h"

namespace sf {

static const char MAGIC[8] = {'W', 'H', 'S', 'C', 'A', 'N', '0', '1'};

// What identifies the source, so a saved list is never applied to another disk: its size and first sectors.
struct Id { u64 size = 0; u32 crc = 0; bool operator==(const Id& o) const { return size == o.size && crc == o.crc; } };
static Id identify(Volume& v) {
    Bytes over; over.swap(v.boot_overlay);          // what is really on the disk, not the boot sector rebuilt in memory
    Bytes b = v.read(0, 4096); over.swap(v.boot_overlay);
    return {v.size(), crc32(U(b), b.size())};
}

struct Scan { std::string spec, label; Id id; std::vector<Item> items; };

struct Out {
    FILE* f; bool ok = true;
    void raw(const void* p, size_t n) { if (n && fwrite(p, 1, n, f) != n) ok = false; }
    template <class T> void num(T v) { raw(&v, sizeof v); }
    void str(const std::string& s) { num<u32>((u32)s.size()); raw(s.data(), s.size()); }
};
struct In {
    FILE* f; bool ok = true;
    void raw(void* p, size_t n) { if (ok && n && fread(p, 1, n, f) != n) ok = false; }
    template <class T> T num() { T v{}; raw(&v, sizeof v); return v; }
    std::string str() { u32 n = num<u32>(); if (n > 64 * MB) ok = false; if (!ok) return {}; std::string s(n, 0); raw(s.data(), n); return s; }
};

static bool save(const std::wstring& path, const Scan& s) {
    FILE* f = _wfopen(path.c_str(), L"wb"); if (!f) return false;
    Out o{f}; o.raw(MAGIC, 8); o.str(s.spec); o.str(s.label); o.num(s.id.size); o.num(s.id.crc); o.num<u64>(s.items.size());
    for (auto& it : s.items) {
        o.str(it.source); o.str(it.name); o.str(it.path); o.str(it.note); o.str(it.inl); o.str(it.src_path);
        o.num(it.size); o.num(it.ref); o.num(it.mtime); o.num<int>(it.chance);
        o.num<u8>((u8)((it.has_inline ? 1 : 0) | (it.raw ? 2 : 0) | (it.unsupported ? 4 : 0) | (it.live ? 8 : 0)));
        o.num<u32>((u32)it.ext.size()); for (auto& e : it.ext) { o.num(e.off); o.num(e.len); }
    }
    bool ok = o.ok; if (fclose(f)) ok = false; return ok;
}

// Returns an empty string on success, otherwise what is wrong with the file.
static std::string load(const std::wstring& path, Scan& s) {
    FILE* f = _wfopen(path.c_str(), L"rb"); if (!f) return "Could not open the file.";
    std::unique_ptr<FILE, int (*)(FILE*)> close(f, fclose);
    In in{f}; char m[8]; in.raw(m, 8); if (!in.ok || memcmp(m, MAGIC, 8)) return "This is not a saved scan of this program.";
    s = Scan(); s.spec = in.str(); s.label = in.str(); s.id.size = in.num<u64>(); s.id.crc = in.num<u32>(); u64 n = in.num<u64>();
    for (u64 i = 0; in.ok && i < n; i++) {
        Item it; it.source = in.str(); it.name = in.str(); it.path = in.str(); it.note = in.str(); it.inl = in.str(); it.src_path = in.str();
        it.size = in.num<u64>(); it.ref = in.num<u64>(); it.mtime = in.num<double>(); it.chance = in.num<int>();
        u8 fl = in.num<u8>(); it.has_inline = fl & 1; it.raw = fl & 2; it.unsupported = fl & 4; it.live = fl & 8;
        u32 ne = in.num<u32>(); if (ne > 4000000) in.ok = false;
        for (u32 k = 0; in.ok && k < ne; k++) { Extent e; e.off = in.num<i64>(); e.len = in.num<u64>(); it.ext.push_back(e); }
        // a path to copy from is only accepted inside a Recycle Bin: a crafted file must not make us copy other files
        if (!it.src_path.empty() && (lower(it.src_path).find(":\\$recycle.bin\\") != 1 || it.src_path.find("..") != std::string::npos)) it.src_path.clear(), it.unsupported = true;
        if (in.ok) s.items.push_back(std::move(it));
    }
    return in.ok ? "" : "The saved scan is incomplete or damaged.";
}
}  // namespace sf
