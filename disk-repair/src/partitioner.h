#pragma once
// Native partitioner: create/delete/format partitions and change letters without PowerShell/diskpart.
// Table: our own write plan (with backup). Formatting: FormatEx (fmifs.dll). Letters: SetVolumeMountPoint.
#include "diskfix.h"

struct FreeSpan { u64 start, size; };
static void guard_disk(const DiskInfo& d) {
    if (d.boot || d.system) throw std::runtime_error("This is the Windows disk. For safety the program does not change its partitions (use Disk Management or the installation media).");
    if (d.readonly) throw std::runtime_error("Read-only disk.");
}
static bool valid_letter(char c) { c = (char)toupper(c); return c >= 'D' && c <= 'Z'; }
static bool letter_in_use(char c) { return (GetLogicalDrives() >> (toupper(c) - 'A')) & 1; }
static char first_free_letter() { for (char c = 'D'; c <= 'Z'; c++) if (!letter_in_use(c)) return c; return 0; }
static std::string clean_label(const std::string& l) {
    if (l.size() > 32) throw std::runtime_error("Label longer than 32 characters.");
    for (char c : l) if (!(isalnum((u8)c) || c == ' ' || c == '.' || c == '-' || c == '_' || (u8)c >= 0x80)) throw std::runtime_error("Invalid label (use letters, numbers, space, dot, hyphen).");
    return l;
}

// free spaces aligned to 1 MiB
static std::vector<FreeSpan> free_spans(const Layout& L, u64 disk_size, u32 sector) {
    u64 lo = MB, hi = (disk_size - (u64)34 * sector) / MB * MB; if (L.style == "MBR") hi = std::min(hi, 2ull * 1024 * 1024 * 1024 * 1024 - MB);
    std::vector<std::pair<u64, u64>> used; for (auto& p : L.parts) used.push_back({p.start, p.end()}); std::sort(used.begin(), used.end());
    std::vector<FreeSpan> out; u64 pos = lo;
    for (auto& [s, e] : used) { if (s > pos) { u64 a = (pos + MB - 1) / MB * MB, b = s / MB * MB; if (b > a) out.push_back({a, b - a}); } pos = std::max(pos, e); }
    if (hi > pos) { u64 a = (pos + MB - 1) / MB * MB; if (hi > a) out.push_back({a, hi - a}); }
    return out;
}
static Plan plan_new_table(Device& d, const std::string& style) {   // RAW disk: empty table
    if (style == "GPT") return plan_write_gpt(d, {}); return plan_write_mbr(d, {});
}
// size = 0 -> the whole largest free space
static Plan plan_create(Device& d, const Layout& L, u64 size, const std::string& fs, Partition& created) {
    if (L.style == "RAW") throw std::runtime_error("Disk without a partition table: initialize it first (GPT or MBR).");
    auto fr = free_spans(L, d.size, d.sector); if (fr.empty()) throw std::runtime_error("There is no free space on the disk.");
    FreeSpan best = fr[0]; for (auto& f : fr) if (size ? (f.size >= size && (best.size < size || f.size < best.size)) : f.size > best.size) best = f;
    if (size && best.size < size) throw std::runtime_error("There is no contiguous free space of " + fmt_size(size) + " (largest: " + fmt_size(best.size) + ").");
    u64 sz = size ? (size + MB - 1) / MB * MB : best.size; if (sz > best.size) sz = best.size;
    Partition np; np.start = best.start; np.size = sz; np.fs = fs; np.name = "Basic data partition"; np.type_id = L.style == "GPT" ? GPT_BASIC : ""; np.type_name = fs;
    std::vector<Partition> parts = L.parts; np.index = (int)parts.size() + 1; parts.push_back(np); created = np;
    return L.style == "GPT" ? plan_write_gpt(d, parts, L.disk_guid) : plan_write_mbr(d, parts);
}
static Plan plan_delete(Device& d, const Layout& L, int index) {
    std::vector<Partition> parts; bool found = false; for (auto& p : L.parts) { if (p.index == index) { found = true; continue; } parts.push_back(p); }
    if (!found) throw std::runtime_error("Partition not found."); int i = 1; for (auto& p : parts) p.index = i++;
    return L.style == "GPT" ? plan_write_gpt(d, parts, L.disk_guid) : plan_write_mbr(d, parts);
}

