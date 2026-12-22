#pragma once
#include "core.h"
// ================================================================== carving
struct Reader {
    Volume& v; u64 cs; u64 pbase = 0; Bytes pwin; u64 base = 0; Bytes win;
    std::vector<Extent> ex; std::vector<u64> lb; u64 ltotal = 0;   // "stitched" mode: free space seen as a continuous stream (skipping clusters in use)
    Reader(Volume& v_, u64 cs_) : v(v_), cs(cs_) {}
    void stitch(const std::vector<Extent>& e) { ex = e; lb.clear(); ltotal = 0; for (auto& x : ex) { lb.push_back(ltotal); ltotal += x.len; } }
    Bytes raw(u64 off, u64 n) {
        if (ex.empty()) return v.read(off, n);
        Bytes out; while (n && off < ltotal) { size_t i = std::upper_bound(lb.begin(), lb.end(), off) - lb.begin() - 1; u64 in = off - lb[i], take = std::min(n, ex[i].len - in); out += v.read((u64)ex[i].off + in, take); off += take; n -= take; }
        return out;
    }
    // physical ranges matching the logical interval [off, off+n)
    std::vector<Extent> phys(u64 off, u64 n) const {
        std::vector<Extent> r; if (ex.empty()) return {{(i64)off, n}};
        while (n && off < ltotal) { size_t i = std::upper_bound(lb.begin(), lb.end(), off) - lb.begin() - 1; u64 in = off - lb[i], take = std::min(n, ex[i].len - in), po = (u64)ex[i].off + in;
            if (!r.empty() && (u64)r.back().off + r.back().len == po) r.back().len += take; else r.push_back({(i64)po, take}); off += take; n -= take; }
        return r;
    }
    Bytes read(u64 off, u64 n) {
        if (off >= pbase && off + n <= pbase + pwin.size()) return pwin.substr(off - pbase, n);
        if (off >= base && off + n <= base + win.size()) return win.substr(off - base, n);
        win = raw(off, std::max<u64>(n, MB)); base = off; return win.substr(0, n);
    }
};
struct Sized { u64 size; std::string ext; bool incomplete = false; };
using Sizer = std::function<std::optional<Sized>(Reader&, u64, u64)>;

