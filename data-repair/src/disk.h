#pragma once
// Discos físicos e tabelas de partição (MBR/GPT): enumeração, leitura e validação. Somente leitura.
#include "core.h"
#include <random>

struct Partition {
    int index = 0; u64 start = 0, size = 0; std::string type_id, type_name, name, guid, fs, label, source = "tabela", note, confidence;
    bool active = false, hidden = false, logical = false; char letter = 0; u64 attrs = 0;
    u64 end() const { return start + size; }
};
struct Layout {
    std::string style = "RAW", signature, disk_guid; std::vector<Partition> parts; std::vector<std::string> issues;
    u32 sector = 512; u64 size = 0; bool gpt_primary = false, gpt_backup = false, mbr_ok = false, boot_code = false;
};
using ReadFn = std::function<Bytes(u64, u64)>;

// ---- tabelas de tipos
static std::string mbr_type_name(u8 t) {
    switch (t) {
    case 0x00: return "Vazio"; case 0x01: return "FAT12"; case 0x04: return "FAT16 (<32 MB)"; case 0x05: return "Estendida"; case 0x06: return "FAT16"; case 0x07: return "NTFS / exFAT";
    case 0x0B: return "FAT32 (CHS)"; case 0x0C: return "FAT32 (LBA)"; case 0x0E: return "FAT16 (LBA)"; case 0x0F: return "Estendida (LBA)"; case 0x11: return "FAT12 oculta";
    case 0x14: case 0x16: return "FAT16 oculta"; case 0x17: return "NTFS oculta"; case 0x1B: return "FAT32 oculta"; case 0x1C: return "FAT32 LBA oculta"; case 0x1E: return "FAT16 LBA oculta";
    case 0x27: return "Recuperação do Windows (oculta)"; case 0x42: return "Disco dinâmico (LDM)"; case 0x82: return "Linux swap"; case 0x83: return "Linux"; case 0x85: return "Estendida Linux";
    case 0x8E: return "Linux LVM"; case 0xA5: return "FreeBSD"; case 0xAB: return "macOS boot"; case 0xAF: return "HFS/HFS+"; case 0xDE: return "Utilitário Dell (oculta)"; case 0xEE: return "GPT protetora";
    case 0xEF: return "Sistema EFI"; case 0xFD: return "Linux RAID"; }
    char b[24]; snprintf(b, sizeof b, "Tipo 0x%02X", t); return b;
}
static bool mbr_hidden(u8 t) { for (u8 x : {0x11, 0x12, 0x14, 0x16, 0x17, 0x1B, 0x1C, 0x1E, 0x27, 0xDE, 0xEF, 0x84, 0xA0}) if (x == t) return true; return false; }
static bool mbr_extended(u8 t) { return t == 0x05 || t == 0x0F || t == 0x85; }

struct GptType { const char* guid; const char* name; bool hidden; };
static const char* GPT_BASIC = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7";
static const char* GPT_ESP = "c12a7328-f81f-11d2-ba4b-00a0c91fd4b2";
static const GptType GPT_TYPES[] = {
    {"c12a7328-f81f-11d2-ba4b-00a0c91fd4b2", "Sistema EFI (ESP)", true}, {"e3c9e316-0b5c-4db8-817d-f92df00215ae", "Reservada da Microsoft (MSR)", true},
    {"ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", "Dados básicos (Windows)", false}, {"de94bba4-06d1-4d40-a16a-bfd50179d6ac", "Recuperação do Windows", true},
    {"e75caf8f-f680-4cee-afa3-b001e56efc2d", "Espaços de Armazenamento", false}, {"5808c8aa-7e8f-42e0-85d2-e1e90434cfb3", "Metadados de disco dinâmico", true},
    {"af9b60a0-1431-4f62-bc68-3311714a69ad", "Dados de disco dinâmico", false}, {"0fc63daf-8483-4772-8e79-3d69d8477de4", "Linux (dados)", false},
    {"0657fd6d-a4ab-43c4-84e5-0933c84b4f4f", "Linux swap", false}, {"e6d6d379-f507-44c2-a23c-238f2a3df928", "Linux LVM", false}, {"4f68bce3-e8cd-4db1-96e7-fbcaf984b709", "Linux raiz (x86-64)", false},
    {"21686148-6449-6e6f-744e-656564454649", "BIOS boot (GRUB)", true}, {"48465300-0000-11aa-aa11-00306543ecac", "macOS HFS+", false}, {"7c3457ef-0000-11aa-aa11-00306543ecac", "macOS APFS", false},
};

