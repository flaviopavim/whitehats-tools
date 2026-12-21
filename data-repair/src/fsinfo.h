#pragma once
// Reconhecimento de sistemas de arquivos/conteúdo de partição (Windows, Linux, macOS, swap, RAID, LVM, criptografia, RAW) e
// leitor somente-leitura de ext2/3/4 (listar e extrair arquivos). Nada aqui grava no disco.
#include "disk.h"
#include <cmath>

namespace fi {

// ---- nomes: rótulos lidos de disco podem ter lixo; só mostramos o que parece texto de verdade
static std::string clean_name(const std::string& s) {
    std::wstring w = wide(s); std::wstring out; int scripts = 0; bool seen[6] = {};
    auto cls = [](wchar_t c) -> int { if (c >= 0x20 && c < 0x250) return 0; if (c >= 0x370 && c < 0x530) return 1; if (c >= 0x3040 && c < 0x3100) return 2; if (c >= 0x4E00 && c < 0xA000) return 3; if (c >= 0xAC00 && c < 0xD7B0) return 4; return -1; };
    for (wchar_t c : w) { if (c == 0) break; int k = cls(c); if (k < 0) return "(nome ilegível)"; if (!seen[k]) { seen[k] = true; scripts++; } out += c; }
    if (scripts > 2 || (seen[3] && seen[4])) return "(nome ilegível)";
    return utf8((const char16_t*)out.data(), out.size());
}
static std::string ascii_label(const u8* p, size_t n) { std::string s; for (size_t i = 0; i < n && p[i]; i++) { if (p[i] < 0x20 || p[i] > 0x7E) { if (p[i] >= 0xA0) { s += (char)(0xC0 | (p[i] >> 6)); s += (char)(0x80 | (p[i] & 0x3F)); continue; } return "(nome ilegível)"; } s += (char)p[i]; } return trim_s(s); }
static std::string uuid_str(const u8* p) { char b[40]; snprintf(b, sizeof b, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]); return b; }
static bool all_zero(const u8* p, size_t n) { for (size_t i = 0; i < n; i++) if (p[i]) return false; return true; }
static u64 be64(const u8* p) { u64 v = 0; for (int i = 0; i < 8; i++) v = (v << 8) | p[i]; return v; }
static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static double entropy(const u8* p, size_t n) { if (!n) return 0; u64 c[256] = {}; for (size_t i = 0; i < n; i++) c[p[i]]++; double h = 0; for (int i = 0; i < 256; i++) if (c[i]) { double q = (double)c[i] / n; h -= q * std::log2(q); } return h; }

