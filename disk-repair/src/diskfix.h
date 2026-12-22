#pragma once
// Repair of sector zero (MBR) and GPT tables. WRITES to the disk — always with a backup first and verification afterwards.
// Works over a Device (physical disk or image file), so it can be tested on images.
#include "disk.h"

struct Device {
    HANDLE h = INVALID_HANDLE_VALUE; std::string path; u32 sector = 512; u64 size = 0; bool writable = false;
    bool open(const std::string& p, u32 sec, bool rw, std::string& err) {
        path = p; sector = sec; writable = rw; std::wstring w = wide(p);
        h = CreateFileW(w.c_str(), rw ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "access denied (run as Administrator)" : "could not open " + p; return false; }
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
        if (!writable) throw std::runtime_error("device opened read-only");
        if (off % sector || d.size() % sector) throw std::runtime_error("write must be sector aligned");
        LARGE_INTEGER li; li.QuadPart = off; SetFilePointerEx(h, li, 0, FILE_BEGIN); DWORD w = 0;
        if (!WriteFile(h, d.data(), (DWORD)d.size(), &w, 0) || w != d.size()) throw std::runtime_error("write failed (code " + std::to_string(GetLastError()) + ")");
        FlushFileBuffers(h);
    }
    void refresh() { DWORD r; DeviceIoControl(h, IOCTL_DISK_UPDATE_PROPERTIES, 0, 0, 0, 0, &r, 0); }   // Windows reads the table again
};

// ---- backup (.frbk file): first 34 + last 33 sectors
struct BackupFile { u32 sector = 512; u64 disk_size = 0; Bytes head, tail; };

