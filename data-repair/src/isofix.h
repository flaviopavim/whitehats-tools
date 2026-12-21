#pragma once
// Imagens de disco óptico/disquete (.iso .img .bin .dd): inspeção, reparo, conversão de CD bruto (2352) e extração de arquivos
// (ISO 9660 + Joliet e UDF), tolerante a imagens cortadas ou com partes ilegíveis (o que faltar vira zeros e é contado).
#include "filefix.h"
#include "imaging.h"

namespace iso {

struct Img {
    ff::MapFile m; u32 sec = 2048, off = 0; bool raw = false; u64 prefix = 0;   // prefix: bytes de lixo antes do 1º setor
    bool open(const std::string& path) {
        if (!m.open(path)) return false;
        static const u8 sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
        if (m.n >= 2352 && !memcmp(m.p, sync, 12)) { raw = true; sec = 2352; off = m.p[15] == 2 ? 24 : 16; } return true;
    }
    u64 sectors() const { return m.n > prefix ? (m.n - prefix) / sec : 0; }
    Bytes read(u64 lba, u64 n, u64* missing = nullptr) const {   // n bytes lógicos a partir do setor lógico lba (zeros além do fim)
        Bytes b(n, '\0'); u64 miss = 0;
        for (u64 done = 0; done < n; done += 2048) { u64 phys = prefix + (lba + done / 2048) * sec + off; u64 k = std::min<u64>(2048, n - done); if (phys + k <= m.n) memcpy(&b[done], m.p + phys, k); else if (phys < m.n) { memcpy(&b[done], m.p + phys, m.n - phys); miss += k - (m.n - phys); } else miss += k; }
        if (missing) *missing += miss; return b;
    }
};
struct Info { std::string kind, label; u64 declared = 0, actual = 0, prefix = 0; bool raw = false, joliet = false, udf = false, iso = false, terminator = true; std::vector<std::string> notes; u32 secSize = 2048; };

static bool m_floppy(u64 sz) { return sz == 1474560 || sz == 737280 || sz == 1228800 || sz == 368640 || sz == 2949120 || sz == 163840 || sz == 327680; }
static std::string clean_ucs2(const u8* p, size_t n) { std::string o; for (size_t i = 0; i + 1 < n; i += 2) { char16_t c = (char16_t)(p[i] << 8 | p[i + 1]); o += utf8(&c, 1); } return o; }
static std::string trim_r(std::string s) { while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back(); return s; }
// procura o descritor primário (CD001) — normalmente no setor 16; se houver lixo no começo, acha o deslocamento
static bool find_pvd(Img& im, u64& lba, bool& found) {
    for (u64 l = 16; l < 48; l++) { Bytes b = im.read(l, 2048); if (b[0] == 1 && !memcmp(b.data() + 1, "CD001", 5)) { lba = l; return found = true; } }
    if (!im.raw) { u64 lim = std::min<u64>(im.m.n, 4 * MB); for (u64 i = 0; i + 8 < lim; i++) if (im.m.p[i] == 1 && !memcmp(im.m.p + i + 1, "CD001", 5)) { u64 start = i - 16 * 2048; if (i >= 16 * 2048) { im.prefix = start; lba = 16; return found = true; } } }
    return found = false;
}
// ================================================================== leitura de sistemas de arquivos de disco óptico
struct Sink { std::function<void(const std::string& path, bool dir, u64 size, const std::function<Bytes(u64, u64)>& reader)> on; };
struct Ctx { const Img& im; u64 missing = 0; std::set<u64> seen; std::vector<std::string> notes; Control* ctl; };
static std::string safe_name(std::string n) { for (auto& c : n) if (strchr("<>:\"/\\|?*", c) || (u8)c < 32) c = '_'; while (!n.empty() && (n.back() == '.' || n.back() == ' ')) n.pop_back(); if (n.empty()) n = "_"; return n; }

// ---- ISO 9660 / Joliet
static void iso_walk(Ctx& c, u64 dirLba, u64 dirSize, const std::string& path, bool joliet, Sink& sink, int depth) {
    if (depth > 40 || !c.seen.insert(dirLba).second || dirSize > (1ull << 28)) return; Bytes d = c.im.read(dirLba, (dirSize + 2047) / 2048 * 2048, &c.missing); u64 pos = 0; struct E { std::string name; u64 lba, size; bool dir; }; std::vector<E> es;
    while (pos < d.size()) { u8 len = (u8)d[pos]; if (!len) { pos = (pos / 2048 + 1) * 2048; continue; } if (pos + len > d.size() || len < 34) break; const u8* r = U(d) + pos; u8 idl = r[32]; if (33 + idl > len) break; u8 fl = r[25]; std::string nm;
        if (idl == 1 && (r[33] == 0 || r[33] == 1)) { pos += len; continue; }   // "." e ".."
        if (joliet) nm = clean_ucs2(r + 33, idl); else nm.assign((const char*)r + 33, idl); { size_t sc = nm.rfind(';'); if (sc != std::string::npos && sc + 1 < nm.size() && isdigit((u8)nm[sc + 1])) nm.resize(sc); } if (!joliet && !nm.empty() && nm.back() == '.') nm.pop_back();
        E e{safe_name(nm), R32(r + 2), R32(r + 10), (fl & 2) != 0}; es.push_back(e); pos += len; }
    for (auto& e : es) { if (c.ctl && c.ctl->cancel) return; std::string p = path.empty() ? e.name : path + "\\" + e.name; if (e.dir) { sink.on(p, true, 0, nullptr); iso_walk(c, e.lba, e.size, p, joliet, sink, depth + 1); }
        else { u64 lba = e.lba, size = e.size; sink.on(p, false, size, [&c, lba](u64 off, u64 n) { u64 first = lba + off / 2048; Bytes b = c.im.read(first, (n + off % 2048 + 2047) / 2048 * 2048, &c.missing); return b.substr(off % 2048, n); }); } }
}
static bool iso_extract(Ctx& c, Sink& sink) {
    u64 lba = 0; bool f = false; Img& im = const_cast<Img&>(c.im); if (!find_pvd(im, lba, f)) return false; u64 root = 0, rsz = 0; bool jol = false; Bytes pvd = im.read(lba, 2048); root = R32(U(pvd) + 156 + 2); rsz = R32(U(pvd) + 156 + 10);
    for (u64 l = lba + 1; l < lba + 16; l++) { Bytes d = im.read(l, 2048); if (d[0] == (char)255) break; if (d[0] == 2 && !memcmp(d.data() + 1, "CD001", 5) && d[88] == '%' && (d[89] == '/') && (d[90] == '@' || d[90] == 'C' || d[90] == 'E')) { root = R32(U(d) + 156 + 2); rsz = R32(U(d) + 156 + 10); jol = true; } }
    iso_walk(c, root, rsz, "", jol, sink, 0); return true;
}

// ---- UDF
struct Udf {
    const Img& im; std::string label; u64 missing = 0; u64 partStart = 0; bool havePart = false, ok = false; u64 rootLbn = 0; std::string err; std::set<u64> seen;
    explicit Udf(const Img& i) : im(i) {}
    Bytes blk(u64 lbn, u64 n = 2048) { return im.read(partStart + lbn, n, &missing); }
    struct Ad { u64 len, lbn; int type; };
    // lê os descritores de alocação de um File Entry
    bool entry(u64 lbn, Bytes& fe, std::vector<Ad>& ads, u64& info, bool& isDir, Bytes& inl) {
        fe = blk(lbn); u16 tag = R16(U(fe)); if (tag != 261 && tag != 266) return false; const u8* p = U(fe); u32 flags = R16(p + 16 + 18) & 7; isDir = p[16 + 11] == 4; info = R64(p + 56);
        u32 lea = tag == 261 ? R32(p + 168) : R32(p + 208), lad = tag == 261 ? R32(p + 172) : R32(p + 212); u32 base = (tag == 261 ? 176 : 216) + lea; if (base + (u64)lad > fe.size()) return false;
        if (flags == 3) { inl = fe.substr(base, lad); return true; } ads.clear(); u32 step = flags == 0 ? 8 : 16; if (flags > 1) return false; Bytes list = fe.substr(base, lad);
        for (int guard = 0; guard < 64; guard++) { bool cont = false; for (size_t o = 0; o + step <= list.size(); o += step) { u32 l = R32(U(list) + o); int ty = l >> 30; u64 ln = l & 0x3FFFFFFF, pos = R32(U(list) + o + 4); if (!ln && ty != 3) break; if (ty == 3) { Bytes aed = blk(pos); if (R16(U(aed)) != 258) return true; u32 al = R32(U(aed) + 20); list = aed.substr(24, std::min<size_t>(al, aed.size() - 24)); cont = true; break; } ads.push_back({ln, pos, ty}); } if (!cont) break; }
        return true;
    }
    Bytes data(const std::vector<Ad>& ads, const Bytes& inl, u64 info, u64 off, u64 n) {   // lê [off, off+n) do conteúdo
        if (!ads.empty() || inl.empty()) { Bytes out; u64 pos = 0; for (auto& a : ads) { if (out.size() >= n) break; u64 s = std::max(off, pos), e = std::min(off + n, pos + a.len); if (e > s) { u64 skip = s - pos, take = e - s; if (a.type == 0) { Bytes b = blk(a.lbn + skip / 2048, (skip % 2048 + take + 2047) / 2048 * 2048); out += b.substr(skip % 2048, take); } else out.append(take, '\0'); } pos += a.len; } out.resize(n, '\0'); (void)info; return out; }
        Bytes o = off < inl.size() ? inl.substr(off, n) : Bytes(); o.resize(n, '\0'); return o;
    }
    bool open() {
        u64 lastSec = im.sectors(); u64 avdpAt = 0; for (u64 cand : {256ull, lastSec ? lastSec - 1 : 0, lastSec > 257 ? lastSec - 257 : 0, 512ull}) { Bytes b = im.read(cand, 2048); if (R16(U(b)) == 2 && R16(U(b) + 12) == cand) { avdpAt = cand; break; } } if (!avdpAt) { err = "UDF: ponteiro AVDP não encontrado."; return false; }
        Bytes av = im.read(avdpAt, 2048); u32 vl = R32(U(av) + 16), vloc = R32(U(av) + 20); u64 fsdLbn = 0; int partNo = -1; bool haveLvd = false; u32 partNum = 0;
        for (u64 s = 0; s < vl / 2048 && s < 256; s++) { Bytes d = im.read(vloc + s, 2048); u16 t = R16(U(d)); if (t == 8) break; if (t == 5) { partNum = R16(U(d) + 22); partStart = R32(U(d) + 188); havePart = true; (void)partNum; } if (t == 6) { { const u8* q = U(d) + 84; size_t L = q[127]; if (L > 1 && L <= 128) label = q[0] == 8 ? std::string((const char*)q + 1, L - 1) : q[0] == 16 ? clean_ucs2(q + 1, L - 1) : ""; } fsdLbn = R32(U(d) + 248 + 4); haveLvd = true; u32 np = R32(U(d) + 268); if (np) { u8 ty = d[440]; if (ty != 1) { err = "UDF com mapa de partição virtual/esparsa (CD-RW por pacotes): não suportado."; return false; } partNo = 0; } } }
        if (!havePart || !haveLvd) { err = "UDF: descritores de volume incompletos."; return false; } (void)partNo; Bytes fsd = blk(fsdLbn); if (R16(U(fsd)) != 256) { err = "UDF: conjunto de arquivos (FSD) ilegível."; return false; } rootLbn = R32(U(fsd) + 400 + 4); ok = true; return true;
    }
    void walk(u64 icb, const std::string& path, Sink& sink, Control* ctl, int depth) {
        if (depth > 40 || !seen.insert(icb).second) return; Bytes fe; std::vector<Ad> ads; u64 info; bool isDir; Bytes inl; if (!entry(icb, fe, ads, info, isDir, inl) || !isDir) return; if (info > (1ull << 28)) return; Bytes d = data(ads, inl, info, 0, info); u64 pos = 0; struct E { std::string name; u64 icb; bool dir; }; std::vector<E> es;
        while (pos + 38 <= d.size()) { const u8* p = U(d) + pos; if (R16(p) != 257) break; u8 ch = p[18], il = p[19]; u32 iu = R16(p + 36); u64 total = (38 + iu + il + 3) & ~3ull; if (pos + total > d.size()) break;
            if (!(ch & 4) && !(ch & 8) && il) { std::string nm; const u8* id = p + 38 + iu; if (id[0] == 8) nm.assign((const char*)id + 1, il - 1); else if (id[0] == 16) nm = ff_ucs2be(id + 1, il - 1); else nm.assign((const char*)id, il); es.push_back({safe_name(nm), R32(p + 20 + 4), (ch & 2) != 0}); } pos += total; }
        for (auto& e : es) { if (ctl && ctl->cancel) return; std::string pth = path.empty() ? e.name : path + "\\" + e.name; if (e.dir) { sink.on(pth, true, 0, nullptr); walk(e.icb, pth, sink, ctl, depth + 1); continue; }
            Bytes f2; std::vector<Ad> a2; u64 in2; bool d2; Bytes inl2; if (!entry(e.icb, f2, a2, in2, d2, inl2)) continue; auto self = this; sink.on(pth, false, in2, [self, a2, inl2, in2](u64 off, u64 n) { return self->data(a2, inl2, in2, off, n); }); }
    }
    static std::string ff_ucs2be(const u8* p, size_t n) { return clean_ucs2(p, n); }
};

static Info inspect(const std::string& path) {
    Info I; Img im; if (!im.open(path)) { I.kind = ""; I.notes.push_back("Não foi possível abrir o arquivo."); return I; }
    I.raw = im.raw; I.secSize = im.sec; I.actual = im.sectors() * 2048; u64 lba = 0; bool f = false;
    if (find_pvd(im, lba, f)) { I.iso = true; I.prefix = im.prefix; Bytes b = im.read(lba, 2048); I.label = trim_r(std::string(b.data() + 40, 32)); u32 vs = R32(U(b) + 80), bs = R16(U(b) + 128); I.declared = (u64)vs * (bs ? bs : 2048); I.actual = im.sectors() * (u64)im.sec; if (im.raw) I.actual = im.sectors() * 2048;
        for (u64 l = lba + 1; l < lba + 16; l++) { Bytes d = im.read(l, 2048); if (d[0] == 2 && !memcmp(d.data() + 1, "CD001", 5) && (d[88] == '%')) I.joliet = true; if (d[0] == (char)255) { I.terminator = true; break; } if (l == lba + 15) I.terminator = false; }
        if (I.prefix) I.notes.push_back("Há " + fmt_size(I.prefix) + " de dados antes do início da imagem."); }
    Bytes avdp = im.read(256, 2048); if (R16(U(avdp)) == 2 && R16(U(avdp) + 12) == 256) { I.udf = true; Udf u(im); if (I.label.empty() && u.open()) I.label = u.label; }
    if (I.iso && I.udf) I.kind = "ISO 9660 + UDF (DVD/Blu-ray em modo ponte)"; else if (I.udf) I.kind = "UDF (DVD / Blu-ray)"; else if (I.iso) I.kind = I.joliet ? "ISO 9660 + Joliet (CD/DVD)" : "ISO 9660 (CD/DVD)";
    if (I.raw) I.notes.push_back("É uma imagem BRUTA de CD (setores de 2352 bytes): converta para .iso (2048) para montar.");
    if (!I.iso && !I.udf) { Bytes b = im.read(0, 2048); const u8* p = U(b);
        if (!memcmp(p + 3, "NTFS    ", 8)) I.kind = "Imagem de volume NTFS"; else if (!memcmp(p + 82, "FAT32   ", 8) || !memcmp(p + 54, "FAT16", 5) || !memcmp(p + 54, "FAT12", 5)) { u32 bps = R16(p + 11), ts = R16(p + 19) ? R16(p + 19) : R32(p + 32); I.kind = std::string("Imagem FAT") + (!memcmp(p + 82, "FAT32", 5) ? "32" : !memcmp(p + 54, "FAT16", 5) ? "16" : "12") + (m_floppy(I.actual) ? " (disquete)" : ""); I.declared = (u64)ts * bps; I.actual = im.m.n; I.label = trim_r(std::string((const char*)p + (!memcmp(p + 82, "FAT32", 5) ? 71 : 43), 11)); }
        else if (p[510] == 0x55 && p[511] == 0xAA) { Bytes s1 = im.read(0, 4096); I.kind = !memcmp(s1.data() + 512, "EFI PART", 8) ? "Imagem de disco com GPT" : "Imagem de disco com MBR"; I.actual = im.m.n; }
        else I.kind = "Formato não reconhecido (pode estar sem a área inicial ou ser outro tipo de arquivo)"; }
    if (I.declared && I.actual && I.actual < I.declared) I.notes.push_back("A imagem está CORTADA: declara " + fmt_size(I.declared) + " mas tem " + fmt_size(I.actual) + " (faltam " + fmt_size(I.declared - I.actual) + ").");
    if (I.iso && !I.terminator) I.notes.push_back("Falta o descritor de término do volume.");
    return I;
}

struct Fix { bool ok = false; std::string err, summary; std::vector<std::string> notes; };
// Conserta o que dá para consertar e grava uma cópia (.iso 2048 bytes/setor quando era bruta).
static Fix repair(const std::string& inPath, const std::string& outPath, Control& ctl) {
    Fix R; Img im; if (!im.open(inPath)) { R.err = "Não foi possível abrir o arquivo."; return R; } Info I = inspect(inPath); u64 lba = 0; bool f = false; im.prefix = 0; find_pvd(im, lba, f); u64 secs = im.sectors();
    if (!I.iso && !I.udf && !im.raw && !m_floppy(im.m.n) && I.declared == 0) { R.err = "Não reconheço este arquivo como imagem de CD/DVD/disquete: " + I.kind; return R; }
    ff::Out o; if (!o.open(outPath)) { R.err = "Não foi possível criar o arquivo de saída."; return R; } u64 total = secs;
    if (im.raw || I.iso || I.udf) {   // grava em setores de 2048
        for (u64 s = 0; s < total && !ctl.cancel; s += 512) { u64 k = std::min<u64>(512, total - s); Bytes b = im.read(s, k * 2048); o.w(b); ctl.progress(s, total, "Copiando setores… " + fmt_size(s * 2048)); }
        if (im.raw) R.notes.push_back("Convertida de 2352 para 2048 bytes por setor (" + std::to_string(secs) + " setores).");
        if (I.prefix) R.notes.push_back("Removi " + fmt_size(I.prefix) + " de lixo no início.");
        u64 declared = I.declared / 2048; if (I.iso && declared > secs) { Bytes z(2048 * 64, '\0'); u64 miss = declared - secs; for (u64 d = 0; d < miss; d += 64) o.w(z.data(), (size_t)std::min<u64>(64, miss - d) * 2048); R.notes.push_back("Completei com zeros até o tamanho declarado (" + fmt_size(miss * 2048) + "): arquivos que estavam nessa parte vêm zerados, mas as pastas e o resto ficam acessíveis."); }
        if (I.iso && !I.terminator) R.notes.push_back("Falta o descritor de término do volume (não foi possível posicioná-lo com segurança).");
    } else {   // imagem de disco/disquete: completa até o tamanho declarado pelo BPB
        o.w(im.m.p, (size_t)im.m.n); if (I.declared > im.m.n && I.declared < (1ull << 40)) { Bytes z(MB, '\0'); u64 miss = I.declared - im.m.n; for (u64 d = 0; d < miss; d += MB) o.w(z.data(), (size_t)std::min<u64>(MB, miss - d)); R.notes.push_back("Completei com zeros até o tamanho declarado no volume (" + fmt_size(miss) + ")."); } }
    if (ctl.cancel) { o.close(); DeleteFileW(wide(outPath).c_str()); R.err = "Cancelado."; return R; }
    if (!o.close()) { R.err = "Falha ao gravar a saída (disco cheio?)."; return R; } R.ok = true; R.summary = I.kind + (I.label.empty() ? "" : " · rótulo “" + I.label + "”"); if (R.notes.empty()) R.notes.push_back("A estrutura básica está íntegra: nada precisou ser consertado."); return R;
}

struct ExtractRes { bool ok = false; std::string kind, err; u64 files = 0, dirs = 0, bytes = 0, missing = 0; std::vector<std::string> notes; };
// Extrai tudo para outDir. Partes que não puderam ser lidas viram zeros (contadas em `missing`).
static ExtractRes extract(const std::string& imgPath, const std::string& outDir, Control& ctl) {
    ExtractRes R; Img im; if (!im.open(imgPath)) { R.err = "Não foi possível abrir a imagem."; return R; } fsys::path root = fsys::u8path(outDir); std::error_code ec; fsys::create_directories(root, ec); u64 total = im.m.n, done = 0;
    Sink sink; sink.on = [&](const std::string& path, bool dir, u64 size, const std::function<Bytes(u64, u64)>& rd) {
        fsys::path p = root / fsys::path(wide(path)); if (dir) { fsys::create_directories(p, ec); R.dirs++; return; } fsys::create_directories(p.parent_path(), ec); if (fsys::exists(p)) { p = p.parent_path() / (p.stem().wstring() + L"_" + std::to_wstring(R.files) + p.extension().wstring()); }
        FILE* f = _wfopen(p.wstring().c_str(), L"wb"); if (!f) { R.notes.push_back("Não consegui criar " + path); return; } for (u64 o = 0; o < size && !ctl.cancel; o += 4 * MB) { u64 k = std::min<u64>(4 * MB, size - o); Bytes b = rd(o, k); fwrite(b.data(), 1, b.size(), f); done += k; ctl.progress(std::min(done, total), total, path + " · " + fmt_size(R.bytes + o)); } fclose(f); R.files++; R.bytes += size; };
    Ctx c{im, 0, {}, {}, &ctl}; bool did = false;
    if (iso_extract(c, sink)) { did = true; R.kind = "ISO 9660"; R.missing = c.missing; }
    else { Udf u(im); if (u.open()) { Img& im2 = const_cast<Img&>(im); (void)im2; R.kind = "UDF"; u.walk(u.rootLbn, "", sink, &ctl, 0); R.missing = u.missing; did = true; } else R.err = u.err; }
    if (!did) { if (R.err.empty()) R.err = "Não encontrei um sistema de arquivos ISO 9660 ou UDF legível nesta imagem."; return R; }
    if (ctl.cancel) { R.err = "Cancelado."; return R; } R.ok = R.files + R.dirs > 0; if (!R.ok) R.err = "A imagem não contém arquivos legíveis."; if (R.missing) R.notes.push_back("Partes ilegíveis ou ausentes: " + fmt_size(R.missing) + " foram gravadas como zeros."); return R;
}

// CD bruto (2352) -> ISO (2048)
static Fix convert_raw(const std::string& inPath, const std::string& outPath, Control& ctl) { return repair(inPath, outPath, ctl); }
}  // namespace iso
