#pragma once
// WhiteHats Backup engine: scheduled tasks, copy into "<name> - YYYY-MM-DD-HH-MM-SS", retention and settings.
#include <windows.h>
#include <string>
#include <vector>
#include <filesystem>
#include <atomic>
#include <functional>
#include <ctime>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cstdint>
#include <set>
#include <wincrypt.h>
#include "whcrypt.h"

namespace bk {
namespace fs_ = std::filesystem;
using i64 = long long; using u64 = unsigned long long;

struct Job {
    int id = 0; std::wstring name, src, dst;
    int mode = 0;            // 0 = every N units, 1 = every day at HH:MM, 2 = when the destination drive is plugged in
    int every = 1, unit = 1; // unit: 0 minutos, 1 horas, 2 dias
    int hh = 3, mm = 0;
    int keep = 0;            // keep only the N most recent backups (0 = all)
    bool enabled = true, skipUnchanged = true;
    bool verify = true, encrypt = false;
    std::wstring secret;     // encryption password, protected by Windows for this user (DPAPI), in hexadecimal
    u64 volume = 0;          // serial number of the destination drive, to find it again under another letter
    i64 created = 0, last = 0; u64 sig = 0; std::wstring lastRes;
};
struct Settings { bool startup = true, notify = true, paused = false; };
struct Result { u64 files = 0, bytes = 0, failed = 0; std::wstring folder, error; bool ok = false, cancelled = false, skipped = false; std::vector<std::wstring> errs; u64 sig = 0; int removed = 0; };

// ---------- utilidades
inline std::string u8(const std::wstring& w) { if (w.empty()) return ""; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, 0, 0); return s; }
inline std::wstring wd(const std::string& s) { if (s.empty()) return L""; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }
inline std::wstring lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
inline i64 now_s() { return (i64)time(nullptr); }
inline std::wstring stamp(i64 t) { time_t tt = (time_t)t; tm l{}; localtime_s(&l, &tt); wchar_t b[40]; wcsftime(b, 40, L"%Y-%m-%d-%H-%M-%S", &l); return b; }
inline std::wstring when_text(i64 t) { if (!t) return L"—"; time_t tt = (time_t)t; tm l{}; localtime_s(&l, &tt); wchar_t b[40]; wcsftime(b, 40, L"%Y-%m-%d %H:%M", &l); return b; }
inline fs_::path lp(const fs_::path& p) {   // caminhos longos
    std::wstring s = p.wstring(); if (s.rfind(L"\\\\?\\", 0) == 0) return p; if (s.rfind(L"\\\\", 0) == 0) return fs_::path(L"\\\\?\\UNC\\" + s.substr(2)); if (s.size() >= 2 && s[1] == L':') return fs_::path(L"\\\\?\\" + s); return p;
}
inline std::wstring norm(const fs_::path& p) { std::error_code ec; fs_::path a = fs_::weakly_canonical(fs_::absolute(p, ec), ec); std::wstring s = lower(a.make_preferred().wstring()); if (s.empty() || s.back() != L'\\') s += L'\\'; return s; }
inline std::wstring base_name(const fs_::path& src) {
    std::wstring n = src.filename().wstring(); if (n.empty() || n == L".") { n = src.parent_path().filename().wstring(); } if (n.empty()) { n = src.root_name().wstring(); n.erase(std::remove(n.begin(), n.end(), L':'), n.end()); } if (n.empty()) n = L"backup";
    for (auto& c : n) if (wcschr(L"<>:\"/\\|?*", c)) c = L'_'; return n;
}
inline bool is_reparse(const fs_::path& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT); }

// ---------- agendamento
inline i64 interval_secs(const Job& j) { i64 u = j.unit == 0 ? 60 : j.unit == 1 ? 3600 : 86400; return std::max(1, j.every) * u; }
inline i64 next_run(const Job& j) {
    i64 base = j.last ? j.last : j.created; if (!base) base = now_s();
    if (j.mode == 0) return base + interval_secs(j);
    time_t tb = (time_t)base; tm l{}; localtime_s(&l, &tb); l.tm_hour = j.hh; l.tm_min = j.mm; l.tm_sec = 0; l.tm_isdst = -1; time_t c = mktime(&l); if ((i64)c <= base) { l.tm_mday++; l.tm_isdst = -1; c = mktime(&l); } return (i64)c;
}
inline bool is_due(const Job& j, i64 now) { return j.enabled && j.mode != 2 && next_run(j) <= now; }

