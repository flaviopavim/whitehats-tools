#pragma once
// Looks for lost/deleted partitions through boot sectors (NTFS, exFAT, FAT32, FAT16/12). Read only.
#include "disk.h"

struct BootInfo { bool ok = false; u64 size = 0, mft_off = 0, total = 0; u32 bps = 0; std::string label; };
static BootInfo parse_boot(const Bytes& b, const std::string& fs) {
    BootInfo r; if (b.size() < 512 || (u8)b[510] != 0x55 || (u8)b[511] != 0xAA) return r; const u8* p = U(b);
    if (fs == "exFAT") { if (p[0x6C] < 9 || p[0x6C] > 12) return r; r.bps = 1u << p[0x6C]; u64 t = R64(p + 0x48); if (!t) return r; r.size = t * r.bps; r.ok = true; return r; }
    r.bps = R16(p + 0x0B); if (r.bps != 512 && r.bps != 1024 && r.bps != 2048 && r.bps != 4096) return r; u32 spc = p[0x0D]; if (!spc || (spc & (spc - 1))) return r;
    if (fs == "NTFS") { u64 t = R64(p + 0x28), m = R64(p + 0x30); if (!t || !m) return r; r.total = t; r.size = (t + 1) * r.bps; r.mft_off = m * spc * r.bps; r.ok = true; return r; }
    u32 t = R16(p + 0x13) ? R16(p + 0x13) : R32(p + 0x20); if (!t || (p[0x10] != 1 && p[0x10] != 2)) return r; r.size = (u64)t * r.bps;
    std::string l = trim_s(std::string(b.data() + (fs == "FAT32" ? 0x47 : 0x2B), 11)); r.label = l == "NO NAME" ? "" : l; r.ok = true; return r;
}
// mode: "quick" (every 1 MiB + sector 63) or "full" (every sector)
static std::vector<Partition> scan_partitions(const ReadFn& read, u64 disk_size, Control& ctl, bool full, u32 sector = 512) {
    struct Pat { const char* sig; size_t len, off; const char* fs; };
    static const Pat PATS[] = {{"NTFS    ", 8, 3, "NTFS"}, {"EXFAT   ", 8, 3, "exFAT"}, {"FAT32   ", 8, 0x52, "FAT32"}, {"FAT16   ", 8, 0x36, "FAT16"}, {"FAT12   ", 8, 0x36, "FAT12"}};
    std::map<u64, std::string> cands; u64 span = std::max<u64>(disk_size, 1);
    if (!full) {
        std::set<u64> offs; for (u64 o = 0; o < disk_size; o += MB) offs.insert(o); offs.insert(63 * 512); offs.insert(32256); u64 n = 0;
        for (u64 o : offs) { if (ctl.cancel) break; if (o >= disk_size) continue; Bytes b = read(o, 512);
            for (auto& p : PATS) if (b.size() >= p.off + p.len && !memcmp(b.data() + p.off, p.sig, p.len)) { cands[o] = p.fs; break; }
            if (++n % 256 == 0) ctl.progress(o, span, "Searching for partitions… " + std::to_string(cands.size()) + " candidate(s)"); }
    } else {
        const u64 CH = 32 * MB;
        for (u64 pos = 0; pos < disk_size; pos += CH) {
            if (ctl.cancel) break; Bytes buf = read(pos, CH + 512); if (buf.empty()) continue;
            for (auto& p : PATS) for (size_t i = buf.find(p.sig, 0, p.len); i != std::string::npos; i = buf.find(p.sig, i + 1, p.len)) { if (i < p.off) continue; u64 s = i - p.off; if (s % sector == 0 && s < CH) cands.emplace(pos + s, p.fs); }
            ctl.progress(std::min(pos + CH, disk_size), span, "Searching for partitions… " + std::to_string(cands.size()) + " candidate(s)");
        }
    }
    std::vector<Partition> found;
    for (auto& [off, fs] : cands) {
        BootInfo bi = parse_boot(read(off, 512), fs); if (!bi.ok) continue; Partition p; p.source = "encontrada"; p.fs = fs; p.type_name = fs; p.label = bi.label; p.start = off; p.size = bi.size; p.confidence = "high";
        if (fs == "NTFS") {
            if (read(off + bi.mft_off, 4) != "FILE") {   // it may be the boot sector COPY (last sector): the start would be total*bps earlier
                u64 st = off >= bi.total * bi.bps ? off - bi.total * bi.bps : ~0ull;
                if (st != ~0ull && read(st + bi.mft_off, 4) == "FILE") { p.start = st; p.note = "start lost, found through the backup copy of the boot sector"; p.confidence = "medium"; }
                else { p.note = "boot sector without a confirmed MFT (damaged volume?)"; p.confidence = "baixa"; } }
        }
        if (p.start + p.size > disk_size) { p.note += std::string(p.note.empty() ? "" : "; ") + "declared size exceeds the disk"; p.confidence = "baixa"; }
        p.type_id = fs == "FAT32" ? "0c" : fs == "FAT16" ? "0e" : fs == "FAT12" ? "01" : "07"; found.push_back(p);
    }
    std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.start != b.start ? a.start < b.start : (a.confidence == "high") > (b.confidence == "high"); });
    std::vector<Partition> out;   // discard copies inside another candidate (FAT32: sector 6; NTFS: end of the volume)
    for (auto& p : found) { bool dup = false; for (auto& q : out) if (q.start <= p.start && p.start < q.end() && (q.start != p.start || q.confidence != "baixa")) dup = true; if (!dup) out.push_back(p); }
    int i = 1; for (auto& p : out) p.index = i++; return out;
}
