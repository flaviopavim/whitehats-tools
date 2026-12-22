#pragma once
// Partition editing "in theory": the user creates/deletes/resizes/formats on an in-memory model (with undo),
// sees the result and only then clicks APPLY — the table is written (with backup + verification) and file systems adjusted.
// Resizing: RIGHT edge only (fixed start). NTFS is shrunk/extended together with the partition (FSCTL_SHRINK/EXTEND_VOLUME).
#include "partitioner.h"
#include "fsinfo.h"

namespace pe {

struct EPart {
    int orig = 0; Partition p; u64 origStart = 0, origSize = 0; std::string origFs, origLabel; char origLetter = 0;
    bool isNew = false, deleted = false, format = false, hasUsage = false; u64 used = 0, fsSize = 0;
    std::string fmtFs, fmtLabel; char wantLetter = 0;
    bool resized() const { return !isNew && !deleted && p.size != origSize; }
    bool relettered() const { return !isNew && !deleted && wantLetter && wantLetter != origLetter; }
};
// how resizing is handled for each format
enum Kind { NO = 0, NTFS_AWARE = 1, TABLE_ONLY = 2, FREE = 3 };

struct Model {
    DiskInfo disk; Layout L; std::vector<EPart> parts; std::vector<std::vector<EPart>> hist; std::vector<std::string> histNote; std::vector<std::string> opsText; std::string style, initStyle;
    // ---------------------------------------------------------------- carga
    void load(const DiskInfo& d, const Layout& layout, const std::vector<fi::FsInfo>* infos = nullptr) {
        disk = d; L = layout; style = L.style; initStyle.clear(); parts.clear(); hist.clear(); histNote.clear(); opsText.clear();
        for (size_t i = 0; i < L.parts.size(); i++) { EPart e; e.orig = L.parts[i].index; e.p = L.parts[i]; e.origStart = e.p.start; e.origSize = e.p.size; e.origFs = e.p.fs; e.origLabel = e.p.label; e.origLetter = e.p.letter; e.wantLetter = e.p.letter;
            if (infos && i < infos->size()) { auto& r = (*infos)[i]; e.hasUsage = r.hasUsage; e.used = r.used; e.fsSize = r.size; if (e.origFs.empty()) e.origFs = r.fs; } parts.push_back(e); }
    }
    // ---------------------------------------------------------------- geometria
    u64 hi() const { u64 tail = (u64)34 * disk.sector; u64 h = disk.size > tail ? (disk.size - tail) / MB * MB : 0; if (style == "MBR") h = std::min(h, 2ull * 1024 * 1024 * 1024 * 1024 - MB); return h; }
    std::vector<int> live() const { std::vector<int> v; for (size_t i = 0; i < parts.size(); i++) if (!parts[i].deleted) v.push_back((int)i); std::sort(v.begin(), v.end(), [&](int a, int b) { return parts[a].p.start < parts[b].p.start; }); return v; }
    std::vector<FreeSpan> free_spans() const {
        std::vector<FreeSpan> out; u64 pos = MB; u64 h = hi();
        for (int i : live()) { u64 s = parts[i].p.start, e = parts[i].p.end(); if (s > pos) { u64 a = (pos + MB - 1) / MB * MB, b = s / MB * MB; if (b > a) out.push_back({a, b - a}); } pos = std::max(pos, e); }
        if (h > pos) { u64 a = (pos + MB - 1) / MB * MB; if (h > a) out.push_back({a, h - a}); } return out;
    }
    u64 limit_end(int i) const { u64 e = hi(); u64 s = parts[i].p.start; for (int j : live()) if (j != i && parts[j].p.start > s) { e = std::min(e, parts[j].p.start); break; } return e; }
    u64 max_size(int i) const { u64 e = limit_end(i); u64 s = parts[i].p.start; u64 m = e > s ? e - s : 0; return m / disk.sector * disk.sector; }
    Kind kind(const EPart& e, std::string* why = nullptr) const {
        auto no = [&](const char* w) { if (why) *why = w; return NO; };
        if (e.isNew) return FREE; const std::string& f = e.origFs; if (e.p.logical) return no("Logical partitions (extended) cannot be resized here.");
        if (f == "NTFS") return NTFS_AWARE; if (f == "vazio" || f.empty()) return TABLE_ONLY;
        if (f == "ext2/3/4" || f == "Btrfs" || f == "XFS" || f == "F2FS" || f == "Linux swap") return TABLE_ONLY;
        if (f == "BitLocker") return no("BitLocker-encrypted volume: Windows does not allow resizing from here. Decrypt it first.");
        if (f == "FAT32" || f == "FAT16" || f == "FAT12" || f == "exFAT") return no("Windows cannot resize FAT/exFAT without erasing. Alternative: create another partition, copy the files (Backup and mirror › files) and format.");
        if (f == "ReFS") return no("ReFS cannot be shrunk; to grow it, use Disk Management.");
        return no("Unrecognized file system: for safety I do not resize, to avoid losing data.");
    }
    u64 min_size(int i) const {
        const EPart& e = parts[i]; if (e.isNew) return 8 * MB; Kind k = kind(e);
        if (k == NTFS_AWARE) return e.hasUsage ? std::min(e.origSize, ((e.used + std::max<u64>(128 * MB, e.used / 20)) + MB - 1) / MB * MB) : e.origSize;
        if (k == TABLE_ONLY) { u64 fsz = e.fsSize ? (e.fsSize + MB - 1) / MB * MB : (e.origFs == "vazio" ? 8 * MB : e.origSize); return std::min(fsz, e.origSize); } return e.origSize;
    }
    // ---------------------------------------------------------------- history
    void snap(const std::string& note) { hist.push_back(parts); histNote.push_back(note); }
    bool can_undo() const { return !hist.empty() || !initStyle.empty(); }
    std::string undo() { if (hist.empty()) { if (initStyle.empty()) return ""; std::string s = "Initialize as " + initStyle; style = L.style; initStyle.clear(); return s; } parts = hist.back(); hist.pop_back(); std::string n = histNote.back(); histNote.pop_back(); return n; }
    void discard() { if (!hist.empty()) { parts = hist.front(); hist.clear(); histNote.clear(); } style = L.style; initStyle.clear(); }
    // ---------------------------------------------------------------- operations
    bool initialize(const std::string& st, std::string& why) {
        if (L.style != "RAW") { why = "The disk already has a partition table."; return false; } if (st == "MBR" && disk.size > 2ull * 1024 * 1024 * 1024 * 1024) { why = "Disk larger than 2 TiB: use GPT."; return false; } style = initStyle = st; return true;
    }
    bool resize(int i, u64 sz, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) { why = "Partition marked for deletion."; return false; } std::string w; Kind k = kind(e, &w); if (k == NO) { why = w; return false; }
        sz = sz / disk.sector * disk.sector; if (sz % MB && e.p.start % MB == 0) sz = (sz + MB / 2) / MB * MB;   // rounds to MiB when the start is aligned
        u64 mn = min_size(i), mx = max_size(i); if (sz > mx && sz - mx < MB) sz = mx; if (sz < mn) { why = "Smaller than the minimum (" + fmt_size(mn) + (e.hasUsage ? ": data already used + margin" : "") + ")."; return false; } if (sz > mx) { why = "Larger than the free space after the partition (maximum " + fmt_size(mx) + ")."; return false; }
        if (sz == e.p.size) return true; if (k == TABLE_ONLY && sz < e.origSize && e.origFs != "vazio" && e.fsSize && sz < e.fsSize) { why = "Smaller than the file system (" + fmt_size(e.fsSize) + ")."; return false; }
        snap("Resize"); e.p.size = sz; return true;
    }
    bool create(u64 spanStart, u64 size, const std::string& fs, const std::string& label, char letter, std::string& why) {
        if (style == "RAW") { why = "Initialize the disk (GPT or MBR) first."; return false; } bool found = false; FreeSpan sp{0, 0}; for (auto& f : free_spans()) if (f.start == spanStart) { sp = f; found = true; } if (!found) { why = "Free space not found."; return false; }
        if (!size || size > sp.size) size = sp.size; size = size / MB * MB; if (size < 8 * MB) { why = "The minimum is 8 MB."; return false; }
        if (style == "MBR") { int n = 0; for (int i : live()) if (!parts[i].p.logical) n++; if (n >= 4) { why = "MBR holds only 4 primary partitions (use GPT)."; return false; } for (int i : live()) if (parts[i].p.logical) { why = "The disk has logical (extended) partitions: cannot create here."; return false; } }
        if (letter) { if (!valid_letter(letter)) { why = "Invalid letter (use D–Z)."; return false; } if (letter_taken(letter, -1)) { why = std::string("The letter ") + (char)toupper(letter) + ": is already in use."; return false; } }
        snap("Create"); EPart e; e.isNew = true; e.p.start = spanStart; e.p.size = size; e.p.fs = fs; e.p.label = label; e.p.name = "Basic data partition"; e.p.type_id = style == "GPT" ? GPT_BASIC : ""; e.p.type_name = fs.empty() ? "Data" : fs; e.origFs = ""; e.fmtFs = fs; e.fmtLabel = label; e.wantLetter = (char)toupper(letter); e.format = !fs.empty(); parts.push_back(e); return true;
    }
    bool remove(int i, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) return true; if (e.p.logical) { why = "Logical partitions cannot be deleted here."; return false; } snap("Delete"); if (e.isNew) parts.erase(parts.begin() + i); else e.deleted = true; return true;
    }
    bool format(int i, const std::string& fs, const std::string& label, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) { why = "Partition marked for deletion."; return false; } if (fs.empty()) { why = "Choose the file system."; return false; }
        snap("Format"); e.format = true; e.fmtFs = fs; e.fmtLabel = label; if (e.isNew) { e.p.fs = fs; e.p.label = label; e.p.type_name = fs; } return true;
    }
    bool letter_taken(char l, int except) const { l = (char)toupper(l); if (letter_in_use(l)) { for (size_t i = 0; i < parts.size(); i++) if ((int)i != except && !parts[i].deleted && toupper(parts[i].origLetter) == l && parts[i].wantLetter == parts[i].origLetter) return true; bool mine = except >= 0 && toupper(parts[except].origLetter) == l; if (!mine) return true; }
        for (size_t i = 0; i < parts.size(); i++) if ((int)i != except && !parts[i].deleted && toupper(parts[i].wantLetter) == l) return true; return false; }
    bool set_letter(int i, char l, std::string& why) {
        EPart& e = parts[i]; if (!valid_letter(l)) { why = "Invalid letter (use D–Z)."; return false; } if (letter_taken(l, i)) { why = std::string("The letter ") + (char)toupper(l) + ": is already in use."; return false; }
        if (e.origLetter == 'C' || e.origLetter == 'c') { why = "C: cannot be changed."; return false; } snap("Letter"); e.wantLetter = (char)toupper(l); return true;
    }
    // ---------------------------------------------------------------- resultado
    bool table_changed() const { if (!initStyle.empty()) return true; for (auto& e : parts) if (e.isNew || e.deleted || e.resized()) return true; return false; }
    bool any_change() const { if (table_changed()) return true; for (auto& e : parts) if (e.format || e.relettered()) return true; return false; }
    std::vector<Partition> final_parts() const {
        std::vector<Partition> out; int idx = 1; for (int i : live()) { Partition q = parts[i].p; q.index = idx++; q.letter = 0; out.push_back(q); } return out;
    }
    std::string check() const {
        if (disk.boot || disk.system) return "This is the Windows disk. For safety the program does not change its partitions (use Disk Management or the installation media).";
        if (disk.readonly) return "Read-only disk.";
        if (style == "RAW" && !live().empty()) return "Disk without a table: initialize it first."; if (style == "RAW" && any_change()) return "Disk without a table: initialize it before creating partitions.";
        if (table_changed() && style == "MBR") { int n = 0; for (int i : live()) { if (parts[i].p.logical) return "The disk has logical (extended) partitions: this program does not rewrite that kind of MBR — use Disk Management."; n++; } if (n > 4) return "MBR holds at most 4 primary partitions."; }
        return "";
    }
    // new table (for the write plan)
    Plan plan(Device& d) const {
        if (!initStyle.empty() && table_changed() && final_parts().empty()) return plan_new_table(d, initStyle);
        auto fp = final_parts(); return style == "GPT" ? plan_write_gpt(d, fp, L.disk_guid) : plan_write_mbr(d, fp);
    }
    std::vector<std::string> describe() const {
        std::vector<std::string> v; if (!initStyle.empty()) v.push_back(tr_("Initialize the disk as") + " " + initStyle);
        for (auto& e : parts) { std::string n = e.isNew ? "" : "#" + std::to_string(e.orig) + (e.origLetter ? std::string(" (") + e.origLetter + ":)" : "");
            if (e.deleted) v.push_back(tr_("Delete partition") + " " + n + " · " + (e.origFs.empty() ? "?" : e.origFs) + " · " + fmt_size(e.origSize));
            else if (e.isNew) v.push_back(tr_("Create partition") + " · " + fmt_size(e.p.size) + " · " + (e.fmtFs.empty() ? tr_("not formatted") : e.fmtFs) + (e.fmtLabel.empty() ? "" : " “" + e.fmtLabel + "”") + (e.wantLetter ? std::string(" · ") + e.wantLetter + ":" : ""));
            else { if (e.resized()) v.push_back(tr_("Resize partition") + " " + n + ": " + fmt_size(e.origSize) + " → " + fmt_size(e.p.size) + (kind(e) == NTFS_AWARE ? " (" + tr_("NTFS adjusted along") + ")" : " (" + tr_("table only") + ")"));
                if (e.format) v.push_back(tr_("Format partition") + " " + n + " " + tr_("as") + " " + e.fmtFs + (e.fmtLabel.empty() ? "" : " “" + e.fmtLabel + "”") + " — " + tr_("ERASES the data"));
                if (e.relettered()) v.push_back(tr_("Change letter of") + " " + n + " " + tr_("to") + " " + e.wantLetter + ":"); } }
        return v;
    }
    static std::string tr_(const std::string& s) { return trfn ? trfn(s) : s; }
    static inline std::function<std::string(const std::string&)> trfn;
};