// ---------- password of encrypted tasks
inline std::wstring protect(const std::wstring& pw) {
    DATA_BLOB in{(DWORD)(pw.size() * 2), (BYTE*)pw.data()}, out{}; if (!CryptProtectData(&in, L"WhiteHats Backup", 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return L"";
    std::wstring hex; const wchar_t* d = L"0123456789abcdef"; for (DWORD i = 0; i < out.cbData; i++) { hex += d[out.pbData[i] >> 4]; hex += d[out.pbData[i] & 15]; } LocalFree(out.pbData); return hex;
}
inline std::wstring unprotect(const std::wstring& hex) {
    std::vector<BYTE> b; auto val = [](wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : 0; };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back((BYTE)(val(hex[i]) << 4 | val(hex[i + 1])));
    DATA_BLOB in{(DWORD)b.size(), b.data()}, out{}; if (b.empty() || !CryptUnprotectData(&in, 0, 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return L"";
    std::wstring pw((const wchar_t*)out.pbData, out.cbData / 2); SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData); return pw;
}

// ---------- destination drive (external disks change letter)
inline u64 serial_of_root(const std::wstring& root) {   // 0 = not a local drive, or not connected
    UINT t = GetDriveTypeW(root.c_str()); if (t != DRIVE_REMOVABLE && t != DRIVE_FIXED) return 0;
    DWORD s = 0; if (!GetVolumeInformationW(root.c_str(), 0, 0, &s, 0, 0, 0, 0)) return 0; return s;
}
inline u64 volume_of(const std::wstring& path) { if (path.size() < 2 || path[1] != L':') return 0; return serial_of_root(path.substr(0, 2) + L"\\"); }
// Where the destination is now: the same folder on the drive with the remembered serial; "" if that drive is not connected.
inline std::wstring resolve_dst(const Job& j) {
    if (!j.volume || j.dst.size() < 2 || j.dst[1] != L':') return j.dst;
    if (volume_of(j.dst) == j.volume) return j.dst;
    UINT old = SetErrorMode(SEM_FAILCRITICALERRORS); std::wstring found; DWORD m = GetLogicalDrives();
    for (int i = 0; i < 26 && found.empty(); i++) if (m & (1u << i)) { std::wstring root = std::wstring(1, (wchar_t)(L'A' + i)) + L":\\"; if (serial_of_root(root) == j.volume) found = std::wstring(1, (wchar_t)(L'A' + i)) + j.dst.substr(1); }
    SetErrorMode(old); return found;
}
inline bool drive_ready(const Job& j) {
    std::wstring d = resolve_dst(j); if (d.empty()) return false; std::error_code ec; return fs_::exists(fs_::path(d).root_path(), ec);
}

// ---------- signature (for "skip if nothing changed")
inline u64 mix(u64 x) { x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33; return x; }
inline u64 signature(const fs_::path& src, std::atomic<bool>* cancel = nullptr) {
    u64 sum = 0, cnt = 0; std::error_code ec; fs_::recursive_directory_iterator it(lp(src), fs_::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) { if (cancel && *cancel) break; std::error_code e2; if (is_reparse(it->path())) { it.disable_recursion_pending(); } else if (it->is_regular_file(e2)) { u64 sz = (u64)it->file_size(e2); auto mt = (u64)it->last_write_time(e2).time_since_epoch().count(); sum += mix(std::hash<std::wstring>()(it->path().wstring()) ^ mix(sz) ^ (mt * 31)); cnt++; } it.increment(ec); }
    return sum ^ (cnt << 48);
}
// ---------- copy
// Reads both files again and compares them; the copy is read past the Windows cache when the drive allows it.
inline bool same_content(const fs_::path& a, const fs_::path& b, std::atomic<bool>& cancel) {
    auto open = [](const fs_::path& p, DWORD extra) { return CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN | extra, 0); };
    whc::Handle ha(open(a, 0)), hb(open(b, FILE_FLAG_NO_BUFFERING)); if (!hb) hb.h = open(b, 0); if (!ha || !hb) return false;
    const DWORD N = 1u << 20; BYTE* buf = (BYTE*)VirtualAlloc(0, (size_t)N * 2, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!buf) return false; bool same = true;
    while (same && !cancel) {
        DWORD na = 0, nb = 0; if (!ReadFile(ha.h, buf, N, &na, 0) || !ReadFile(hb.h, buf + N, N, &nb, 0)) { same = false; break; }
        same = na == nb && !memcmp(buf, buf + N, na); if (na < N) break;
    }
    VirtualFree(buf, 0, MEM_RELEASE); return same;
}
inline void copy_tree(const fs_::path& s, const fs_::path& d, Result& r, std::atomic<bool>& cancel, const std::function<void(const std::wstring&)>& prog, bool verify = false) {
    std::error_code ec; fs_::create_directories(d, ec); if (ec) { r.failed++; if (r.errs.size() < 20) r.errs.push_back(d.wstring()); return; }
    fs_::directory_iterator it(s, fs_::directory_options::skip_permission_denied, ec), end; if (ec) { r.failed++; if (r.errs.size() < 20) r.errs.push_back(s.wstring()); return; }
    for (; it != end && !cancel; it.increment(ec)) {
        if (ec) break; const fs_::path p = it->path(); std::error_code e2;
        if (is_reparse(p)) continue;
        if (it->is_directory(e2)) { copy_tree(p, d / p.filename(), r, cancel, prog, verify); continue; }
        if (!it->is_regular_file(e2)) continue;
        u64 sz = (u64)it->file_size(e2); fs_::path t = d / p.filename(); SetFileAttributesW(t.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (CopyFileW(p.c_str(), t.c_str(), FALSE)) { if (verify && !same_content(p, t, cancel) && !cancel) { r.failed++; if (r.errs.size() < 20) r.errs.push_back(p.wstring() + L" (the copy is different from the original)"); } r.files++; r.bytes += sz; if ((r.files & 63) == 0) prog(std::to_wstring(r.files)); } else { r.failed++; if (r.errs.size() < 20) r.errs.push_back(p.wstring() + L" (" + std::to_wstring(GetLastError()) + L")"); }
    }
}
inline bool is_stamped(const std::wstring& name, const std::wstring& base) {   // "<base> - AAAA-MM-DD-HH-MM-SS"
    std::wstring pre = base + L" - "; if (name.size() != pre.size() + 19 || name.compare(0, pre.size(), pre) != 0) return false;
    for (int i = 0; i < 19; i++) { wchar_t c = name[pre.size() + i]; if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16) { if (c != L'-') return false; } else if (c < L'0' || c > L'9') return false; } return true;
}
inline std::vector<fs_::path> list_backups(const fs_::path& dst, const std::wstring& base) {
    std::vector<fs_::path> v; std::error_code ec; for (auto& e : fs_::directory_iterator(dst, ec)) { std::error_code e2; if (e.is_directory(e2) && is_stamped(e.path().filename().wstring(), base)) v.push_back(e.path());
        else if (e.is_regular_file(e2) && lower(e.path().extension().wstring()) == L".whz" && is_stamped(e.path().stem().wstring(), base)) v.push_back(e.path()); } std::sort(v.begin(), v.end()); return v;
}
inline void remove_tree(const fs_::path& p) {   // clears read-only attributes before deleting
    std::error_code ec; for (auto& e : fs_::recursive_directory_iterator(lp(p), fs_::directory_options::skip_permission_denied, ec)) SetFileAttributesW(e.path().c_str(), FILE_ATTRIBUTE_NORMAL); fs_::remove_all(lp(p), ec);
}
inline std::wstring validate(const Job& j) {   // "" = ok
    std::error_code ec; if (j.src.empty() || !fs_::is_directory(fs_::path(j.src), ec)) return L"src"; if (j.dst.empty()) return L"dst";
    std::wstring a = norm(j.src), b = norm(j.dst); if (b.rfind(a, 0) == 0) return L"inside"; return L"";
}
inline Result run(const Job& job, bool force, std::atomic<bool>& cancel, const std::function<void(const std::wstring&)>& prog, int logN = 16) {
    Result r; Job j = job; j.dst = resolve_dst(job); if (j.dst.empty() && !job.dst.empty()) { r.error = L"nodrive"; return r; }
    std::wstring v = validate(j); if (!v.empty()) { r.error = v; return r; }
    std::wstring pw; if (j.encrypt) { pw = unprotect(j.secret); if (pw.empty()) { r.error = L"password"; return r; } }
    std::error_code ec; fs_::path src = lp(fs_::path(j.src)), dst = fs_::path(j.dst); fs_::create_directories(lp(dst), ec); if (ec) { r.error = L"mkdir"; return r; }
    r.sig = signature(fs_::path(j.src), &cancel); if (cancel) { r.cancelled = true; return r; }
    std::wstring base = base_name(fs_::path(j.src)), ext = j.encrypt ? L".whz" : L"";
    if (!force && j.skipUnchanged && j.sig && j.sig == r.sig && !list_backups(dst, base).empty()) { r.ok = r.skipped = true; return r; }
    fs_::path fin = dst / (base + L" - " + stamp(now_s()) + ext); for (int k = 1; k <= 30 && fs_::exists(lp(fin), ec); k++) fin = dst / (base + L" - " + stamp(now_s() + k) + ext);
    for (auto& e : fs_::directory_iterator(lp(dst), ec)) {   // leftovers of interrupted runs
        std::wstring n = e.path().filename().wstring(); auto ends = [&](const wchar_t* x) { size_t l = wcslen(x); return n.size() > l && n.compare(n.size() - l, l, x) == 0; };
        if (n.rfind(base + L" - ", 0) == 0 && (ends(L".partial") || ends(L".whz.part"))) remove_tree(e.path());
    }
    if (j.encrypt) {
        ::Control c; c.quiet = true; c.cancel = cancel; c.hook = [&](u64 d, u64 t, const std::string&) { if (cancel) c.cancel = true; prog(std::to_wstring(t ? d * 100 / t : 0) + L"%"); };
        try {
            auto e = whc::encrypt({j.src}, pw, false, c, logN, L"", fin.wstring());
            r.files = e.files; r.bytes = e.bytes; r.failed = e.errors.size(); for (size_t i = 0; i < e.errors.size() && i < 20; i++) r.errs.push_back(wd(e.errors[i]));
            if (j.verify) { whc::Pick p; p.dry = true; try { whc::decrypt(fin.wstring(), pw, c, L"", &p); } catch (...) { fs_::remove(lp(fin), ec); throw; } }
        } catch (std::exception& x) { SecureZeroMemory(pw.data(), pw.size() * 2); if (cancel) r.cancelled = true; else { r.error = L"encrypt"; r.errs.push_back(wd(x.what())); } return r; }
        SecureZeroMemory(pw.data(), pw.size() * 2);
    } else {
        fs_::path part = fin; part += L".partial"; copy_tree(src, lp(part), r, cancel, prog, j.verify);
        if (cancel) { remove_tree(part); r.cancelled = true; return r; }
        fs_::rename(lp(part), lp(fin), ec); if (ec) { r.error = L"rename"; remove_tree(part); return r; }
    }
    r.folder = fin.wstring(); r.ok = true;
    if (j.keep > 0) { auto all = list_backups(dst, base); while ((int)all.size() > j.keep) { remove_tree(all.front()); all.erase(all.begin()); r.removed++; } }
    return r;
}

// ---------- restore
struct Entry { std::wstring rel; bool dir = false; u64 size = 0; };   // rel: path inside the source folder
inline bool is_encrypted(const fs_::path& version) { std::error_code ec; return fs_::is_regular_file(lp(version), ec); }
// inside a .whz everything is under one top folder (the source folder): leave it out
inline std::wstring inside(const std::wstring& rel) { size_t s = rel.find(L'\\'); return s == std::wstring::npos ? L"" : rel.substr(s + 1); }
// "" in `chosen` = everything; otherwise a file or folder, or anything below a chosen folder
inline bool is_chosen(const std::set<std::wstring>& chosen, const std::wstring& rel) {
    if (chosen.empty()) return true;
    for (size_t i = rel.size(); i != std::wstring::npos && i > 0; i = rel.rfind(L'\\', i - 1)) if (chosen.count(rel.substr(0, i))) return true;
    return false;
}
inline std::vector<Entry> entries(const fs_::path& version, const std::wstring& pw, std::atomic<bool>& cancel) {
    std::vector<Entry> v; std::error_code ec;
    if (is_encrypted(version)) {
        ::Control c; c.quiet = true; c.hook = [&](u64, u64, const std::string&) { if (cancel) c.cancel = true; };
        whc::Pick p; p.dry = true; p.map = [&](const std::wstring& rel, bool dir, u64 size) { std::wstring r = inside(rel); if (!r.empty()) v.push_back({r, dir, size}); return std::wstring(); };
        whc::decrypt(version.wstring(), pw, c, L"", &p); return v;
    }
    fs_::path root = lp(version); size_t skip = root.wstring().size() + 1;
    for (fs_::recursive_directory_iterator it(root, fs_::directory_options::skip_permission_denied, ec), end; !ec && it != end && !cancel; it.increment(ec)) {
        if (is_reparse(it->path())) { it.disable_recursion_pending(); continue; }
        std::error_code e2; bool dir = it->is_directory(e2); v.push_back({it->path().wstring().substr(skip), dir, dir ? 0 : (u64)it->file_size(e2)});
    }
    return v;
}
// Copies the chosen items of a version into a NEW folder inside `dest`: nothing that exists is ever overwritten.
inline Result restore(const fs_::path& version, const std::wstring& pw, const std::set<std::wstring>& chosen, const fs_::path& dest, std::atomic<bool>& cancel, const std::function<void(const std::wstring&)>& prog) {
    Result r; std::error_code ec; fs_::create_directories(lp(dest), ec);
    std::wstring name = (is_encrypted(version) ? version.stem() : version.filename()).wstring() + L" (restored)";
    if (is_encrypted(version)) {
        ::Control c; c.quiet = true; c.hook = [&](u64 d, u64 t, const std::string&) { if (cancel) c.cancel = true; prog(std::to_wstring(t ? d * 100 / t : 0) + L"%"); };
        whc::Pick p; p.folder = name; p.map = [&](const std::wstring& rel, bool, u64) { std::wstring in = inside(rel); return !in.empty() && is_chosen(chosen, in) ? in : std::wstring(); };
        try { auto d = whc::decrypt(version.wstring(), pw, c, dest.wstring(), &p); r.files = d.files; r.bytes = d.bytes; r.folder = d.output; r.ok = true; }
        catch (std::exception& x) { if (cancel) r.cancelled = true; else r.error = wd(x.what()); }
        return r;
    }
    fs_::path out = dest / name; for (int k = 2; fs_::exists(lp(out), ec); k++) out = dest / (name + L" " + std::to_wstring(k));
    fs_::create_directories(lp(out), ec); if (ec) { r.error = L"Could not create the folders at the destination."; return r; }
    for (auto& e : entries(version, L"", cancel)) {
        if (cancel) break; if (!is_chosen(chosen, e.rel)) continue;
        fs_::path from = lp(version / e.rel), to = lp(out / e.rel); std::error_code e2;
        if (e.dir) { fs_::create_directories(to, e2); continue; }
        fs_::create_directories(to.parent_path(), e2);
        if (CopyFileW(from.c_str(), to.c_str(), TRUE)) { r.files++; r.bytes += e.size; SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL); if ((r.files & 63) == 0) prog(std::to_wstring(r.files)); }
        else { r.failed++; if (r.errs.size() < 20) r.errs.push_back(e.rel); }
    }
    r.folder = out.wstring(); r.cancelled = cancel; r.ok = !cancel; return r;
}

// ---------- settings (UTF-8 text: [settings] and several [job])
inline fs_::path config_dir() { wchar_t b[MAX_PATH] = {}; GetEnvironmentVariableW(L"WHBK_DIR", b, MAX_PATH); if (!*b) GetEnvironmentVariableW(L"APPDATA", b, MAX_PATH), wcscat_s(b, L"\\WhiteHatsBackup"); return b; }
inline void save(const fs_::path& file, const Settings& s, const std::vector<Job>& jobs) {
    std::error_code ec; fs_::create_directories(file.parent_path(), ec); std::ostringstream o; o << "[settings]\nstartup=" << s.startup << "\nnotify=" << s.notify << "\npaused=" << s.paused << "\n";
    for (auto& j : jobs) o << "\n[job]\nid=" << j.id << "\nname=" << u8(j.name) << "\nsrc=" << u8(j.src) << "\ndst=" << u8(j.dst) << "\nmode=" << j.mode << "\nevery=" << j.every << "\nunit=" << j.unit << "\nhh=" << j.hh << "\nmm=" << j.mm << "\nkeep=" << j.keep << "\nverify=" << j.verify << "\nencrypt=" << j.encrypt << "\nsecret=" << u8(j.secret) << "\nvolume=" << j.volume << "\nenabled=" << j.enabled << "\nskip=" << j.skipUnchanged << "\ncreated=" << j.created << "\nlast=" << j.last << "\nsig=" << j.sig << "\nres=" << u8(j.lastRes) << "\n";
    fs_::path tmp = file; tmp += L".tmp"; { std::ofstream f(tmp, std::ios::binary); f << o.str(); } fs_::rename(tmp, file, ec); if (ec) { fs_::remove(file, ec); fs_::rename(tmp, file, ec); }
}
inline bool load(const fs_::path& file, Settings& s, std::vector<Job>& jobs) {
    std::ifstream f(file, std::ios::binary); if (!f) return false; std::string line; Job* cur = nullptr; bool inSet = false; jobs.clear();
    while (std::getline(f, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (line == "[settings]") { inSet = true; cur = nullptr; continue; } if (line == "[job]") { jobs.emplace_back(); cur = &jobs.back(); inSet = false; continue; }
        size_t e = line.find('='); if (e == std::string::npos) continue; std::string k = line.substr(0, e), v = line.substr(e + 1); auto I = [&] { return atoll(v.c_str()); };
        if (inSet) { if (k == "startup") s.startup = I(); else if (k == "notify") s.notify = I(); else if (k == "paused") s.paused = I(); }
        else if (cur) { if (k == "verify") cur->verify = I(); else if (k == "encrypt") cur->encrypt = I(); else if (k == "secret") cur->secret = wd(v); else if (k == "volume") cur->volume = strtoull(v.c_str(), 0, 10); else if (k == "id") cur->id = (int)I(); else if (k == "name") cur->name = wd(v); else if (k == "src") cur->src = wd(v); else if (k == "dst") cur->dst = wd(v); else if (k == "mode") cur->mode = (int)I(); else if (k == "every") cur->every = (int)I(); else if (k == "unit") cur->unit = (int)I(); else if (k == "hh") cur->hh = (int)I(); else if (k == "mm") cur->mm = (int)I();
            else if (k == "keep") cur->keep = (int)I(); else if (k == "enabled") cur->enabled = I(); else if (k == "skip") cur->skipUnchanged = I(); else if (k == "created") cur->created = I(); else if (k == "last") cur->last = I(); else if (k == "sig") cur->sig = strtoull(v.c_str(), 0, 10); else if (k == "res") cur->lastRes = wd(v); } }
    return true;
}
}  // namespace bk
