#pragma once
// Reparo de MP4/MOV sem "moov" (estilo untrunc): usa um vídeo BOM da mesma câmera/celular como referência
// (codec, resolução, timescale) e reconstrói a tabela de amostras percorrendo o mdat do arquivo danificado.
// Suporta vídeo H.264 (avc1/avc3) e H.265 (hvc1/hev1) com NALs em formato AVCC/HVCC. Áudio é descartado.
#include "core.h"
#include <array>
namespace mf {

struct Rd {   // leitor com janela sobre um arquivo grande
    FILE* f = nullptr; u64 size = 0, wb = 0; Bytes w;
    bool open(const std::string& p) { f = _wfopen(fsys::u8path(p).c_str(), L"rb"); if (!f) return false; _fseeki64(f, 0, SEEK_END); size = (u64)_ftelli64(f); return true; }
    ~Rd() { if (f) fclose(f); }
    bool get(u64 p, void* dst, size_t n) {
        if (p + n > size) return false;
        if (!(p >= wb && p + n <= wb + w.size())) { size_t want = (size_t)std::min<u64>(8 * MB, size - p); w.resize(want); _fseeki64(f, (long long)p, SEEK_SET); size_t g = fread(&w[0], 1, want, f); w.resize(g); wb = p; if (p + n > wb + w.size()) return false; }
        memcpy(dst, w.data() + (p - wb), n); return true;
    }
    Bytes read(u64 p, u64 n) { Bytes b; if (p >= size) return b; n = std::min(n, size - p); b.resize((size_t)n); _fseeki64(f, (long long)p, SEEK_SET); size_t g = fread(&b[0], 1, (size_t)n, f); b.resize(g); return b; }
};
struct Box { u64 off = 0, size = 0, hdr = 8; u32 type = 0; };
static u32 fcc(const char* s) { return ((u8)s[0] << 24) | ((u8)s[1] << 16) | ((u8)s[2] << 8) | (u8)s[3]; }
static bool next_box(Rd& r, u64 pos, u64 end, Box& b) {
    u8 h[16]; if (pos + 8 > end || !r.get(pos, h, 8)) return false; u64 sz = B32(h); b.type = B32(h + 4); b.off = pos; b.hdr = 8;
    if (sz == 1) { if (!r.get(pos, h, 16)) return false; sz = ((u64)B32(h + 8) << 32) | B32(h + 12); b.hdr = 16; } else if (sz == 0) sz = end - pos;
    if (sz < b.hdr) return false; b.size = sz; return true;
}
// caixas dentro de um Bytes (moov carregado em memória)
struct Mem {
    const Bytes& d; explicit Mem(const Bytes& x) : d(x) {}
    bool find(u64 s, u64 e, const char* t, u64& cs, u64& ce, u64* bs = nullptr) const {
        for (u64 p = s; p + 8 <= e;) { u64 sz = B32(U(d) + p); u32 ty = B32(U(d) + p + 4); u64 h = 8; if (sz == 1 && p + 16 <= e) { sz = ((u64)B32(U(d) + p + 8) << 32) | B32(U(d) + p + 12); h = 16; } else if (!sz) sz = e - p; if (sz < h || p + sz > e) return false;
            if (ty == fcc(t)) { cs = p + h; ce = p + sz; if (bs) *bs = p; return true; } p += sz; }
        return false;
    }
};
struct Ref {
    bool ok = false; std::string err; Bytes hdlr, vmhd, dinf, stsd; u32 timescale = 0, delta = 0; Bytes matrix, wh; Bytes lang; int lenSize = 4; bool hevc = false; u32 w = 0, h = 0;
};
static Ref read_reference(const std::string& path) {
    Ref R; Rd f; if (!f.open(path)) { R.err = "não foi possível abrir o arquivo de referência"; return R; }
    Box b; bool got = false; for (u64 pos = 0; next_box(f, pos, f.size, b); pos += b.size) if (b.type == fcc("moov")) { got = true; break; }
    if (!got) { R.err = "a referência não tem moov (precisa ser um vídeo que abre normalmente)"; return R; }
    Bytes mv = f.read(b.off + b.hdr, b.size - b.hdr); Mem m(mv); u64 s, e, a, c;
    u64 ts = 0, te = 0, pos = 0; bool video = false;
    for (pos = 0; pos + 8 <= mv.size();) {   // percorre os trak
        u64 sz = B32(U(mv) + pos); u32 ty = B32(U(mv) + pos + 4); if (sz < 8 || pos + sz > mv.size()) break;
        if (ty == fcc("trak")) { ts = pos + 8; te = pos + sz; u64 ms, me; if (m.find(ts, te, "mdia", ms, me) && m.find(ms, me, "hdlr", a, c) && c - a >= 12 && !memcmp(mv.data() + a + 8, "vide", 4)) { video = true; break; } }
        pos += sz;
    }
    if (!video) { R.err = "a referência não tem trilha de vídeo"; return R; }
    u64 ms, me, ns, ne, bs;
    if (!m.find(ts, te, "tkhd", s, e)) { R.err = "tkhd ausente"; return R; }
    { u8 ver = (u8)mv[s]; size_t mo = ver ? 52 : 40, wo = ver ? 88 : 76; if (s + wo + 8 > e) { R.err = "tkhd inválido"; return R; } R.matrix = mv.substr(s + mo, 36); R.wh = mv.substr(s + wo, 8); R.w = B32(U(mv) + s + wo) >> 16; R.h = B32(U(mv) + s + wo + 4) >> 16; }
    m.find(ts, te, "mdia", ms, me);
    if (!m.find(ms, me, "mdhd", s, e)) { R.err = "mdhd ausente"; return R; }
    { u8 ver = (u8)mv[s]; size_t to = ver ? 20 : 12, lo = ver ? 32 : 20; if (s + lo + 2 > e) { R.err = "mdhd inválido"; return R; } R.timescale = B32(U(mv) + s + to); R.lang = mv.substr(s + lo, 2); }
    if (!m.find(ms, me, "hdlr", s, e, &bs)) { R.err = "hdlr ausente"; return R; } R.hdlr = mv.substr(bs, e - bs);
    if (!m.find(ms, me, "minf", ns, ne)) { R.err = "minf ausente"; return R; }
    if (!m.find(ns, ne, "vmhd", s, e, &bs)) { R.err = "vmhd ausente"; return R; } R.vmhd = mv.substr(bs, e - bs);
    if (!m.find(ns, ne, "dinf", s, e, &bs)) { R.err = "dinf ausente"; return R; } R.dinf = mv.substr(bs, e - bs);
    u64 ss, se; if (!m.find(ns, ne, "stbl", ss, se)) { R.err = "stbl ausente"; return R; }
    if (!m.find(ss, se, "stsd", s, e, &bs)) { R.err = "stsd ausente"; return R; } R.stsd = mv.substr(bs, e - bs);
    { auto at = [&](const char* t) { return R.stsd.find(t); }; size_t p = at("avcC"); if (p != std::string::npos && p + 9 <= R.stsd.size()) { R.lenSize = ((u8)R.stsd[p + 4 + 4] & 3) + 1; }
      else { p = at("hvcC"); if (p != std::string::npos && p + 4 + 22 <= R.stsd.size()) { R.hevc = true; R.lenSize = ((u8)R.stsd[p + 4 + 21] & 3) + 1; } else { R.err = "codec não suportado (só H.264 e H.265)"; return R; } } }
    if (!m.find(ss, se, "stts", s, e) || e - s < 16 || B32(U(mv) + s + 4) < 1) { R.err = "stts ausente"; return R; }
    { u32 cnt = B32(U(mv) + s + 4); u32 best = 0, bc = 0; for (u32 i = 0; i < cnt && s + 8 + 8 * (i + 1) <= e; i++) { u32 n = B32(U(mv) + s + 8 + 8 * i), d = B32(U(mv) + s + 12 + 8 * i); if (n > bc) { bc = n; best = d; } } R.delta = best; }
    if (!R.delta || !R.timescale) { R.err = "temporização inválida na referência"; return R; }
    R.ok = true; return R;
}

struct WB {   // escritor big-endian
    Bytes b;
    void u8(u32 v) { b += (char)v; } void u16(u32 v) { u8(v >> 8); u8(v); } void u32_(u32 v) { u16(v >> 16); u16(v); } void u64_(u64 v) { u32_((u32)(v >> 32)); u32_((u32)v); }
    void raw(const Bytes& x) { b += x; } void fcc_(const char* t) { b.append(t, 4); } void zeros(size_t n) { b.append(n, '\0'); }
    size_t begin(const char* t) { size_t p = b.size(); u32_(0); fcc_(t); return p; }
    void end(size_t p) { u32 sz = (u32)(b.size() - p); for (int i = 0; i < 4; i++) b[p + i] = (char)(sz >> (24 - 8 * i)); }
};
struct Sample { u64 off, size; bool key; };
static std::array<u32, 9> idm2() { return {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000}; }
struct NalInfo { bool ok = false; bool vcl = false, first = false, idr = false, suffix = false; };
static NalInfo classify(Rd& r, u64 p, int ls, u64 len, bool hevc) {
    NalInfo n; u8 h[3] = {0, 0, 0}; r.get(p + ls, h, (size_t)std::min<u64>(len, hevc ? 3 : 2));
    if (!hevc) { if (h[0] & 0x80) return n; int t = h[0] & 31, ref = (h[0] >> 5) & 3; if (!(t == 1 || t == 5 || t == 6 || t == 7 || t == 8 || t == 9)) return n; if ((t == 5 || t == 7 || t == 8) && !ref) return n; if ((t == 6 || t == 9) && ref) return n;
        if (t == 9 && len > 4) return n; n.ok = true; n.vcl = t == 1 || t == 5; n.idr = t == 5; n.first = n.vcl && len >= 2 && (h[1] & 0x80); }
    else { if (h[0] & 0x80) return n; int t = (h[0] >> 1) & 63, layer = ((h[0] & 1) << 5) | (h[1] >> 3), tid = h[1] & 7; if (layer || !tid) return n; if (!((t <= 9) || (t >= 16 && t <= 21) || t == 32 || t == 33 || t == 34 || t == 35 || t == 39 || t == 40)) return n;
        n.ok = true; n.vcl = t < 32; n.idr = t >= 16 && t <= 21; n.suffix = t == 40; n.first = n.vcl && len >= 3 && (h[2] & 0x80); }
    return n;
}
static bool nal_at(Rd& r, u64 p, u64 end, int ls, bool hevc, u64& len, NalInfo& ni) {
    u8 b[4]; if (p + ls > end || !r.get(p, b, ls)) return false; len = 0; for (int i = 0; i < ls; i++) len = (len << 8) | b[i];
    if (!len || len > 32 * MB || p + ls + len > end) return false; ni = classify(r, p, ls, len, hevc); return ni.ok;
}
static bool chain_ok(Rd& r, u64 p, u64 end, int ls, bool hevc) {
    u64 len; NalInfo ni; if (!nal_at(r, p, end, ls, hevc, len, ni)) return false; u64 q = p + ls + len; if (q == end) return true;
    u64 l2; NalInfo n2; if (!nal_at(r, q, end, ls, hevc, l2, n2)) return false; q += ls + l2; if (q == end) return true; return nal_at(r, q, end, ls, hevc, l2, n2);
}
struct Gap { u64 off, end; };
static std::vector<Sample> find_samples(Rd& r, u64 ps, u64 pe, int ls, bool hevc, Control& ctl, u64& skipped, std::vector<Gap>* gaps = nullptr) {
    std::vector<Sample> out; u64 pos = ps; bool has = false, key = false; u64 cstart = 0; i64 pend = -1; skipped = 0; u64 tick = 0;
    auto close = [&](u64 end) { if (has && end > cstart) out.push_back({cstart, end - cstart, key}); has = false; key = false; };
    while (pos < pe && !ctl.cancel) {
        u64 len; NalInfo ni;
        if (!nal_at(r, pos, pe, ls, hevc, len, ni)) {   // dados que não são vídeo (áudio, lixo, ou arquivo cortado): fecha e ressincroniza
            u64 gs = pend >= 0 ? (u64)pend : pos; close(gs); pend = -1; u64 q = pos + 1; bool found = false;
            for (; q + ls + 8 < pe; q++) { if (chain_ok(r, q, pe, ls, hevc)) { u64 l2; NalInfo n2; nal_at(r, q, pe, ls, hevc, l2, n2); if (n2.vcl ? n2.first : true) { found = true; break; } } if (((q - pos) & 0xFFFFF) == 0 && ctl.cancel) break; }
            if (!found) { skipped += pe - pos; if (gaps) gaps->push_back({gs, pe}); break; } skipped += q - pos; if (gaps) gaps->push_back({gs, q}); pos = q; continue;
        }
        if (ni.vcl) {
            if (has && ni.first) { close(pend >= 0 ? (u64)pend : pos); }
            if (!has) { cstart = pend >= 0 ? (u64)pend : pos; has = true; key = false; } pend = -1; if (ni.idr) key = true;
        } else if (!(ni.suffix && has)) { if (pend < 0) pend = (i64)pos; }
        pos += ls + len;
        if ((++tick & 0xFFF) == 0) ctl.progress(pos - ps, pe - ps, "Procurando quadros de vídeo: " + std::to_string(out.size()));
    }
    close(pend >= 0 ? (u64)pend : pos); return out;
}


// ---- áudio
struct ARef { bool present = false, splittable = false; Bytes hdlr, smhd, dinf, stsd, lang; u32 timescale = 0, delta = 1024, constSize = 0, minSize = 0; u64 mask = 0, val = 0; std::string err; };
static ARef read_audio_reference(const std::string& path) {
    ARef A; Rd f; if (!f.open(path)) return A; Box b; bool got = false; for (u64 pos = 0; next_box(f, pos, f.size, b); pos += b.size) if (b.type == fcc("moov")) { got = true; break; } if (!got) return A;
    Bytes mv = f.read(b.off + b.hdr, b.size - b.hdr); Mem m(mv); u64 ts = 0, te = 0, a, c; bool snd = false;
    for (u64 pos = 0; pos + 8 <= mv.size();) { u64 sz = B32(U(mv) + pos); u32 ty = B32(U(mv) + pos + 4); if (sz < 8 || pos + sz > mv.size()) break;
        if (ty == fcc("trak")) { ts = pos + 8; te = pos + sz; u64 ms, me; if (m.find(ts, te, "mdia", ms, me) && m.find(ms, me, "hdlr", a, c) && c - a >= 12 && !memcmp(mv.data() + a + 8, "soun", 4)) { snd = true; break; } } pos += sz; }
    if (!snd) return A;
    u64 ms, me, ns, ne, ss, se, s0, e0, bs; m.find(ts, te, "mdia", ms, me);
    if (!m.find(ms, me, "mdhd", s0, e0)) return A; { u8 ver = (u8)mv[s0]; size_t to = ver ? 20 : 12, lo = ver ? 32 : 20; if (s0 + lo + 2 > e0) return A; A.timescale = B32(U(mv) + s0 + to); A.lang = mv.substr(s0 + lo, 2); }
    if (!m.find(ms, me, "hdlr", s0, e0, &bs)) return A; A.hdlr = mv.substr(bs, e0 - bs);
    if (!m.find(ms, me, "minf", ns, ne)) return A;
    if (m.find(ns, ne, "smhd", s0, e0, &bs)) A.smhd = mv.substr(bs, e0 - bs); else { WB w; size_t p = w.begin("smhd"); w.u32_(0); w.u32_(0); w.end(p); A.smhd = w.b; }
    if (!m.find(ns, ne, "dinf", s0, e0, &bs)) return A; A.dinf = mv.substr(bs, e0 - bs);
    if (!m.find(ns, ne, "stbl", ss, se) || !m.find(ss, se, "stsd", s0, e0, &bs)) return A; A.stsd = mv.substr(bs, e0 - bs);
    if (m.find(ss, se, "stts", s0, e0) && e0 - s0 >= 16) { u32 cnt = B32(U(mv) + s0 + 4), best = 1024, bc = 0; for (u32 i = 0; i < cnt && s0 + 8 + 8 * (i + 1) <= e0; i++) { u32 n = B32(U(mv) + s0 + 8 + 8 * i), d = B32(U(mv) + s0 + 12 + 8 * i); if (n > bc) { bc = n; best = d; } } A.delta = best ? best : 1024; }
    if (!A.timescale || !m.find(ss, se, "stsz", s0, e0) || e0 - s0 < 12) return A;
    u32 fixedSz = B32(U(mv) + s0 + 4), nsamp = B32(U(mv) + s0 + 8); A.present = true;
    if (fixedSz) { A.constSize = fixedSz; return A; }                       // PCM / G.711 etc.: tamanho fixo
    // aprende o "início de quadro" (bits que se repetem) nos primeiros quadros da referência
    std::vector<u32> sizes; for (u32 i = 0; i < nsamp && i < 400 && s0 + 12 + 4 * (i + 1) <= e0; i++) sizes.push_back(B32(U(mv) + s0 + 12 + 4 * i));
    std::vector<std::pair<u32, u32>> stsc; if (m.find(ss, se, "stsc", s0, e0)) { u32 n = B32(U(mv) + s0 + 4); for (u32 i = 0; i < n && s0 + 8 + 12 * (i + 1) <= e0; i++) stsc.push_back({B32(U(mv) + s0 + 8 + 12 * i), B32(U(mv) + s0 + 12 + 12 * i)}); }
    std::vector<u64> co; bool c64 = false; if (m.find(ss, se, "stco", s0, e0) || (c64 = m.find(ss, se, "co64", s0, e0))) { u32 n = B32(U(mv) + s0 + 4); for (u32 i = 0; i < n; i++) { size_t o = s0 + 8 + (c64 ? 8 : 4) * i; if (o + (c64 ? 8 : 4) > e0) break; co.push_back(c64 ? (((u64)B32(U(mv) + o) << 32) | B32(U(mv) + o + 4)) : B32(U(mv) + o)); } }
    if (stsc.empty() || co.empty() || sizes.size() < 5) { A.err = "áudio da referência sem tabelas legíveis"; return A; }
    u64 andAll = ~0ull, orAll = 0; size_t si = 0, got2 = 0; u32 mn = ~0u;
    for (size_t ch = 0; ch < co.size() && si < sizes.size(); ch++) { u32 spc = 0; for (auto& e : stsc) if (e.first <= ch + 1) spc = e.second; u64 off = co[ch];
        for (u32 k = 0; k < spc && si < sizes.size(); k++, si++) { u8 hb[6] = {0}; if (sizes[si] >= 6 && f.get(off, hb, 6)) { u64 v = 0; for (int i = 0; i < 6; i++) v = (v << 8) | hb[i]; andAll &= v; orAll |= v; got2++; mn = std::min(mn, sizes[si]); } off += sizes[si]; } }
    if (got2 < 5) { A.err = "não consegui ler quadros de áudio da referência"; return A; }
    u64 fixed = ~(andAll ^ orAll) & 0xFFFFFFFFFFFFull; if (__builtin_popcountll(fixed) < 14) { A.err = "o áudio da referência não tem um padrão de início de quadro que permita separar os quadros"; return A; }
    A.mask = fixed; A.val = andAll & fixed; A.minSize = mn; A.splittable = true; return A;
}
// divide um trecho do mdat em quadros de áudio; devolve os tamanhos
static std::vector<u32> split_audio(const Bytes& d, const ARef& A, bool truncatedEnd) {
    std::vector<u32> out; if (A.constSize) { size_t n = d.size() / A.constSize; for (size_t i = 0; i < n; i++) out.push_back(A.constSize); return out; }
    std::vector<size_t> cand; if (d.size() < 6) return out; u64 v = 0; for (int i = 0; i < 5; i++) v = (v << 8) | (u8)d[i];
    for (size_t i = 0; i + 6 <= d.size(); i++) { v = ((v << 8) | (u8)d[i + 5]) & 0xFFFFFFFFFFFFull; if ((v & A.mask) == A.val) cand.push_back(i); }
    if (cand.empty() || cand[0] != 0) return out;   // o trecho tem de começar num quadro
    size_t minAccept = std::max<size_t>(8, A.minSize / 2), cur = 0; std::vector<size_t> starts{0};
    for (size_t c : cand) if (c >= cur + minAccept) { starts.push_back(c); cur = c; }
    for (size_t i = 0; i < starts.size(); i++) { size_t e = i + 1 < starts.size() ? starts[i + 1] : d.size(); out.push_back((u32)(e - starts[i])); }
    if (truncatedEnd && !out.empty()) out.pop_back();   // o último quadro de um arquivo cortado pode estar incompleto
    return out;
}
struct Summary { bool ok = false; u64 samples = 0, keyframes = 0, chunks = 0, firstOffset = 0, duration = 0; u32 timescale = 0; };
static Summary inspect(const std::string& path, int trakIndex = 0) {
    Summary S; Rd f; if (!f.open(path)) return S; Box b; bool got = false; for (u64 pos = 0; next_box(f, pos, f.size, b); pos += b.size) if (b.type == fcc("moov")) { got = true; break; } if (!got) return S;
    Bytes mv = f.read(b.off + b.hdr, b.size - b.hdr); Mem m(mv); u64 ts, te, ms, me, ns, ne, ss, se, s, e;
    { u64 pos = 0; int k = -1; bool f2 = false; while (pos + 8 <= mv.size()) { u64 sz = B32(U(mv) + pos); u32 ty = B32(U(mv) + pos + 4); if (sz < 8 || pos + sz > mv.size()) break; if (ty == fcc("trak") && ++k == trakIndex) { ts = pos + 8; te = pos + sz; f2 = true; break; } pos += sz; } if (!f2) return S; }
    if (!m.find(ts, te, "mdia", ms, me) || !m.find(ms, me, "minf", ns, ne) || !m.find(ns, ne, "stbl", ss, se)) return S;
    if (m.find(ms, me, "mdhd", s, e)) S.timescale = B32(U(mv) + s + ((u8)mv[s] ? 20 : 12)), S.duration = B32(U(mv) + s + ((u8)mv[s] ? 24 : 16));
    if (m.find(ss, se, "stsz", s, e)) S.samples = B32(U(mv) + s + 8);
    if (m.find(ss, se, "stss", s, e)) S.keyframes = B32(U(mv) + s + 4);
    if (m.find(ss, se, "stco", s, e)) { S.chunks = B32(U(mv) + s + 4); if (S.chunks) S.firstOffset = B32(U(mv) + s + 8); } else if (m.find(ss, se, "co64", s, e)) { S.chunks = B32(U(mv) + s + 4); if (S.chunks) S.firstOffset = ((u64)B32(U(mv) + s + 8) << 32) | B32(U(mv) + s + 12); }
    S.ok = true; return S;
}
struct Result { bool ok = false; std::string err, note, audioNote; u64 samples = 0, keyframes = 0, skipped = 0, audioFrames = 0; double seconds = 0; };
static Result repair(const std::string& broken, const std::string& reference, const std::string& outPath, Control& ctl, bool wantAudio = true) {
    Result R; Ref ref = read_reference(reference); if (!ref.ok) { R.err = ref.err; return R; }
    Rd f; if (!f.open(broken)) { R.err = "não foi possível abrir o arquivo danificado"; return R; }
    Box b, md{}; bool haveMdat = false, haveFtyp = false; u64 mdEnd = 0;
    for (u64 pos = 0; next_box(f, pos, f.size, b); pos += b.size) { if (b.type == fcc("moov")) { R.err = "o arquivo já tem moov — não precisa deste reparo (tente outro player ou a referência trocada)"; return R; } if (b.type == fcc("ftyp")) haveFtyp = true; if (b.type == fcc("mdat") && !haveMdat) { md = b; haveMdat = true; } }
    if (!haveMdat) { u8 h[8]; if (f.get(0, h, 8) && !memcmp(h + 4, "ftyp", 4)) { R.err = "não achei a caixa mdat (dados de vídeo)"; } else R.err = "não achei ftyp/mdat: não parece MP4/MOV"; return R; }
    (void)haveFtyp; u64 ps = md.off + md.hdr; mdEnd = std::min(f.size, md.off + md.size); if (md.size < md.hdr || md.off + md.size > f.size) mdEnd = f.size;
    u64 skipped = 0; std::vector<Gap> gaps; auto samples = find_samples(f, ps, mdEnd, ref.lenSize, ref.hevc, ctl, skipped, &gaps); if (ctl.cancel) { R.err = "cancelado"; return R; }
    if (samples.size() < 2) { R.err = "não encontrei quadros de vídeo compatíveis com a referência (codec/formato diferente?)"; return R; }
    u64 nk = 0; for (auto& s : samples) nk += s.key; if (!nk) samples[0].key = true, nk = 1;   // sem IDR visível: marca o primeiro para permitir a reprodução
    // ---- áudio: separa os trechos que não são vídeo em quadros
    struct AChunk { u64 off; std::vector<u32> sizes; }; std::vector<AChunk> achunks; u64 aTotal = 0; ARef ar;
    if (wantAudio) { ar = read_audio_reference(reference);
        if (!ar.present) R.audioNote = "a referência não tem áudio: o vídeo ficou sem som";
        else if (!ar.constSize && !ar.splittable) { R.audioNote = ar.err.empty() ? "não foi possível separar o áudio" : ar.err; ar.present = false; }
        else { for (auto& g : gaps) { if (g.end <= g.off + 6) continue; Bytes d = f.read(g.off, g.end - g.off); auto sz = split_audio(d, ar, g.end >= mdEnd && mdEnd == f.size); if (sz.empty()) continue; aTotal += sz.size(); achunks.push_back({g.off, std::move(sz)}); }
            if (!aTotal) { R.audioNote = "não achei quadros de áudio compatíveis com o da referência"; ar.present = false; } } }
    bool haveAudio = ar.present && aTotal > 0;
    // ---- monta o moov
    u64 n = samples.size(), dur = n * (u64)ref.delta; u32 mvDur = (u32)std::min<u64>(0xFFFFFFFFull, dur * 1000 / ref.timescale); WB w; size_t moov = w.begin("moov");
    size_t mvhd = w.begin("mvhd"); w.u32_(0); w.u32_(0); w.u32_(0); w.u32_(1000); w.u32_(mvDur); w.u32_(0x00010000); w.u16(0x0100); w.zeros(10); static const u32 idm[9] = {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000}; for (u32 v : idm) w.u32_(v); w.zeros(24); w.u32_(haveAudio ? 3 : 2); w.end(mvhd);
    size_t trak = w.begin("trak"); size_t tkhd = w.begin("tkhd"); w.u32_(7); w.u32_(0); w.u32_(0); w.u32_(1); w.u32_(0); w.u32_(mvDur); w.zeros(8); w.u16(0); w.u16(0); w.u16(0); w.u16(0); w.raw(ref.matrix); w.raw(ref.wh); w.end(tkhd);
    size_t mdia = w.begin("mdia"); size_t mdhd = w.begin("mdhd"); w.u32_(0); w.u32_(0); w.u32_(0); w.u32_(ref.timescale); w.u32_((u32)std::min<u64>(0xFFFFFFFFull, dur)); w.raw(ref.lang); w.u16(0); w.end(mdhd); w.raw(ref.hdlr);
    size_t minf = w.begin("minf"); w.raw(ref.vmhd); w.raw(ref.dinf); size_t stbl = w.begin("stbl"); w.raw(ref.stsd);
    size_t stts = w.begin("stts"); w.u32_(0); w.u32_(1); w.u32_((u32)n); w.u32_(ref.delta); w.end(stts);
    size_t stss = w.begin("stss"); w.u32_(0); w.u32_((u32)nk); for (u64 i = 0; i < n; i++) if (samples[i].key) w.u32_((u32)(i + 1)); w.end(stss);
    size_t stsc = w.begin("stsc"); w.u32_(0); w.u32_(1); w.u32_(1); w.u32_(1); w.u32_(1); w.end(stsc);
    size_t stsz = w.begin("stsz"); w.u32_(0); w.u32_(0); w.u32_((u32)n); for (auto& s : samples) w.u32_((u32)s.size); w.end(stsz);
    bool big = samples.back().off > 0xFFFFFFF0ull; size_t co = w.begin(big ? "co64" : "stco"); w.u32_(0); w.u32_((u32)n); for (auto& s : samples) { if (big) w.u64_(s.off); else w.u32_((u32)s.off); } w.end(co);
    w.end(stbl); w.end(minf); w.end(mdia); w.end(trak);
    if (haveAudio) {
        u64 adur = aTotal * (ar.constSize ? 1 : (u64)ar.delta); if (ar.constSize) { u64 bytes = 0; for (auto& c : achunks) bytes += c.sizes.size(); adur = bytes * (u64)ar.delta; } u32 amv = (u32)std::min<u64>(0xFFFFFFFFull, adur * 1000 / ar.timescale);
        size_t at = w.begin("trak"); size_t tk = w.begin("tkhd"); w.u32_(7); w.u32_(0); w.u32_(0); w.u32_(2); w.u32_(0); w.u32_(amv); w.zeros(8); w.u16(0); w.u16(1); w.u16(0x0100); w.u16(0); for (u32 v : idm2()) w.u32_(v); w.u32_(0); w.u32_(0); w.end(tk);
        size_t am = w.begin("mdia"); size_t amd = w.begin("mdhd"); w.u32_(0); w.u32_(0); w.u32_(0); w.u32_(ar.timescale); w.u32_((u32)std::min<u64>(0xFFFFFFFFull, adur)); w.raw(ar.lang); w.u16(0); w.end(amd); w.raw(ar.hdlr);
        size_t ami = w.begin("minf"); w.raw(ar.smhd); w.raw(ar.dinf); size_t ast = w.begin("stbl"); w.raw(ar.stsd);
        size_t a1 = w.begin("stts"); w.u32_(0); w.u32_(1); w.u32_((u32)adur / ar.delta); w.u32_(ar.delta); w.end(a1);
        std::vector<std::pair<u32, u32>> sc; { u32 idx = 1; for (auto& c : achunks) { u32 n = (u32)c.sizes.size(); if (sc.empty() || sc.back().second != n) sc.push_back({idx, n}); idx++; } }
        size_t a2 = w.begin("stsc"); w.u32_(0); w.u32_((u32)sc.size()); for (auto& e : sc) { w.u32_(e.first); w.u32_(e.second); w.u32_(1); } w.end(a2);
        size_t a3 = w.begin("stsz"); w.u32_(0); if (ar.constSize) { w.u32_(ar.constSize); u64 n = 0; for (auto& c : achunks) n += c.sizes.size(); w.u32_((u32)n); } else { w.u32_(0); w.u32_((u32)aTotal); for (auto& c : achunks) for (u32 z : c.sizes) w.u32_(z); } w.end(a3);
        bool abig = achunks.back().off > 0xFFFFFFF0ull; size_t a4 = w.begin(abig ? "co64" : "stco"); w.u32_(0); w.u32_((u32)achunks.size()); for (auto& c : achunks) { if (abig) w.u64_(c.off); else w.u32_((u32)c.off); } w.end(a4);
        w.end(ast); w.end(ami); w.end(am); w.end(at); R.audioFrames = aTotal; R.audioNote = "";
    }
    w.end(moov);
    // ---- grava: início do arquivo até o fim do mdat + moov
    FILE* o = _wfopen(fsys::u8path(outPath).c_str(), L"wb"); if (!o) { R.err = "não foi possível criar o arquivo de saída"; return R; }
    u64 total = mdEnd, done = 0; bool werr = false;
    while (done < total && !ctl.cancel) { Bytes c = f.read(done, std::min<u64>(4 * MB, total - done)); if (c.empty()) break; if (fwrite(c.data(), 1, c.size(), o) != c.size()) { werr = true; break; } done += c.size(); ctl.progress(done, total, "Gravando " + fmt_size(done) + " / " + fmt_size(total)); }
    if (!werr && !ctl.cancel) werr = fwrite(w.b.data(), 1, w.b.size(), o) != w.b.size(); fclose(o);
    if (ctl.cancel) { std::error_code ec; fsys::remove(fsys::u8path(outPath), ec); R.err = "cancelado"; return R; } if (werr) { R.err = "erro de gravação (disco cheio?)"; return R; }
    R.ok = true; R.samples = n; R.keyframes = nk; R.skipped = skipped; R.seconds = (double)dur / ref.timescale;
    R.note = ref.hevc ? "H.265" : "H.264"; return R;
}
}  // namespace mf
