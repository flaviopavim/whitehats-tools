#pragma once
// Bootable USB writer. Two methods:
//   raw   — the image is copied sector by sector to the drive (IMG and "hybrid" ISOs, i.e. most Linux and rescue
//           systems) and then read back and compared byte by byte.
//   files — the drive gets one FAT32 partition and the files of the ISO are copied to it (Windows installer and
//           other UEFI ISOs). A sources\install.wim over 4 GB is split with DISM, which ships with Windows.
// Only USB, SD and removable drives can be targets, never the disk Windows runs from.
// Include after partitioner.h.
#include <windows.h>
#include <virtdisk.h>
#include <algorithm>

namespace usbw {

static const u64 CHUNK = 4 * MB;
static const u64 FAT32_MAX_FILE = 0xFFFFFFFFull;
static const u64 FAT32_MAX_PART = 32ull * 1024 * MB;      // Windows does not format FAT32 above 32 GB

static std::string u8s(const std::wstring& w) { return utf8((const char16_t*)w.data(), w.size()); }
// Why this disk cannot be written to; empty when it can.
static std::string target_problem(const DiskInfo& d) {
    if (d.boot || d.system) return "Windows runs from this disk.";
    if (d.readonly) return "This drive is write protected.";
    if (!(d.bus == "USB" || d.bus == "SD" || d.removable)) return "Only USB, SD and removable drives can be used.";
    if (!d.size) return "No media in the drive.";
    return "";
}
static std::vector<DiskInfo> targets(const std::vector<DiskInfo>& all) {
    std::vector<DiskInfo> out; for (auto& d : all) if (target_problem(d).empty()) out.push_back(d); return out;
}

// A disk image carries its own partition table: an isohybrid ISO or an IMG. The Windows installer ISO does not.
static bool has_partition_table(const Bytes& sec0) {
    if (sec0.size() < 512 || (u8)sec0[510] != 0x55 || (u8)sec0[511] != 0xAA) return false;
    for (int i = 0; i < 4; i++) { const u8* e = (const u8*)sec0.data() + 446 + 16 * i; if ((e[0] == 0 || e[0] == 0x80) && e[4] && R32(e + 12)) return true; }
    return false;
}
static bool ends_with(const std::wstring& s, const wchar_t* suf) {
    size_t n = wcslen(suf); return s.size() >= n && _wcsicmp(s.c_str() + s.size() - n, suf) == 0;
}
// true = write sector by sector; false = copy the files.
static bool prefers_raw(const std::wstring& path, const Bytes& sec0) { return !ends_with(path, L".iso") || has_partition_table(sec0); }

struct File {   // small RAII handle
    HANDLE h = INVALID_HANDLE_VALUE;
    File() {} File(HANDLE x) : h(x) {} File(const File&) = delete; File(File&& o) : h(o.h) { o.h = INVALID_HANDLE_VALUE; }
    ~File() { close(); } void close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
};
struct Buffer {   // page aligned, as unbuffered I/O requires
    u8* p; Buffer(u64 n) : p((u8*)VirtualAlloc(0, (SIZE_T)n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) { if (!p) throw std::runtime_error("Out of memory."); }
    ~Buffer() { VirtualFree(p, 0, MEM_RELEASE); } Buffer(const Buffer&) = delete;
};
static std::string winerr() { return " (error " + std::to_string(GetLastError()) + ")"; }
static void seek(HANDLE h, u64 off) { LARGE_INTEGER li; li.QuadPart = off; if (!SetFilePointerEx(h, li, 0, FILE_BEGIN)) throw std::runtime_error("seek failed" + winerr()); }
static u64 file_size(HANDLE h) { LARGE_INTEGER s; if (!GetFileSizeEx(h, &s)) throw std::runtime_error("could not read the file size" + winerr()); return s.QuadPart; }
static void check_cancel(Control& c) { if (c.cancel) throw std::runtime_error("Cancelled. The drive is incomplete and will not boot."); }
static void read_exact(HANDLE h, u8* p, DWORD n, const char* what) {
    DWORD got = 0, r = 0; while (got < n) { if (!ReadFile(h, p + got, n - got, &r, 0)) throw std::runtime_error(std::string(what) + winerr()); if (!r) break; got += r; }
    if (got < n) memset(p + got, 0, n - got);
}
static void write_exact(HANDLE h, u64 off, const u8* p, DWORD n) {
    seek(h, off); DWORD w = 0; if (!WriteFile(h, p, n, &w, 0) || w != n) throw std::runtime_error("Writing to the drive failed" + winerr());
}
static Bytes first_sector(const std::wstring& path) {
    File f(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0)); if (!f) return {};
    Bytes b(512, 0); DWORD r = 0; if (!ReadFile(f.h, b.data(), 512, &r, 0)) return {}; b.resize(r); return b;
}

// Copies the image onto an open target (a disk, or a file in the tests). The first block is written last, so the
// drive only gets a partition table once everything else is in place.
static void raw_write(HANDLE src, HANDLE dst, u64 size, u32 sector, Control& c) {
    Buffer buf(CHUNK); u64 done = 0;
    auto one = [&](u64 off) {
        check_cancel(c); u64 n = std::min(CHUNK, size - off), padded = (n + sector - 1) / sector * sector;
        seek(src, off); read_exact(src, buf.p, (DWORD)n, "Reading the image failed"); memset(buf.p + n, 0, (size_t)(padded - n));
        write_exact(dst, off, buf.p, (DWORD)padded); done += n; c.progress(done, size, "Writing");
    };
    for (u64 off = CHUNK; off < size; off += CHUNK) one(off);
    if (size) one(0);
    FlushFileBuffers(dst);
}
// Reads the target back and compares it with the image, byte by byte.
static void raw_verify(HANDLE src, HANDLE dst, u64 size, u32 sector, Control& c) {
    Buffer a(CHUNK), b(CHUNK);
    for (u64 off = 0; off < size; off += CHUNK) {
        check_cancel(c); u64 n = std::min(CHUNK, size - off), padded = (n + sector - 1) / sector * sector;
        seek(src, off); read_exact(src, a.p, (DWORD)n, "Reading the image failed");
        seek(dst, off); read_exact(dst, b.p, (DWORD)padded, "Reading the drive back failed");
        if (memcmp(a.p, b.p, (size_t)n)) {
            u64 i = 0; while (i < n && a.p[i] == b.p[i]) i++;
            throw std::runtime_error("Verification FAILED at byte " + std::to_string(off + i) + ": the drive did not keep what was written. It may be defective or fake.");
        }
        c.progress(off + n, size, "Verifying");
    }
}

// ---- the physical drive
// Locks and dismounts every volume of the disk; they stay locked while the returned handles are open.
static std::vector<File> lock_volumes(int disk) {
    std::vector<File> out; wchar_t name[MAX_PATH]; HANDLE f = FindFirstVolumeW(name, MAX_PATH); if (f == INVALID_HANDLE_VALUE) return out;
    do {
        std::wstring n = name; if (!n.empty() && n.back() == L'\\') n.pop_back(); VolExt e; if (!volume_extent(n, e) || e.disk != disk) continue;
        File h(CreateFileW(n.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0)); DWORD r; bool locked = false;
        if (h) for (int i = 0; i < 20 && !locked; i++) { locked = DeviceIoControl(h.h, FSCTL_LOCK_VOLUME, 0, 0, 0, 0, &r, 0) != 0; if (!locked) Sleep(250); }
        if (!locked) { FindVolumeClose(f); throw std::runtime_error("The drive is in use. Close the programs and windows that are using it and try again."); }
        DeviceIoControl(h.h, FSCTL_DISMOUNT_VOLUME, 0, 0, 0, 0, &r, 0); out.push_back(std::move(h));
    } while (FindNextVolumeW(f, name, MAX_PATH));
    FindVolumeClose(f); return out;
}
// The disk number may have changed since the list was shown: confirm it is still the same drive.
static DiskInfo same_drive(const DiskInfo& picked) {
    for (auto& d : list_disks()) if (d.number == picked.number && d.size == picked.size && d.serial == picked.serial && d.name == picked.name) {
        std::string why = target_problem(d); if (!why.empty()) throw std::runtime_error(why); return d; }
    throw std::runtime_error("The drive changed or was removed. Refresh the list and pick it again.");
}
static bool image_is_on_disk(const std::wstring& image, const DiskInfo& d) {
    wchar_t full[MAX_PATH]; if (!GetFullPathNameW(image.c_str(), MAX_PATH, full, 0) || full[1] != L':') return false;
    for (auto& l : d.letters) if (toupper(l.letter) == towupper(full[0])) return true; return false;
}
static File open_drive(const DiskInfo& d) {
    File h(CreateFileW(wide(d.path()).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, 0));
    if (!h) throw std::runtime_error("Could not open the drive for writing" + winerr() + ". Open the program as administrator.");
    return h;
}
// Zeroes the first and last MiB: old MBR, primary GPT and backup GPT.
static void wipe_tables(HANDLE h, u64 disk_size, u32 sector) {
    Buffer z(MB); write_exact(h, 0, z.p, (DWORD)MB); write_exact(h, (disk_size - MB) / sector * sector, z.p, (DWORD)MB);
}
static void write_raw_to_drive(const std::wstring& image, const DiskInfo& picked, Control& c) {
    DiskInfo d = same_drive(picked); if (image_is_on_disk(image, d)) throw std::runtime_error("The image is stored on the drive that would be erased.");
    File src(CreateFileW(image.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0)); if (!src) throw std::runtime_error("Could not open the image" + winerr() + ".");
    u64 size = file_size(src.h); if (!size) throw std::runtime_error("The image is empty.");
    if (size > d.size) throw std::runtime_error("The image (" + fmt_size(size) + ") does not fit on the drive (" + fmt_size(d.size) + ").");
    auto locks = lock_volumes(d.number); File dst = open_drive(d); wipe_tables(dst.h, d.size, d.sector);
    raw_write(src.h, dst.h, size, d.sector, c); raw_verify(src.h, dst.h, size, d.sector, c);
    DWORD r; locks.clear(); DeviceIoControl(dst.h, IOCTL_DISK_UPDATE_PROPERTIES, 0, 0, 0, 0, &r, 0);
}

// ---- ISO mounted by Windows itself
struct Iso {
    HANDLE h = INVALID_HANDLE_VALUE; std::wstring root;   // "X:\"
    Iso(const std::wstring& path) {
        VIRTUAL_STORAGE_TYPE t{}; t.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO; t.VendorId = {0xec984aec, 0xa0f9, 0x47e9, {0x90, 0x1f, 0x71, 0x41, 0x5a, 0x66, 0x34, 0x5b}};   // Microsoft
        DWORD e = OpenVirtualDisk(&t, path.c_str(), (VIRTUAL_DISK_ACCESS_MASK)(VIRTUAL_DISK_ACCESS_ATTACH_RO | VIRTUAL_DISK_ACCESS_GET_INFO), OPEN_VIRTUAL_DISK_FLAG_NONE, 0, &h);
        if (e) { h = INVALID_HANDLE_VALUE; throw std::runtime_error("Windows could not open the ISO (error " + std::to_string(e) + ")."); }
        ATTACH_VIRTUAL_DISK_PARAMETERS p{}; p.Version = ATTACH_VIRTUAL_DISK_VERSION_1;
        e = AttachVirtualDisk(h, 0, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, &p, 0);
        if (e) { CloseHandle(h); h = INVALID_HANDLE_VALUE; throw std::runtime_error("Windows could not mount the ISO (error " + std::to_string(e) + "). If it is already mounted, eject it first."); }
        wchar_t dev[MAX_PATH]; ULONG n = sizeof dev; if (GetVirtualDiskPhysicalPath(h, &n, dev)) { release(); throw std::runtime_error("Could not find the mounted ISO."); }
        std::wstring num; for (const wchar_t* q = dev; *q; q++) if (iswdigit(*q)) num += *q;          // \\.\CDROMn
        std::wstring want = L"\\Device\\CdRom" + num;
        for (int tries = 0; tries < 40 && root.empty(); tries++, Sleep(250))
            for (wchar_t l = L'A'; l <= L'Z'; l++) { wchar_t drv[] = {l, L':', 0}, target[MAX_PATH];
                if (QueryDosDeviceW(drv, target, MAX_PATH) && _wcsicmp(target, want.c_str()) == 0) { root = std::wstring(drv) + L"\\"; break; } }
        if (root.empty()) { release(); throw std::runtime_error("Windows gave the mounted ISO no drive letter."); }
        for (int tries = 0; tries < 40 && GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES; tries++) Sleep(250);
    }
    void release() { if (h != INVALID_HANDLE_VALUE) { DetachVirtualDisk(h, DETACH_VIRTUAL_DISK_FLAG_NONE, 0); CloseHandle(h); h = INVALID_HANDLE_VALUE; } }
    ~Iso() { release(); }
    Iso(const Iso&) = delete;
};

// ---- file tree
struct Entry { std::wstring rel; u64 size; };
static void list_tree(const std::wstring& root, const std::wstring& rel, std::vector<std::wstring>& dirs, std::vector<Entry>& files, int depth = 0) {
    if (depth > 32) throw std::runtime_error("Folders nested too deeply.");
    WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW((root + rel + L"*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) { if (GetLastError() == ERROR_FILE_NOT_FOUND) return; throw std::runtime_error("Could not read the image" + winerr() + "."); }
    do {
        std::wstring n = fd.cFileName; if (n == L"." || n == L".." || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { dirs.push_back(rel + n); list_tree(root, rel + n + L"\\", dirs, files, depth + 1); }
        else files.push_back({rel + n, ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow});
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}
struct Contents {
    std::vector<std::wstring> dirs; std::vector<Entry> files; u64 total = 0; bool windows = false, uefi = false; std::wstring split;   // file to be split
};
static Contents inspect(const std::wstring& root) {
    Contents k; list_tree(root, L"", k.dirs, k.files);
    for (auto& f : k.files) {
        k.total += f.size; std::wstring p = f.rel; for (auto& ch : p) ch = towlower(ch);
        if (p == L"sources\\install.wim" || p == L"sources\\install.esd" || p == L"sources\\boot.wim") k.windows = true;
        if ((p.rfind(L"efi\\boot\\boot", 0) == 0 && ends_with(p, L".efi")) || p.rfind(L"efi\\microsoft\\boot\\", 0) == 0) k.uefi = true;
        if (f.size > FAT32_MAX_FILE) {
            if (p != L"sources\\install.wim") throw std::runtime_error("The image has a file over 4 GB (" + u8s(f.rel) + ") that FAT32 cannot hold.");
            k.split = f.rel;
        }
    }
    return k;
}
static void compare_files(const std::wstring& a, const std::wstring& b, u64 size, Control& c, u64& done, u64 total) {
    File x(CreateFileW(a.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0));
    File y(CreateFileW(b.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, 0));   // really read the drive, not the cache
    if (!x || !y) throw std::runtime_error("Could not reopen " + u8s(b) + " to verify it" + winerr() + ".");
    if (file_size(y.h) != size) throw std::runtime_error("Verification FAILED: " + u8s(b) + " has the wrong size.");
    Buffer p(CHUNK), q(CHUNK);
    for (u64 off = 0; off < size; off += CHUNK) {
        check_cancel(c); DWORD n = (DWORD)std::min(CHUNK, size - off);
        read_exact(x.h, p.p, n, "Reading the image failed"); DWORD got = 0;   // unbuffered: always ask for a full block
        if (!ReadFile(y.h, q.p, (DWORD)CHUNK, &got, 0) || got < n || memcmp(p.p, q.p, n)) throw std::runtime_error("Verification FAILED: " + u8s(b) + " differs from the image.");
        done += n; c.progress(done, total, "Verifying");
    }
}
// Copies every file (except k.split) from one root to the other, then compares them.
static void copy_tree(const std::wstring& from, const std::wstring& to, const Contents& k, Control& c) {
    for (auto& d : k.dirs) if (!CreateDirectoryW((to + d).c_str(), 0) && GetLastError() != ERROR_ALREADY_EXISTS) throw std::runtime_error("Could not create a folder on the drive" + winerr() + ".");
    u64 total = 0; for (auto& f : k.files) if (f.rel != k.split) total += f.size;
    u64 done = 0; Buffer buf(CHUNK);
    for (auto& f : k.files) {
        if (f.rel == k.split) continue;
        File in(CreateFileW((from + f.rel).c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0));
        File out(CreateFileW((to + f.rel).c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH, 0));
        if (!in || !out) throw std::runtime_error("Could not copy " + u8s(f.rel) + winerr() + ".");
        for (u64 off = 0; off < f.size; off += CHUNK) {
            check_cancel(c); DWORD n = (DWORD)std::min(CHUNK, f.size - off), w = 0; read_exact(in.h, buf.p, n, "Reading the image failed");
            if (!WriteFile(out.h, buf.p, n, &w, 0) || w != n) throw std::runtime_error("Writing to the drive failed" + winerr() + ".");
            done += n; c.progress(done, total, "Copying");
        }
    }
    done = 0; for (auto& f : k.files) if (f.rel != k.split) compare_files(from + f.rel, to + f.rel, f.size, c, done, total);
}

// ---- splitting install.wim with Windows' DISM
static void run_dism(const std::wstring& args, Control& c) {
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH); std::wstring exe = std::wstring(sys) + L"\\dism.exe", cmd = L"\"" + exe + L"\" " + args;
    SECURITY_ATTRIBUTES sa{sizeof sa, 0, TRUE}; HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 0)) throw std::runtime_error("Could not start DISM."); SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    File in(rd), out(wr);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = out.h; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) throw std::runtime_error("Could not start DISM" + winerr() + ".");
    File proc(pi.hProcess), thr(pi.hThread); out.close();
    std::string tail; char b[512]; DWORD n = 0;
    while (ReadFile(in.h, b, sizeof b, &n, 0) && n) {
        if (c.cancel) { TerminateProcess(proc.h, 1); break; }
        tail.append(b, n); if (tail.size() > 4000) tail.erase(0, tail.size() - 4000);
        size_t pc = tail.rfind('%'); if (pc != std::string::npos) { size_t s = pc; while (s && (isdigit((u8)tail[s - 1]) || tail[s - 1] == '.')) s--; c.progress((u64)atoi(tail.c_str() + s), 100, "Splitting install.wim"); }
    }
    WaitForSingleObject(proc.h, INFINITE); DWORD code = 1; GetExitCodeProcess(proc.h, &code); check_cancel(c);
    if (code) throw std::runtime_error("DISM could not split install.wim (error " + std::to_string(code) + ").");
}

static std::string fat_label(const std::wstring& isoRoot) {
    wchar_t v[64] = {}; GetVolumeInformationW(isoRoot.c_str(), v, 63, 0, 0, 0, 0, 0);
    std::string out; for (const wchar_t* p = v; *p && out.size() < 11; p++) if (*p < 128 && (isalnum(*p) || *p == L'_' || *p == L'-' || *p == L' ')) out += (char)toupper(*p);
    return out.empty() ? "BOOTUSB" : out;
}
// Erases the drive, creates one active FAT32 partition (MBR) and formats it. Returns "X:\".
static std::wstring prepare_fat32(const DiskInfo& d, const std::string& label, Control& c) {
    Partition p; p.index = 1; p.start = MB; p.size = std::min(FAT32_MAX_PART - MB, (d.size - 2 * MB) / MB * MB); p.fs = "FAT32";
    {
        auto locks = lock_volumes(d.number); { File raw = open_drive(d); wipe_tables(raw.h, d.size, d.sector); }
        Device dev; std::string err; if (!dev.open(d.path(), d.sector, true, err)) throw std::runtime_error(err);
        for (auto& w : plan_write_mbr(dev, {p}, 1).writes) dev.write(w.first, w.second);
        locks.clear(); dev.refresh();
    }
    c.progress(0, 100, "Formatting");
    std::wstring vol = find_volume(d.number, p.start, 15000); if (vol.empty()) throw std::runtime_error("Windows did not recognize the new partition. Remove the drive, insert it again and retry.");
    wchar_t names[MAX_PATH] = {}; DWORD len = 0; std::wstring root;
    for (int i = 0; i < 6 && root.empty(); i++, Sleep(500)) if (GetVolumePathNamesForVolumeNameW(vol.c_str(), names, MAX_PATH, &len) && names[0]) root = names;
    if (root.empty()) { char letter = first_free_letter(); if (!letter) throw std::runtime_error("There is no free drive letter."); assign_letter(vol, letter); root = std::wstring(1, (wchar_t)letter) + L":\\"; }
    format_volume(root, "FAT32", label, true);
    return root;
}
struct FilesResult { std::wstring root; bool windows = false, split = false; };
static FilesResult write_files_to_drive(const std::wstring& image, const DiskInfo& picked, Control& c) {
    DiskInfo d = same_drive(picked); if (image_is_on_disk(image, d)) throw std::runtime_error("The image is stored on the drive that would be erased.");
    Iso iso(image); Contents k = inspect(iso.root);       // everything is checked before the drive is touched
    if (!k.uefi) throw std::runtime_error("This ISO has no UEFI boot files and no partition table, so it cannot be made bootable.");
    u64 room = std::min(FAT32_MAX_PART, d.size); if (k.total + 64 * MB > room) throw std::runtime_error("The files (" + fmt_size(k.total) + ") do not fit on the drive (" + fmt_size(room) + " usable).");
    std::wstring root = prepare_fat32(d, fat_label(iso.root), c);
    copy_tree(iso.root, root, k, c);
    if (!k.split.empty()) {
        std::wstring swm = root + k.split.substr(0, k.split.size() - 3) + L"swm";
        run_dism(L"/English /Split-Image /ImageFile:\"" + iso.root + k.split + L"\" /SWMFile:\"" + swm + L"\" /FileSize:3800 /CheckIntegrity", c);
    }
    return {root, k.windows, !k.split.empty()};
}

}  // namespace usbw
