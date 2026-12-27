#pragma once
#include "core.h"
// ================================================================== FAT32 / exFAT
static bool mk_fat_item(FS& fs, const char* src, const std::string& name, const std::string& path, u64 size, u64 start, double mt, Item& it) {
    u64 ncl = std::max<u64>(1, (size + fs.cs - 1) / fs.cs);
    if (start < 2 || start - 2 + ncl > fs.nclusters) return false;
    it.source = src; it.name = name; it.path = path; it.size = size; it.mtime = mt;
    it.ext = {{(i64)(fs.data_start + (start - 2) * fs.cs), ncl * fs.cs}};
    u64 alloc = fs.has_bitmap ? count_set(fs.bitmap, start - 2, start - 2 + ncl) : 0;
    it.chance = (int)((100 * (ncl - alloc) + ncl / 2) / ncl);
    if (alloc) it.note = std::to_string(alloc * 100 / ncl) + "% of clusters already reused";
    if (ncl > 1) { it.note += (it.note.empty() ? "" : "; ") + std::string("assumes a contiguous file"); it.chance = std::min(it.chance, 90); }
    return true;
}
// A file that was not deleted: follow its real cluster list instead of assuming it is contiguous.
static bool mk_live_item(FS& fs, const char* src, const std::string& name, const std::string& path, u64 size, const std::vector<u32>& clusters, double mt, Item& it) {
    it.source = src; it.name = name; it.path = path; it.size = size; it.mtime = mt; it.live = true; it.chance = 100;
    u64 covered = 0;
    for (u32 c : clusters) {
        if (c < 2 || c - 2 >= fs.nclusters || covered >= size) break;
        i64 off = (i64)(fs.data_start + (u64)(c - 2) * fs.cs); covered += fs.cs;
        if (!it.ext.empty() && it.ext.back().off + (i64)it.ext.back().len == off) it.ext.back().len += fs.cs; else it.ext.push_back({off, fs.cs});
    }
    if (covered < size) { it.chance = 25; it.note = "missing fragments"; }
    return !it.ext.empty() || !size;
}
static u8 lfn_ck(const u8* s) { u8 c = 0; for (int i = 0; i < 11; i++) c = (u8)((((c & 1) << 7) + (c >> 1) + s[i]) & 0xFF); return c; }