// GUID <-> texto (os três primeiros campos são little-endian no disco)
static std::string guid_str(const u8* p) {
    char b[40]; snprintf(b, sizeof b, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", R32(p), R16(p + 4), R16(p + 6), p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]); return b;
}
static bool guid_parse(const std::string& s, u8* out) {
    unsigned v[16]; if (sscanf(s.c_str(), "%2x%2x%2x%2x-%2x%2x-%2x%2x-%2x%2x-%2x%2x%2x%2x%2x%2x", &v[3], &v[2], &v[1], &v[0], &v[5], &v[4], &v[7], &v[6], &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &v[14], &v[15]) != 16) return false;
    for (int i = 0; i < 16; i++) out[i] = (u8)v[i]; return true;
}
static std::string new_guid() {
    static std::mt19937_64 rng{std::random_device{}()}; u8 b[16]; for (auto& x : b) x = (u8)rng(); b[7] = (b[7] & 0x0F) | 0x40; b[8] = (b[8] & 0x3F) | 0x80; return guid_str(b);
}

static std::string detect_fs_bytes(const Bytes& b) {
    if (b.size() < 512) return "?"; const char* p = b.data();
    if (!memcmp(p + 3, "NTFS    ", 8)) return "NTFS"; if (!memcmp(p + 3, "EXFAT   ", 8)) return "exFAT";
    if (!memcmp(p + 3, "-FVE-FS-", 8) || !memcmp(p + 160, "-FVE-FS-", 8)) return "BitLocker"; if (!memcmp(p + 3, "ReFS", 4)) return "ReFS";
    if (!memcmp(p + 0x52, "FAT32   ", 8)) return "FAT32"; if (!memcmp(p + 0x36, "FAT16", 5)) return "FAT16"; if (!memcmp(p + 0x36, "FAT12", 5)) return "FAT12";
    if (b.size() >= 1082 && (u8)p[1080] == 0x53 && (u8)p[1081] == 0xEF) return "ext2/3/4";
    if (b.find_first_not_of('\0') == std::string::npos) return "vazio";
    return "desconhecido";
}

// ---- GPT
struct GptPart { std::string type, guid, name; u64 first, last, attrs; };
struct Gpt { std::string disk_guid; std::vector<GptPart> parts; u64 cur, bak, first, last, ent_lba; u32 n, esz; bool crc_ok; Bytes raw; };
static std::optional<Gpt> read_gpt(const ReadFn& read, u32 sector, u64 lba) {
    Bytes h = read(lba * sector, 512); if (h.size() < 92 || memcmp(h.data(), "EFI PART", 8)) return std::nullopt;
    u32 hs = R32(U(h) + 12); if (hs < 92 || hs > sector || hs > h.size()) return std::nullopt;
    Bytes hb = h.substr(0, hs); memset(&hb[16], 0, 4); if (crc32(U(hb), hs) != R32(U(h) + 16)) return std::nullopt;
    Gpt g; const u8* p = U(h); g.cur = R64(p + 24); g.bak = R64(p + 32); g.first = R64(p + 40); g.last = R64(p + 48); g.disk_guid = guid_str(p + 56);
    g.ent_lba = R64(p + 72); g.n = R32(p + 80); g.esz = R32(p + 84); u32 ecrc = R32(p + 88);
    if (!g.n || g.n > 4096 || g.esz < 128 || g.esz > 1024 || (g.esz & (g.esz - 1))) return std::nullopt;
    g.raw = read(g.ent_lba * sector, (u64)g.n * g.esz); g.crc_ok = g.raw.size() == (u64)g.n * g.esz && crc32(U(g.raw), g.raw.size()) == ecrc;
    for (u32 i = 0; i < g.n && (u64)(i + 1) * g.esz <= g.raw.size(); i++) {
        const u8* e = U(g.raw) + (u64)i * g.esz; bool z = true; for (int k = 0; k < 16; k++) if (e[k]) z = false; if (z) continue;
        u64 f = R64(e + 32), l = R64(e + 40); if (l < f) continue;
        std::string nm = utf8(e + 56, 36); auto zp = nm.find('\0'); if (zp != std::string::npos) nm.resize(zp);
        g.parts.push_back({guid_str(e), guid_str(e + 16), nm, f, l, R64(e + 48)});
    }
    return g;
}

// ---- MBR/EBR
static Layout parse_layout(const ReadFn& read, u64 disk_size, u32 sector = 512) {
    Layout L; L.sector = sector; L.size = disk_size; Bytes s0 = read(0, 512);
    if (s0.size() < 512) { L.issues.push_back("Não foi possível ler o setor 0."); return L; }
    const u8* b = U(s0); L.mbr_ok = b[510] == 0x55 && b[511] == 0xAA; for (int i = 0; i < 440; i++) if (b[i]) { L.boot_code = true; break; }
    char sg[16]; snprintf(sg, sizeof sg, "%08X", R32(b + 440)); L.signature = sg;
    struct E { u8 boot, type; u32 lba, count; }; std::vector<E> ent;
    if (L.mbr_ok) for (int i = 0; i < 4; i++) { const u8* e = b + 446 + 16 * i; ent.push_back({e[0], e[4], R32(e + 8), R32(e + 12)}); }
    bool prot = false; for (auto& e : ent) if (e.type == 0xEE) prot = true;
    auto gp = read_gpt(read, sector, 1);
    auto gb = disk_size ? read_gpt(read, sector, std::max<u64>(disk_size / sector, 2) - 1) : std::nullopt;
    L.gpt_primary = gp.has_value(); L.gpt_backup = gb.has_value();
    if (!gp && sector == 512 && read(4096, 8) == "EFI PART") return parse_layout(read, disk_size, 4096);   // disco 4Kn
    const Gpt* g = gp ? &*gp : gb ? &*gb : nullptr;
    if (g) {
        L.style = "GPT"; L.disk_guid = g->disk_guid; int i = 1;
        for (auto& p : g->parts) {
            Partition q; q.index = i++; q.start = p.first * sector; q.size = (p.last - p.first + 1) * sector; q.type_id = p.type; q.guid = p.guid; q.name = p.name; q.attrs = p.attrs;
            q.type_name = "Tipo " + p.type; bool hid = false; for (auto& t : GPT_TYPES) if (p.type == t.guid) { q.type_name = t.name; hid = t.hidden; }
            q.hidden = hid || ((p.attrs >> 62) & 1) || ((p.attrs >> 63) & 1); L.parts.push_back(q);
        }
        if (!gp) L.issues.push_back("Cabeçalho GPT primário danificado — usando a cópia de backup (dá para reparar).");
        else if (!gb) L.issues.push_back("Cabeçalho GPT de backup (fim do disco) ausente ou danificado.");
        else if (!gp->crc_ok) L.issues.push_back("CRC da tabela de entradas GPT não confere.");
        if (!prot) L.issues.push_back("MBR protetor ausente (GPT sem proteção contra ferramentas antigas).");
    } else if (L.mbr_ok && std::any_of(ent.begin(), ent.end(), [](const E& e) { return e.type != 0; })) {
        L.style = "MBR"; int idx = 1;
        for (auto& e : ent) {
            if (!e.type || !e.count) continue;
            if (mbr_extended(e.type)) {                                    // cadeia de EBRs
                u64 lba = e.lba; std::set<u64> seen;
                while (lba && !seen.count(lba) && seen.size() < 128) {
                    seen.insert(lba); Bytes eb = read(lba * sector, 512);
                    if (eb.size() < 512 || (u8)eb[510] != 0x55 || (u8)eb[511] != 0xAA) { L.issues.push_back("EBR inválido no setor " + std::to_string(lba) + "."); break; }
                    const u8* x = U(eb) + 446; u8 ty = x[4]; u32 rel = R32(x + 8), cnt = R32(x + 12);
                    if (ty && cnt) { Partition q; q.index = idx++; q.start = (lba + rel) * sector; q.size = (u64)cnt * sector; char t[8]; snprintf(t, sizeof t, "%02x", ty); q.type_id = t; q.type_name = mbr_type_name(ty); q.active = x[0] & 0x80; q.hidden = mbr_hidden(ty); q.logical = true; L.parts.push_back(q); }
                    const u8* nx = U(eb) + 462; if (mbr_extended(nx[4]) && R32(nx + 8)) lba = e.lba + R32(nx + 8); else break;
                }
                continue;
            }
            Partition q; q.index = idx++; q.start = (u64)e.lba * sector; q.size = (u64)e.count * sector; char t[8]; snprintf(t, sizeof t, "%02x", e.type); q.type_id = t; q.type_name = mbr_type_name(e.type); q.active = e.boot & 0x80; q.hidden = mbr_hidden(e.type); L.parts.push_back(q);
        }
        for (auto& p : L.parts) if (disk_size && p.end() > disk_size) L.issues.push_back("Partição " + std::to_string(p.index) + " ultrapassa o tamanho do disco.");
    } else L.issues.push_back(L.mbr_ok ? "Tabela de partições vazia." : "Assinatura 55AA ausente no setor 0 (MBR inexistente ou apagado).");
    for (auto& p : L.parts) if (p.size) p.fs = detect_fs_bytes(read(p.start, 4096));
    std::vector<Partition*> ps; for (auto& p : L.parts) ps.push_back(&p); std::sort(ps.begin(), ps.end(), [](auto a, auto b) { return a->start < b->start; });
    for (size_t i = 1; i < ps.size(); i++) if (ps[i - 1]->end() > ps[i]->start && ps[i - 1]->logical == ps[i]->logical) L.issues.push_back("Partições " + std::to_string(ps[i - 1]->index) + " e " + std::to_string(ps[i]->index) + " se sobrepõem.");
    return L;
}
static std::string describe_layout(const Layout& L) {
    std::string t = "Estilo: " + L.style + "   Assinatura MBR: " + L.signature + (L.disk_guid.empty() ? "" : "   GUID: " + L.disk_guid) + "\r\n";
    if (L.style == "GPT") t += std::string("GPT primária: ") + (L.gpt_primary ? "OK" : "DANIFICADA") + "   backup: " + (L.gpt_backup ? "OK" : "DANIFICADO") + "\r\n";
    for (auto& i : L.issues) t += "⚠ " + i + "\r\n"; return t;
}

// ---- hex
static std::string hexdump(const Bytes& b, u64 base = 0, size_t limit = 512) {
    std::string out; char tmp[16];
    for (size_t i = 0; i < b.size() && i < limit; i += 16) {
        snprintf(tmp, sizeof tmp, "%08llx  ", (unsigned long long)(base + i)); out += tmp;
        for (size_t k = 0; k < 16; k++) { if (i + k < b.size()) { snprintf(tmp, sizeof tmp, "%02x ", (u8)b[i + k]); out += tmp; } else out += "   "; if (k == 7) out += " "; }
        out += " "; for (size_t k = 0; k < 16 && i + k < b.size(); k++) { u8 c = b[i + k]; out += (c >= 32 && c < 127) ? (char)c : '.'; } out += "\r\n";
    }
    return out;
}

// ================================================================== discos físicos (API do Windows, sem PowerShell)
struct DLetter { char letter; u64 offset, size; };
struct DiskInfo {
    int number = 0; std::string name, serial, bus, media = "?", style = "RAW"; u64 size = 0; u32 sector = 512; bool boot = false, system = false, readonly = false;
    std::vector<DLetter> letters;
    std::string path() const { return "\\\\.\\PhysicalDrive" + std::to_string(number); }
    bool is_ssd() const { return media == "SSD" || bus == "NVMe"; }
    std::string kind() const { if (bus == "NVMe") return "NVMe (M.2/SSD)"; if (bus == "USB") return media == "SSD" ? "USB · SSD" : "USB"; if (media == "SSD") return "SSD " + bus; if (media == "HDD") return "HD " + bus; return bus.empty() ? "Disco" : bus; }
    std::string label() const { return "Disco " + std::to_string(number) + " · " + (name.empty() ? "?" : name) + " · " + fmt_size(size) + " · " + kind(); }
    std::string letters_str() const { std::string s; for (auto& l : letters) { if (!s.empty()) s += " "; s += l.letter; s += ':'; } return s; }
};
static const char* bus_name(int t) { static const char* n[] = {"?", "SCSI", "ATAPI", "ATA", "1394", "SSA", "FC", "USB", "RAID", "iSCSI", "SAS", "SATA", "SD", "MMC", "Virtual", "FBV", "Spaces", "NVMe"}; return t >= 0 && t < 18 ? n[t] : "?"; }
static std::string trim_s(std::string s) { while (!s.empty() && isspace((u8)s.back())) s.pop_back(); size_t a = 0; while (a < s.size() && isspace((u8)s[a])) a++; return s.substr(a); }

static std::vector<DiskInfo> list_disks() {
    std::vector<DiskInfo> out;
    wchar_t wd[MAX_PATH] = {}; GetWindowsDirectoryW(wd, MAX_PATH); char winLetter = (char)toupper((int)wd[0]);
    struct Ext { char letter; int disk; u64 off, len; }; std::vector<Ext> exts;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) {
        wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveTypeW(root); if (t != 2 && t != 3) continue;
        wchar_t dv[] = {L'\\', L'\\', L'.', L'\\', (wchar_t)(L'A' + i), L':', 0};
        HANDLE h = CreateFileW(dv, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) continue;
        alignas(8) u8 buf[512]; DWORD r;
        if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, 0, 0, buf, sizeof buf, &r, 0)) { auto* v = (VOLUME_DISK_EXTENTS*)buf; for (DWORD k = 0; k < v->NumberOfDiskExtents; k++) exts.push_back({(char)('A' + i), (int)v->Extents[k].DiskNumber, (u64)v->Extents[k].StartingOffset.QuadPart, (u64)v->Extents[k].ExtentLength.QuadPart}); }
        CloseHandle(h);
    }
    for (int n = 0; n < 64; n++) {
        std::wstring p = L"\\\\.\\PhysicalDrive" + std::to_wstring(n);
        HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) h = CreateFileW(p.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) continue;
        DiskInfo d; d.number = n; DWORD r;
        GET_LENGTH_INFORMATION li; if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &r, 0)) d.size = li.Length.QuadPart;
        if (!d.size) { alignas(8) u8 gb[256]; if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, 0, 0, gb, sizeof gb, &r, 0)) d.size = ((DISK_GEOMETRY_EX*)gb)->DiskSize.QuadPart; }
        STORAGE_PROPERTY_QUERY q{}; q.QueryType = PropertyStandardQuery; alignas(8) u8 buf[2048];
        q.PropertyId = StorageDeviceProperty;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &r, 0)) {
            auto* dd = (STORAGE_DEVICE_DESCRIPTOR*)buf; auto str = [&](DWORD o) { return o && o < sizeof buf ? trim_s((const char*)buf + o) : std::string(); };
            d.name = trim_s(str(dd->VendorIdOffset) + " " + str(dd->ProductIdOffset)); d.serial = str(dd->SerialNumberOffset); d.bus = bus_name((int)dd->BusType); }
        q.PropertyId = StorageDeviceSeekPenaltyProperty;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &r, 0)) d.media = ((DEVICE_SEEK_PENALTY_DESCRIPTOR*)buf)->IncursSeekPenalty ? "HDD" : "SSD";
        q.PropertyId = StorageAccessAlignmentProperty;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &r, 0)) { auto* a = (STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR*)buf; if (a->BytesPerLogicalSector) d.sector = a->BytesPerLogicalSector; }
        { std::vector<u8> lay(1 << 16); if (d.size && DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, 0, 0, lay.data(), (DWORD)lay.size(), &r, 0)) { auto* l = (DRIVE_LAYOUT_INFORMATION_EX*)lay.data(); d.style = l->PartitionStyle == PARTITION_STYLE_GPT ? "GPT" : l->PartitionStyle == PARTITION_STYLE_MBR ? "MBR" : "RAW"; } }
        if (!DeviceIoControl(h, IOCTL_DISK_IS_WRITABLE, 0, 0, 0, 0, &r, 0) && GetLastError() == ERROR_WRITE_PROTECT) d.readonly = true;
        CloseHandle(h);
        for (auto& e : exts) if (e.disk == n) { d.letters.push_back({e.letter, e.off, e.len}); if (e.letter == winLetter) d.boot = d.system = true; }
        out.push_back(std::move(d));
    }
    return out;
}
// TRIM do Windows ativo? (DisableDeleteNotify = 0 ou ausente). -1 = desconhecido
static int trim_enabled() {
    HKEY k; if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", 0, KEY_READ, &k) != ERROR_SUCCESS) return -1;
    DWORD v = 0, n = sizeof v, t = 0; LONG r = RegQueryValueExW(k, L"DisableDeleteNotify", 0, &t, (BYTE*)&v, &n); RegCloseKey(k); return r != ERROR_SUCCESS ? 1 : (v == 0 ? 1 : 0);
}
// Lê a tabela do disco (precisa de administrador). Devolve false e erro se não abrir.
static bool read_disk_layout(const DiskInfo& d, Layout& L, std::string& err) {
    HANDLE h = CreateFileW(wide(d.path()).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "Acesso negado — abra o programa como administrador." : "Não foi possível abrir " + d.path(); return false; }
    u32 s = d.sector; ReadFn rd = [&](u64 off, u64 n) -> Bytes {
        u64 a = off - off % s, e = (off + n + s - 1) / s * s; if (d.size && a >= d.size) return {}; if (d.size) e = std::min(e, d.size / s * s);
        Bytes b(e - a, 0); LARGE_INTEGER li; li.QuadPart = a; SetFilePointerEx(h, li, 0, FILE_BEGIN); DWORD r = 0; if (!ReadFile(h, b.data(), (DWORD)b.size(), &r, 0)) return {};
        b.resize(r); return off - a < b.size() ? b.substr(off - a, n) : Bytes(); };
    L = parse_layout(rd, d.size, s); CloseHandle(h);
    for (auto& p : L.parts) for (auto& l : d.letters) if (l.offset == p.start) p.letter = l.letter;
    return true;
}