struct FsInfo {
    std::string fs = "desconhecido", family = "raw" /* windows|linux|swap|raid|crypto|mac|disc|empty|raw */, label, uuid, notes;
    u64 size = 0, used = 0, free = 0; bool browsable = false, hasUsage = false; double entropy = -1;
};
// read(off, n) é relativo ao INÍCIO da partição.
static FsInfo probe(const ReadFn& rd, u64 part_size) {
    FsInfo r; Bytes b0 = rd(0, 4096); if (b0.size() < 512) { r.fs = "ilegível"; r.notes = "Não foi possível ler o início da partição."; return r; }
    b0.resize(std::max<size_t>(b0.size(), 4096), 0); const u8* p = U(b0); Bytes sb = rd(1024, 2048); sb.resize(2048, 0); const u8* s = U(sb);
    if (all_zero(p, 4096) && all_zero(s, 1024)) { Bytes b1 = rd(0x10000, 0x1000); b1.resize(0x1000, 0); if (all_zero(U(b1), 0x1000)) { r.fs = "vazio"; r.family = "empty"; r.notes = "Início da partição todo zerado: sem sistema de arquivos (ou apagada/TRIM)."; return r; } }
    auto fin = [&] { if (!r.size) r.size = part_size; return r; };
    // ---- Windows / FAT
    if (!memcmp(p + 3, "NTFS    ", 8)) { r.fs = "NTFS"; r.family = "windows"; u32 bps = R16(p + 0x0B); u32 spc = p[0x0D]; u64 t = R64(p + 0x28); r.size = (t + 1) * bps; char b[40]; snprintf(b, sizeof b, "%016llx", (unsigned long long)R64(p + 0x48)); r.uuid = b; r.notes = "Cluster de " + fmt_size((u64)bps * spc) + "."; return fin(); }
    if (!memcmp(p + 3, "EXFAT   ", 8)) { r.fs = "exFAT"; r.family = "windows"; u32 bps = 1u << p[0x6C]; r.size = R64(p + 0x48) * bps; char b[16]; snprintf(b, sizeof b, "%08X", R32(p + 0x64)); r.uuid = b; r.notes = "Cluster de " + fmt_size((u64)bps << p[0x6D]) + "."; return fin(); }
    if (!memcmp(p + 3, "-FVE-FS-", 8) || !memcmp(p + 160, "-FVE-FS-", 8)) { r.fs = "BitLocker"; r.family = "crypto"; r.notes = "Volume criptografado pelo BitLocker: é preciso a senha/chave de recuperação (use o Windows para desbloquear)."; return fin(); }
    if (!memcmp(p + 3, "ReFS", 4)) { r.fs = "ReFS"; r.family = "windows"; return fin(); }
    if ((p[510] == 0x55 && p[511] == 0xAA) && (!memcmp(p + 0x52, "FAT32   ", 8) || !memcmp(p + 0x36, "FAT16", 5) || !memcmp(p + 0x36, "FAT12", 5))) {
        bool f32 = !memcmp(p + 0x52, "FAT32   ", 8); r.fs = f32 ? "FAT32" : !memcmp(p + 0x36, "FAT16", 5) ? "FAT16" : "FAT12"; r.family = "windows"; u32 bps = R16(p + 0x0B); u32 t = R16(p + 0x13) ? R16(p + 0x13) : R32(p + 0x20); r.size = (u64)t * bps;
        r.label = ascii_label(p + (f32 ? 0x47 : 0x2B), 11); if (r.label == "NO NAME") r.label.clear(); char b[16]; snprintf(b, sizeof b, "%04X-%04X", R32(p + (f32 ? 0x43 : 0x27)) >> 16, R32(p + (f32 ? 0x43 : 0x27)) & 0xFFFF); r.uuid = b;
        if (f32) { r.notes = "Pode ser a partição do sistema EFI (boot) ou um pendrive/cartão."; } return fin(); }
    // ---- Linux: ext2/3/4
    if (R16(s + 56) == 0xEF53) {
        u32 comp = R32(s + 92), inc = R32(s + 96), ro = R32(s + 100); bool ext4 = (inc & (0x40 | 0x80 | 0x200)) || (ro & (0x8 | 0x20 | 0x40)), j = comp & 4; r.fs = ext4 ? "ext4" : j ? "ext3" : "ext2"; r.family = "linux"; r.browsable = true;
        u32 lbs = R32(s + 24); u64 bsz = 1024ull << lbs; u64 blocks = R32(s + 4) | ((inc & 0x80) ? (u64)R32(s + 336) << 32 : 0), fr = R32(s + 12) | ((inc & 0x80) ? (u64)R32(s + 344) << 32 : 0);
        r.size = blocks * bsz; r.free = fr * bsz; r.used = r.size > r.free ? r.size - r.free : 0; r.hasUsage = true; r.uuid = uuid_str(s + 104); r.label = ascii_label(s + 120, 16);
        std::string nt = "Bloco de " + fmt_size(bsz) + "."; if (R32(s + 96) & 0x4) nt += " Precisa de recuperação do journal (desligamento sujo)."; if (inc & 0x1000) nt += " Tem criptografia de arquivos (nomes/conteúdo ilegíveis)."; r.notes = nt; return r; }
    // ---- Btrfs
    { Bytes bt = rd(0x10000, 0x1000); bt.resize(0x1000, 0); const u8* q = U(bt); if (!memcmp(q + 0x40, "_BHRfS_M", 8)) {
        r.fs = "Btrfs"; r.family = "linux"; r.uuid = uuid_str(q + 0x20); r.size = R64(q + 0x70); r.used = R64(q + 0x78); r.free = r.size > r.used ? r.size - r.used : 0; r.hasUsage = true; r.label = ascii_label(q + 0x12B, 256);
        u64 nd = R64(q + 0x88); r.notes = "Sistema de arquivos com subvolumes/snapshots" + std::string(nd > 1 ? "; faz parte de um conjunto de " + std::to_string(nd) + " discos." : "."); r.notes += " Listagem de arquivos ainda não suportada: use a Recuperação de arquivos (varredura profunda) ou monte no Linux."; return r; } }
    // ---- XFS
    if (!memcmp(p, "XFSB", 4)) { r.fs = "XFS"; r.family = "linux"; u32 bs = be32(p + 4); r.size = be64(p + 8) * bs; r.free = be64(p + 144) * bs; r.used = r.size > r.free ? r.size - r.free : 0; r.hasUsage = true; r.uuid = uuid_str(p + 32); r.label = ascii_label(p + 108, 12); r.notes = "Listagem de arquivos ainda não suportada: use a Recuperação de arquivos (varredura profunda) ou monte no Linux."; return r; }
    // ---- F2FS (Android)
    if (R32(s) == 0xF2F52010u) { r.fs = "F2FS"; r.family = "linux"; u32 lbs = R32(s + 16); r.size = R64(s + 36) << lbs; r.uuid = uuid_str(s + 108); std::wstring w; for (int i = 0; i < 512; i += 2) { char16_t c = (char16_t)(s[124 + i] | (s[125 + i] << 8)); if (!c) break; w += (wchar_t)c; } r.label = clean_name(utf8((const char16_t*)w.data(), w.size())); r.notes = "Usado em Android/celulares e alguns SSDs. Listagem não suportada."; return r; }
    // ---- erofs / squashfs / iso / outros
    if (R32(s) == 0xE0F5E1E2u) { r.fs = "EROFS"; r.family = "linux"; r.notes = "Sistema de arquivos somente leitura (Android/imagens do sistema)."; return fin(); }
    if (!memcmp(p, "hsqs", 4)) { r.fs = "SquashFS"; r.family = "linux"; r.notes = "Imagem comprimida somente leitura (live CD, snap, firmware)."; return fin(); }
    if (!memcmp(p, "LUKS\xBA\xBE", 6)) { r.fs = "LUKS"; r.family = "crypto"; u32 v = (u32)(p[6] << 8 | p[7]); r.uuid = std::string((const char*)p + 168, strnlen((const char*)p + 168, 36)); r.notes = "Volume Linux criptografado (LUKS" + std::to_string(v) + "): é preciso a senha para ler o conteúdo (cryptsetup no Linux)."; return fin(); }
    // linux swap: assinatura no fim da 1ª página (4K/8K/16K/64K)
    for (u32 pg : {4096u, 8192u, 16384u, 65536u}) { Bytes sw = rd(pg - 10, 10); if (sw.size() == 10 && (!memcmp(sw.data(), "SWAPSPACE2", 10) || !memcmp(sw.data(), "SWAP-SPACE", 10))) {
        Bytes h = rd(1024, 64); h.resize(64, 0); r.fs = "Linux swap"; r.family = "swap"; u32 last = R32(U(h) + 4); r.size = ((u64)last + 1) * pg; r.uuid = uuid_str(U(h) + 12); r.label = ascii_label(U(h) + 28, 16);
        r.notes = "Área de troca (memória virtual) do Linux, página de " + fmt_size(pg) + ". O conteúdo é só pedaços temporários da memória RAM; não tem arquivos."; return r; } }
    // LVM2 / RAID
    for (int i = 0; i < 4; i++) { Bytes l = rd(512 * i, 64); if (l.size() >= 64 && !memcmp(l.data(), "LABELONE", 8) && !memcmp(l.data() + 24, "LVM2 001", 8)) { r.fs = "LVM2 (volume físico)"; r.family = "raid"; r.uuid = std::string(l.data() + 32, 32); r.notes = "Volume físico do LVM: contém volumes lógicos (ext4/btrfs/swap…). Para ler, monte o grupo de volumes no Linux."; return fin(); } }
    { Bytes m = rd(4096, 8); if (m.size() == 8 && R32(U(m)) == 0xA92B4EFCu) { r.fs = "Linux RAID (mdadm)"; r.family = "raid"; r.notes = "Membro de um RAID por software do Linux (md). Precisa dos outros discos para montar."; return fin(); }
      Bytes m0 = rd(0, 4); if (m0.size() == 4 && R32(U(m0)) == 0xA92B4EFCu) { r.fs = "Linux RAID (mdadm 1.1)"; r.family = "raid"; return fin(); } }
    // ---- macOS / discos ópticos / outros
    if (!memcmp(s, "H+", 2) || !memcmp(s, "HX", 2)) { r.fs = "HFS+"; r.family = "mac"; r.notes = "Sistema de arquivos do macOS (antigo)."; return fin(); }
    if (!memcmp(p + 32, "NXSB", 4)) { r.fs = "APFS"; r.family = "mac"; r.notes = "Contêiner APFS do macOS/iOS."; return fin(); }
    { Bytes iso = rd(0x8000, 8); if (iso.size() == 8 && !memcmp(iso.data() + 1, "CD001", 5)) { r.fs = "ISO 9660"; r.family = "disc"; r.notes = "Imagem de disco óptico/instalador."; return fin(); }
      if (iso.size() == 8 && !memcmp(iso.data() + 1, "JFS1", 4)) {}
      Bytes jfs = rd(0x8000, 4); if (jfs.size() == 4 && !memcmp(jfs.data(), "JFS1", 4)) { r.fs = "JFS"; r.family = "linux"; return fin(); }
      Bytes rf = rd(0x10034, 10); if (rf.size() >= 9 && (!memcmp(rf.data(), "ReIsEr2Fs", 9) || !memcmp(rf.data(), "ReIsErFs", 8))) { r.fs = "ReiserFS"; r.family = "linux"; return fin(); } }
    // ZFS: uberblock (0x00bab10c) a partir de 128 KiB do rótulo
    { Bytes z = rd(0x20000, 0x8000); for (size_t o = 0; o + 8 <= z.size(); o += 1024) if (R64(U(z) + o) == 0x00bab10cull) { r.fs = "ZFS"; r.family = "linux"; r.notes = "Membro de um pool ZFS; importe o pool no Linux/FreeBSD (zpool import)."; return fin(); } }
    // ---- RAW: nada reconhecido
    r.entropy = entropy(p, 4096); Bytes big = rd(0, 65536); if (big.size() > 4096) r.entropy = entropy(U(big), big.size());
    if (R16(p + 510) == 0xAA55) { r.fs = "tabela de partição aninhada?"; r.notes = "Setor com assinatura 55AA e sem sistema de arquivos conhecido: pode ser um disco inteiro dentro da partição (imagem de VM, por exemplo)."; return fin(); }
    r.fs = "RAW (desconhecido)"; r.family = "raw";
    if (r.entropy > 7.9) r.notes = "Conteúdo com aparência totalmente aleatória (entropia " + std::to_string(r.entropy).substr(0, 4) + "/8): provavelmente criptografado (VeraCrypt/dm-crypt sem cabeçalho) ou comprimido. Sem a senha não dá para ler.";
    else r.notes = "Nenhum sistema de arquivos conhecido (entropia " + std::to_string(r.entropy).substr(0, 4) + "/8). Pode estar danificada ou ser de um formato não suportado — use a Recuperação de arquivos (varredura profunda por assinaturas) para tentar resgatar arquivos.";
    return fin();
}

