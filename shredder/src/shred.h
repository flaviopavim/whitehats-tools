#pragma once
// WhiteHats Shredder: overwrites with random data, renames and deletes. Does not go through the Recycle Bin.
// Links and junctions are removed without following them; system folders and drive roots are refused.
#include "core.h"
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>

namespace shd {

struct Result { u64 files = 0, dirs = 0, bytes = 0; std::vector<std::string> errors; };

static std::string u8s(const std::wstring& w) { return utf8((const char16_t*)w.data(), w.size()); }
static std::wstring lp(const std::wstring& p) {
    if (p.rfind(L"\\\\?\\", 0) == 0) return p;
    if (p.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    return L"\\\\?\\" + p;
}
static std::wstring low(std::wstring s) { CharLowerW(s.data()); return s; }

// real path (resolves 8.3 names and junctions along the way); the last item is not followed
static std::wstring real_path(const std::wstring& p) {
    std::wstring full(32768, 0); full.resize(GetFullPathNameW(p.c_str(), 32768, full.data(), nullptr));
    while (full.size() > 3 && full.back() == L'\\') full.pop_back();
    auto s = full.find_last_of(L'\\'); if (s == std::wstring::npos || s + 1 >= full.size()) return full;
    std::wstring dir = full.substr(0, s + 1), name = full.substr(s + 1);
    HANDLE h = CreateFileW(lp(dir).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return full;
    std::wstring fin(32768, 0); DWORD n = GetFinalPathNameByHandleW(h, fin.data(), 32768, FILE_NAME_NORMALIZED); CloseHandle(h);
    if (!n || n >= 32768) return full; fin.resize(n);
    if (fin.rfind(L"\\\\?\\UNC\\", 0) == 0) fin = L"\\\\" + fin.substr(8); else if (fin.rfind(L"\\\\?\\", 0) == 0) fin = fin.substr(4);
    if (fin.back() != L'\\') fin += L'\\';
    WIN32_FIND_DATAW d; HANDLE f = FindFirstFileW(lp(fin + name).c_str(), &d); if (f != INVALID_HANDLE_VALUE) { name = d.cFileName; FindClose(f); }
    return fin + name;
}
static std::wstring known(int csidl) { wchar_t p[MAX_PATH] = {}; return SHGetFolderPathW(0, csidl, 0, 0, p) == S_OK ? low(p) : L""; }
// returns the reason for refusing, or empty if it may be shredded
static std::string refused(const std::wstring& path) {
    std::wstring p = low(path);
    if (p.size() <= 3) return "it is the root of a drive";
    if (p.rfind(L"\\\\", 0) == 0 && std::count(p.begin() + 2, p.end(), L'\\') < 2) return "it is the root of a share";
    auto inside = [&](const std::wstring& d) { return !d.empty() && (p == d || p.rfind(d + L"\\", 0) == 0); };
    auto contains = [&](const std::wstring& d) { return !d.empty() && (p == d || d.rfind(p + L"\\", 0) == 0); };
    for (int id : {CSIDL_WINDOWS, CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86}) { std::wstring d = known(id); if (inside(d) || contains(d)) return "it is a system or programs folder"; }
    for (int id : {CSIDL_PROFILE, CSIDL_COMMON_APPDATA, CSIDL_APPDATA, CSIDL_LOCAL_APPDATA, CSIDL_DESKTOPDIRECTORY, CSIDL_PERSONAL}) if (contains(known(id))) return "it is a main user or system folder";
    return "";
}

static void random_fill(std::vector<u8>& b) { BCryptGenRandom(nullptr, b.data(), (ULONG)b.size(), BCRYPT_USE_SYSTEM_PREFERRED_RNG); }
static std::wstring random_name() {
    std::vector<u8> r(12); random_fill(r); std::wstring n; for (u8 c : r) n += (wchar_t)(L'a' + c % 26); return n;
}
// renames a few times before deleting, so the original name does not stay in the file system table
static std::wstring scramble(const std::wstring& p) {
    std::wstring cur = p, dir = p.substr(0, p.find_last_of(L'\\') + 1);
    for (int i = 0; i < 3; i++) { std::wstring n = dir + random_name(); if (!MoveFileW(lp(cur).c_str(), lp(n).c_str())) break; cur = n; }
    return cur;
}

static void shred_file(const std::wstring& p, int passes, Control& ctl, u64& done, u64 total, Result& r) {
    std::string shown = u8s(p);
    DWORD attr = GetFileAttributesW(lp(p).c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(lp(p).c_str(), attr & ~FILE_ATTRIBUTE_READONLY);
    HANDLE h = CreateFileW(lp(p).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) { r.errors.push_back(shown + ": in use or no permission"); return; }
    BY_HANDLE_FILE_INFORMATION info{}; if (!GetFileInformationByHandle(h, &info)) { CloseHandle(h); r.errors.push_back(shown + ": could not be read"); return; }
    // the same content has another name elsewhere: overwriting would destroy that one too
    if (info.nNumberOfLinks > 1) { CloseHandle(h); r.errors.push_back(shown + ": another name points to the same content (hard link); left untouched"); return; }
    u64 size = ((u64)info.nFileSizeHigh << 32) | info.nFileSizeLow; bool ok = true;
    std::vector<u8> buf(1u << 20);
    for (int pass = 0; pass < passes && ok && !ctl.cancel; pass++) {
        LARGE_INTEGER zero{}; SetFilePointerEx(h, zero, nullptr, FILE_BEGIN);
        for (u64 off = 0; off < size && ok && !ctl.cancel;) {
            random_fill(buf); DWORD n = (DWORD)std::min<u64>(buf.size(), size - off), w = 0;
            ok = WriteFile(h, buf.data(), n, &w, nullptr) && w == n; off += n; done += n; ctl.progress(done, total, shown);
        }
        if (ok) ok = FlushFileBuffers(h) != 0;
    }
    if (ok && !ctl.cancel) { LARGE_INTEGER zero{}; ok = SetFilePointerEx(h, zero, nullptr, FILE_BEGIN) && SetEndOfFile(h); }
    CloseHandle(h);
    if (ctl.cancel) { r.errors.push_back(shown + ": cancelled midway (the content may already be damaged)"); return; }
    if (!ok) { r.errors.push_back(shown + ": overwrite failed"); return; }
    if (!DeleteFileW(lp(scramble(p)).c_str())) { r.errors.push_back(shown + ": overwritten but could not be deleted"); return; }
    r.files++; r.bytes += size;
}

static std::vector<std::pair<std::wstring, DWORD>> children(const std::wstring& p) {
    std::vector<std::pair<std::wstring, DWORD>> v; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((lp(p) + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return v;
    do { if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) v.push_back({p + L"\\" + d.cFileName, d.dwFileAttributes}); } while (FindNextFileW(h, &d));
    FindClose(h); return v;
}
static bool is_link(const std::wstring& p) {
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(lp(p).c_str(), &d); if (h == INVALID_HANDLE_VALUE) return false; FindClose(h);
    return (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 == IO_REPARSE_TAG_SYMLINK || d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
}
static u64 tree_size(const std::wstring& p, DWORD attr) {
    if (is_link(p)) return 0;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) { u64 n = 0; for (auto& c : children(p)) n += tree_size(c.first, c.second); return n; }
    WIN32_FILE_ATTRIBUTE_DATA d{}; if (!GetFileAttributesExW(lp(p).c_str(), GetFileExInfoStandard, &d)) return 0; return ((u64)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}
static void walk(const std::wstring& p, DWORD attr, int passes, Control& ctl, u64& done, u64 total, Result& r) {
    if (ctl.cancel) return;
    if (is_link(p)) {   // removes only the link; the target stays intact
        bool ok = (attr & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(lp(p).c_str()) : DeleteFileW(lp(p).c_str());
        if (ok) r.files++; else r.errors.push_back(u8s(p) + ": could not remove the link");
        return;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) { shred_file(p, passes, ctl, done, total, r); return; }
    for (auto& c : children(p)) walk(c.first, c.second, passes, ctl, done, total, r);
    if (ctl.cancel) return;
    if (attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(lp(p).c_str(), attr & ~FILE_ATTRIBUTE_READONLY);
    if (RemoveDirectoryW(lp(scramble(p)).c_str())) r.dirs++; else r.errors.push_back(u8s(p) + ": the folder is not empty or is in use");
}

static Result shred(const std::vector<std::wstring>& paths, int passes, Control& ctl) {
    Result r; std::vector<std::pair<std::wstring, DWORD>> items; u64 total = 0, done = 0;
    for (auto& in : paths) {
        std::wstring p = real_path(in); std::string why = refused(p);
        if (!why.empty()) { r.errors.push_back(u8s(p) + ": refused, " + why); continue; }
        DWORD a = GetFileAttributesW(lp(p).c_str()); if (a == INVALID_FILE_ATTRIBUTES) { r.errors.push_back(u8s(p) + ": not found"); continue; }
        items.push_back({p, a}); total += tree_size(p, a) * passes;
    }
    for (auto& it : items) walk(it.first, it.second, passes, ctl, done, total, r);
    return r;
}

}  // namespace shd

namespace shd {
// Shreds what is in the Recycle Bin of every drive (only the items this user can reach).
static Result shred_recycle_bin(int passes, Control& ctl) {
    std::vector<std::wstring> items; DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(drives & (1u << i))) continue;
        std::wstring bin = std::wstring(1, (wchar_t)(L'A' + i)) + L":\\$Recycle.Bin";
        if (GetDriveTypeW(bin.substr(0, 3).c_str()) != DRIVE_FIXED) continue;
        for (auto& user : children(bin))
            for (auto& item : children(user.first)) { std::wstring n = item.first.substr(item.first.find_last_of(L'\\') + 1); if (n.size() > 2 && n[0] == L'$' && (n[1] == L'R' || n[1] == L'I')) items.push_back(item.first); }
    }
    Result r; u64 done = 0, total = 0;
    for (auto& p : items) total += tree_size(p, GetFileAttributesW(lp(p).c_str()));
    for (auto& p : items) { if (ctl.cancel) break; walk(p, GetFileAttributesW(lp(p).c_str()), passes, ctl, done, total, r); }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return r;
}

// Fills the free space of the drive that holds `folder` with random data and then removes it, so that files deleted
// earlier cannot be recovered. Existing files are not touched. `limit` (bytes) is only used by the tests.
static Result wipe_free_space(const std::wstring& folder, Control& ctl, u64 limit = ~0ull) {
    Result r; std::wstring dir = folder; if (!dir.empty() && dir.back() != L'\\') dir += L'\\'; dir += L"whitehats-wipe-" + random_name();
    if (!CreateDirectoryW(lp(dir).c_str(), nullptr)) { r.errors.push_back("Could not create the temporary folder on this drive."); return r; }
    ULARGE_INTEGER avail{}; GetDiskFreeSpaceExW(dir.c_str(), &avail, nullptr, nullptr);
    u64 total = std::min<u64>(avail.QuadPart, limit);
    std::vector<u8> buf(4u << 20); std::vector<std::wstring> files; bool full = false;
    while (!full && !ctl.cancel && r.bytes < limit) {   // one file per 1 GB, so FAT32 drives work too
        std::wstring p = dir + L"\\" + random_name(); HANDLE h = CreateFileW(lp(p).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_WRITE_THROUGH, nullptr);
        if (h == INVALID_HANDLE_VALUE) break; files.push_back(p); u64 in_file = 0; size_t block = buf.size();
        while (in_file < (1ull << 30) && !ctl.cancel && r.bytes < limit) {
            random_fill(buf); DWORD w = 0, want = (DWORD)std::min<u64>(block, limit - r.bytes);
            if (!WriteFile(h, buf.data(), want, &w, nullptr) || !w) { if (block <= 4096) { full = true; break; } block /= 16; continue; }   // shrink to fill the last gaps
            in_file += w; r.bytes += w; if (ctl.hook) ctl.hook(r.bytes, total, "Overwriting free space…");
        }
        FlushFileBuffers(h); CloseHandle(h);
    }
    for (auto& p : files) if (DeleteFileW(lp(p).c_str())) r.files++; else r.errors.push_back("A temporary file could not be removed: " + u8s(p));
    RemoveDirectoryW(lp(dir).c_str());
    return r;
}
}
