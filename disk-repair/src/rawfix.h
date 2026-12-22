#pragma once
// Volumes that Windows shows as RAW. Two ways back:
//  1) boot_rescue(): read only. Finds the spare boot sector, or rebuilds one from the $MFT, and shows it to the file
//     system reader in memory, so the files are listed with their original names and folders.
//  2) plan_repair_boot(): writes the spare boot sector over the damaged one, so Windows mounts the volume again.
#include "diskfix.h"

namespace rawfix {

static bool boot_known(const Bytes& b) { return b.size() >= 512 && (!memcmp(&b[3], "NTFS    ", 8) || !memcmp(&b[3], "EXFAT   ", 8) || !memcmp(&b[0x52], "FAT32   ", 8)); }
static bool signed55aa(const Bytes& b) { return b.size() >= 512 && (u8)b[510] == 0x55 && (u8)b[511] == 0xAA; }

// Spare boot sector of an NTFS / FAT32 / exFAT volume of `size` bytes. `rd` reads relative to the volume start.
struct Spare { std::string fs; u64 off = 0; u32 bytes = 512; };
static bool valid_ntfs(const ReadFn& rd, const Bytes& b, u64 at) {
    if (!signed55aa(b) || memcmp(&b[3], "NTFS    ", 8)) return false; const u8* p = U(b); u32 bps = R16(p + 11), spc = p[13]; if (spc > 128) spc = 1u << (256 - spc);
    if (bps < 512 || (bps & (bps - 1)) || !spc) return false;
    if (at && R64(p + 0x28) * bps != at) return false;   // the copy sits right after the last sector of the volume
    Bytes m = rd(R64(p + 0x30) * spc * bps, 4); return m == "FILE";
}
static bool find_spare(const ReadFn& rd, u64 size, Spare& out) {
    Bytes f = rd(6 * 512, 512); if (signed55aa(f) && !memcmp(&f[0x52], "FAT32   ", 8)) { out = {"FAT32", 6 * 512, 512}; return true; }
    Bytes x = rd(12 * 512, 12 * 512);
    if (x.size() == 12 * 512 && !memcmp(&x[3], "EXFAT   ", 8)) {   // the whole 12-sector boot region, checked by its checksum sector
        u32 sum = 0; for (u32 i = 0; i < 11 * 512; i++) { if (i == 106 || i == 107 || i == 112) continue; sum = ((sum & 1) ? 0x80000000u : 0) + (sum >> 1) + (u8)x[i]; }
        if (R32(U(x) + 11 * 512) == sum) { out = {"exFAT", 12 * 512, 12 * 512}; return true; }
    }
    u64 end = size / 512 * 512, span = std::min<u64>(end, 4 * MB); Bytes tail = rd(end - span, span);
    for (u64 o = tail.size() >= 512 ? (tail.size() - 512) / 512 * 512 : 0; tail.size() >= 512; o -= 512) {
        u64 at = end - span + o; if (at && valid_ntfs(rd, tail.substr(o, 512), at)) { out = {"NTFS", at, 512}; return true; }
        if (!o) break;
    }
    return false;
}

// Both boot sectors lost: the first $MFT record says at which cluster it starts; its position then gives the cluster size.
static Bytes make_ntfs_boot(u64 volume_size, u32 cluster, u64 mft_lcn, u32 record) {
    Bytes b(512, 0); u8* p = (u8*)&b[0]; u16 bps = 512; u64 total = volume_size / 512 - 1, mirr = 2;
    memcpy(p + 3, "NTFS    ", 8); memcpy(p + 11, &bps, 2); u32 spc = cluster / 512; if (spc <= 128) p[13] = (u8)spc; else { int k = 0; while ((1u << k) < spc) k++; p[13] = (u8)(256 - k); }
    memcpy(p + 0x28, &total, 8); memcpy(p + 0x30, &mft_lcn, 8); memcpy(p + 0x38, &mirr, 8);
    int k = 0; while ((1u << k) < record) k++; p[0x40] = (u8)(256 - k); p[510] = 0x55; p[511] = 0xAA; return b;
}
static Bytes rebuild_ntfs(const ReadFn& rd, u64 size, Control* ctl, u64 limit = 8ull * 1024 * MB) {
    u64 end = std::min(size, limit); const u64 CH = 8 * MB;
    for (u64 pos = 0; pos < end; pos += CH) {
        if (ctl && ctl->cancel) break; if (ctl) ctl->progress(pos, end, "Looking for the file table ($MFT)…");
        Bytes c = rd(pos, CH + 4096);
        for (u64 o = 0; o + 1024 <= c.size() && o < CH; o += 512) {
            if (memcmp(&c[o], "FILE", 4)) continue; u32 rec = R32(U(c) + o + 0x1C); if ((rec != 1024 && rec != 4096) || o + rec > c.size()) continue;
            Bytes r = c.substr(o, rec); auto pr = parse_record(r, 0); if (!pr || !pr->data || pr->data->res || pr->data->vcn || pr->data->runs.empty()) continue;
            bool mft = false; for (auto& n : pr->names) if (n.name == "$MFT") mft = true; i64 lcn = pr->data->runs[0].lcn; if (!mft || lcn <= 0) continue;
            u64 at = pos + o, cs = at / (u64)lcn; if (!at || at % (u64)lcn || cs < 512 || cs > 2 * MB || (cs & (cs - 1))) continue;   // the mirror copy fails here
            return make_ntfs_boot(size, (u32)cs, (u64)lcn, rec);
        }
    }
    return Bytes();
}
static void boot_rescue(Volume& v, Control* ctl) {
    Bytes b = v.read(0, 512); if (b.size() < 512 || boot_known(b) || !v.boot_overlay.empty()) return;
    ReadFn rd = [&v](u64 o, u64 n) { return v.read(o, n); }; Spare s;
    if (find_spare(rd, v.size(), s)) { Bytes copy = v.read(s.off, s.bytes); v.boot_overlay = copy; v.boot_note = "Damaged boot sector: reading with the spare copy (nothing was written)."; return; }
    Bytes made = rebuild_ntfs(rd, v.size(), ctl); if (!made.empty()) { v.boot_overlay = made; v.boot_note = "Both boot sectors are lost: rebuilt in memory from the $MFT (nothing was written)."; }
}

// `start`/`size`: the partition inside the disk. Only the damaged boot sector (exFAT: boot region) is overwritten.
static Plan plan_repair_boot(Device& d, u64 start, u64 size) {
    ReadFn rd = [&d, start](u64 o, u64 n) { return d.read(start + o, n); }; Spare s;
    if (boot_known(rd(0, 512))) throw std::runtime_error("The boot sector of this partition looks fine; the problem is elsewhere. Use “File recovery” on it.");
    if (!find_spare(rd, size, s)) throw std::runtime_error("No valid spare boot sector was found. Nothing was written. Use “File recovery”: it can still read an NTFS volume through its file table.");
    Plan pl; pl.title = "Repair RAW partition"; pl.writes.push_back({start, rd(s.off, s.bytes)});
    pl.summary = "A valid spare " + s.fs + " boot sector was found. It will be copied over the damaged one, so Windows can open the partition again.\r\n\r\nIf the files matter, copy them first with “File recovery”, which writes nothing to this disk.";
    return pl;
}

}  // namespace rawfix