// ================================================================== aplicar (Windows)
#ifndef WHDR_NO_WIN_RESIZE
struct ShrinkInfo { int type; u64 flags; i64 sectors; };
static const DWORD FSCTL_SHRINK_ = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 132, METHOD_BUFFERED, FILE_SPECIAL_ACCESS);
static const DWORD FSCTL_EXTEND_ = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 478, METHOD_BUFFERED, FILE_ANY_ACCESS);
static HANDLE open_volume_rw(const std::wstring& volname) {
    std::wstring n = volname; if (n.size() > 1 && n.back() == L'\\') n.pop_back(); return CreateFileW(n.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
}
static std::string werr(DWORD e) { return " (error " + std::to_string(e) + ")"; }
static void shrink_ntfs(const DiskInfo& d, const EPart& e) {
    std::wstring vn = find_volume(d.number, e.origStart, 4000); if (vn.empty()) throw std::runtime_error("I could not find the NTFS volume of partition " + std::to_string(e.orig) + " to shrink it (it must be mounted).");
    HANDLE h = open_volume_rw(vn); if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not open the volume to shrink NTFS" + werr(GetLastError())); DWORD r; ShrinkInfo si{1 /*prepare*/, 0, (i64)(e.p.size / d.sector)};
    if (!DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0)) { DWORD er = GetLastError(); CloseHandle(h); throw std::runtime_error("Windows could not shrink NTFS down to " + fmt_size(e.p.size) + " (unmovable files such as pagefile or MFT prevent it)" + werr(er) + ". Choose a larger size. Nothing was changed."); }
    si.type = 2; /*commit*/ if (!DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0)) { DWORD er = GetLastError(); si.type = 3; DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0); CloseHandle(h); throw std::runtime_error("Failed to commit the NTFS shrink" + werr(er)); }
    CloseHandle(h);
}
static void extend_ntfs(const DiskInfo& d, const EPart& e) {
    std::wstring vn = find_volume(d.number, e.origStart, 12000); if (vn.empty()) throw std::runtime_error("Windows did not remount the volume of partition " + std::to_string(e.orig) + " after enlarging it (refresh the list and use ‘Extend’ in Disk Management).");
    HANDLE h = open_volume_rw(vn); if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not open the volume to extend NTFS" + werr(GetLastError())); DWORD r; i64 n = (i64)(e.p.size / d.sector); bool ok = DeviceIoControl(h, FSCTL_EXTEND_, &n, sizeof n, 0, 0, &r, 0);
    if (!ok) { n--; ok = DeviceIoControl(h, FSCTL_EXTEND_, &n, sizeof n, 0, 0, &r, 0); } DWORD er = GetLastError(); CloseHandle(h); if (!ok) throw std::runtime_error("The partition was enlarged, but NTFS did not extend" + werr(er) + ". Use ‘Extend volume’ in Disk Management.");
}
using Prog = std::function<void(int, const std::string&)>;
// Runs everything; returns the sector zero/GPT backup path. Throws a clear error (what was already done is in the text).
static std::string apply(const Model& m, const Prog& prog, Control& ctl, std::vector<std::string>& notes) {
    std::string bad = m.check(); if (!bad.empty()) throw std::runtime_error(bad); if (!m.any_change()) throw std::runtime_error("Nothing to apply.");
    Layout cur; std::string err; if (!read_disk_layout(m.disk, cur, err)) throw std::runtime_error(err);
    if (cur.parts.size() != m.L.parts.size() || cur.style != m.L.style) throw std::runtime_error("The disk changed since it was read. Refresh the list and redo the changes.");
    for (size_t i = 0; i < cur.parts.size(); i++) if (cur.parts[i].start != m.L.parts[i].start || cur.parts[i].size != m.L.parts[i].size) throw std::runtime_error("The disk changed since it was read. Refresh the list and redo the changes.");
    int total = 2; for (auto& e : m.parts) { if (e.resized()) total += 2; if (e.isNew) total += 3; else if (e.format) total += 2; if (e.relettered()) total++; if (e.deleted && e.origLetter) total++; } int done = 0; auto step = [&](const std::string& t) { prog(std::min(99, 100 * done / total), t); done++; };
    std::string backup;
    // 1) NTFS: shrink the file system BEFORE shrinking the partition
    for (auto& e : m.parts) if (e.resized() && e.p.size < e.origSize && m.kind(e) == NTFS_AWARE) { if (ctl.cancel) throw std::runtime_error("Cancelled before writing — nothing was changed."); step("Shrinking the NTFS of partition " + std::to_string(e.orig)); shrink_ntfs(m.disk, e); }
    for (auto& e : m.parts) if (e.deleted && e.origLetter) { step(std::string("Dismounting ") + e.origLetter + ":"); dismount_letter(e.origLetter); }
    // 2) tabela
    if (m.table_changed()) { step("Writing the partition table (with backup)"); Device d; std::string er; if (!d.open(m.disk.path(), m.disk.sector, true, er)) throw std::runtime_error("Could not open the disk for writing: " + er); Plan pl = m.plan(d); backup = apply_plan(d, pl); notes.push_back("Table backup: " + backup); Sleep(1500); }
    // 3) NTFS: extend after growing the partition
    for (auto& e : m.parts) if (e.resized() && e.p.size > e.origSize && m.kind(e) == NTFS_AWARE) { step("Extending the NTFS of partition " + std::to_string(e.orig)); extend_ntfs(m.disk, e); }
    for (auto& e : m.parts) if (e.resized() && m.kind(e) == TABLE_ONLY) notes.push_back("Partition " + std::to_string(e.orig) + ": only the table was changed" + (e.p.size > e.origSize ? " — extend the file system from inside its own OS (e.g. resize2fs on Linux)." : "."));
    // 4) new partitions and formatting
    for (auto& e : m.parts) { if (e.deleted) continue;
        if (e.isNew && !e.format && !e.wantLetter) continue;
        if (e.isNew || e.format || e.relettered()) { if (ctl.cancel) { notes.push_back("Cancelled: the remaining steps (format/letters) were not done."); break; }
            std::wstring vn; char letter = e.origLetter;
            if (e.relettered() && letter && !e.isNew) { step(std::string("Changing the letter ") + letter + ": → " + e.wantLetter + ":"); change_letter(letter, e.wantLetter); letter = e.wantLetter; }
            else if (!letter) { vn = find_volume(m.disk.number, e.isNew ? e.p.start : e.origStart); if (vn.empty()) { notes.push_back("Windows did not create the volume of partition " + (e.isNew ? std::string("new") : std::to_string(e.orig)) + ": format/assign a letter from the list."); continue; } char l = e.wantLetter ? e.wantLetter : first_free_letter(); if (!l) throw std::runtime_error("No free letters."); step(std::string("Assigning the letter ") + l + ":"); assign_letter(vn, l); letter = l; }
            if (e.format && !e.fmtFs.empty()) { step("Formatting " + std::string(1, letter) + ": como " + e.fmtFs); std::string lab = clean_label(e.fmtLabel); format_volume(std::wstring(1, (wchar_t)letter) + L":\\", e.fmtFs, lab, true, [&](int pct) { prog(std::min(99, (100 * done) / total), "Formatting " + std::string(1, letter) + ": " + std::to_string(pct) + "%"); }); } } }
    prog(100, "Done"); return backup;
}
#endif
}  // namespace pe
