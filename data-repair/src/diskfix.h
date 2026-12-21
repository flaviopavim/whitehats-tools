#pragma once
// Reparo do setor zero (MBR) e das tabelas GPT. ESCREVE no disco — sempre com backup antes e conferência depois.
// Trabalha sobre um Device (disco físico ou arquivo de imagem), então é testável em imagens.
#include "disk.h"

struct Device {
    HANDLE h = INVALID_HANDLE_VALUE; std::string path; u32 sector = 512; u64 size = 0; bool writable = false;
    bool open(const std::string& p, u32 sec, bool rw, std::string& err) {
        path = p; sector = sec; writable = rw; std::wstring w = wide(p);
        h = CreateFileW(w.c_str(), rw ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "acesso negado (execute como Administrador)" : "não foi possível abrir " + p; return false; }
        GET_LENGTH_INFORMATION li; DWORD r;
        if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &r, 0)) size = li.Length.QuadPart; else { LARGE_INTEGER s; GetFileSizeEx(h, &s); size = s.QuadPart; }
        if (rw) DeviceIoControl(h, FSCTL_ALLOW_EXTENDED_DASD_IO, 0, 0, 0, 0, &r, 0);
        return true;
    }
    ~Device() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    Bytes read(u64 off, u64 n) {
        if (!n || h == INVALID_HANDLE_VALUE) return {}; u64 a = off - off % sector, e = (off + n + sector - 1) / sector * sector;
        if (size) { if (a >= size) return {}; e = std::min(e, size / sector * sector); }
        Bytes b(e - a, 0); LARGE_INTEGER li; li.QuadPart = a; SetFilePointerEx(h, li, 0, FILE_BEGIN); DWORD r = 0;
        if (!ReadFile(h, b.data(), (DWORD)b.size(), &r, 0)) return {}; b.resize(r); return off - a < b.size() ? b.substr(off - a, n) : Bytes();
    }
    ReadFn reader() { return [this](u64 o, u64 n) { return read(o, n); }; }
    void write(u64 off, const Bytes& d) {
        if (!writable) throw std::runtime_error("dispositivo aberto somente para leitura");
        if (off % sector || d.size() % sector) throw std::runtime_error("escrita precisa estar alinhada ao setor");
        LARGE_INTEGER li; li.QuadPart = off; SetFilePointerEx(h, li, 0, FILE_BEGIN); DWORD w = 0;
        if (!WriteFile(h, d.data(), (DWORD)d.size(), &w, 0) || w != d.size()) throw std::runtime_error("falha de escrita (código " + std::to_string(GetLastError()) + ")");
        FlushFileBuffers(h);
    }
    void refresh() { DWORD r; DeviceIoControl(h, IOCTL_DISK_UPDATE_PROPERTIES, 0, 0, 0, 0, &r, 0); }   // o Windows relê a tabela
};

// ---- backup (arquivo .frbk): 34 primeiros + 33 últimos setores
struct BackupFile { u32 sector = 512; u64 disk_size = 0; Bytes head, tail; };