static std::optional<Sized> size_jpeg(Reader& r, u64 off, u64 lim) {
    u64 pos = 2;
    while (pos < lim) {
        Bytes b = r.read(off + pos, 4); if (b.size() < 4 || (u8)b[0] != 0xFF) return std::nullopt; u8 m = (u8)b[1];
        if (m == 0xFF) { pos++; continue; } if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 1) { pos += 2; continue; }
        if (m == 0xD9) return pos > 4 ? std::optional<Sized>({pos + 2, "jpg"}) : std::nullopt;
        u32 ln = ((u8)b[2] << 8) | (u8)b[3]; if (ln < 2) return std::nullopt; pos += 2 + ln;
        if (m == 0xDA) for (;;) {
            Bytes c = r.read(off + pos, 1 << 16); if (c.size() < 2) return std::nullopt; size_t i = 0; long at = -1;
            for (;;) { size_t j = c.find('\xff', i); if (j == std::string::npos || j + 1 >= c.size()) break; u8 nb = (u8)c[j + 1];
                if (!nb || (nb >= 0xD0 && nb <= 0xD7)) i = j + 2; else if (nb == 0xFF) i = j + 1; else { at = (long)j; break; } }
            if (at >= 0) { pos += at; break; }
            pos += (u8)c.back() == 0xFF ? c.size() - 1 : c.size(); if (pos >= lim) return std::nullopt;
        }
    }
    return std::nullopt;
}
static std::optional<Sized> size_png(Reader& r, u64 off, u64 lim) {
    u64 pos = 8;
    while (pos < lim) { Bytes h = r.read(off + pos, 8); if (h.size() < 8) return std::nullopt; u32 ln = B32(U(h)); if (!isalpha((u8)h[4]) || !isalpha((u8)h[5]) || !isalpha((u8)h[6]) || !isalpha((u8)h[7]) || ln > 0x7FFFFFFF) return std::nullopt;
        pos += 12ull + ln; if (!memcmp(&h[4], "IEND", 4)) return Sized{pos, "png"}; }
    return std::nullopt;
}
static std::optional<Sized> size_gif(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 13); if (h.size() < 13) return std::nullopt; u64 pos = 13; if ((u8)h[10] & 0x80) pos += 3ull * (1 << (((u8)h[10] & 7) + 1));
    auto skip = [&](u64 p) -> i64 { while (p < lim) { Bytes n = r.read(off + p, 1); if (n.empty()) return -1; if (!n[0]) return (i64)p + 1; p += 1 + (u8)n[0]; } return -1; };
    int frames = 0;
    while (pos < lim) { Bytes b = r.read(off + pos, 1); if (b.empty()) return std::nullopt; u8 c = (u8)b[0];
        if (c == 0x3B) return frames ? std::optional<Sized>({pos + 1, "gif"}) : std::nullopt;
        i64 np; if (c == 0x21) np = skip(pos + 2); else if (c == 0x2C) { Bytes d = r.read(off + pos, 10); if (d.size() < 10) return std::nullopt; u64 p = pos + 10; if ((u8)d[9] & 0x80) p += 3ull * (1 << (((u8)d[9] & 7) + 1)); np = skip(p + 1); frames++; } else return std::nullopt;
        if (np < 0) return std::nullopt; pos = np; }
    return std::nullopt;
}
static std::optional<Sized> size_bmp(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 30); if (h.size() < 30) return std::nullopt; u32 sz = R32(U(h) + 2), d = R32(U(h) + 14);
    if (sz < 54 || sz > lim || (d != 12 && d != 40 && d != 52 && d != 56 && d != 64 && d != 108 && d != 124)) return std::nullopt; return Sized{sz, "bmp"};
}
static std::optional<Sized> size_pdf(Reader& r, u64 off, u64 lim) {
    u64 pos = 0;
    while (pos < lim) { Bytes b = r.read(off + pos, MB); if (b.empty()) return std::nullopt; size_t i = b.find("%%EOF");
        if (i != std::string::npos) { u64 end = pos + i + 5; Bytes t = r.read(off + end, 2); if (t.size() == 2 && t[0] == '\r' && t[1] == '\n') end += 2; else if (!t.empty() && (t[0] == '\n' || t[0] == '\r')) end += 1; return Sized{end, "pdf"}; }
        if (b.size() < MB) return std::nullopt; pos += b.size() - 4; }
    return std::nullopt;
}
static std::string zip_kind(Reader& r, u64 off, u64 cdo, u64 cds) {
    Bytes cd = r.read(off + cdo, std::min<u64>(cds, 4 * MB)); std::vector<std::string> names; size_t p = 0;
    while (p + 46 <= cd.size() && !memcmp(&cd[p], "PK\x01\x02", 4)) { u16 nl = R16(U(cd) + p + 28), el = R16(U(cd) + p + 30), cl = R16(U(cd) + p + 32); if (p + 46 + nl > cd.size()) break; names.push_back(cd.substr(p + 46, nl)); p += 46ull + nl + el + cl; }
    auto has = [&](const char* pre) { for (auto& n : names) if (n.rfind(pre, 0) == 0) return true; return false; };
    if (has("word/")) return "docx"; if (has("xl/")) return "xlsx"; if (has("ppt/")) return "pptx";
    if (has("AndroidManifest.xml")) return "apk"; if (has("META-INF/MANIFEST.MF")) return "jar";
    if (has("mimetype")) { Bytes mt = r.read(off + 38, 60); if (mt.find("opendocument.text") != std::string::npos) return "odt"; if (mt.find("opendocument.spreadsheet") != std::string::npos) return "ods"; if (mt.find("opendocument.presentation") != std::string::npos) return "odp"; }
    return "zip";
}
static std::optional<Sized> size_zip(Reader& r, u64 off, u64 lim) {
    u64 pos = 30;
    while (pos < lim) { Bytes blk = r.read(off + pos, 4 * MB); if (blk.size() < 22) return std::nullopt; size_t i = 0;
        while ((i = blk.find("PK\x05\x06", i, 4)) != std::string::npos) { if (i + 22 <= blk.size()) { const u8* e = U(blk) + i; u32 cds = R32(e + 12), cdo = R32(e + 16); u16 cl = R16(e + 20);
            if ((u64)cdo + cds == pos + i && cdo < lim) return Sized{pos + i + 22 + cl, zip_kind(r, off, cdo, cds)}; } i += 4; }
        pos += blk.size() - 3; }
    return std::nullopt;
}
static std::optional<Sized> size_7z(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 32); if (h.size() < 32 || h[6]) return std::nullopt; if (crc32(U(h) + 12, 20) != R32(U(h) + 8)) return std::nullopt;
    u64 t = 32 + R64(U(h) + 12) + R64(U(h) + 20); return (t > 32 && t <= lim) ? std::optional<Sized>({t, "7z"}) : std::nullopt;
}
static std::optional<Sized> size_mp4(Reader& r, u64 off, u64 lim) {
    static const char* top[] = {"ftyp", "moov", "mdat", "free", "skip", "wide", "uuid", "moof", "mfra", "sidx", "styp", "meta", "pdin", "junk", "udta", "pnot"};
    u64 pos = 0; bool ftyp = false, data = false, moov = false; std::string brand;
    while (pos < lim) { Bytes h = r.read(off + pos, 16); if (h.size() < 8) break; u64 sz = B32(U(h)); std::string t = h.substr(4, 4); bool ok = false; for (auto x : top) if (t == x) ok = true; if (!ok) break;
        if (sz == 1 && h.size() >= 16) sz = ((u64)B32(U(h) + 8) << 32) | B32(U(h) + 12); if (sz < 8) break;
        if (t == "ftyp") { if (pos) break; ftyp = true; brand = h.size() >= 12 ? h.substr(8, 4) : ""; } else if (t == "moov" || t == "mdat" || t == "moof") { data = true; if (t == "moov" || t == "moof") moov = true; }
        if (!ftyp) return std::nullopt; pos += sz; }
    if (!(ftyp && data) || pos > lim) return std::nullopt;
    std::string e = brand == "qt  " ? "mov" : brand == "M4A " ? "m4a" : brand == "M4V " ? "m4v" : (brand == "heic" || brand == "heix" || brand == "mif1") ? "heic" : brand == "avif" ? "avif" : brand.rfind("3g", 0) == 0 ? "3gp" : "mp4";
    Sized rs{pos, e}; rs.incomplete = !moov; return rs;
}
// ---- other video formats
static bool ebml_vint(const Bytes& b, size_t at, u64& val, size_t& len, bool& unknown) {
    if (at >= b.size()) return false; u8 f = (u8)b[at]; if (!f) return false; len = 1; while (!(f & (0x80 >> (len - 1)))) len++; if (at + len > b.size()) return false;
    val = f & (0xFF >> len); bool all = val == (u64)(0xFF >> len); for (size_t i = 1; i < len; i++) { val = (val << 8) | (u8)b[at + i]; all = all && (u8)b[at + i] == 0xFF; } unknown = all; return true;
}
static std::optional<Sized> size_mkv(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 4096); u64 v; size_t l; bool unk; if (h.size() < 32 || !ebml_vint(h, 4, v, l, unk) || unk) return std::nullopt; u64 hdr = 4 + l + v; if (hdr > 4000) return std::nullopt;
    bool webm = h.find("webm") != std::string::npos && h.find("webm") < hdr; Bytes sg = r.read(off + hdr, 16); if (sg.size() < 12 || memcmp(sg.data(), "\x18\x53\x80\x67", 4)) return std::nullopt;
    if (!ebml_vint(sg, 4, v, l, unk) || unk) return std::nullopt; u64 total = hdr + 4 + l + v; if (total < 1024 || total > lim) return std::nullopt; return Sized{total, webm ? "webm" : "mkv"};
}
static std::optional<Sized> size_asf(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 32); if (h.size() < 32) return std::nullopt; u64 hs = R64(U(h) + 16); if (hs < 30 || hs > 4 * MB) return std::nullopt;
    Bytes d = r.read(off + hs, 24); static const u8 dg[8] = {0x36, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11}; if (d.size() < 24 || memcmp(d.data(), dg, 8)) return std::nullopt;
    u64 ds = R64(U(d) + 16); u64 t = hs + ds; return (ds > 50 && t <= lim) ? std::optional<Sized>({t, "wmv"}) : std::nullopt;
}
static std::optional<Sized> size_flv(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 9); if (h.size() < 9 || h[3] != 1) return std::nullopt; u64 pos = B32(U(h) + 5); if (pos < 9 || pos > 64) return std::nullopt; int tags = 0;
    while (pos + 15 <= lim) { Bytes t = r.read(off + pos, 15); if (t.size() < 15) break; u8 ty = (u8)t[4]; u32 sz = ((u8)t[5] << 16) | ((u8)t[6] << 8) | (u8)t[7]; if (ty != 8 && ty != 9 && ty != 18) break; pos += 15ull + sz; tags++; }
    return tags > 5 && pos > 100 ? std::optional<Sized>({pos, "flv"}) : std::nullopt;
}
static std::optional<Sized> size_ts(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 8); if (h.size() < 8) return std::nullopt; u64 pk = 188, so = 0; if ((u8)h[0] != 0x47) { pk = 192; so = 4; if ((u8)h[4] != 0x47) return std::nullopt; }
    u64 pos = 0; int n = 0; while (pos + pk <= lim) { Bytes b = r.read(off + pos + so, 1); if (b.empty() || (u8)b[0] != 0x47) break; pos += pk; n++; }
    return n >= 200 ? std::optional<Sized>({pos, pk == 192 ? "m2ts" : "ts"}) : std::nullopt;
}
static std::optional<Sized> size_riff(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 12); if (h.size() < 12) return std::nullopt; std::string k = h.substr(8, 4); std::string e = k == "WAVE" ? "wav" : k == "AVI " ? "avi" : k == "WEBP" ? "webp" : "";
    u64 sz = (u64)R32(U(h) + 4) + 8; return (!e.empty() && sz > 12 && sz <= lim) ? std::optional<Sized>({sz, e}) : std::nullopt;
}
static std::optional<Sized> size_sqlite(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 100); if (h.size() < 100) return std::nullopt; u64 ps = ((u8)h[16] << 8) | (u8)h[17]; if (ps == 1) ps = 65536; u64 pages = B32(U(h) + 28);
    if (ps < 512 || (ps & (ps - 1)) || !pages || ps * pages > lim) return std::nullopt; return Sized{ps * pages, "sqlite"};
}
static std::optional<Sized> size_pe(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 0x40); if (h.size() < 0x40) return std::nullopt; u32 pe = R32(U(h) + 0x3C); if (pe < 0x40 || pe > 0x400) return std::nullopt;
    Bytes x = r.read(off + pe, 24 + 240 + 40 * 96); if (x.size() < 24 || memcmp(x.data(), "PE\0\0", 4)) return std::nullopt; const u8* p = U(x);
    u16 ns = R16(p + 6), soh = R16(p + 20), ch = R16(p + 22); if (ns < 1 || ns > 96 || soh < 96) return std::nullopt;
    u64 end = 0; size_t st = 24 + soh;
    for (int i = 0; i < ns; i++) { if (st + i * 40 + 40 > x.size()) return std::nullopt; const u8* s = p + st + i * 40; end = std::max<u64>(end, (u64)R32(s + 20) + R32(s + 16)); }
    size_t dd = 24 + (R16(p + 24) == 0x20B ? 112 : 96) + 32; if (dd + 8 <= x.size()) end = std::max<u64>(end, (u64)R32(p + dd) + R32(p + dd + 4));
    if (end + pe < 512 || end + pe > lim) return std::nullopt; return Sized{end, (ch & 0x2000) ? "dll" : "exe"};
}
static std::optional<Sized> size_ole(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 512); if (h.size() < 512 || R16(U(h) + 28) != 0xFFFE) return std::nullopt; u32 sh = R16(U(h) + 30); if (sh != 9 && sh != 12) return std::nullopt;
    u64 ss = 1ull << sh; u32 nfat = R32(U(h) + 44); if (!nfat || nfat > 4096) return std::nullopt; std::vector<u32> fat; u32 cnt = 0;
    for (int i = 0; i < 109 && cnt < nfat; i++) { u32 s = R32(U(h) + 76 + 4 * i); if (s >= 0xFFFFFFFAu) continue; cnt++; Bytes b = r.read(off + (s + 1ull) * ss, ss); for (size_t k = 0; k + 4 <= b.size(); k += 4) fat.push_back(R32(U(b) + k)); }
    long last = -1; for (size_t i = 0; i < fat.size(); i++) if (fat[i] != 0xFFFFFFFFu) last = (long)i; if (last < 0) return std::nullopt;
    u64 total = (u64)(last + 2) * ss; if (total > lim) return std::nullopt;
    std::string ext = "ole"; u32 sec = R32(U(h) + 48); int n = 0;
    while (sec < 0xFFFFFFFAu && n < 64 && sec < fat.size()) { Bytes d = r.read(off + (sec + 1ull) * ss, ss);
        for (size_t k = 0; k + 128 <= d.size(); k += 128) { std::string nm = utf8(U(d) + k, 32); auto z = nm.find('\0'); if (z != std::string::npos) nm.resize(z);
            if (nm == "WordDocument") ext = "doc"; else if ((nm == "Workbook" || nm == "Book") && ext == "ole") ext = "xls"; else if (nm == "PowerPoint Document" && ext == "ole") ext = "ppt"; }
        sec = fat[sec]; n++; }
    return Sized{total, ext};
}

