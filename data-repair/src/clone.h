#pragma once
// Backup/espelho de partições e discos (imagem .img/.vhd fixo, restauração e cópia direta) e conversão MBR <-> GPT.
// ESCREVE no destino: confira sempre origem/destino antes (a interface exige confirmação digitada).
#include "partitioner.h"
#include "imaging.h"
#include "fsinfo.h"

namespace cl {

// ---- VHD fixo: o arquivo é a imagem crua + rodapé de 512 bytes (o Windows monta direto em Gerenciamento de Disco)
static void be32w(u8* p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = (u8)v; }
static void be64w(u8* p, u64 v) { be32w(p, (u32)(v >> 32)); be32w(p + 4, (u32)v); }
static Bytes vhd_footer(u64 size) {
    u8 f[512] = {}; memcpy(f, "conectix", 8); be32w(f + 8, 2); be32w(f + 12, 0x00010000); be64w(f + 16, ~0ull);
    SYSTEMTIME st; GetSystemTime(&st); FILETIME ft; SystemTimeToFileTime(&st, &ft); u64 t = ((u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10000000ULL - 11644473600ULL - 946684800ULL; be32w(f + 24, (u32)t);
    memcpy(f + 28, "whdr", 4); be32w(f + 32, 0x00010000); memcpy(f + 36, "Wi2k", 4); be64w(f + 40, size); be64w(f + 48, size); be32w(f + 60, 2);
    u64 ts = size / 512; u32 spt, hds, cth; if (ts > 65535ull * 16 * 255) ts = 65535ull * 16 * 255;
    if (ts >= 65535ull * 16 * 63) { spt = 255; hds = 16; cth = (u32)(ts / spt); } else { spt = 17; cth = (u32)(ts / spt); hds = (cth + 1023) / 1024; if (hds < 4) hds = 4; if (cth >= hds * 1024 || hds > 16) { spt = 31; hds = 16; cth = (u32)(ts / spt); } if (cth >= hds * 1024) { spt = 63; hds = 16; cth = (u32)(ts / spt); } }
    u32 cyl = cth / hds; f[56] = (u8)(cyl >> 8); f[57] = (u8)cyl; f[58] = (u8)hds; f[59] = (u8)spt;
    std::string g = new_guid(); u8 id[16]; guid_parse(g, id); memcpy(f + 68, id, 16);
    u32 sum = 0; for (int i = 0; i < 512; i++) sum += f[i]; be32w(f + 64, ~sum); return Bytes((const char*)f, 512);
}
// arquivo .vhd fixo? devolve o tamanho útil (sem o rodapé), senão o tamanho do arquivo
static u64 image_payload(const std::string& path) {
    HANDLE h = CreateFileW(wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return 0; LARGE_INTEGER sz; GetFileSizeEx(h, &sz); u64 n = sz.QuadPart;
    if (n > 512) { u8 f[512]; DWORD r; LARGE_INTEGER o; o.QuadPart = n - 512; SetFilePointerEx(h, o, 0, FILE_BEGIN); if (ReadFile(h, f, 512, &r, 0) && r == 512 && !memcmp(f, "conectix", 8) && f[63] == 2 && R64(f) != 0) n -= 512; } CloseHandle(h); return n;
}

struct CopyResult { u64 copied = 0, total = 0, badBlocks = 0; bool cancelled = false, verified = false, verifyFailed = false; std::string sha256; std::vector<u64> bad; };
// lê com tolerância a erro: tenta o bloco, depois 64 KiB, depois setor a setor (zerando o que não lê)
static Bytes read_tolerant(Device& d, u64 off, u64 n, u64& badBlocks, std::vector<u64>* bad) {
    Bytes b = d.read(off, n); if (b.size() == n) return b; b.clear(); b.reserve(n); bool any = false;
    for (u64 o = 0; o < n; o += 65536) { u64 k = std::min<u64>(65536, n - o); Bytes p = d.read(off + o, k); if (p.size() == k) { b += p; continue; }
        for (u64 q = 0; q < k; q += d.sector) { u64 m = std::min<u64>(d.sector, k - q); Bytes s = d.read(off + o + q, m); if (s.size() != m) { s.assign(m, 0); any = true; if (bad) bad->push_back(off + o + q); } b += s; } }
    if (any) badBlocks++; return b;
}
// Disco/partição/arquivo -> arquivo (img ou vhd fixo). Só LÊ a origem.
static CopyResult to_image(Device& src, u64 soff, u64 len, const std::string& out, bool vhd, Control& ctl) {
    CopyResult R; R.total = len; Sha256 sha; const u64 BLK = 4 * MB; DWORD t0 = GetTickCount(); FILE* f = _wfopen(wide(out).c_str(), L"wb"); if (!f) throw std::runtime_error("não foi possível criar " + out);
    for (u64 pos = 0; pos < len && !ctl.cancel; pos += BLK) { u64 n = std::min(BLK, len - pos); Bytes d = read_tolerant(src, soff + pos, n, R.badBlocks, &R.bad); d.resize(n, 0); if (fwrite(d.data(), 1, n, f) != n) { fclose(f); throw std::runtime_error("falha ao gravar o arquivo de imagem (disco cheio?)"); } sha.update(U(d), n); R.copied = pos + n;
        double el = std::max((GetTickCount() - t0) / 1000.0, 0.001); ctl.progress(R.copied, len, "Copiando " + fmt_size(R.copied) + " / " + fmt_size(len) + " · " + fmt_size((u64)(R.copied / el)) + "/s" + (R.badBlocks ? " · blocos com erro: " + std::to_string(R.badBlocks) : "")); }
    R.cancelled = ctl.cancel; if (!R.cancelled) { if (vhd) { Bytes ft = vhd_footer(len); fwrite(ft.data(), 1, ft.size(), f); } R.sha256 = sha.hex(); } fclose(f);
    if (R.cancelled) { std::error_code ec; fsys::remove(fsys::u8path(out), ec); }
    else if (FILE* lg = _wfopen(wide(out + ".log.txt").c_str(), L"w")) { fprintf(lg, "Origem: %s\nDeslocamento: %llu\nTamanho: %llu\nSHA-256 (dados): %s\nBlocos com setores ilegíveis (zerados): %llu\n", src.path.c_str(), (unsigned long long)soff, (unsigned long long)len, R.sha256.c_str(), (unsigned long long)R.badBlocks); fclose(lg); }
    return R;
}
// Bloqueia/desmonta todos os volumes do Windows que tocam [off, off+len) do disco; mantém os handles até destruir.
struct VolLocks {
    std::vector<HANDLE> hs; ~VolLocks() { for (HANDLE h : hs) CloseHandle(h); }
    void lock(int disk, u64 off, u64 len) {
        wchar_t name[MAX_PATH]; HANDLE f = FindFirstVolumeW(name, MAX_PATH); if (f == INVALID_HANDLE_VALUE) return;
        do { std::wstring n = name; if (n.size() > 1 && n.back() == L'\\') n.pop_back();
            HANDLE h = CreateFileW(n.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) continue; alignas(8) u8 buf[1024]; DWORD r; bool hit = false;
            if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, 0, 0, buf, sizeof buf, &r, 0)) { auto* v = (VOLUME_DISK_EXTENTS*)buf; for (DWORD k = 0; k < v->NumberOfDiskExtents; k++) { auto& e = v->Extents[k]; if ((int)e.DiskNumber == disk && (u64)e.StartingOffset.QuadPart < off + len && (u64)e.StartingOffset.QuadPart + (u64)e.ExtentLength.QuadPart > off) hit = true; } }
            CloseHandle(h); if (!hit) continue;
            HANDLE w = CreateFileW(n.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (w == INVALID_HANDLE_VALUE) throw std::runtime_error("não foi possível abrir um volume do destino para bloqueá-lo");
            if (!DeviceIoControl(w, FSCTL_LOCK_VOLUME, 0, 0, 0, 0, &r, 0)) { CloseHandle(w); FindVolumeClose(f); throw std::runtime_error("Um volume do destino está em uso (feche programas/janelas que o usam, ou desconecte-o) e tente de novo."); }
            DeviceIoControl(w, FSCTL_DISMOUNT_VOLUME, 0, 0, 0, 0, &r, 0); hs.push_back(w);
        } while (FindNextVolumeW(f, name, MAX_PATH)); FindVolumeClose(f); }
};
// Copia [soff, soff+len) de src para [doff, ...) de dst. dst precisa estar aberto para escrita.
static CopyResult copy_range(Device& src, u64 soff, Device& dst, u64 doff, u64 len, Control& ctl, bool verify) {
    CopyResult R; R.total = len; if (len % dst.sector || doff % dst.sector || soff % src.sector) throw std::runtime_error("deslocamento/tamanho não alinhados ao setor");
    if (src.sector != dst.sector && (len % std::max(src.sector, dst.sector))) throw std::runtime_error("origem e destino têm tamanhos de setor diferentes (512 x 4096): a cópia direta não é segura");
    Sha256 sha; const u64 BLK = 4 * MB; DWORD t0 = GetTickCount();
    for (u64 pos = 0; pos < len && !ctl.cancel; pos += BLK) { u64 n = std::min(BLK, len - pos); Bytes d = read_tolerant(src, soff + pos, n, R.badBlocks, &R.bad); d.resize(n, 0); dst.write(doff + pos, d); sha.update(U(d), n); R.copied = pos + n;
        double el = std::max((GetTickCount() - t0) / 1000.0, 0.001); ctl.progress(R.copied, len * (verify ? 2 : 1), "Copiando " + fmt_size(R.copied) + " / " + fmt_size(len) + " · " + fmt_size((u64)(R.copied / el)) + "/s" + (R.badBlocks ? " · blocos com erro: " + std::to_string(R.badBlocks) : "")); }
    R.cancelled = ctl.cancel; if (R.cancelled) return R; R.sha256 = sha.hex();
    if (verify) { Sha256 v; for (u64 pos = 0; pos < len && !ctl.cancel; pos += BLK) { u64 n = std::min(BLK, len - pos); Bytes d = dst.read(doff + pos, n); if (d.size() != n) { R.verifyFailed = true; break; } v.update(U(d), n); ctl.progress(len + pos + n, len * 2, "Conferindo " + fmt_size(pos + n) + " / " + fmt_size(len)); }
        R.cancelled = ctl.cancel; if (!R.cancelled && !R.verifyFailed) { R.verified = v.hex() == R.sha256; R.verifyFailed = !R.verified; } }
    return R;
}
// Disco de destino depois de um espelho de disco inteiro: refaz a GPT de backup no fim (se o disco for maior) e troca os identificadores
static std::string fix_ids_after_disk_clone(Device& d, bool newIds) {
    u32 s = d.sector; u64 total = d.size / s; auto L = parse_layout(d.reader(), d.size, s); std::string msg;
    if (L.style == "GPT") { auto gp = read_gpt(d.reader(), s, 1); if (!gp) return "GPT não encontrada no destino."; std::vector<Partition> parts; int i = 1;
        for (auto& p : gp->parts) { Partition q; q.index = i++; q.start = p.first * s; q.size = (p.last - p.first + 1) * s; q.type_id = p.type; q.guid = p.guid; q.name = p.name; q.attrs = p.attrs; parts.push_back(q); }
        GptImage im = build_gpt(total, s, parts, newIds ? new_guid() : gp->disk_guid, gp->n, gp->esz); Plan pl; pl.writes = {{s, im.primary_hdr}, {2ull * s, im.entries}, {im.backup_entries_lba * s, im.entries}, {(total - 1) * s, im.backup_hdr}};
        for (auto& [o, b] : pl.writes) d.write(o, b); msg = std::string("GPT refeita no fim do disco") + (newIds ? " com novo GUID de disco." : "."); }
    else if (L.style == "MBR" && newIds) { Bytes s0 = d.read(0, 512); if (s0.size() == 512) { std::mt19937 g{std::random_device{}()}; u32 sig = g() | 1; memcpy(&s0[440], &sig, 4); Bytes full = d.read(0, s); full.replace(0, 512, s0); d.write(0, full); msg = "Nova assinatura de disco MBR gravada."; } }
    d.refresh(); return msg;
}

// ================================================================== conversão de tabela
static u8 mbr_type_from_gpt(const Partition& p, bool& drop) {
    drop = false; std::string t = p.type_id; for (auto& c : t) c = (char)tolower(c);
    if (t == "e3c9e316-0b5c-4db8-817d-f92df00215ae") { drop = true; return 0; }   // MSR: reservada vazia, não precisa existir no MBR
    if (t == GPT_ESP) return 0xEF; if (t == "de94bba4-06d1-4d40-a16a-bfd50179d6ac") return 0x27; if (t == "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f") return 0x82; if (t == "e6d6d379-f507-44c2-a23c-238f2a3df928") return 0x8E;
    if (t == "0fc63daf-8483-4772-8e79-3d69d8477de4" || t == "4f68bce3-e8cd-4db1-96e7-fbcaf984b709") return 0x83;
    if (t == GPT_BASIC) { if (p.fs == "FAT32") return 0x0C; if (p.fs == "FAT16") return 0x0E; if (p.fs == "FAT12") return 0x01; if (p.fs == "ext2/3/4" || p.fs == "ext4" || p.fs == "ext3" || p.fs == "ext2" || p.fs == "Btrfs" || p.fs == "XFS") return 0x83; return 0x07; }
    throw std::runtime_error("partição " + std::to_string(p.index) + " tem tipo GPT sem equivalente no MBR (" + p.type_name + ")");
}
static const char* gpt_guid_from_mbr(u8 t, const std::string& fs) {
    switch (t) { case 0xEF: return GPT_ESP; case 0x82: return "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f"; case 0x83: return "0fc63daf-8483-4772-8e79-3d69d8477de4"; case 0x8E: return "e6d6d379-f507-44c2-a23c-238f2a3df928"; case 0x27: return "de94bba4-06d1-4d40-a16a-bfd50179d6ac"; }
    if (fs == "ext2/3/4" || fs == "ext4" || fs == "Btrfs" || fs == "XFS") return "0fc63daf-8483-4772-8e79-3d69d8477de4"; return GPT_BASIC;
}
// MBR -> GPT sem mexer nos dados das partições (só as tabelas). Lógicas viram partições comuns.
static Plan plan_mbr_to_gpt(Device& d) {
    Layout L = parse_layout(d.reader(), d.size, d.sector); if (L.style != "MBR") throw std::runtime_error("o disco não é MBR (estilo atual: " + L.style + ")."); if (L.parts.empty()) throw std::runtime_error("o disco MBR não tem partições.");
    std::vector<Partition> parts; int i = 1; for (auto& p : L.parts) { Partition q = p; q.index = i++; q.guid = new_guid(); q.type_id = gpt_guid_from_mbr((u8)strtoul(p.type_id.c_str(), 0, 16), p.fs); q.name = p.fs.empty() ? "Partição" : p.fs; q.attrs = 0; q.logical = false; parts.push_back(q); }
    Plan pl = plan_write_gpt(d, parts, new_guid()); pl.title = "Converter MBR → GPT"; pl.summary = "As partições e seus dados NÃO são alterados; só a tabela. " + std::to_string(parts.size()) + " partição(ões) serão listadas na GPT (as lógicas viram partições comuns). O MBR passa a ser o protetor.\r\nAtenção: sistemas que iniciam por BIOS/Legacy (Windows ou Linux antigos) deixam de dar boot em disco GPT.";
    return pl;
}
static Plan plan_gpt_to_mbr(Device& d) {
    Layout L = parse_layout(d.reader(), d.size, d.sector); if (L.style != "GPT") throw std::runtime_error("o disco não é GPT (estilo atual: " + L.style + ")."); u32 s = d.sector;
    std::vector<Partition> parts; std::string dropped; int i = 1;
    for (auto& p : L.parts) { bool drop; u8 t = mbr_type_from_gpt(p, drop); if (drop) { dropped += (dropped.empty() ? "" : ", ") + std::to_string(p.index) + " (" + p.type_name + ")"; continue; }
        if (p.end() / s > 0xFFFFFFFFull || p.start / s > 0xFFFFFFFFull) throw std::runtime_error("a partição " + std::to_string(p.index) + " passa do limite de 2 TiB do MBR."); Partition q = p; q.index = i++; char tb[8]; snprintf(tb, sizeof tb, "%02x", t); q.type_id = tb; parts.push_back(q); }
    if (parts.size() > 4) throw std::runtime_error("o MBR só comporta 4 partições primárias; o disco tem " + std::to_string(parts.size()) + ". Apague/una partições antes.");
    if (parts.empty()) throw std::runtime_error("nenhuma partição conversível.");
    Plan pl = plan_write_mbr(d, parts); pl.title = "Converter GPT → MBR"; Bytes z(s, 0);
    pl.writes.push_back({s, Bytes(33ull * s - s + s, 0)});   // LBA 1..33: cabeçalho e entradas da GPT primária
    pl.writes.push_back({d.size / s * s - 33ull * s, Bytes(33ull * s, 0)});   // GPT de backup
    pl.summary += "\r\nOs cabeçalhos GPT (início e fim do disco) serão zerados para o disco não ser confundido com GPT." + (dropped.empty() ? std::string() : "\r\nPartição(ões) descartada(s) por não terem uso no MBR: " + dropped + ".");
    return pl;
}
}  // namespace cl

// partições do disco com o sistema de arquivos reconhecido (usa o leitor completo)
static void probeParts(Device& dv, Layout& L, std::vector<fi::FsInfo>* infos = nullptr) {
    if (infos) infos->clear();
    for (auto& p : L.parts) { ReadFn rd = [&dv, st = p.start, sz = p.size](u64 o, u64 n) -> Bytes { if (o >= sz) return {}; return dv.read(st + o, std::min<u64>(n, sz - o)); }; fi::FsInfo r = fi::probe(rd, p.size); p.fs = r.fs; if (p.label.empty()) p.label = r.label; if (infos) infos->push_back(r); }
}