static void make_backup(Device& d, const std::string& path) {
    BackupFile b; b.sector = d.sector; b.disk_size = d.size; b.head = d.read(0, (u64)34 * d.sector);
    u64 tn = std::min<u64>((u64)33 * d.sector, d.size); b.tail = d.size ? d.read(d.size - tn, tn) : Bytes();
    fsys::create_directories(fsys::absolute(fsys::u8path(path)).parent_path());
    FILE* f = _wfopen(wide(path).c_str(), L"wb"); if (!f) throw std::runtime_error("não foi possível criar o backup " + path);
    u32 hdr[6] = {0x4B425246u /*FRBK*/, 1, b.sector, (u32)b.head.size(), (u32)b.tail.size(), 0}; u64 sz = b.disk_size; u32 c1 = crc32(U(b.head), b.head.size()), c2 = crc32(U(b.tail), b.tail.size());
    fwrite(hdr, 4, 5, f); fwrite(&sz, 8, 1, f); fwrite(&c1, 4, 1, f); fwrite(&c2, 4, 1, f); fwrite(b.head.data(), 1, b.head.size(), f); fwrite(b.tail.data(), 1, b.tail.size(), f); fclose(f);
}
static BackupFile read_backup(const std::string& path) {
    FILE* f = _wfopen(wide(path).c_str(), L"rb"); if (!f) throw std::runtime_error("não foi possível abrir " + path);
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); Bytes all(n, 0); fread(all.data(), 1, n, f); fclose(f);
    BackupFile b;
    if (n == 512) { if ((u8)all[510] != 0x55 || (u8)all[511] != 0xAA) throw std::runtime_error("arquivo de 512 bytes sem assinatura 55AA — não é um setor 0 válido"); b.head = all; return b; }
    if (n < 36 || R32(U(all)) != 0x4B425246u) throw std::runtime_error("arquivo não é um backup deste programa nem um setor 0 de 512 bytes");
    const u8* p = U(all); b.sector = R32(p + 8); u32 hl = R32(p + 12), tl = R32(p + 16); b.disk_size = R64(p + 20); u32 c1 = R32(p + 28), c2 = R32(p + 32);
    if (36 + (u64)hl + tl > (u64)n) throw std::runtime_error("backup truncado");
    b.head = all.substr(36, hl); b.tail = all.substr(36 + hl, tl);
    if (crc32(U(b.head), hl) != c1 || crc32(U(b.tail), tl) != c2) throw std::runtime_error("backup corrompido (CRC não confere)");
    return b;
}
static std::string default_backup_path(const std::string& devpath) {
    wchar_t docs[MAX_PATH] = {}; SHGetFolderPathW(0, CSIDL_PERSONAL, 0, 0, docs); std::string n; for (char c : devpath) n += isalnum((u8)c) ? c : '_';
    SYSTEMTIME t; GetLocalTime(&t); char ts[40]; snprintf(ts, sizeof ts, "%04d%02d%02d_%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return utf8((const char16_t*)docs, wcslen(docs)) + "\\RecuperadorBackups\\setor0_" + n + "_" + ts + ".frbk";
}

// ---- construção de MBR/GPT
struct Plan { std::string title, summary; std::vector<std::pair<u64, Bytes>> writes; };
static u8 mbr_type_for_fs(const std::string& fs) { return fs == "FAT32" ? 0x0C : fs == "FAT16" ? 0x0E : fs == "FAT12" ? 0x01 : 0x07; }

static Bytes build_mbr(const Bytes& sec0, std::vector<Partition> parts, u32 sector, int active = -1) {
    if (parts.size() > 4) throw std::runtime_error("MBR comporta no máximo 4 partições primárias (use GPT).");
    Bytes b = sec0.size() >= 512 ? sec0.substr(0, 512) : Bytes(512, 0);
    if (!R32(U(b) + 440)) { std::mt19937 r{std::random_device{}()}; u32 v = r() | 1; memcpy(&b[440], &v, 4); }
    memset(&b[446], 0, 64); std::sort(parts.begin(), parts.end(), [](auto& x, auto& y) { return x.start < y.start; });
    for (size_t i = 0; i < parts.size(); i++) {
        auto& p = parts[i]; u64 lba = p.start / sector, cnt = p.size / sector;
        if (lba >= (1ull << 32) || cnt >= (1ull << 32) || lba + cnt > (1ull << 32)) throw std::runtime_error("partição além de 2 TiB não cabe em MBR (use GPT).");
        u8 t = (!p.type_id.empty() && p.type_id.size() <= 2) ? (u8)strtoul(p.type_id.c_str(), 0, 16) : mbr_type_for_fs(p.fs);
        u8* e = (u8*)&b[446 + 16 * i]; e[0] = (active == p.index || (active < 0 && p.active)) ? 0x80 : 0; e[1] = e[2] = e[3] = 0xFE; e[1] = 0xFE; e[2] = 0xFF; e[3] = 0xFF; e[4] = t; e[5] = 0xFE; e[6] = e[7] = 0xFF;
        u32 l = (u32)lba, c = (u32)cnt; memcpy(e + 8, &l, 4); memcpy(e + 12, &c, 4);
    }
    b[510] = (char)0x55; b[511] = (char)0xAA; return b;
}
static Bytes protective_mbr(u32 sector, u64 total, const Bytes& sec0) {
    Bytes b = sec0.size() >= 512 ? sec0.substr(0, 512) : Bytes(512, 0); memset(&b[446], 0, 64);
    u8* e = (u8*)&b[446]; e[2] = 2; e[4] = 0xEE; e[5] = e[6] = e[7] = 0xFF; u32 one = 1, cnt = (u32)std::min<u64>(total - 1, 0xFFFFFFFFull); memcpy(e + 8, &one, 4); memcpy(e + 12, &cnt, 4);
    b[510] = (char)0x55; b[511] = (char)0xAA; return b;
}
struct GptImage { Bytes primary_hdr, entries, backup_hdr; u64 backup_entries_lba; };
static GptImage build_gpt(u64 total, u32 sector, const std::vector<Partition>& parts, const std::string& disk_guid, u32 n = 128, u32 esz = 128) {
    if (parts.size() > n) throw std::runtime_error("partições demais para a tabela GPT");
    Bytes raw((size_t)n * esz, 0);
    for (size_t i = 0; i < parts.size(); i++) {
        auto& p = parts[i]; std::string tid = p.type_id.size() > 4 ? p.type_id : (p.fs == "FAT32" && p.size < (600ull << 20) ? GPT_ESP : GPT_BASIC);
        u8* e = (u8*)&raw[i * esz]; guid_parse(tid, e); guid_parse(p.guid.empty() ? new_guid() : p.guid, e + 16);
        u64 f = p.start / sector, l = p.end() / sector - 1; memcpy(e + 32, &f, 8); memcpy(e + 40, &l, 8); memcpy(e + 48, &p.attrs, 8);
        for (size_t k = 0; k < 36 && k < p.name.size(); k++) { u16 c = (u8)p.name[k]; memcpy(e + 56 + 2 * k, &c, 2); }   // nome: ASCII/Latin-1
    }
    u32 entSectors = (u32)((raw.size() + sector - 1) / sector); u64 first = 2 + entSectors, last = total - 2 - entSectors; u32 ecrc = crc32(U(raw), raw.size());
    u8 dg[16]; guid_parse(disk_guid.empty() ? new_guid() : disk_guid, dg);
    auto header = [&](u64 cur, u64 bak, u64 entLba) { Bytes h(92, 0); u8* p = (u8*)h.data(); memcpy(p, "EFI PART", 8); u32 v = 0x00010000, hs = 92; memcpy(p + 8, &v, 4); memcpy(p + 12, &hs, 4);
        memcpy(p + 24, &cur, 8); memcpy(p + 32, &bak, 8); memcpy(p + 40, &first, 8); memcpy(p + 48, &last, 8); memcpy(p + 56, dg, 16); memcpy(p + 72, &entLba, 8); memcpy(p + 80, &n, 4); memcpy(p + 84, &esz, 4); memcpy(p + 88, &ecrc, 4);
        u32 c = crc32(p, 92); memcpy(p + 16, &c, 4); h.resize(sector, 0); return h; };
    raw.resize((size_t)entSectors * sector, 0);
    return {header(1, total - 1, 2), raw, header(total - 1, 1, total - 1 - entSectors), total - 1 - entSectors};
}
static void check_partitions(std::vector<Partition> parts, u64 disk_size, u32 sector) {
    std::sort(parts.begin(), parts.end(), [](auto& a, auto& b) { return a.start < b.start; });
    for (auto& p : parts) {
        if (p.start % sector || p.size % sector || !p.size) throw std::runtime_error("partição " + std::to_string(p.index) + ": início/tamanho não alinhados ao setor");
        if (p.end() > disk_size) throw std::runtime_error("partição " + std::to_string(p.index) + " ultrapassa o fim do disco");
    }
    for (size_t i = 1; i < parts.size(); i++) if (parts[i - 1].end() > parts[i].start) throw std::runtime_error("partições " + std::to_string(parts[i - 1].index) + " e " + std::to_string(parts[i].index) + " se sobrepõem");
}
static Plan plan_write_mbr(Device& d, const std::vector<Partition>& parts, int active = -1) {
    for (auto& p : parts) if (p.logical) throw std::runtime_error("o disco tem partições lógicas (estendida); este programa não regrava esse tipo de MBR — use o Gerenciamento de Disco.");
    check_partitions(parts, d.size, d.sector); Plan pl; pl.title = "Gravar tabela MBR"; pl.writes.push_back({0, build_mbr(d.read(0, 512), parts, d.sector, active)});
    pl.summary = "O setor 0 será reescrito com:\r\n"; for (auto& p : parts) pl.summary += "  " + std::to_string(p.index) + ": início " + std::to_string(p.start / d.sector) + " · " + fmt_size(p.size) + " · " + (p.fs.empty() ? p.type_name : p.fs) + "\r\n"; return pl;
}
static Plan plan_write_gpt(Device& d, const std::vector<Partition>& parts, const std::string& disk_guid = "") {
    check_partitions(parts, d.size, d.sector); u32 s = d.sector; u64 total = d.size / s;
    std::string g = disk_guid; if (g.empty()) { auto o = read_gpt(d.reader(), s, 1); if (!o) o = read_gpt(d.reader(), s, total - 1); if (o) g = o->disk_guid; }
    GptImage im = build_gpt(total, s, parts, g); u64 first = 2 + im.entries.size() / s;
    for (auto& p : parts) if (p.start / s < first || p.end() / s > total - 1 - im.entries.size() / s) throw std::runtime_error("partição " + std::to_string(p.index) + " invade a área reservada da GPT");
    Plan pl; pl.title = "Gravar tabela GPT"; pl.summary = "MBR protetor + GPT primária + GPT de backup com " + std::to_string(parts.size()) + " partição(ões).";
    pl.writes = {{0, protective_mbr(s, total, d.read(0, 512))}, {s, im.primary_hdr}, {2ull * s, im.entries}, {im.backup_entries_lba * s, im.entries}, {(total - 1) * s, im.backup_hdr}}; return pl;
}
// Copia a GPT boa (primária ou de backup) por cima da danificada.
static Plan plan_repair_gpt(Device& d) {
    u32 s = d.sector; u64 total = d.size / s; auto gp = read_gpt(d.reader(), s, 1), gb = read_gpt(d.reader(), s, total - 1);
    if (gp && gb && gp->crc_ok && gb->crc_ok) throw std::runtime_error("As duas GPT estão íntegras — nada a reparar.");
    const Gpt* good = (gp && gp->crc_ok) ? &*gp : (gb && gb->crc_ok) ? &*gb : nullptr;
    if (!good) throw std::runtime_error("Nenhuma das duas GPT está íntegra. Use 'Partições perdidas' e reconstrua a tabela.");
    std::vector<Partition> parts; int i = 1;
    for (auto& p : good->parts) { Partition q; q.index = i++; q.start = p.first * s; q.size = (p.last - p.first + 1) * s; q.type_id = p.type; q.guid = p.guid; q.name = p.name; q.attrs = p.attrs; parts.push_back(q); }
    GptImage im = build_gpt(total, s, parts, good->disk_guid, good->n, good->esz); Plan pl; pl.title = "Reparar GPT";
    pl.summary = std::string("A cópia ") + (good == &*gb ? "de backup" : "primária") + " é válida (" + std::to_string(parts.size()) + " partições). Será usada para refazer a outra.";
    Bytes s0 = d.read(0, 512); if (!(s0.size() >= 512 && (u8)s0[510] == 0x55 && (u8)s0[511] == 0xAA && (u8)s0[450] == 0xEE)) pl.writes.push_back({0, protective_mbr(s, total, s0)});
    pl.writes.push_back({s, im.primary_hdr}); pl.writes.push_back({2ull * s, im.entries}); pl.writes.push_back({im.backup_entries_lba * s, im.entries}); pl.writes.push_back({(total - 1) * s, im.backup_hdr}); return pl;
}
static Plan plan_restore(Device& d, const std::string& path, bool include_tail = true) {
    BackupFile b = read_backup(path);
    if (b.disk_size) { if (b.sector != d.sector) throw std::runtime_error("tamanho de setor diferente do backup"); if (b.disk_size != d.size) throw std::runtime_error("o backup é de um disco de " + std::to_string(b.disk_size) + " bytes; este tem " + std::to_string(d.size)); }
    Plan pl; if (b.head.size() == 512) { pl.title = "Restaurar setor 0"; pl.summary = "Somente o setor 0 (MBR) será restaurado."; pl.writes.push_back({0, b.head}); return pl; }
    pl.title = "Restaurar backup"; pl.writes.push_back({0, b.head}); if (include_tail && !b.tail.empty()) pl.writes.push_back({d.size - b.tail.size(), b.tail});
    pl.summary = "Serão restaurados os " + std::to_string(b.head.size() / d.sector) + " primeiros setores" + (include_tail && !b.tail.empty() ? " e os " + std::to_string(b.tail.size() / d.sector) + " últimos." : "."); return pl;
}
// Backup obrigatório -> escrita -> conferência por leitura. Devolve o caminho do backup.
static std::string apply_plan(Device& d, const Plan& pl, std::string backup = "") {
    if (!d.writable) throw std::runtime_error("dispositivo aberto somente para leitura");
    if (backup.empty()) backup = default_backup_path(d.path); make_backup(d, backup); read_backup(backup);
    for (auto& [off, data] : pl.writes) d.write(off, data);
    for (auto& [off, data] : pl.writes) if (d.read(off, data.size()) != data) throw std::runtime_error("conferência falhou no offset " + std::to_string(off) + ": o disco não guardou a escrita");
    d.refresh(); return backup;
}