// ---- TIFF and the camera RAW formats built on it (CR2, NEF, ARW, DNG): the file ends at the farthest block any IFD points to
static std::optional<Sized> size_tiff(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 16); if (h.size() < 16) return std::nullopt; bool be = h[0] == 'M';
    auto g16 = [be](const u8* p) -> u32 { return be ? (u32)((p[0] << 8) | p[1]) : (u32)R16(p); }; auto g32 = [be](const u8* p) -> u32 { return be ? B32(p) : R32(p); };
    std::vector<u64> todo = {g32(U(h) + 4)}; std::set<u64> seen; u64 end = 8; std::string make; bool dng = false, image = false;
    static const u32 LEN[14] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4};
    while (!todo.empty() && seen.size() < 40) {
        u64 ifd = todo.back(); todo.pop_back(); if (ifd < 8 || ifd >= lim || !seen.insert(ifd).second) continue;
        Bytes n = r.read(off + ifd, 2); if (n.size() < 2) continue; u32 cnt = g16(U(n)); if (!cnt || cnt > 512) continue;
        Bytes e = r.read(off + ifd + 2, cnt * 12 + 4); if (e.size() < cnt * 12 + 4) continue; end = std::max<u64>(end, ifd + 2 + cnt * 12 + 4);
        std::vector<u64> at, sz; u64 jpg = 0, jlen = 0;
        for (u32 i = 0; i < cnt; i++) {
            const u8* t = U(e) + i * 12; u32 tag = g16(t), type = g16(t + 2), num = g32(t + 4); if (!type || type > 13 || num > 1000000) continue;
            u64 bytes = (u64)num * LEN[type]; Bytes val = bytes <= 4 ? Bytes((const char*)t + 8, 4) : r.read(off + g32(t + 8), std::min<u64>(bytes, 1 << 20));
            if (bytes > 4) end = std::max<u64>(end, g32(t + 8) + bytes);
            auto item = [&](u32 k) -> u64 { if (type == 3) return (k * 2 + 2 <= val.size()) ? g16(U(val) + k * 2) : 0; return (k * 4 + 4 <= val.size()) ? g32(U(val) + k * 4) : 0; };
            if (tag == 273 || tag == 324) for (u32 k = 0; k < num && k < 100000; k++) at.push_back(item(k));
            else if (tag == 279 || tag == 325) for (u32 k = 0; k < num && k < 100000; k++) sz.push_back(item(k));
            else if (tag == 513) jpg = item(0); else if (tag == 514) jlen = item(0);
            else if (tag == 330) for (u32 k = 0; k < num && k < 16; k++) todo.push_back(item(k));
            else if (tag == 34665) todo.push_back(item(0));
            else if (tag == 271 && make.empty()) make = lower(Bytes(val.c_str()));
            else if (tag == 50706) dng = true;
        }
        for (size_t k = 0; k < at.size() && k < sz.size(); k++) { end = std::max(end, at[k] + sz[k]); image = true; }
        if (jpg && jlen) { end = std::max(end, jpg + jlen); image = true; }
        todo.push_back(g32(U(e) + cnt * 12));
    }
    if (!image || end < 64 || end > lim) return std::nullopt;
    std::string ext = !memcmp(&h[8], "CR", 2) ? "cr2" : dng ? "dng" : make.rfind("nikon", 0) == 0 ? "nef" : make.rfind("sony", 0) == 0 ? "arw" : "tif";
    return Sized{end, ext};
}
static std::optional<Sized> size_psd(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 26); if (h.size() < 26) return std::nullopt; u32 ver = (u8)h[5], ch = (u8)h[13], rows = B32(U(h) + 14), cols = B32(U(h) + 18), depth = (u8)h[23];
    if (ver != 1 || !ch || ch > 56 || !rows || !cols || rows > 30000 || cols > 30000 || (depth != 1 && depth != 8 && depth != 16 && depth != 32)) return std::nullopt;
    u64 pos = 26; for (int i = 0; i < 3; i++) { Bytes l = r.read(off + pos, 4); if (l.size() < 4) return std::nullopt; pos += 4ull + B32(U(l)); if (pos > lim) return std::nullopt; }
    Bytes c = r.read(off + pos, 2); if (c.size() < 2 || c[0]) return std::nullopt; pos += 2;
    if (!c[1]) pos += (u64)rows * ((cols * depth + 7) / 8) * ch;
    else if (c[1] == 1) { u64 n = (u64)rows * ch; Bytes t = r.read(off + pos, n * 2); if (t.size() < n * 2) return std::nullopt; pos += n * 2; for (u64 i = 0; i < n; i++) pos += ((u8)t[2 * i] << 8) | (u8)t[2 * i + 1]; }
    else return std::nullopt;
    return pos <= lim ? std::optional<Sized>({pos, "psd"}) : std::nullopt;
}
static std::optional<Sized> size_cab(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 36); if (h.size() < 36 || R32(U(h) + 4) || (u8)h[25] != 1) return std::nullopt; u64 n = R32(U(h) + 8); return (n > 36 && n <= lim) ? std::optional<Sized>({n, "cab"}) : std::nullopt;
}
static std::optional<Sized> size_aiff(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 12); if (h.size() < 12 || (h.substr(8, 4) != "AIFF" && h.substr(8, 4) != "AIFC")) return std::nullopt; u64 n = (u64)B32(U(h) + 4) + 8; return (n > 12 && n <= lim) ? std::optional<Sized>({n, "aiff"}) : std::nullopt;
}
static std::optional<Sized> size_midi(Reader& r, u64 off, u64 lim) {
    Bytes h = r.read(off, 14); if (h.size() < 14) return std::nullopt; u32 tracks = ((u8)h[10] << 8) | (u8)h[11]; if (!tracks || tracks > 512) return std::nullopt;
    u64 pos = 14; for (u32 i = 0; i < tracks; i++) { Bytes t = r.read(off + pos, 8); if (t.size() < 8 || memcmp(t.data(), "MTrk", 4)) return std::nullopt; pos += 8ull + B32(U(t) + 4); if (pos > lim) return std::nullopt; }
    return Sized{pos, "mid"};
}