struct FAT32 : FS {
    std::vector<u32> fat; u32 root;
    explicit FAT32(Volume& v) : FS(v) {
        name = "FAT32"; Bytes b = v.read(0, 512); const u8* p = U(b);
        u32 bps = R16(p + 11), spc = p[13], reserved = R16(p + 14), nfats = p[16], total = R32(p + 32) ? R32(p + 32) : R16(p + 19), fatsz = R32(p + 36); root = R32(p + 44);
        if ((bps != 512 && bps != 1024 && bps != 2048 && bps != 4096) || !spc || !fatsz || !nfats) throw std::runtime_error("invalid FAT32 boot sector");
        cs = (u64)bps * spc; data_start = (u64)(reserved + (u64)nfats * fatsz) * bps;
        nclusters = std::min<u64>(((u64)total * bps - data_start) / cs, (u64)fatsz * bps / 4 - 2);
        Bytes raw = v.read((u64)reserved * bps, (nclusters + 2) * 4); fat.resize(raw.size() / 4); memcpy(fat.data(), raw.data(), fat.size() * 4);
        bitmap.assign((nclusters + 7) / 8, 0);
        for (u64 c = 2; c < std::min<u64>(fat.size(), nclusters + 2); c++) if (fat[c] & 0x0FFFFFFF) { u64 i = c - 2; bitmap[i >> 3] |= (char)(1 << (i & 7)); }
        has_bitmap = true;
    }
    std::vector<u32> chain(u32 s) { std::vector<u32> o; u32 c = s; while (c >= 2 && c < fat.size() && o.size() < (1u << 20) && (o.empty() || c != o.back())) { o.push_back(c); u32 n = fat[c] & 0x0FFFFFFF; if (n >= 0x0FFFFFF8 || !n) break; c = n; } return o; }
    void scan(Control& ctl, std::vector<Item>& out) override {
        struct S { u32 start; std::string path; bool del; }; std::vector<S> st{{root, "\\", false}}; std::set<u32> vis; u64 n = 0;
        while (!st.empty() && !ctl.cancel) {
            S s = st.back(); st.pop_back(); if (vis.count(s.start) || s.start < 2 || s.start - 2 >= nclusters) continue; vis.insert(s.start);
            Bytes data; for (u32 c : s.del ? std::vector<u32>{s.start} : chain(s.start)) data += vol.read(data_start + (u64)(c - 2) * cs, cs);
            std::vector<const u8*> lfn;
            for (size_t o = 0; o + 32 <= data.size(); o += 32) {
                const u8* e = U(data) + o; u8 first = e[0];
                if (!first) { if (!s.del) break; lfn.clear(); continue; }
                u8 attr = e[11]; if (attr == 0x0F) { lfn.push_back(e); continue; }
                bool isdel = first == 0xE5; std::vector<const u8*> parts; std::vector<const u8*> l = std::move(lfn); lfn.clear();
                if (!l.empty()) { u8 ck = l.back()[13]; bool ok = false;
                    if (isdel) { u8 t[11]; memcpy(t, e, 11); for (int c = 0x20; c < 0x100 && !ok; c++) { t[0] = (u8)c; ok = lfn_ck(t) == ck; } } else ok = lfn_ck(e) == ck;
                    if (ok) for (auto x : l) if (x[13] == ck) parts.push_back(x); }
                if (attr & 8) continue; if (e[0] == '.' && (e[1] == ' ' || e[1] == '.')) continue;
                std::string nm;
                if (!parts.empty()) { std::u16string w; for (int i = (int)parts.size() - 1; i >= 0; i--) { auto x = parts[i]; for (int k : {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}) w += (char16_t)R16(x + k); }
                    size_t z = w.find_first_of(std::u16string(1, u'\0') + u'\xffff'); if (z != std::u16string::npos) w.resize(z); nm = utf8(w.data(), w.size()); }
                else { std::string b8((const char*)e, 8), x3((const char*)e + 8, 3); while (!b8.empty() && b8.back() == ' ') b8.pop_back(); while (!x3.empty() && x3.back() == ' ') x3.pop_back(); if (isdel) b8[0] = '_'; nm = b8 + (x3.empty() ? "" : "." + x3); }
                if (nm.empty()) continue;
                u32 cl = ((u32)R16(e + 20) << 16) | R16(e + 26), size = R32(e + 28);
                if (attr & 0x10) { if (cl >= 2) st.push_back({cl, (s.path.back() == '\\' ? s.path : s.path + "\\") + nm, s.del || isdel}); continue; }
                if (!(isdel || s.del)) {
                    Item it; if (list_existing && mk_live_item(*this, "fat", nm, s.path, size, size ? chain(cl) : std::vector<u32>(), dos_epoch(R16(e + 24), R16(e + 22)), it)) { out.push_back(std::move(it)); n++; }
                    continue;
                }
                if (!size) continue;
                Item it; if (mk_fat_item(*this, "fat", nm, s.path, size, cl, dos_epoch(R16(e + 24), R16(e + 22)), it)) { out.push_back(std::move(it)); n++; }
            }
            ctl.progress(vis.size(), vis.size() + st.size(), "Folders: " + std::to_string(n) + (list_existing ? " files found" : " deleted found"));
        }
    }
};

