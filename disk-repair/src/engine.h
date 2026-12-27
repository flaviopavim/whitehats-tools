#pragma once
// Orchestrates the scans: file system detection, folder/type filters, quick and deep scan.
#include "recover.h"
#include "rawfix.h"

static bool is_admin() { return IsUserAnAdmin() != 0; }

static std::unique_ptr<FS> detect(Volume& v, Control* ctl = nullptr) {
    rawfix::boot_rescue(v, ctl);   // RAW volumes: read through a spare or rebuilt boot sector
    Bytes b = v.read(0, 512); if (b.size() < 512) return std::make_unique<RawFS>(v);
    try { if (!memcmp(&b[3], "NTFS    ", 8)) return std::make_unique<NTFS>(v); if (!memcmp(&b[3], "EXFAT   ", 8)) return std::make_unique<ExFAT>(v); if (!memcmp(&b[0x52], "FAT32   ", 8)) return std::make_unique<FAT32>(v); }
    catch (std::exception& e) { auto f = std::make_unique<RawFS>(v); f->error = e.what(); return f; }
    return std::make_unique<RawFS>(v);
}

// ---- type groups (UI and command line)
// extensions that the signature scan reports for each requested extension (docx -> zip, doc -> ole …)
static std::set<std::string> carve_types(const std::set<std::string>& ex) {
    static const std::map<std::string, std::string> alias = {{"docx", "zip"}, {"xlsx", "zip"}, {"pptx", "zip"}, {"odt", "zip"}, {"ods", "zip"}, {"odp", "zip"}, {"epub", "zip"},
        {"jar", "zip"}, {"apk", "zip"}, {"doc", "ole"}, {"xls", "ole"}, {"ppt", "ole"}, {"jpeg", "jpg"}, {"mov", "mp4"}, {"m4v", "mp4"}, {"3gp", "mp4"}, {"m4a", "mp4"}};
    std::set<std::string> out = ex; for (auto& e : ex) { auto it = alias.find(e); if (it != alias.end()) out.insert(it->second); } return out;
}

// ---- shadow copies (VSS / "previous versions"): bring back files deleted AFTER the snapshot, even on SSDs with TRIM
struct ShadowSrc { int n; char letter; u64 size; std::string spec() const { return "SH:" + std::to_string(n) + ":" + (letter ? std::string(1, letter) : ""); } };
static std::vector<ShadowSrc> shadow_sources() {
    std::vector<ShadowSrc> out; std::map<std::string, char> serial;      // NTFS serial number -> letter
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t dev[] = {L'\\', L'\\', L'.', L'\\', (wchar_t)(L'A' + i), L':', 0}; wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; if (GetDriveTypeW(root) != DRIVE_FIXED) continue;
        HANDLE h = CreateFileW(dev, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) continue; u8 b[512]; DWORD r = 0; if (ReadFile(h, b, 512, &r, 0) && r == 512 && !memcmp(b + 3, "NTFS", 4)) serial[std::string((char*)b + 0x48, 8)] = (char)('A' + i); CloseHandle(h); }
    for (int n = 1; n <= 64; n++) { std::wstring p = L"\\\\?\\GLOBALROOT\\Device\\HarddiskVolumeShadowCopy" + std::to_wstring(n);
        HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) continue;
        u8 b[512]; DWORD r = 0; char letter = 0; if (ReadFile(h, b, 512, &r, 0) && r == 512 && !memcmp(b + 3, "NTFS", 4)) { auto it = serial.find(std::string((char*)b + 0x48, 8)); if (it != serial.end()) letter = it->second; }
        GET_LENGTH_INFORMATION li{}; DWORD rr; u64 sz = DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &rr, 0) ? (u64)li.Length.QuadPart : 0; CloseHandle(h); out.push_back({n, letter, sz}); }
    return out;
}

// ---- folder
static std::string norm_folder(std::string f) {
    if (f.size() >= 2 && f[1] == ':') f = f.substr(2);
    for (auto& c : f) if (c == '/') c = '\\';
    while (!f.empty() && f.front() == '\\') f.erase(0, 1); while (!f.empty() && f.back() == '\\') f.pop_back();
    return f.empty() ? "" : "\\" + lower(f);
}
static bool in_folder(const Item& it, const std::string& folder, bool sub) {
    if (folder.empty()) return true;
    std::string p = lower(it.path); while (!p.empty() && p.back() == '\\') p.pop_back(); if (p.empty() || p[0] != '\\') p = "\\" + p;
    return p == folder || (sub && p.size() > folder.size() && p.compare(0, folder.size(), folder) == 0 && p[folder.size()] == '\\');
}
static void filter_items(std::vector<Item>& v, const std::string& folder, const std::set<std::string>& exts, bool sub) {
    std::string f = norm_folder(folder); std::set<std::string> ct = carve_types(exts); std::vector<Item> out;
    for (auto& it : v) {
        if (it.source != "carve" && !in_folder(it, f, sub)) continue;
        if (!exts.empty() && !exts.count(it.extn()) && !(it.source == "carve" && ct.count(it.extn()))) continue;
        out.push_back(std::move(it));
    }
    v = std::move(out);
}

// ---- varreduras
static void quick_scan(FS& fs, Control& ctl, const std::string& folder, const std::set<std::string>& exts, bool sub, std::vector<Item>& out, bool existing = false) {
    fs.list_existing = existing;
    std::vector<Item> v; scan_recycle(fs.vol.letter, v); fs.scan(ctl, v);
    if (!folder.empty() || !exts.empty()) filter_items(v, folder, exts, sub);
    for (auto& i : v) out.push_back(std::move(i));
}
// The deep scan finds files by content: it knows no folders (only the type filter applies).
static void deep_scan(FS& fs, Control& ctl, const std::vector<Item>& known, bool whole, const std::set<std::string>& exts, std::vector<Item>& out) {
    std::unordered_set<u64> skip; for (auto& it : known) if (!it.ext.empty() && it.ext[0].off >= 0) skip.insert(it.ext[0].off);
    // 1) NTFS: old MFT records (give the original name and folder even after formatting)
    if (auto* nt = dynamic_cast<NTFS*>(&fs)) { std::vector<Item> old; bool keep = fs.list_existing; fs.list_existing = false; nt->scan_old_records(ctl, skip, whole, old); fs.list_existing = keep; if (!exts.empty()) filter_items(old, "", exts, true); for (auto& i : old) out.push_back(std::move(i)); }
    // 2) content signature
    size_t c0 = out.size(); if (!ctl.cancel) carve(fs, ctl, whole, skip, carve_types(exts), out);
    if (auto* nt = dynamic_cast<NTFS*>(&fs)) nt->name_carved(out, c0);
}