struct Sig { int lead; std::function<bool(const u8*, size_t)> match; Sizer sizer; u64 lim; bool approx; std::string hext; u64 hcap; };
static bool pre(const u8* p, size_t n, const char* s, size_t l) { return n >= l && !memcmp(p, s, l); }
#define PRE(lit) [](const u8* p, size_t n) { return pre(p, n, lit, sizeof(lit) - 1); }
static std::vector<Sig>& sigs() {
    static std::vector<Sig> S;
    if (!S.empty()) return S;
    auto add = [&](int lead, std::function<bool(const u8*, size_t)> m, Sizer s, u64 lim) { S.push_back({lead, m, s, lim, false, "", 0}); };
    auto heur = [&](std::function<bool(const u8*, size_t)> m, const char* ext, u64 cap) { S.push_back({0, m, nullptr, cap, true, ext, cap}); };
    add(0, [](const u8* p, size_t n) { return n >= 4 && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF && strchr("\xe0\xe1\xe2\xe3\xe8\xdb\xee\xed\xfe", p[3]) && p[3]; }, size_jpeg, 200 * MB);
    add(0, PRE("\x89PNG\r\n\x1a\n"), size_png, 200 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 6 && (!memcmp(p, "GIF87a", 6) || !memcmp(p, "GIF89a", 6)); }, size_gif, 100 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 10 && p[0] == 'B' && p[1] == 'M' && !R32(p + 6); }, size_bmp, 500 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 7 && !memcmp(p, "%PDF-", 5) && (p[5] == '1' || p[5] == '2') && p[6] == '.'; }, size_pdf, 500 * MB);
    add(0, PRE("PK\x03\x04"), size_zip, 2048 * MB);
    add(0, PRE("7z\xbc\xaf\x27\x1c"), size_7z, 4096 * MB);
    add(4, PRE("ftyp"), size_mp4, 8192 * MB);
    add(0, PRE("\x1a\x45\xdf\xa3"), size_mkv, 64ull * 1024 * MB);
    add(0, PRE("\x30\x26\xb2\x75\x8e\x66\xcf\x11\xa6\xd9\x00\xaa\x00\x62\xce\x6c"), size_asf, 32ull * 1024 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 9 && !memcmp(p, "FLV\x01", 4) && (p[4] & 0xFA) == 0; }, size_flv, 8192 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 565 && p[0] == 0x47 && p[188] == 0x47 && p[376] == 0x47 && p[564] == 0x47; }, size_ts, 16384 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 773 && p[4] == 0x47 && p[196] == 0x47 && p[388] == 0x47 && p[580] == 0x47; }, size_ts, 16384 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 12 && !memcmp(p, "RIFF", 4) && (!memcmp(p + 8, "WAVE", 4) || !memcmp(p + 8, "AVI ", 4) || !memcmp(p + 8, "WEBP", 4)); }, size_riff, 4096 * MB);
    add(0, PRE("SQLite format 3\0"), size_sqlite, 2048 * MB);
    add(0, PRE("MZ"), size_pe, 500 * MB);
    add(0, PRE("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"), size_ole, 500 * MB);
    add(0, [](const u8* p, size_t n) { return n >= 8 && (!memcmp(p, "II*\0", 4) || !memcmp(p, "MM\0*", 4)); }, size_tiff, 500 * MB);
    add(0, PRE("8BPS\0\x01"), size_psd, 2048 * MB);
    add(0, PRE("MSCF\0\0\0\0"), size_cab, 2048 * MB);
    add(0, PRE("FORM"), size_aiff, 2048 * MB);
    add(0, PRE("MThd\0\0\0\x06"), size_midi, 16 * MB);
    heur(PRE("Rar!\x1a\x07"), "rar", 64 * MB); heur(PRE("\x1f\x8b\x08"), "gz", 64 * MB);
    heur([](const u8* p, size_t n) { return n >= 5 && !memcmp(p, "ID3", 3) && p[3] >= 2 && p[3] <= 4 && !p[4]; }, "mp3", 16 * MB);
    heur(PRE("\x1a\x45\xdf\xa3\x9f\x42\x86\x81"), "mkv", 256 * MB); heur(PRE("fLaC\0\0\0\x22"), "flac", 64 * MB); heur(PRE("OggS\0\x02"), "ogg", 32 * MB);
    return S;
}
static bool any_sig(const u8* p, size_t n) { for (auto& s : sigs()) if (s.lead == 0 && s.match(p, n)) return true; return false; }