struct ExFAT : FS {
    u64 fat_off, root; std::unordered_map<u64, Bytes> fc;
    explicit ExFAT(Volume& v) : FS(v) {
        name = "exFAT"; Bytes b = v.read(0, 512); const u8* p = U(b); u64 bps = 1ull << p[108]; cs = bps << p[109];
        fat_off = (u64)R32(p + 80) * bps; data_start = (u64)R32(p + 88) * bps; nclusters = R32(p + 92); root = R32(p + 96);
        if (p[108] < 9 || p[108] > 12 || !nclusters || root < 2) throw std::runtime_error("invalid exFAT boot sector");
        Bytes d = read_cl(root, cs * 4, false);
        for (size_t o = 0; o + 32 <= d.size(); o += 32) if (U(d)[o] == 0x81) { u32 s = R32(U(d) + o + 20); u64 sz = R64(U(d) + o + 24);
            if (s >= 2 && sz > 0 && sz <= (1u << 28)) { Bytes bm = read_cl(s, sz, true); bm.resize(std::min<size_t>(bm.size(), sz)); if (bm.size() * 8 >= nclusters) { bitmap = bm; has_bitmap = true; } } break; }
    }
    u32 next(u32 c) { u64 blk = c / 1024; auto it = fc.find(blk); if (it == fc.end()) it = fc.emplace(blk, vol.read(fat_off + blk * 4096, 4096)).first; return R32(U(it->second) + (c % 1024) * 4); }
    std::vector<u32> chain(u32 s, u64 lim = 1u << 20) { std::vector<u32> o; u32 c = s; while (c >= 2 && c < nclusters + 2 && o.size() < lim && (o.empty() || c != o.back())) { o.push_back(c); c = next(c); if (c >= 0xFFFFFFF7u || !c) break; } return o; }
    Bytes read_cl(u32 s, u64 size, bool nofat) {
        u64 n = std::max<u64>(1, (size + cs - 1) / cs); std::vector<u32> cl; if (nofat) for (u64 i = 0; i < n; i++) cl.push_back(s + (u32)i); else cl = chain(s, n);
        Bytes out; for (u32 c : cl) out += vol.read(data_start + (u64)(c - 2) * cs, cs); return out;
    }
    static double xt(u32 v) { return dos_epoch(v >> 16, v & 0xFFFF); }
    void scan(Control& ctl, std::vector<Item>& out) override {
        struct S { u32 start; std::string path; bool del; u64 size; bool nofat; }; std::vector<S> st{{(u32)root, "\\", false, 0, false}}; std::set<u32> vis; u64 n = 0;
        while (!st.empty() && !ctl.cancel) {
            S s = st.back(); st.pop_back(); if (vis.count(s.start) || s.start < 2) continue; vis.insert(s.start);
            Bytes data = (s.del || s.nofat) ? read_cl(s.start, s.size ? s.size : cs, s.nofat || s.del) : read_cl(s.start, ~0ull >> 20, false);
            size_t o = 0;
            while (o + 32 <= data.size()) {
                const u8* e = U(data) + o; u8 t = e[0];
                if (!t) { if (!s.del) break; o += 32; continue; }
                if ((t == 0x85 || t == 0x05) && o + 64 <= data.size()) {
                    u8 sec = e[1]; size_t need = 32 * (size_t)(sec + 1);
                    if (o + need > data.size() || sec < 2 || (e[32] & 0x7F) != 0x40) { o += 32; continue; }
                    u16 attrs = R16(e + 4); u8 flags = e[33], nlen = e[35]; u64 dlen = R64(e + 56); u32 first = R32(e + 52);
                    std::u16string w; for (int i = 2; i <= sec; i++) if ((e[32 * i] & 0x7F) == 0x41) for (int k = 0; k < 15; k++) w += (char16_t)R16(e + 32 * i + 2 + 2 * k);
                    w.resize(std::min<size_t>(w.size(), nlen)); std::string nm = utf8(w.data(), w.size()); bool inuse = t & 0x80;
                    if (attrs & 0x10) { if (first >= 2) st.push_back({first, (s.path.back() == '\\' ? s.path : s.path + "\\") + nm, s.del || !inuse, dlen, (bool)(flags & 2)}); }
                    else if (inuse && !s.del) {
                        u64 ncl = (dlen + cs - 1) / cs; std::vector<u32> cl;
                        if (list_existing && ncl <= nclusters) { if (flags & 2) for (u64 i = 0; i < ncl; i++) cl.push_back(first + (u32)i); else if (ncl) cl = chain(first, ncl);
                            Item it; if (mk_live_item(*this, "exfat", nm, s.path, dlen, cl, xt(R32(e + 12)), it)) { out.push_back(std::move(it)); n++; } }
                    }
                    else if (dlen) { Item it; if (mk_fat_item(*this, "exfat", nm, s.path, dlen, first, xt(R32(e + 12)), it)) { out.push_back(std::move(it)); n++; } }
                    o += need; continue;
                }
                o += 32;
            }
            ctl.progress(vis.size(), vis.size() + st.size(), "Folders: " + std::to_string(n) + (list_existing ? " files found" : " deleted found"));
        }
    }
};

