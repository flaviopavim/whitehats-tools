#pragma once
// Folder synchronization: scanning, path validation and writing.
#include "common.h"

const size_t SYNC_LIMIT = 5000;           // files per folder
const uint64_t SYNC_TOLERANCE = 20000000; // 2 s in FILETIME units (FAT drives round)
const wchar_t* const SYNC_PART = L".whpart";

struct SyncFile {
    std::wstring name;  // path relative to the synchronized folder
    uint64_t size = 0, time = 0;
};
// lower-case key: Windows does not tell names apart by case
using SyncTree = std::map<std::wstring, SyncFile>;

inline std::wstring lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}

// The path comes from the other side: it cannot leave the synchronized folder.
inline bool safeRelative(const std::wstring& p) {
    if (p.empty() || p.find_first_of(L":/") != std::wstring::npos) return false;
    for (size_t i = 0;;) {
        size_t j = p.find(L'\\', i);
        std::wstring part = p.substr(i, j == std::wstring::npos ? j : j - i);
        // Windows ignores trailing dots and spaces: ".. " is also ".."
        if (part.empty() || part.back() == L'.' || part.back() == L' ') return false;
        if (j == std::wstring::npos) return true;
        i = j + 1;
    }
}

// false when the folder could not be read completely; an incomplete list would
// overwrite files that exist but did not show up.
inline bool scanTree(const std::wstring& root, const std::wstring& sub, SyncTree& out) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((root + sub + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    do {
        std::wstring name = f.cFileName;
        if (name == L"." || name == L".." || (f.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM)) continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            // folder links (junctions) could create a loop
            bool junction = (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                            (f.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT || f.dwReserved0 == IO_REPARSE_TAG_SYMLINK);
            if (!junction) ok = scanTree(root, sub + name + L"\\", out);
        } else {
            size_t n = wcslen(SYNC_PART);
            if (name.size() >= n && !_wcsicmp(name.c_str() + name.size() - n, SYNC_PART)) continue;
            SyncFile file;
            file.name = sub + name;
            file.size = (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow;
            file.time = (uint64_t)f.ftLastWriteTime.dwHighDateTime << 32 | f.ftLastWriteTime.dwLowDateTime;
            out[lower(file.name)] = file;
            ok = out.size() <= SYNC_LIMIT;
        }
    } while (ok && FindNextFileW(h, &f));
    if (ok) ok = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return ok;
}

inline bool isFolder(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

inline void createParents(const std::wstring& file) {
    size_t cut = file.find_last_of(L'\\');
    if (cut != std::wstring::npos) SHCreateDirectoryExW(nullptr, file.substr(0, cut).c_str(), nullptr);
}

inline bool sameFile(const SyncFile& a, const SyncFile& b) {
    return a.size == b.size && a.time <= b.time + SYNC_TOLERANCE && b.time <= a.time + SYNC_TOLERANCE;
}

// Record of what has already been equal on both sides. It tells a file deleted
// on one side from a file created on the other. The first line identifies the pair.
inline SyncTree loadRecord(const std::wstring& path, const std::string& pair) {
    SyncTree tree;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb")) return tree;
    char line[4096];
    bool first = true;
    while (fgets(line, sizeof(line), f)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (first) {
            if (s != pair) break;
            first = false;
            continue;
        }
        SyncFile file;
        int used = 0;
        if (sscanf_s(s.c_str(), "%llu %llu %n", &file.size, &file.time, &used) != 2 || !used) continue;
        file.name = widen(s.substr(used));
        tree[lower(file.name)] = file;
    }
    fclose(f);
    return tree;
}

inline bool saveRecord(const std::wstring& path, const std::string& pair, const SyncTree& tree) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, (path + L".tmp").c_str(), L"wb")) return false;
    fprintf(f, "%s\n", pair.c_str());
    for (auto& kv : tree) fprintf(f, "%llu %llu %s\n", kv.second.size, kv.second.time, narrow(kv.second.name).c_str());
    bool ok = !ferror(f);
    ok = fclose(f) == 0 && ok;
    return ok && MoveFileExW((path + L".tmp").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

inline bool recycle(const std::wstring& path) {
    std::wstring from = path + L'\0';  // the list ends with two nulls
    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return !SHFileOperationW(&op) && !op.fAnyOperationsAborted;
}

// Deletes what was deleted on the other side, only if unchanged since the comparison.
// Subfolders left empty go too, up to the synchronized root.
inline bool removeSynced(const std::wstring& path, size_t rootLength, const SyncFile& expected) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return false;
    SyncFile now;
    now.size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    now.time = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    if ((a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !sameFile(now, expected) || !recycle(path)) return false;
    for (size_t cut = path.find_last_of(L'\\'); cut != std::wstring::npos && cut >= rootLength; cut = path.find_last_of(L'\\', cut - 1))
        if (!RemoveDirectoryW(path.substr(0, cut).c_str())) break;
    return true;
}

// Puts the received file in place. The old version goes to the Recycle Bin.
inline bool replaceFile(const std::wstring& temp, const std::wstring& path, uint64_t time) {
    HANDLE h = CreateFileW(temp.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILETIME t = { (DWORD)time, (DWORD)(time >> 32) };
    SetFileTime(h, nullptr, nullptr, &t);  // same date on both sides = nothing to do
    CloseHandle(h);
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && !recycle(path)) return false;
    return MoveFileW(temp.c_str(), path.c_str()) != 0;
}