static void carve(FS& fs, Control& ctl, bool whole, const std::unordered_set<u64>& skip, const std::set<std::string>& types, std::vector<Item>& out) {
    Volume& vol = fs.vol; u64 cs = fs.cs; std::vector<Extent> extents; bool raw;
    if (whole || !fs.has_bitmap) { extents = {{0, vol.size()}}; raw = true; } else { raw = false; }
    Reader r(vol, cs);
    if (!raw) { std::vector<Extent> fr = fs.unallocated(); r.stitch(fr); extents = {{0, r.ltotal}}; }   // the file continues in the next FREE cluster, skipping the ones in use
    u64 total = 0; for (auto& e : extents) total += e.len; if (!total) total = 1; u64 done = 0, cursor = 0, counter = 0; const u64 CH = 16 * MB, OV = 64;
    for (auto& ex : extents) {
        for (u64 pos = 0; pos < ex.len; pos += CH) {
            if (ctl.cancel) return;
            u64 n = std::min(CH + OV, ex.len - pos), base = ex.off + pos; Bytes chunk = r.raw(base, n); if (chunk.empty()) break; r.pbase = base; r.pwin = chunk;
            bool last = pos + CH >= ex.len; u64 phase = raw ? (cs - (base - fs.data_start) % cs) % cs : (cs - base % cs) % cs;
            for (u64 o = phase; o < CH && o < chunk.size(); o += cs) {
                if (!last && o >= CH) break;
                for (size_t si = 0; si < sigs().size(); si++) {
                    Sig& s = sigs()[si]; if (o + s.lead >= chunk.size()) continue;
                    if (!s.match(U(chunk) + o + s.lead, chunk.size() - o - s.lead)) continue;
                    u64 start = base + o; if (start < cursor) break; { auto pe = r.phys(start, 1); if (skip.count(pe.empty() ? start : (u64)pe[0].off)) break; }
                    Sized sz; if (s.approx) { u64 end = std::min(s.hcap, s.lim), p = cs; for (; p < end; p += cs) { Bytes b = r.read(start + p, cs); if (b.size() < cs || b.find_first_not_of('\0') == std::string::npos || any_sig(U(b), b.size())) break; } sz = {std::min(p, end), s.hext}; }
                    else { auto res = s.sizer(r, start, s.lim); if (!res) continue; sz = *res; }
                    if (!sz.size || (!types.empty() && !types.count(sz.ext))) break;
                    u64 limit = raw ? vol.size() : r.ltotal; u64 size = std::min<u64>(sz.size, limit - start); counter++;
                    Item it; char nm[48]; snprintf(nm, sizeof nm, "file_%06llu.%s", (unsigned long long)counter, sz.ext.c_str());
                    it.source = "carve"; it.name = nm; it.path = "\\(varredura profunda)"; it.size = size; it.ref = start; it.raw = raw; it.ext = r.phys(start, size);
                    u64 alloc = raw ? fs.alloc_count(start, size) : 0, clusters = std::max<u64>(1, (size + cs - 1) / cs);
                    it.chance = (int)((s.approx ? 40.0 : 75.0) * (1.0 - (double)alloc / clusters) + 0.5); it.note = s.approx ? "estimated size" : "structure validated";
                    if (sz.incomplete) { it.note = "no index (moov) — use “Repair videos” (needs a good video from the same camera)"; it.chance = std::max(5, it.chance - 30); }
                    if (alloc) it.note += "; " + std::to_string(alloc * 100 / clusters) + "% sobreposto a dados atuais";
                    if (!raw && it.ext.size() > 1) { it.chance = it.chance * 85 / 100; it.note += "; fragmented file: assembled by skipping " + std::to_string(it.ext.size() - 1) + " in-use section(s)"; }
                    out.push_back(std::move(it)); cursor = start + (s.approx ? cs : size); break;
                }
            }
            done += std::min(CH, ex.len - pos); ctl.progress(done, total, "Deep scan: " + std::to_string(counter) + " files");
        }
    }
}

