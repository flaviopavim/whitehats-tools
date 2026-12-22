#pragma once
// FILE mirror: folder/drive -> folder/drive (incremental copy, optional "mirroring", tolerant to read errors).
// Only READS the source. In the destination, what no longer exists in the source is MOVED to a "_removed_<date>" folder (never deleted).
#include "imaging.h"

namespace mr {

struct Opts { bool mirror = true, skipSame = true, verify = false, tolerant = true; };
struct Result { u64 files = 0, bytes = 0, skipped = 0, removed = 0, failed = 0, bad = 0, total = 0, totalBytes = 0; bool cancelled = false; std::string removedDir; std::vector<std::string> errors; };

static fsys::path lp(const fsys::path& p) {   // caminhos longos
    std::wstring s = p.wstring(); if (s.rfind(L"\\\\?\\", 0) == 0) return p; if (s.rfind(L"\\\\", 0) == 0) return fsys::path(L"\\\\?\\UNC\\" + s.substr(2)); if (s.size() >= 2 && s[1] == L':') return fsys::path(L"\\\\?\\" + s); return p;
}
static std::wstring norm(const fsys::path& p) { std::error_code ec; fsys::path a = fsys::weakly_canonical(fsys::absolute(p, ec), ec); std::wstring s = a.make_preferred().wstring(); for (auto& c : s) c = (wchar_t)towlower(c); if (s.empty() || s.back() != L'\\') s += L'\\'; return s; }
static bool is_reparse(const fsys::path& p) { DWORD a = GetFileAttributesW(lp(p).c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT); }
static bool skip_name(const std::wstring& n, bool top) {
    std::wstring l = n; for (auto& c : l) c = (wchar_t)towlower(c);
    if (top && (l == L"system volume information" || l == L"$recycle.bin" || l == L"pagefile.sys" || l == L"hiberfil.sys" || l == L"swapfile.sys" || l == L"$winreagent")) return true;
    return l.rfind(L"_removed_", 0) == 0;
}
static bool inside(const fsys::path& a, const fsys::path& b) { std::wstring x = norm(a), y = norm(b); return x.size() >= y.size() && x.compare(0, y.size(), y) == 0; }   // a is inside b (or is b)

struct Entry { std::wstring rel; bool dir; u64 size; FILETIME mt; };
static std::vector<Entry> list_tree(const fsys::path& root, Control& ctl, bool skipSys) {
    std::vector<Entry> out; std::vector<std::wstring> stack{L""};
    while (!stack.empty() && !ctl.cancel) {
        std::wstring rel = stack.back(); stack.pop_back(); WIN32_FIND_DATAW fd; std::wstring pat = (lp(root) / rel / L"*").wstring(); HANDLE h = FindFirstFileExW(pat.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, 0, FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE) continue;
        do { std::wstring n = fd.cFileName; if (n == L"." || n == L"..") continue; if (skipSys && skip_name(n, rel.empty())) continue; if (!skipSys && n.rfind(L"_removed_", 0) == 0 && rel.empty()) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;      // does not follow shortcuts/junctions (avoids loops)
            std::wstring r = rel.empty() ? n : rel + L"\\" + n; bool d = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            out.push_back({r, d, d ? 0 : ((u64)fd.nFileSizeHigh << 32 | fd.nFileSizeLow), fd.ftLastWriteTime}); if (d) stack.push_back(r); } while (FindNextFileW(h, &fd)); FindClose(h);
    }
    return out;
}
static u64 ft64(const FILETIME& f) { return (u64)f.dwHighDateTime << 32 | f.dwLowDateTime; }
static bool same_file(const Entry& s, const fsys::path& dst, const std::wstring& rel) {
    WIN32_FILE_ATTRIBUTE_DATA d; if (!GetFileAttributesExW((lp(dst) / rel).c_str(), GetFileExInfoStandard, &d)) return false; u64 sz = (u64)d.nFileSizeHigh << 32 | d.nFileSizeLow; if (sz != s.size) return false;
    u64 a = ft64(s.mt), b = ft64(d.ftLastWriteTime); return (a > b ? a - b : b - a) <= 30000000ull;   // ±3 s (FAT stores times in 2 s steps)
}
static std::string sha_of(const fsys::path& p, u64* bytes = nullptr) {
    HANDLE h = CreateFileW(lp(p).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0); if (h == INVALID_HANDLE_VALUE) return ""; Sha256 s; Bytes b(MB, 0); DWORD r; u64 n = 0;
    while (ReadFile(h, b.data(), (DWORD)b.size(), &r, 0) && r) { s.update(U(b), r); n += r; } CloseHandle(h); if (bytes) *bytes = n; return s.hex();
}
// copy that does not give up on files with bad sectors: what cannot be read becomes zeros (and is counted)
static bool copy_tolerant(const fsys::path& src, const fsys::path& dst, u64& bad, Control& ctl) {
    HANDLE in = CreateFileW(lp(src).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0); if (in == INVALID_HANDLE_VALUE) return false;
    HANDLE out = CreateFileW(lp(dst).c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (out == INVALID_HANDLE_VALUE) { CloseHandle(in); return false; }
    LARGE_INTEGER sz; GetFileSizeEx(in, &sz); const DWORD BLK = 1 << 20; Bytes b(BLK, 0); bool ok = true;
    for (i64 pos = 0; pos < sz.QuadPart && !ctl.cancel; pos += BLK) {
        DWORD want = (DWORD)std::min<i64>(BLK, sz.QuadPart - pos), got = 0; LARGE_INTEGER o; o.QuadPart = pos; SetFilePointerEx(in, o, 0, FILE_BEGIN);
        if (!ReadFile(in, b.data(), want, &got, 0) || got != want) {
            memset(b.data(), 0, want); for (DWORD q = 0; q < want; q += 512) { DWORD k = std::min<DWORD>(512, want - q), g = 0; o.QuadPart = pos + q; SetFilePointerEx(in, o, 0, FILE_BEGIN); if (!ReadFile(in, b.data() + q, k, &g, 0) || g != k) { memset(b.data() + q, 0, k); bad++; } } }
        DWORD w = 0; if (!WriteFile(out, b.data(), want, &w, 0) || w != want) { ok = false; break; }
    }
    FILETIME c, a, m; if (GetFileTime(in, &c, &a, &m)) SetFileTime(out, &c, &a, &m); CloseHandle(in); CloseHandle(out); if (!ok || ctl.cancel) DeleteFileW(lp(dst).c_str()); return ok && !ctl.cancel;
}
struct CpCtx { Control* ctl; u64* done; u64 base, total; DWORD t0; std::string name; };
static DWORD CALLBACK cp_cb(LARGE_INTEGER, LARGE_INTEGER moved, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID d) {
    auto* c = (CpCtx*)d; if (c->ctl->cancel) return PROGRESS_CANCEL; u64 now = c->base + (u64)moved.QuadPart; double el = std::max((GetTickCount() - c->t0) / 1000.0, 0.001);
    c->ctl->progress(now, c->total, c->name + " · " + fmt_size(now) + " / " + fmt_size(c->total) + " · " + fmt_size((u64)(now / el)) + "/s"); return PROGRESS_CONTINUE;
}
static std::string stamp() { SYSTEMTIME t; GetLocalTime(&t); char b[40]; snprintf(b, sizeof b, "%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return b; }

// Validates source/destination (throws an error explaining the problem).
static void check_paths(const fsys::path& src, const fsys::path& dst) {
    if (!fsys::is_directory(lp(src))) throw std::runtime_error("The source is not an accessible folder/drive: " + src.u8string());
    if (inside(dst, src)) throw std::runtime_error("The destination is inside the source — that would copy the folder into itself. Choose another destination.");
    if (inside(src, dst) && norm(src) != norm(dst)) throw std::runtime_error("The source is inside the destination. In mirror mode that could move the source itself. Choose another destination.");
    if (norm(src) == norm(dst)) throw std::runtime_error("Source and destination are the same folder.");
}
static Result run(const fsys::path& src, const fsys::path& dst, const Opts& o, Control& ctl) {
    Result R; check_paths(src, dst); std::error_code ec; fsys::create_directories(lp(dst), ec); if (!fsys::is_directory(lp(dst))) throw std::runtime_error("Could not create/use the destination: " + dst.u8string());
    ctl.progress(0, 1, "Reading the file list…"); auto S = list_tree(src, ctl, true); if (ctl.cancel) { R.cancelled = true; return R; }
    std::sort(S.begin(), S.end(), [](const Entry& a, const Entry& b) { return a.dir != b.dir ? a.dir > b.dir : a.rel < b.rel; });   // folders first
    for (auto& e : S) if (!e.dir) { R.total++; R.totalBytes += e.size; }
    u64 doneBytes = 0; DWORD t0 = GetTickCount(); std::unordered_set<std::wstring> keep;
    auto lc = [](std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; };
    for (auto& e : S) { keep.insert(lc(e.rel)); if (ctl.cancel) break; fsys::path d = lp(dst) / e.rel;
        if (e.dir) { fsys::create_directories(d, ec); continue; }
        if (o.skipSame && same_file(e, dst, e.rel)) { R.skipped++; doneBytes += e.size; continue; }
        fsys::create_directories(d.parent_path(), ec); CpCtx cx{&ctl, &doneBytes, doneBytes, R.totalBytes, t0, fsys::path(e.rel).filename().u8string()};
        SetFileAttributesW(d.c_str(), FILE_ATTRIBUTE_NORMAL);   // a read-only destination does not block the update
        BOOL canc = FALSE; bool ok = CopyFileExW((lp(src) / e.rel).c_str(), d.c_str(), cp_cb, &cx, &canc, COPY_FILE_ALLOW_DECRYPTED_DESTINATION); DWORD er = ok ? 0 : GetLastError();
        if (!ok && er != ERROR_REQUEST_ABORTED && !ctl.cancel && o.tolerant && (er == 23 || er == 27 || er == 30 || er == 1117 || er == 121 || er == 21 || er == 483 || er == 1 || er == 31)) { u64 b0 = R.bad; ok = copy_tolerant(src / e.rel, dst / e.rel, R.bad, ctl); if (ok && R.bad > b0) R.errors.push_back(e.rel.empty() ? "" : fsys::path(e.rel).u8string() + ": " + std::to_string(R.bad - b0) + " unreadable sector(s) written as zeros"); }
        if (ctl.cancel) break;
        if (!ok) { R.failed++; R.errors.push_back(fsys::path(e.rel).u8string() + ": failed (error " + std::to_string(er) + ")"); doneBytes += e.size; continue; }
        if (o.verify) { std::string a = sha_of(src / e.rel), b = sha_of(dst / e.rel); if (a.empty() || a != b) { R.failed++; R.errors.push_back(fsys::path(e.rel).u8string() + ": the SHA-256 check failed"); doneBytes += e.size; continue; } }
        R.files++; R.bytes += e.size; doneBytes += e.size;
    }
    if (ctl.cancel) { R.cancelled = true; return R; }
    if (o.mirror) {   // what is left over in the destination goes to _removed_*
        auto D = list_tree(dst, ctl, false); std::sort(D.begin(), D.end(), [](const Entry& a, const Entry& b) { return a.rel.size() > b.rel.size(); }); fsys::path rm = lp(dst) / ("_removed_" + stamp());
        for (auto& e : D) { if (keep.count(lc(e.rel))) continue;
            fsys::path from = lp(dst) / e.rel, to = rm / e.rel; if (e.dir) continue; fsys::create_directories(to.parent_path(), ec); if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED)) { R.removed++; R.removedDir = fsys::path(rm).u8string(); } else { R.failed++; R.errors.push_back(fsys::path(e.rel).u8string() + ": could not move to _removidos"); } }
        for (auto& e : D) if (e.dir && !keep.count(lc(e.rel))) { std::error_code e2; fsys::remove(lp(dst) / e.rel, e2); }   // folders that became empty
    }
    return R;
}
}  // namespace mr