static void make_backup(Device& d, const std::string& path) {
    BackupFile b; b.sector = d.sector; b.disk_size = d.size; b.head = d.read(0, (u64)34 * d.sector);
    u64 tn = std::min<u64>((u64)33 * d.sector, d.size); b.tail = d.size ? d.read(d.size - tn, tn) : Bytes();
    fsys::create_directories(fsys::absolute(fsys::u8path(path)).parent_path());
    FILE* f = _wfopen(wide(path).c_str(), L"wb"); if (!f) throw std::runtime_error("could not create the backup " + path);
    u32 hdr[6] = {0x4B425246u /*FRBK*/, 1, b.sector, (u32)b.head.size(), (u32)b.tail.size(), 0}; u64 sz = b.disk_size; u32 c1 = crc32(U(b.head), b.head.size()), c2 = crc32(U(b.tail), b.tail.size());
    fwrite(hdr, 4, 5, f); fwrite(&sz, 8, 1, f); fwrite(&c1, 4, 1, f); fwrite(&c2, 4, 1, f); fwrite(b.head.data(), 1, b.head.size(), f); fwrite(b.tail.data(), 1, b.tail.size(), f); fclose(f);
}
static BackupFile read_backup(const std::string& path) {
    FILE* f = _wfopen(wide(path).c_str(), L"rb"); if (!f) throw std::runtime_error("could not open " + path);
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); Bytes all(n, 0); fread(all.data(), 1, n, f); fclose(f);
    BackupFile b;
    if (n == 512) { if ((u8)all[510] != 0x55 || (u8)all[511] != 0xAA) throw std::runtime_error("512-byte file without the 55AA signature: not a valid sector 0"); b.head = all; return b; }
    if (n < 36 || R32(U(all)) != 0x4B425246u) throw std::runtime_error("file is neither a backup from this program nor a 512-byte sector 0");
    const u8* p = U(all); b.sector = R32(p + 8); u32 hl = R32(p + 12), tl = R32(p + 16); b.disk_size = R64(p + 20); u32 c1 = R32(p + 28), c2 = R32(p + 32);
    if (36 + (u64)hl + tl > (u64)n) throw std::runtime_error("truncated backup");
    b.head = all.substr(36, hl); b.tail = all.substr(36 + hl, tl);
    if (crc32(U(b.head), hl) != c1 || crc32(U(b.tail), tl) != c2) throw std::runtime_error("corrupted backup (CRC does not match)");
    return b;
}
static std::string default_backup_path(const std::string& devpath) {
    wchar_t docs[MAX_PATH] = {}; SHGetFolderPathW(0, CSIDL_PERSONAL, 0, 0, docs); std::string n; for (char c : devpath) n += isalnum((u8)c) ? c : '_';
    SYSTEMTIME t; GetLocalTime(&t); char ts[40]; snprintf(ts, sizeof ts, "%04d%02d%02d_%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return utf8((const char16_t*)docs, wcslen(docs)) + "\\RecoveryBackups\\sector0_" + n + "_" + ts + ".frbk";
}

// ---- MBR/GPT construction
struct Plan { std::string title, summary; std::vector<std::pair<u64, Bytes>> writes; };
static u8 mbr_type_for_fs(const std::string& fs) { return fs == "FAT32" ? 0x0C : fs == "FAT16" ? 0x0E : fs == "FAT12" ? 0x01 : 0x07; }

static Bytes build_mbr(const Bytes& sec0, std::vector<Partition> parts, u32 sector, int active = -1) {
    if (parts.size() > 4) throw std::runtime_error("MBR holds at most 4 primary partitions (use GPT).");
    Bytes b = sec0.size() >= 512 ? sec0.substr(0, 512) : Bytes(512, 0);
    if (!R32(U(b) + 440)) { std::mt19937 r{std::random_device{}()}; u32 v = r() | 1; memcpy(&b[440], &v, 4); }
    memset(&b[446], 0, 64); std::sort(parts.begin(), parts.end(), [](auto& x, auto& y) { return x.start < y.start; });
    for (size_t i = 0; i < parts.size(); i++) {
        auto& p = parts[i]; u64 lba = p.start / sector, cnt = p.size / sector;
        if (lba >= (1ull << 32) || cnt >= (1ull << 32) || lba + cnt > (1ull << 32)) throw std::runtime_error("a partition beyond 2 TiB does not fit in MBR (use GPT).");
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
    if (parts.size() > n) throw std::runtime_error("too many partitions for the GPT table");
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
        if (p.start % sector || p.size % sector || !p.size) throw std::runtime_error("partition " + std::to_string(p.index) + ": start/size not aligned to the sector");
        if (p.end() > disk_size) throw std::runtime_error("partition " + std::to_string(p.index) + " goes past the end of the disk");
    }
    for (size_t i = 1; i < parts.size(); i++) if (parts[i - 1].end() > parts[i].start) throw std::runtime_error("partitions " + std::to_string(parts[i - 1].index) + " e " + std::to_string(parts[i].index) + " overlap");
}
static Plan plan_write_mbr(Device& d, const std::vector<Partition>& parts, int active = -1) {
    for (auto& p : parts) if (p.logical) throw std::runtime_error("the disk has logical (extended) partitions; this program does not rewrite that kind of MBR, use Disk Management.");
    check_partitions(parts, d.size, d.sector); Plan pl; pl.title = "Write MBR table"; pl.writes.push_back({0, build_mbr(d.read(0, 512), parts, d.sector, active)});
    pl.summary = "Sector 0 will be rewritten with:\r\n"; for (auto& p : parts) pl.summary += "  " + std::to_string(p.index) + ": start " + std::to_string(p.start / d.sector) + " · " + fmt_size(p.size) + " · " + (p.fs.empty() ? p.type_name : p.fs) + "\r\n"; return pl;
}
static Plan plan_write_gpt(Device& d, const std::vector<Partition>& parts, const std::string& disk_guid = "") {
    check_partitions(parts, d.size, d.sector); u32 s = d.sector; u64 total = d.size / s;
    std::string g = disk_guid; if (g.empty()) { auto o = read_gpt(d.reader(), s, 1); if (!o) o = read_gpt(d.reader(), s, total - 1); if (o) g = o->disk_guid; }
    GptImage im = build_gpt(total, s, parts, g); u64 first = 2 + im.entries.size() / s;
    for (auto& p : parts) if (p.start / s < first || p.end() / s > total - 1 - im.entries.size() / s) throw std::runtime_error("partition " + std::to_string(p.index) + " invades the GPT reserved area");
    Plan pl; pl.title = "Write GPT table"; pl.summary = "Protective MBR + primary GPT + backup GPT with " + std::to_string(parts.size()) + " partition(s).";
    pl.writes = {{0, protective_mbr(s, total, d.read(0, 512))}, {s, im.primary_hdr}, {2ull * s, im.entries}, {im.backup_entries_lba * s, im.entries}, {(total - 1) * s, im.backup_hdr}}; return pl;
}
// Copies the good GPT (primary or backup) over the damaged one.
static Plan plan_repair_gpt(Device& d) {
    u32 s = d.sector; u64 total = d.size / s; auto gp = read_gpt(d.reader(), s, 1), gb = read_gpt(d.reader(), s, total - 1);
    if (gp && gb && gp->crc_ok && gb->crc_ok) throw std::runtime_error("Both GPTs are intact, nothing to repair.");
    const Gpt* good = (gp && gp->crc_ok) ? &*gp : (gb && gb->crc_ok) ? &*gb : nullptr;
    if (!good) throw std::runtime_error("Neither GPT is intact. Use 'Lost partitions' and rebuild the table.");
    std::vector<Partition> parts; int i = 1;
    for (auto& p : good->parts) { Partition q; q.index = i++; q.start = p.first * s; q.size = (p.last - p.first + 1) * s; q.type_id = p.type; q.guid = p.guid; q.name = p.name; q.attrs = p.attrs; parts.push_back(q); }
    GptImage im = build_gpt(total, s, parts, good->disk_guid, good->n, good->esz); Plan pl; pl.title = "Repair GPT";
    pl.summary = std::string("The ") + (good == &*gb ? "backup" : "primary") + " copy is valid (" + std::to_string(parts.size()) + " partitions). It will be used to rebuild the other one.";
    Bytes s0 = d.read(0, 512); if (!(s0.size() >= 512 && (u8)s0[510] == 0x55 && (u8)s0[511] == 0xAA && (u8)s0[450] == 0xEE)) pl.writes.push_back({0, protective_mbr(s, total, s0)});
    pl.writes.push_back({s, im.primary_hdr}); pl.writes.push_back({2ull * s, im.entries}); pl.writes.push_back({im.backup_entries_lba * s, im.entries}); pl.writes.push_back({(total - 1) * s, im.backup_hdr}); return pl;
}
static Plan plan_restore(Device& d, const std::string& path, bool include_tail = true) {
    BackupFile b = read_backup(path);
    if (b.disk_size) { if (b.sector != d.sector) throw std::runtime_error("sector size differs from the backup"); if (b.disk_size != d.size) throw std::runtime_error("the backup is from a disk of " + std::to_string(b.disk_size) + " bytes; this one has " + std::to_string(d.size)); }
    Plan pl; if (b.head.size() == 512) { pl.title = "Restore sector 0"; pl.summary = "Only sector 0 (MBR) will be restored."; pl.writes.push_back({0, b.head}); return pl; }
    pl.title = "Restore backup"; pl.writes.push_back({0, b.head}); if (include_tail && !b.tail.empty()) pl.writes.push_back({d.size - b.tail.size(), b.tail});
    pl.summary = "This will restore the first " + std::to_string(b.head.size() / d.sector) + " sectors" + (include_tail && !b.tail.empty() ? " e os " + std::to_string(b.tail.size() / d.sector) + " last ones." : "."); return pl;
}
// Mandatory backup -> write -> verification by reading back. Returns the backup path.
static std::string apply_plan(Device& d, const Plan& pl, std::string backup = "") {
    if (!d.writable) throw std::runtime_error("device opened read-only");
    if (backup.empty()) backup = default_backup_path(d.path); make_backup(d, backup); read_backup(backup);
    for (auto& [off, data] : pl.writes) if (off >= (u64)34 * d.sector && (!d.size || off + data.size() <= d.size - (u64)33 * d.sector)) {   // keep the old bytes too
        Bytes old = d.read(off, data.size()); std::string p = backup + ".offset" + std::to_string(off) + ".bin"; FILE* f = _wfopen(wide(p).c_str(), L"wb"); if (!f || fwrite(old.data(), 1, old.size(), f) != old.size()) { if (f) fclose(f); throw std::runtime_error("could not create the backup " + p); } fclose(f); }
    for (auto& [off, data] : pl.writes) d.write(off, data);
    for (auto& [off, data] : pl.writes) if (d.read(off, data.size()) != data) throw std::runtime_error("verification failed at offset " + std::to_string(off) + ": the disk did not keep the write");
    d.refresh(); return backup;
}