// ============================================================ ext2/3/4 (leitura)
struct ExtEntry { std::string name; u32 ino = 0; u8 type = 0 /*1 arq, 2 dir, 7 link*/; u64 size = 0; i64 mtime = 0; u16 mode = 0; };
struct ExtFs {
    ReadFn rd; u32 bs = 4096, isz = 128, ipg = 0, bpg = 0, dsz = 32, first_data = 0; u64 gdt_off = 0, nblocks = 0; u32 incompat = 0; std::string label, uuid; u32 ninodes = 0;
    struct Inode { u16 mode = 0; u64 size = 0; u32 flags = 0; i64 mtime = 0; u8 blk[60] = {}; bool ok = false; };
    struct Run { u64 lblk, len, pblk; };   // pblk==0 → buraco (zeros)
    bool open(const ReadFn& r, std::string& err) {
        rd = r; Bytes sb = rd(1024, 1024); if (sb.size() < 1024 || R16(U(sb) + 56) != 0xEF53) { err = "não é ext2/3/4"; return false; } const u8* s = U(sb);
        bs = 1024u << R32(s + 24); if (bs > 65536) { err = "tamanho de bloco inválido"; return false; } ipg = R32(s + 40); bpg = R32(s + 32); ninodes = R32(s + 0); incompat = R32(s + 96); first_data = R32(s + 20);
        isz = R32(s + 76) >= 1 ? R16(s + 88) : 128; if (isz < 128 || isz > 4096) { err = "tamanho de inode inválido"; return false; } dsz = (incompat & 0x80) ? R16(s + 254) : 32; if (dsz < 32) dsz = 32;
        nblocks = R32(s + 4) | ((incompat & 0x80) ? (u64)R32(s + 336) << 32 : 0); label = ascii_label(s + 120, 16); uuid = uuid_str(s + 104);
        gdt_off = (u64)(first_data + 1) * bs; if (bs > 1024) gdt_off = bs; if (!ipg || !bpg) { err = "superbloco inconsistente"; return false; }
        if (incompat & 0x10) { err = "meta_bg não suportado"; return false; } return true; }
    Bytes rblk(u64 blk, u64 n = 1) { return rd(blk * bs, n * bs); }
    Inode get(u32 ino) {
        Inode in; if (!ino || ino > ninodes) return in; u32 g = (ino - 1) / ipg, idx = (ino - 1) % ipg; Bytes gd = rd(gdt_off + (u64)g * dsz, dsz); if (gd.size() < dsz) return in;
        u64 tbl = R32(U(gd) + 8) | ((dsz >= 64) ? (u64)R32(U(gd) + 0x28) << 32 : 0); Bytes raw = rd(tbl * bs + (u64)idx * isz, isz); if (raw.size() < 128) return in; const u8* p = U(raw);
        in.mode = R16(p); in.size = R32(p + 4) | ((u64)R32(p + 108) << 32); in.mtime = R32(p + 16); in.flags = R32(p + 32); memcpy(in.blk, p + 40, 60); in.ok = in.mode != 0 || in.size != 0; if ((in.mode & 0xF000) != 0x8000) in.size = (in.mode & 0xF000) == 0x4000 ? R32(p + 4) : in.size; return in; }
    void ext_runs(const u8* node, int depth, std::vector<Run>& out) {
        const u8* h = node; if (R16(h) != 0xF30A) return; u16 n = R16(h + 2), dp = R16(h + 6);
        for (u16 i = 0; i < n; i++) { const u8* e = h + 12 + 12 * i;
            if (dp == 0) { u32 lb = R32(e); u16 len = R16(e + 4); bool uninit = len > 32768; if (uninit) len -= 32768; u64 pb = R32(e + 8) | ((u64)R16(e + 6) << 32); out.push_back({lb, len, uninit ? 0 : pb}); }
            else if (depth < 6) { u64 leaf = R32(e + 4) | ((u64)R16(e + 8) << 32); Bytes nb = rblk(leaf); if (nb.size() >= bs) ext_runs(U(nb), depth + 1, out); } }
    }
    void map_runs(u32 blk, int level, u64& lb, u64 limit, std::vector<Run>& out) {   // blocos indiretos
        if (!blk) { u64 span = 1; for (int i = 0; i < level; i++) span *= bs / 4; lb += span; return; }
        if (level == 0) { out.push_back({lb++, 1, blk}); return; }
        Bytes ib = rblk(blk); if (ib.size() < bs) return; for (u32 i = 0; i < bs / 4 && lb < limit; i++) map_runs(R32(U(ib) + 4 * i), level - 1, lb, limit, out);
    }
    std::vector<Run> runs(const Inode& in) {
        std::vector<Run> r; u64 nb = (in.size + bs - 1) / bs;
        if (in.flags & 0x80000) ext_runs(in.blk, 0, r);
        else { u64 lb = 0; for (int i = 0; i < 12; i++) map_runs(R32(in.blk + 4 * i), 0, lb, nb, r); for (int lv = 1; lv <= 3 && lb < nb; lv++) map_runs(R32(in.blk + 48 + 4 * (lv - 1)), lv, lb, nb, r); }
        std::sort(r.begin(), r.end(), [](const Run& a, const Run& b) { return a.lblk < b.lblk; }); return r; }
    // envia o conteúdo em pedaços; false se o sink pediu para parar
    bool read_data(const Inode& in, const std::function<bool(const u8*, size_t)>& sink, std::string* warn = nullptr) {
        if (in.flags & 0x10000000) { size_t n = (size_t)std::min<u64>(in.size, 60); if (in.size > 60 && warn) *warn = "dados em linha (inline_data) parciais"; return sink(in.blk, n); }
        auto rs = runs(in); u64 pos = 0; std::vector<u8> zero(1 << 20, 0);
        auto hole = [&](u64 n) { while (n) { size_t k = (size_t)std::min<u64>(n, zero.size()); if (!sink(zero.data(), k)) return false; n -= k; } return true; };
        for (auto& r : rs) { u64 start = r.lblk * bs; if (start >= in.size) break; if (start > pos) { if (!hole(start - pos)) return false; pos = start; } else if (start < pos) continue;
            u64 len = std::min<u64>(r.len * bs, in.size - pos); if (!r.pblk) { if (!hole(len)) return false; pos += len; continue; }
            for (u64 o = 0; o < len;) { u64 n = std::min<u64>(len - o, 4 * MB); Bytes d = rd(r.pblk * bs + o, n); if (d.size() < n) { d.resize(n, 0); if (warn) *warn = "blocos ilegíveis (zerados)"; } if (!sink(U(d), (size_t)n)) return false; o += n; }
            pos += len; }
        if (pos < in.size) return hole(in.size - pos); return true; }
    std::vector<ExtEntry> list(u32 dir_ino) {
        std::vector<ExtEntry> out; Inode d = get(dir_ino); if (!d.ok || (d.mode & 0xF000) != 0x4000) return out; Bytes all; read_data(d, [&](const u8* p, size_t n) { all.append((const char*)p, n); return all.size() < 256 * MB; });
        const u8* p = U(all); for (size_t o = 0; o + 8 <= all.size();) { u32 ino = R32(p + o); u16 rl = R16(p + o + 4); u8 nl = p[o + 6], ft = p[o + 7]; if (rl < 8 || o + rl > all.size() || (size_t)nl + 8 > rl) break;
            if (ino && nl) { std::string nm((const char*)p + o + 8, nl); if (nm != "." && nm != "..") { ExtEntry e; e.name = nm; e.ino = ino; Inode c = get(ino); if (c.ok) { u16 t = c.mode & 0xF000; e.type = t == 0x4000 ? 2 : t == 0xA000 ? 7 : t == 0x8000 ? 1 : 0; e.size = c.size; e.mtime = c.mtime; e.mode = c.mode; } else e.type = ft == 2 ? 2 : 1; out.push_back(e); } }
            o += rl; }
        std::sort(out.begin(), out.end(), [](const ExtEntry& a, const ExtEntry& b) { if ((a.type == 2) != (b.type == 2)) return a.type == 2; return lower(a.name) < lower(b.name); }); return out; }
};
static std::string win_safe(std::string n) { for (auto& c : n) if (strchr("<>:\"/\\|?*", c) || (u8)c < 32) c = '_'; while (!n.empty() && (n.back() == '.' || n.back() == ' ')) n.pop_back(); if (n.empty()) n = "_"; static const char* res[] = {"con", "prn", "aux", "nul", "com1", "com2", "lpt1", "lpt2"}; std::string l = lower(n.substr(0, n.find('.'))); for (auto r : res) if (l == r) n = "_" + n; return n; }
struct ExtractStats { u64 files = 0, bytes = 0, dirs = 0, skipped = 0, failed = 0; std::vector<std::string> notes; };
static void set_mtime(const fsys::path& p, i64 t) { if (t <= 0) return; HANDLE h = CreateFileW(p.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0); if (h == INVALID_HANDLE_VALUE) return; u64 x = ((u64)t + 11644473600ULL) * 10000000ULL; FILETIME ft{(DWORD)x, (DWORD)(x >> 32)}; SetFileTime(h, 0, 0, &ft); CloseHandle(h); }
// Extrai uma entrada (arquivo ou pasta inteira) para dst. Links simbólicos/dispositivos são ignorados.
static void extract(ExtFs& fs, const ExtEntry& e, const fsys::path& dst, Control& ctl, ExtractStats& st, int depth = 0) {
    if (ctl.cancel || depth > 64) return; std::error_code ec; fsys::path me = dst / fsys::u8path(win_safe(e.name)); for (int k = 2; fsys::exists(me, ec) && k < 1000; k++) me = dst / fsys::u8path(win_safe(e.name) + " (" + std::to_string(k) + ")");
    if (e.type == 2) { fsys::create_directories(me, ec); st.dirs++; for (auto& c : fs.list(e.ino)) extract(fs, c, me, ctl, st, depth + 1); set_mtime(me, e.mtime); return; }
    if (e.type != 1) { st.skipped++; return; }
    ExtFs::Inode in = fs.get(e.ino); if (!in.ok) { st.failed++; return; } if (in.flags & 0x800) { st.skipped++; if (st.notes.size() < 5) st.notes.push_back(e.name + ": arquivo criptografado"); return; }
    fsys::create_directories(me.parent_path(), ec); FILE* f = _wfopen(me.c_str(), L"wb"); if (!f) { st.failed++; return; } std::string warn; u64 w = 0;
    bool done = fs.read_data(in, [&](const u8* p, size_t n) { if (ctl.cancel) return false; fwrite(p, 1, n, f); w += n; st.bytes += n; return true; }, &warn); fclose(f);
    if (!done) { fsys::remove(me, ec); return; } st.files++; set_mtime(me, e.mtime); if (!warn.empty() && st.notes.size() < 5) st.notes.push_back(e.name + ": " + warn); ctl.progress(st.bytes, 0, "Extraindo… " + std::to_string(st.files) + " arquivos · " + fmt_size(st.bytes));
}
}  // namespace fi