// ---- Windows volumes
struct VolExt { int disk; u64 off; };
static bool volume_extent(const std::wstring& path, VolExt& out) {
    HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return false;
    alignas(8) u8 buf[512]; DWORD r; bool ok = false;
    if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, 0, 0, buf, sizeof buf, &r, 0)) { auto* v = (VOLUME_DISK_EXTENTS*)buf; if (v->NumberOfDiskExtents) { out = {(int)v->Extents[0].DiskNumber, (u64)v->Extents[0].StartingOffset.QuadPart}; ok = true; } }
    CloseHandle(h); return ok;
}
// Name of the volume (\\?\Volume{...}\) starting at `off` on disk `disk`; waits for Windows to create it.
static std::wstring find_volume(int disk, u64 off, int wait_ms = 8000) {
    for (int t = 0; t <= wait_ms; t += 500) {
        wchar_t name[MAX_PATH]; HANDLE f = FindFirstVolumeW(name, MAX_PATH);
        if (f != INVALID_HANDLE_VALUE) { do { std::wstring n = name; if (n.size() > 1 && n.back() == L'\\') n.pop_back(); VolExt e; if (volume_extent(n, e) && e.disk == disk && e.off == off) { FindVolumeClose(f); return std::wstring(name); } } while (FindNextVolumeW(f, name, MAX_PATH)); FindVolumeClose(f); }
        Sleep(500);
    }
    return L"";
}
static void assign_letter(const std::wstring& volname, char letter) {
    std::wstring root = std::wstring(1, (wchar_t)toupper(letter)) + L":\\"; if (!SetVolumeMountPointW(root.c_str(), volname.c_str())) throw std::runtime_error("could not assign the letter " + std::string(1, letter) + ": (error " + std::to_string(GetLastError()) + ")");
}
static void change_letter(char from, char to) {
    if (!valid_letter(to)) throw std::runtime_error("Invalid letter (use D–Z)."); if (letter_in_use(to)) throw std::runtime_error(std::string("The letter ") + to + ": is already in use.");
    std::wstring a = std::wstring(1, (wchar_t)toupper(from)) + L":\\", b = std::wstring(1, (wchar_t)toupper(to)) + L":\\"; wchar_t vn[MAX_PATH];
    if (!GetVolumeNameForVolumeMountPointW(a.c_str(), vn, MAX_PATH)) throw std::runtime_error("volume not found.");
    if (!DeleteVolumeMountPointW(a.c_str())) throw std::runtime_error("could not release the current letter (volume in use?)."); assign_letter(vn, to);
}
// Dismounts the volume (fails if files are open) — required before removing the partition from the table.
static void dismount_letter(char letter) {
    std::wstring p = L"\\\\.\\"; p += (wchar_t)toupper(letter); p += L":"; HANDLE h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("could not open the volume to dismount it."); DWORD r;
    if (!DeviceIoControl(h, FSCTL_LOCK_VOLUME, 0, 0, 0, 0, &r, 0)) { CloseHandle(h); throw std::runtime_error(std::string("The volume ") + letter + ": is in use (close programs and windows using it)."); }
    DeviceIoControl(h, FSCTL_DISMOUNT_VOLUME, 0, 0, 0, 0, &r, 0); CloseHandle(h);
}

// ---- formatting (FormatEx from fmifs.dll)
struct FmtState { bool done = false, ok = false; std::string msg; std::function<void(int)> prog; };
static FmtState* g_fmt = nullptr;
static BOOLEAN WINAPI fmt_cb(int type, DWORD arg, PVOID data) {
    if (!g_fmt) return TRUE;
    switch (type) {
    case 0: if (g_fmt->prog) g_fmt->prog((int)arg); break;                        // PROGRESS
    case 11: g_fmt->done = true; g_fmt->ok = data && *(BOOLEAN*)data; break;      // DONE
    case 6: g_fmt->msg = "access denied"; break; case 7: g_fmt->msg = "write-protected media"; break; case 8: g_fmt->msg = "volume in use"; break;
    case 9: g_fmt->msg = "quick format is not possible"; break; case 12: g_fmt->msg = "invalid label"; break; case 3: g_fmt->msg = "file system not supported on this volume (Windows only formats FAT32 up to 32 GB)"; break;
    }
    return TRUE;
}
static void format_volume(const std::wstring& root, const std::string& fs, const std::string& label, bool quick, std::function<void(int)> prog = nullptr) {
    typedef void (WINAPI *FormatEx_t)(PWCHAR, DWORD, PWCHAR, PWCHAR, BOOL, DWORD, void*);
    HMODULE m = LoadLibraryW(L"fmifs.dll"); FormatEx_t fx = m ? (FormatEx_t)GetProcAddress(m, "FormatEx") : nullptr; if (!fx) throw std::runtime_error("fmifs.dll/FormatEx not available on this Windows.");
    FmtState st; st.prog = prog; g_fmt = &st; std::wstring r = root, f = wide(fs), l = wide(label);
    fx(r.data(), 12 /*FixedMedia*/, f.data(), l.data(), quick, 0, (void*)fmt_cb); g_fmt = nullptr;
    if (!st.ok) throw std::runtime_error("Formatting failed" + (st.msg.empty() ? "." : ": " + st.msg + "."));
}
