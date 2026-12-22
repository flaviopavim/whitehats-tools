#pragma once
// Damaged file repair: ZIP (and DOCX/XLSX/APK/JAR...), RAR 4 and 5, JPEG, PNG, GIF, BMP.
// Never changes the original: writes a repaired copy. Each function returns a report of what was saved and what was lost.
#include "core.h"

namespace ff {

struct Report { bool ok = false; std::string kind, summary, err; std::vector<std::string> notes; u64 good = 0, partial = 0, lost = 0; };

// ---- memory mapped file (read only)
struct MapFile {
    HANDLE f = INVALID_HANDLE_VALUE, m = 0; const u8* p = nullptr; u64 n = 0;
    bool open(const std::string& path) {
        f = CreateFileW(wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0); if (f == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz; GetFileSizeEx(f, &sz); n = sz.QuadPart; if (!n) return false; m = CreateFileMappingW(f, 0, PAGE_READONLY, 0, 0, 0); if (!m) return false; p = (const u8*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); return p != nullptr;
    }
    ~MapFile() { if (p) UnmapViewOfFile(p); if (m) CloseHandle(m); if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
};
static void put16(Bytes& b, u32 v) { b += (char)v; b += (char)(v >> 8); }
static void put32(Bytes& b, u32 v) { for (int i = 0; i < 4; i++) b += (char)(v >> (8 * i)); }
static void put64(Bytes& b, u64 v) { for (int i = 0; i < 8; i++) b += (char)(v >> (8 * i)); }
struct Out {   // output file
    FILE* f = nullptr; u64 pos = 0; bool ok = true;
    bool open(const std::string& p) { f = _wfopen(wide(p).c_str(), L"wb"); return f != nullptr; }
    void w(const void* d, size_t n) { if (n && fwrite(d, 1, n, f) != n) ok = false; pos += n; } void w(const Bytes& b) { w(b.data(), b.size()); }
    bool close() { if (f) { fclose(f); f = nullptr; } return ok; }
    ~Out() { if (f) fclose(f); }
};

// ================================================================== inflate (RFC 1951)
struct Huff { short count[16]; short symbol[288]; };
struct Inflater {
    const u8* in; size_t n, pos = 0; u32 bitbuf = 0; int bitcnt = 0; bool eof = false; Bytes* out; size_t maxOut;
    int bits(int need) { u32 val = bitbuf; while (bitcnt < need) { if (pos >= n) { eof = true; return 0; } val |= (u32)in[pos++] << bitcnt; bitcnt += 8; } bitbuf = need >= 32 ? 0 : val >> need; bitcnt -= need; return (int)(val & ((1u << need) - 1)); }
    int decode(const Huff& h) { int code = 0, first = 0, index = 0; for (int len = 1; len <= 15; len++) { code |= bits(1); if (eof) return -1; int count = h.count[len]; if (code - count < first) return h.symbol[index + (code - first)]; index += count; first += count; first <<= 1; code <<= 1; } return -2; }
    static int construct(Huff& h, const short* length, int n) {
        for (int l = 0; l <= 15; l++) h.count[l] = 0; for (int s = 0; s < n; s++) h.count[length[s]]++; if (h.count[0] == n) return 0;
        int left = 1; for (int l = 1; l <= 15; l++) { left <<= 1; left -= h.count[l]; if (left < 0) return left; } short offs[16]; offs[1] = 0; for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h.count[l];
        for (int s = 0; s < n; s++) if (length[s]) h.symbol[offs[length[s]]++] = (short)s; return left;
    }
    int codes(const Huff& lc, const Huff& dc) {
        static const short lens[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0},
            dists[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577}, dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) { int sym = decode(lc); if (sym < 0) return eof ? 1 : 2; if (sym < 256) { out->push_back((char)sym); if (out->size() > maxOut) return 3; continue; } if (sym == 256) return 0; sym -= 257; if (sym >= 29) return 2;
            int len = lens[sym] + bits(lext[sym]); if (eof) return 1; int ds = decode(dc); if (ds < 0) return eof ? 1 : 2; if (ds >= 30) return 2; size_t dist = (size_t)dists[ds] + bits(dext[ds]); if (eof) return 1; if (dist > out->size()) return 2;
            size_t from = out->size() - dist; for (int i = 0; i < len; i++) out->push_back((*out)[from + i]); if (out->size() > maxOut) return 3; }
    }
    int stored() { bitbuf = 0; bitcnt = 0; if (pos + 4 > n) { eof = true; return 1; } u32 len = in[pos] | in[pos + 1] << 8, nl = in[pos + 2] | in[pos + 3] << 8; if (len != (~nl & 0xFFFF)) return 2; pos += 4; size_t av = std::min<size_t>(len, n - pos); out->append((const char*)in + pos, av); pos += av; if (av < len) { eof = true; return 1; } return out->size() > maxOut ? 3 : 0; }
    int fixed() { static Huff lc, dc; static bool init = false; if (!init) { short l[288]; int s = 0; for (; s < 144; s++) l[s] = 8; for (; s < 256; s++) l[s] = 9; for (; s < 280; s++) l[s] = 7; for (; s < 288; s++) l[s] = 8; construct(lc, l, 288); for (s = 0; s < 30; s++) l[s] = 5; construct(dc, l, 30); init = true; } return codes(lc, dc); }
    int dynamic() {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}; short lengths[320]; int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4; if (eof) return 1; if (nlen > 286 || ndist > 30) return 2;
        int i = 0; for (; i < ncode; i++) lengths[order[i]] = (short)bits(3); for (; i < 19; i++) lengths[order[i]] = 0; if (eof) return 1; Huff lc, dc; if (construct(lc, lengths, 19) != 0) return 2;
        i = 0; while (i < nlen + ndist) { int sym = decode(lc); if (sym < 0) return eof ? 1 : 2; if (sym < 16) lengths[i++] = (short)sym; else { int len = 0, rep; if (sym == 16) { if (i == 0) return 2; len = lengths[i - 1]; rep = 3 + bits(2); } else if (sym == 17) rep = 3 + bits(3); else rep = 11 + bits(7); if (eof) return 1; if (i + rep > nlen + ndist) return 2; while (rep--) lengths[i++] = (short)len; } }
        if (lengths[256] == 0) return 2; int e = construct(lc, lengths, nlen); if (e < 0 || (e > 0 && nlen - lc.count[0] != 1)) return 2; e = construct(dc, lengths + nlen, ndist); if (e < 0 || (e > 0 && ndist - dc.count[0] != 1)) return 2; return codes(lc, dc);
    }
    // 0 = complete stream, 1 = input ended (truncated), 2 = corrupted data, 3 = output too large
    int run() { int last; do { last = bits(1); int type = bits(2); if (eof) return 1; int e = type == 0 ? stored() : type == 1 ? fixed() : type == 2 ? dynamic() : 2; if (e) return e; } while (!last); return 0; }
};
static int inflate_raw(const u8* in, size_t n, Bytes& out, size_t& used, size_t maxOut = (size_t)3 << 30) { Inflater f{in, n, 0, 0, 0, false, &out, maxOut}; int r = f.run(); used = f.pos; return r; }
static u32 adler32(const u8* p, size_t n) { u32 a = 1, b = 0; while (n) { size_t k = std::min<size_t>(n, 5552); n -= k; while (k--) { a += *p++; b += a; } a %= 65521; b %= 65521; } return b << 16 | a; }
static Bytes zlib_store(const Bytes& d) {   // zlib without compression ("stored" blocks)
    Bytes o; o += (char)0x78; o += (char)0x01; size_t pos = 0; if (d.empty()) { o += (char)1; put16(o, 0); put16(o, 0xFFFF); }
    while (pos < d.size()) { size_t k = std::min<size_t>(65535, d.size() - pos); o += (char)(pos + k >= d.size() ? 1 : 0); put16(o, (u32)k); put16(o, (u32)(~k & 0xFFFF)); o.append(d, pos, k); pos += k; }
    u32 ad = adler32(U(d), d.size()); for (int i = 3; i >= 0; i--) o += (char)(ad >> (8 * i)); return o;
}

// ================================================================== ZIP
static const u8 SIG_LOC[4] = {'P', 'K', 3, 4}, SIG_CEN[4] = {'P', 'K', 1, 2}, SIG_END[4] = {'P', 'K', 5, 6}, SIG_DD[4] = {'P', 'K', 7, 8};
static u64 find_sig(const u8* p, u64 n, u64 from, const u8* sig) { for (u64 i = from; i + 4 <= n; i++) { const u8* q = (const u8*)memchr(p + i, 'P', n - i - 3 > 0 ? n - i - 3 : 0); if (!q) return n; i = q - p; if (!memcmp(p + i, sig, 4)) return i; } return n; }
struct ZCen { std::string name; u16 flags, method, time, date; u32 crc, csize, usize; u64 off; bool dir; };

static Report zip_repair(const std::string& inPath, const std::string& outPath, Control& ctl) {
    Report R; R.kind = "ZIP"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; u64 n = mf.n; Out out; if (!out.open(outPath)) { R.err = "Could not create the output file."; return R; }
    std::vector<ZCen> cen; u64 pos = find_sig(p, n, 0, SIG_LOC); if (pos >= n) { R.err = "No ZIP (PK) file record was found: the content does not look like a ZIP."; return R; } if (pos) R.notes.push_back("Há " + fmt_size(pos) + " of data before the first file (ignored).");
    auto emit = [&](const std::string& name, u16 flags, u16 method, u16 tm, u16 dt, u32 crc, const u8* data, u64 len, u64 usize, bool dir) {
        ZCen c{name, (u16)(flags & ~8), method, tm, dt, crc, (u32)len, (u32)usize, out.pos, dir}; Bytes h; h.append((const char*)SIG_LOC, 4); put16(h, 20); put16(h, c.flags); put16(h, method); put16(h, tm); put16(h, dt); put32(h, crc); put32(h, (u32)len); put32(h, (u32)usize); put16(h, (u32)name.size()); put16(h, 0); h += name;
        out.w(h); out.w(data, (size_t)len); cen.push_back(c); };
    while (pos + 30 <= n && !ctl.cancel) {
        ctl.progress(pos, n, "Finding and checking files inside the ZIP… " + std::to_string(cen.size()));
        if (memcmp(p + pos, SIG_LOC, 4)) { if (!memcmp(p + pos, SIG_CEN, 4) || !memcmp(p + pos, SIG_END, 4)) break; u64 nx = find_sig(p, n, pos + 1, SIG_LOC); if (nx > pos + 1) R.lost++; pos = nx; continue; }
        const u8* h = p + pos; u16 flags = R16(h + 6), method = R16(h + 8), tm = R16(h + 10), dt = R16(h + 12); u32 crc = R32(h + 14); u64 cs = R32(h + 18), us = R32(h + 22); u32 nl = R16(h + 26), el = R16(h + 28);
        bool okName = nl > 0 && nl <= 1024 && pos + 30 + nl + el <= n; if (okName) for (u32 i = 0; i < nl; i++) if (h[30 + i] < 0x20) okName = false; if (!okName) { pos = find_sig(p, n, pos + 1, SIG_LOC); continue; }
        std::string name((const char*)h + 30, nl); u64 ds = pos + 30 + nl + el;
        if (cs == 0xFFFFFFFFull || us == 0xFFFFFFFFull) { const u8* x = h + 30 + nl; u32 e = 0; while (e + 4 <= el) { u16 id = R16(x + e), sz = R16(x + e + 2); if (id == 1) { u32 q = e + 4; if (us == 0xFFFFFFFFull && q + 8 <= e + 4 + sz) { us = R64(x + q); q += 8; } if (cs == 0xFFFFFFFFull && q + 8 <= e + 4 + sz) cs = R64(x + q); } e += 4 + sz; } }
        bool dir = name.back() == '/', enc = flags & 1, bit3 = flags & 8, known = !bit3 && !(cs == 0 && us > 0);
        if (dir) { emit(name, flags, 0, tm, dt, 0, nullptr, 0, 0, true); pos = ds; R.good++; continue; }
        if (enc) { if (known && ds + cs <= n) { emit(name, flags, method, tm, dt, crc, p + ds, cs, us, false); R.good++; R.notes.push_back(name + ": encrypted — copied without being able to verify"); pos = ds + cs; } else { R.lost++; R.notes.push_back(name + ": encrypted and of unknown size — discarded"); pos = find_sig(p, n, ds, SIG_LOC); } continue; }
        if (method == 0) {
            u64 len, next; if (known) { len = std::min<u64>(us, n - ds); next = ds + us; } else { u64 q = ds; len = 0; next = n; for (;;) { u64 dd = find_sig(p, n, q, SIG_DD); u64 nx = find_sig(p, n, q, SIG_LOC), cn = find_sig(p, n, q, SIG_CEN); if (dd < n && dd + 16 <= n && R32(p + dd + 8) == dd - ds) { len = dd - ds; next = dd + 16; break; } u64 e = std::min(nx, cn); len = e - ds; next = e; break; } }
            u32 c = crc32(p + ds, (size_t)len); bool full = known ? len == us : true; if (!full) { emit(name + ".parcial", flags, 0, tm, dt, c, p + ds, len, len, false); R.partial++; R.notes.push_back(name + ": truncated (" + fmt_size(len) + " of " + fmt_size(us) + ") — saved as .parcial"); }
            else { if (known && c != crc) R.notes.push_back(name + ": the CRC does not match (altered data) — copied anyway"); emit(name, flags, 0, tm, dt, c, p + ds, len, len, false); R.good++; } pos = std::min(next, n); continue; }
        if (method == 8) {
            Bytes od; size_t used = 0; u64 lim = known && ds + cs <= n ? cs : n - ds; int st = inflate_raw(p + ds, (size_t)lim, od, used);
            if (st == 0) { u32 c = crc32(U(od), od.size()); if (known && (c != crc || od.size() != us)) R.notes.push_back(name + ": the header CRC/size does not match — I used the one of the decompressed content"); emit(name, flags, 8, tm, dt, c, p + ds, used, od.size(), false); R.good++; pos = ds + used;
                if (bit3) { if (pos + 16 <= n && !memcmp(p + pos, SIG_DD, 4)) pos += 16; else if (pos + 12 <= n && R32(p + pos) == c) pos += 12; } else if (known && ds + cs <= n && used != cs) pos = ds + cs; continue; }
            if (!od.empty()) { u32 c = crc32(U(od), od.size()); emit(name + ".parcial", flags, 0, tm, dt, c, (const u8*)od.data(), od.size(), od.size(), false); R.partial++; R.notes.push_back(name + (st == 1 ? ": truncated" : ": corrupted data") + " — saved " + fmt_size(od.size()) + " (.parcial)"); }
            else { R.lost++; R.notes.push_back(name + ": nothing could be recovered"); } pos = (known && ds + cs <= n) ? ds + cs : find_sig(p, n, ds, SIG_LOC); continue; }
        R.lost++; R.notes.push_back(name + ": compression method " + std::to_string(method) + " not supported for repair — discarded"); pos = known && ds + cs <= n ? ds + cs : find_sig(p, n, ds, SIG_LOC);
    }
    if (ctl.cancel) { out.close(); DeleteFileW(wide(outPath).c_str()); R.err = "Cancelled."; return R; }
    if (cen.empty()) { out.close(); DeleteFileW(wide(outPath).c_str()); R.err = "Could not recover any file from this ZIP."; return R; }
    if (cen.size() > 65535 || out.pos > 0xFFFFFFF0ull) { out.close(); DeleteFileW(wide(outPath).c_str()); R.err = "The result exceeds 65,535 files or 4 GB (ZIP64 is not supported in this version)."; return R; }
    u64 cstart = out.pos; for (auto& c : cen) { Bytes b; b.append((const char*)SIG_CEN, 4); put16(b, 20); put16(b, 20); put16(b, c.flags); put16(b, c.method); put16(b, c.time); put16(b, c.date); put32(b, c.crc); put32(b, c.csize); put32(b, c.usize); put16(b, (u32)c.name.size()); put16(b, 0); put16(b, 0); put16(b, 0); put16(b, 0); put32(b, c.dir ? 0x10 : 0); put32(b, (u32)c.off); b += c.name; out.w(b); }
    Bytes e; e.append((const char*)SIG_END, 4); put16(e, 0); put16(e, 0); put16(e, (u32)cen.size()); put16(e, (u32)cen.size()); put32(e, (u32)(out.pos - cstart)); put32(e, (u32)cstart); put16(e, 0); out.w(e);
    if (!out.close()) { R.err = "Failed to write the output file (disk full?)."; return R; }
    R.ok = true; R.summary = std::to_string(R.good) + " intact file(s)" + (R.partial ? ", " + std::to_string(R.partial) + " partial" : "") + (R.lost ? ", " + std::to_string(R.lost) + " lost" : ""); return R;
}

// ================================================================== RAR (4.x e 5.x)
static bool rvint(const u8* p, u64 n, u64& pos, u64& v) { v = 0; for (int s = 0; s < 70 && pos < n; s += 7) { u8 b = p[pos++]; v |= (u64)(b & 0x7F) << s; if (!(b & 0x80)) return true; } return false; }
struct RBlk { u64 off = 0, hdr = 0, data = 0; int type = 0; bool ok = false, solid = false, enc = false, cont = false, afterGap = false; std::string name; };
static const u8 RAR4_SIG[7] = {0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x00}, RAR5_SIG[8] = {0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x01, 0x00};
static RBlk rar4_block(const u8* p, u64 n, u64 o) {
    RBlk b; b.off = o; if (o + 7 > n) return b; u32 crc = R16(p + o), flags = R16(p + o + 3), hs = R16(p + o + 5); int ty = p[o + 2]; if (ty < 0x72 || ty > 0x7B || hs < 7 || o + hs > n) return b;
    if ((crc32(p + o + 2, hs - 2) & 0xFFFF) != crc) return b; b.type = ty; b.hdr = hs; if ((flags & 0x8000) || ty == 0x74) { if (hs < 11) return b; b.data = R32(p + o + 7); if (ty == 0x74 && (flags & 0x100) && hs >= 36) b.data |= (u64)R32(p + o + 32) << 32; }
    if (ty == 0x74 && hs >= 32) { u32 nl = R16(p + o + 26); if (32 + nl <= hs) b.name.assign((const char*)p + o + (flags & 0x100 ? 40 : 32), std::min<u32>(nl, hs - (flags & 0x100 ? 40 : 32))); b.solid = flags & 0x10; b.enc = flags & 4; b.cont = flags & 1; }
    if (ty == 0x73) { b.solid = flags & 8; b.enc = flags & 0x80; } b.ok = true; return b;
}
static RBlk rar5_block(const u8* p, u64 n, u64 o) {
    RBlk b; b.off = o; if (o + 8 > n) return b; u32 crc = R32(p + o); u64 q = o + 4, hs; if (!rvint(p, n, q, hs) || hs < 2 || hs > (1 << 21) || q + hs > n) return b; u64 body = q; if (crc32(p + o + 4, (size_t)(q - o - 4 + hs)) != crc) return b;
    u64 ty, fl, x; u64 r = body; if (!rvint(p, n, r, ty) || !rvint(p, n, r, fl)) return b; if ((fl & 1) && !rvint(p, n, r, x)) return b; u64 ds = 0; if ((fl & 2) && !rvint(p, n, r, ds)) return b; if (ty < 1 || ty > 5) return b;
    b.type = (int)ty; b.hdr = q - o + hs; b.data = ds; if (ty == 4) b.enc = true;
    if (ty == 2) { u64 ff, us, at; if (rvint(p, n, r, ff) && rvint(p, n, r, us) && rvint(p, n, r, at)) { if (ff & 2) r += 4; if (ff & 4) r += 4; u64 ci, os, nl; if (rvint(p, n, r, ci) && rvint(p, n, r, os) && rvint(p, n, r, nl) && r + nl <= body + hs) { b.solid = (ci >> 6) & 1; b.name.assign((const char*)p + r, (size_t)nl); } } }
    if (ty == 1) { u64 af; if (rvint(p, n, r, af)) b.solid = (af & 4) != 0; } b.ok = true; return b;
}
static Report rar_repair(const std::string& inPath, const std::string& outPath, Control& ctl) {
    Report R; R.kind = "RAR"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; u64 n = mf.n; u64 start = n; bool v5 = false;
    for (u64 i = 0; i + 8 <= n; i++) { const u8* q = (const u8*)memchr(p + i, 'R', n - i - 7 > 0 ? n - i - 7 : 0); if (!q) break; i = q - p; if (!memcmp(p + i, RAR5_SIG, 8)) { start = i; v5 = true; break; } if (!memcmp(p + i, RAR4_SIG, 7)) { start = i; break; } }
    if (start >= n) { R.err = "RAR signature (Rar!) not found: the file does not look like a RAR."; return R; } if (start) R.notes.push_back("Há " + fmt_size(start) + " of data before the RAR (ignored).");
    auto block = [&](u64 o) { return v5 ? rar5_block(p, n, o) : rar4_block(p, n, o); };
    auto plausible = [&](const RBlk& b) { return v5 ? (b.type == 2 || b.type == 5 || b.type == 3) : (b.type == 0x74 || b.type == 0x7B || b.type == 0x7A); };
    u64 pos = start + (v5 ? 8 : 7); std::vector<RBlk> files; RBlk mainB; bool haveMain = false, mainSolid = false, damaged = false, truncated = false, ended = false; Out out;
    while (pos < n && !ctl.cancel) {
        ctl.progress(pos, n, "Walking through the RAR blocks… " + std::to_string(files.size()) + " file(s)"); RBlk b = block(pos);
        if (!b.ok) { damaged = true; u64 q = pos + 1; bool found = false; for (; q + 8 < n; q++) { if (!v5 && p[q + 2] != 0x74 && p[q + 2] != 0x7B) continue; RBlk c = block(q); if (c.ok && plausible(c)) { found = true; break; } } if (!found) break; R.notes.push_back("Damaged stretch of " + fmt_size(q - pos) + " at offset " + std::to_string(pos) + " — resumed at the next valid block."); pos = q; continue; }
        if (b.enc && (b.type == (v5 ? 4 : 0x73))) { R.err = "This RAR's headers are encrypted: it cannot be repaired without the password."; return R; }
        if (b.type == (v5 ? 1 : 0x73)) { if (!haveMain) { mainB = b; haveMain = true; mainSolid = b.solid; } }
        else if (b.type == (v5 ? 2 : 0x74)) { if (b.off + b.hdr + b.data > n) { truncated = true; R.lost++; R.notes.push_back((b.name.empty() ? "last file" : b.name) + ": the data ends early (truncated) — removed from the result"); pos = n; break; } b.afterGap = damaged; files.push_back(b); }
        else if (b.type == (v5 ? 5 : 0x7B)) { ended = true; pos = b.off + b.hdr; if (!v5 || true) break; }
        pos = b.off + b.hdr + b.data;
    }
    if (ctl.cancel) { R.err = "Cancelled."; return R; } (void)ended;
    if (files.empty()) { R.err = "No complete file could be recovered from this RAR."; return R; }
    if (!out.open(outPath)) { R.err = "Could not create the output file."; return R; }
    if (v5) out.w(RAR5_SIG, 8); else out.w(RAR4_SIG, 7);
    if (haveMain) out.w(p + mainB.off, (size_t)mainB.hdr);
    else if (v5) { u8 body[3] = {1, 0, 0}; Bytes h; h += (char)3; h.append((const char*)body, 3); u32 c = crc32(U(h), h.size()); Bytes o; put32(o, c); o += h; out.w(o); }
    else { u8 m[13] = {0, 0, 0x73, 0, 0, 13, 0, 0, 0, 0, 0, 0, 0}; u32 c = crc32(m + 2, 11) & 0xFFFF; m[0] = (u8)c; m[1] = (u8)(c >> 8); out.w(m, 13); }
    // solid: a lost block drags down the ones depending on it (independent files after the bad part are recovered)
    u64 kept = 0;
    for (auto& f : files) { if (f.afterGap && (mainSolid || f.solid)) { R.lost++; R.notes.push_back((f.name.empty() ? "file" : f.name) + ": depends on lost blocks (solid archive) — not recoverable"); continue; }
        out.w(p + f.off, (size_t)(f.hdr + f.data)); kept++; R.good++; }
    (void)truncated;
    if (v5) { u8 e[8] = {0x1D, 0x77, 0x56, 0x51, 0x03, 0x05, 0x04, 0x00}; out.w(e, 8); } else { u8 e[7] = {0xC4, 0x3D, 0x7B, 0x00, 0x40, 0x07, 0x00}; out.w(e, 7); }
    if (!out.close()) { R.err = "Failed to write the output file."; return R; } if (!kept) { DeleteFileW(wide(outPath).c_str()); R.err = "No file remained usable."; return R; }
    R.ok = true; R.summary = std::to_string(R.good) + " intact file(s) reused" + (R.lost ? ", " + std::to_string(R.lost) + " lost" : "") + ". Comments and the recovery record were discarded."; return R;
}

// ================================================================== JPEG
struct JpegInfo { bool ok = false; int w = 0, h = 0, comps = 0; bool hasDHT = false, hasDQT = false, eoi = false, progressive = false; u64 start = 0, scanStart = 0; };
static JpegInfo jpeg_inspect(const u8* p, u64 n) {
    JpegInfo J; u64 s = 0; for (; s + 3 < n; s++) if (p[s] == 0xFF && p[s + 1] == 0xD8 && p[s + 2] == 0xFF) break; if (s + 3 >= n) return J; J.start = s; u64 i = s + 2;
    while (i + 4 <= n) { if (p[i] != 0xFF) return J; u8 m = p[i + 1]; if (m == 0xFF) { i++; continue; } if (m == 0xD9) { J.eoi = true; break; } u32 len = p[i + 2] << 8 | p[i + 3]; if (len < 2 || i + 2 + len > n) return J;
        if (m == 0xDB) J.hasDQT = true; if (m == 0xC4) J.hasDHT = true; if ((m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xCF && m != 0xC8 && m != 0xCC)) { if (len >= 8) { J.h = p[i + 5] << 8 | p[i + 6]; J.w = p[i + 7] << 8 | p[i + 8]; J.comps = p[i + 9]; J.progressive = (m == 0xC2); } }
        if (m == 0xDA) { J.scanStart = i + 2 + len; J.ok = J.w > 0 && J.h > 0; return J; } i += 2 + len; }
    return J;
}
// Fixes: junk before SOI, unstuffed 0xFF inside the scan, missing EOI, junk after EOI. With a reference (same camera), rebuilds a broken header.
static Report jpeg_repair(const std::string& inPath, const std::string& outPath, const std::string& refPath = "") {
    Report R; R.kind = "JPEG"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; u64 n = mf.n; JpegInfo J = jpeg_inspect(p, n); Bytes head; u64 scan = 0; JpegInfo D; MapFile rf;
    if (J.ok) { head.assign((const char*)p + J.start, (size_t)(J.scanStart - J.start)); scan = J.scanStart; if (J.start) R.notes.push_back("Removed " + fmt_size(J.start) + " of junk before the start of the image."); }
    else { if (refPath.empty()) { R.err = "The image header is damaged. Provide a good photo from the SAME camera (same resolution/settings) as a reference to rebuild the header."; return R; }
        if (!rf.open(refPath)) { R.err = "Could not open the reference."; return R; } D = jpeg_inspect(rf.p, rf.n); if (!D.ok) { R.err = "The reference is not a valid JPEG either."; return R; }
        u64 sos = n; for (u64 i = 0; i + 4 < n; i++) if (p[i] == 0xFF && p[i + 1] == 0xDA && p[i + 2] == 0 && (p[i + 3] == 12 || p[i + 3] == 8)) { sos = i; break; }
        if (sos >= n) { R.err = "I could not find the start of the image data (SOS marker) in the damaged file."; return R; } u32 len = p[sos + 2] << 8 | p[sos + 3]; scan = sos + 2 + len; head.assign((const char*)rf.p + D.start, (size_t)(D.scanStart - D.start));
        R.notes.push_back("Header rebuilt from the reference (" + std::to_string(D.w) + "×" + std::to_string(D.h) + ") — if the colors/size come out wrong, the reference is not from the same camera."); J = D; }
    Bytes body; body.reserve((size_t)(n - scan) + 16); u64 i = scan; u64 stray = 0; bool eoi = false;
    while (i < n) { u8 c = p[i]; if (c != 0xFF) { body += (char)c; i++; continue; } if (i + 1 >= n) { i++; break; } u8 m = p[i + 1];
        if (m == 0x00 || (m >= 0xD0 && m <= 0xD7)) { body += (char)c; body += (char)m; i += 2; continue; } if (m == 0xFF) { i++; continue; }
        if (m == 0xD9) { eoi = true; i += 2; break; }
        if (m == 0xDA || m == 0xC4 || m == 0xDD || m == 0xDB || m == 0xFE || (m >= 0xE0 && m <= 0xEF)) { if (i + 4 <= n) { u32 len = p[i + 2] << 8 | p[i + 3]; if (len >= 2 && i + 2 + len <= n) { body.append((const char*)p + i, 2 + len); i += 2 + len; continue; } } }
        body += (char)0xFF; body += (char)0x00; stray++; i += 1; }   // stray 0xFF in the middle of the data: needs stuffing
    if (stray) R.notes.push_back("Fixed " + std::to_string(stray) + " stray 0xFF byte(s) in the image data."); if (!eoi) R.notes.push_back("The end marker (EOI) was missing — truncated file; I added it. The last part of the image may look gray/repeated."); else if (i < n) R.notes.push_back("Discarded " + fmt_size(n - i) + " after the end of the image.");
    Out o; if (!o.open(outPath)) { R.err = "Could not create the output file."; return R; } o.w(head); o.w(body); static const u8 e[2] = {0xFF, 0xD9}; o.w(e, 2); if (!o.close()) { R.err = "Write failed."; return R; }
    R.ok = true; R.good = 1; R.summary = std::to_string(J.w) + "×" + std::to_string(J.h) + (J.progressive ? " progressive" : "") + " · " + fmt_size(body.size()) + " of image data" + (eoi ? "" : " (truncated)"); return R;
}
// JPEG thumbnail embedded in EXIF (when the main image cannot be fixed)
static Report jpeg_thumbnail(const std::string& inPath, const std::string& outPath) {
    Report R; R.kind = "JPEG"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; u64 n = mf.n; u64 i = 0; for (; i + 12 < n && i < (1 << 20); i++) if (!memcmp(p + i, "Exif\0\0", 6)) break;
    if (i + 12 >= n || i >= (1 << 20)) { R.err = "This file has no EXIF."; return R; } const u8* t = p + i + 6; u64 tn = n - (i + 6); bool le = t[0] == 'I'; auto r16 = [&](u64 o) -> u32 { if (o + 2 > tn) return 0; return le ? t[o] | t[o + 1] << 8 : t[o] << 8 | t[o + 1]; }; auto r32 = [&](u64 o) -> u32 { if (o + 4 > tn) return 0; return le ? R32(t + o) : B32(t + o); };
    u64 ifd0 = r32(4); if (!ifd0 || ifd0 + 2 > tn) { R.err = "Unreadable EXIF."; return R; } u32 cnt = r16(ifd0); u64 ifd1 = r32(ifd0 + 2 + 12ull * cnt); if (!ifd1 || ifd1 + 2 > tn) { R.err = "There is no embedded thumbnail."; return R; } u32 c1 = r16(ifd1); u32 off = 0, len = 0;
    for (u32 k = 0; k < c1 && k < 64; k++) { u64 e = ifd1 + 2 + 12ull * k; u32 tag = r16(e); if (tag == 0x201) off = r32(e + 8); if (tag == 0x202) len = r32(e + 8); } if (!off || !len || off + (u64)len > tn || t[off] != 0xFF || t[off + 1] != 0xD8) { R.err = "There is no usable embedded thumbnail."; return R; }
    Out o; if (!o.open(outPath)) { R.err = "Could not create the output."; return R; } o.w(t + off, len); o.close(); R.ok = true; R.good = 1; R.summary = "Thumbnail of " + fmt_size(len) + " extracted (low resolution, but it is the photo)."; return R;
}

// ================================================================== PNG
static bool png_type_ok(const u8* t) { for (int i = 0; i < 4; i++) if (!isalpha(t[i])) return false; return true; }
static Report png_repair(const std::string& inPath, const std::string& outPath) {
    Report R; R.kind = "PNG"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; u64 n = mf.n; static const u8 SIG[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    u64 pos = 0; for (; pos + 8 <= n; pos++) if (!memcmp(p + pos, SIG, 8)) break; if (pos + 8 > n) { // damaged signature (e.g. line ending conversion)? look for IHDR
        u64 q = 0; for (; q + 4 <= n; q++) if (!memcmp(p + q, "IHDR", 4)) break; if (q + 4 > n || q < 4) { R.err = "Not a PNG (signature and IHDR missing)."; return R; } R.notes.push_back("The PNG signature was damaged — I restored it."); pos = q - 4; } else pos += 8;
    struct Ch { std::string type; Bytes data; }; std::vector<Ch> pre, post; Bytes idat; int w = 0, h = 0, depth = 8, ctype = 2, interlace = 0; bool gotIHDR = false, truncated = false; u32 badCrc = 0;
    while (pos + 12 <= n) { u32 len = B32(p + pos); const u8* t = p + pos + 4; bool known = png_type_ok(t); if (!known || (u64)len + 12 > n - pos) { if (known && (u64)len + 12 > n - pos) { // truncated: save what there is
                if (!memcmp(t, "IDAT", 4)) { idat.append((const char*)p + pos + 8, (size_t)(n - pos - 8)); truncated = true; } break; }
            u64 q = pos + 1; for (; q + 12 <= n; q++) if (png_type_ok(p + q + 4) && (!memcmp(p + q + 4, "IDAT", 4) || !memcmp(p + q + 4, "IEND", 4) || !memcmp(p + q + 4, "IHDR", 4) || !memcmp(p + q + 4, "PLTE", 4))) { u32 l2 = B32(p + q); if ((u64)l2 + 12 <= n - q && crc32(p + q + 4, l2 + 4) == B32(p + q + 8 + l2)) break; }
            if (q + 12 > n) break; R.notes.push_back("Unreadable block at " + std::to_string(pos) + " — resumed at " + std::to_string(q) + "."); R.lost++; pos = q; continue; }
        std::string ty((const char*)t, 4); const u8* d = p + pos + 8; u32 crc = B32(p + pos + 8 + len); if (crc32(t, len + 4) != crc) { badCrc++; }
        if (ty == "IHDR" && len == 13) { w = (int)B32(d); h = (int)B32(d + 4); depth = d[8]; ctype = d[9]; interlace = d[12]; gotIHDR = true; pre.push_back({ty, Bytes((const char*)d, len)}); }
        else if (ty == "IDAT") idat.append((const char*)d, len); else if (ty == "IEND") break; else (idat.empty() ? pre : post).push_back({ty, Bytes((const char*)d, len)});
        pos += 12 + len; }
    if (!gotIHDR) { R.err = "The PNG header (IHDR) is missing or unreadable; the image size cannot be known."; return R; } if (w <= 0 || h <= 0 || w > 100000 || h > 100000) { R.err = "Invalid dimensions in the IHDR."; return R; }
    if (badCrc) R.notes.push_back(std::to_string(badCrc) + " block(s) with a wrong CRC — CRCs recomputed."); if (truncated) R.notes.push_back("The file ends in the middle of the image data."); if (idat.empty()) { R.err = "The PNG has no image data (IDAT)."; return R; }
    int chans = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4; u64 rowBytes = 1 + ((u64)w * chans * depth + 7) / 8; Bytes raw; size_t used = 0; int st = idat.size() > 2 ? inflate_raw(U(idat) + 2, idat.size() - 2, raw, used, (size_t)(rowBytes * (u64)h + 64)) : 1;
    u64 rows = raw.size() / rowBytes; bool complete = st == 0 && rows >= (u64)h; if (!complete && interlace) R.notes.push_back("Damaged interlaced PNG: the data cannot be rebuilt; only the chunks were fixed.");
    Bytes newIdat; if (complete || interlace) newIdat = idat; else { raw.resize((size_t)(rowBytes * (u64)h), 0); for (u64 r = rows; r < (u64)h; r++) raw[(size_t)(r * rowBytes)] = 0; newIdat = zlib_store(raw);
        R.notes.push_back("Recovered " + std::to_string(rows) + " of " + std::to_string(h) + " rows (" + std::to_string(h ? 100 * rows / h : 0) + "%); the rest became black/transparent."); R.partial = 1; }
    Out o; if (!o.open(outPath)) { R.err = "Could not create the output."; return R; } o.w(SIG, 8);
    auto chunk = [&](const std::string& ty, const Bytes& d) { Bytes b; for (int i = 3; i >= 0; i--) b += (char)(d.size() >> (8 * i)); b += ty; b += d; u32 c = crc32(U(b) + 4, b.size() - 4); for (int i = 3; i >= 0; i--) b += (char)(c >> (8 * i)); o.w(b); };
    for (auto& c : pre) chunk(c.type, c.data); chunk("IDAT", newIdat); for (auto& c : post) if (c.type != "IDAT") chunk(c.type, c.data); chunk("IEND", Bytes());
    if (!o.close()) { R.err = "Write failed."; return R; } R.ok = true; if (!R.partial) R.good = 1; R.summary = std::to_string(w) + "×" + std::to_string(h) + (complete ? " · complete image" : " · partial image"); return R;
}
// ================================================================== GIF e BMP (consertos simples)
static Report gif_repair(const std::string& inPath, const std::string& outPath) {
    Report R; R.kind = "GIF"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } if (mf.n < 14 || memcmp(mf.p, "GIF8", 4)) { R.err = "Not a GIF (GIF8 header missing)."; return R; }
    Out o; if (!o.open(outPath)) { R.err = "Could not create the output."; return R; } u64 n = mf.n; while (n > 0 && mf.p[n - 1] == 0) n--; bool tr = n && mf.p[n - 1] == 0x3B; o.w(mf.p, (size_t)(tr ? n : mf.n)); if (!tr) { u8 z = 0x3B; o.w(&z, 1); R.notes.push_back("The GIF terminator (;) was missing — I added it; the final frames may be incomplete."); } o.close();
    R.ok = true; R.good = 1; R.summary = "GIF " + std::to_string(R16(mf.p + 6)) + "×" + std::to_string(R16(mf.p + 8)); return R;
}
static Report bmp_repair(const std::string& inPath, const std::string& outPath) {
    Report R; R.kind = "BMP"; MapFile mf; if (!mf.open(inPath)) { R.err = "Could not open the file."; return R; } const u8* p = mf.p; if (mf.n < 54 || p[0] != 'B' || p[1] != 'M') { R.err = "Not a BMP (BM header missing)."; return R; }
    i64 w = (i64)(int)R32(p + 18), h = (i64)(int)R32(p + 22); u32 bpp = R16(p + 28), off = R32(p + 10); if (w <= 0 || h == 0 || w > 100000 || std::llabs(h) > 100000 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) { R.err = "Invalid dimensions or depth in the header."; return R; }
    u64 stride = ((u64)w * bpp + 31) / 32 * 4, need = stride * (u64)std::llabs(h); u32 hdr = R32(p + 14); if (off < 14 + hdr || off > mf.n) { off = 14 + hdr + (bpp <= 8 ? (R32(p + 46) ? R32(p + 46) : (1u << bpp)) * 4 : 0); R.notes.push_back("The pixel offset was wrong — recalculated."); }
    Bytes d((const char*)p, (size_t)std::min<u64>(mf.n, off + need)); if (d.size() < off + need) { u64 rows = (d.size() > off ? d.size() - off : 0) / stride; R.notes.push_back("Cut-off data: " + std::to_string(rows) + " of " + std::to_string(std::llabs(h)) + " rows existed; the rest became black."); R.partial = 1; d.resize((size_t)(off + need), 0); }
    u32 fs = (u32)d.size(); memcpy(&d[2], &fs, 4); memcpy(&d[10], &off, 4); Out o; if (!o.open(outPath)) { R.err = "Could not create the output."; return R; } o.w(d); o.close(); R.ok = true; if (!R.partial) R.good = 1; R.summary = std::to_string(w) + "×" + std::to_string(std::llabs(h)) + " · " + std::to_string(bpp) + " bits"; return R;
}

// ---- detection by content
static std::string detect(const std::string& path) {
    FILE* f = _wfopen(wide(path).c_str(), L"rb"); if (!f) return ""; u8 b[16] = {}; size_t k = fread(b, 1, 16, f); fclose(f); if (k < 4) return "";
    if (!memcmp(b, "PK", 2)) return "zip"; if (!memcmp(b, "Rar!", 4)) return "rar"; if (b[0] == 0xFF && b[1] == 0xD8) return "jpeg"; if (b[0] == 0x89 && !memcmp(b + 1, "PNG", 3)) return "png"; if (!memcmp(b, "GIF8", 4)) return "gif"; if (b[0] == 'B' && b[1] == 'M') return "bmp";
    std::string e = lower(fsys::u8path(path).extension().string()); if (e == ".zip" || e == ".docx" || e == ".xlsx" || e == ".pptx" || e == ".odt" || e == ".jar" || e == ".apk" || e == ".epub") return "zip"; if (e == ".rar") return "rar"; if (e == ".jpg" || e == ".jpeg") return "jpeg"; if (e == ".png") return "png"; if (e == ".gif") return "gif"; if (e == ".bmp") return "bmp";
    if (e == ".iso" || e == ".img" || e == ".bin" || e == ".dd" || e == ".raw") return "image"; return "";
}
}  // namespace ff
