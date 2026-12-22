#pragma once
// File management: temporary files cleanup, duplicates, large files, empty folders and organizing by type.
#include "core.h"
#include "imaging.h"
#include <fstream>
#include <shlobj.h>
#include <shellapi.h>

namespace fm {

static std::wstring envw(const wchar_t* n) { wchar_t b[2048]; DWORD r = GetEnvironmentVariableW(n, b, 2048); return r && r < 2048 ? std::wstring(b) : L""; }
static fsys::path envp(const wchar_t* n) { auto s = envw(n); return s.empty() ? fsys::path() : fsys::path(s); }
static i64 unix_mtime(const fsys::path& p) {
    WIN32_FILE_ATTRIBUTE_DATA d; if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    ULARGE_INTEGER u; u.LowPart = d.ftLastWriteTime.dwLowDateTime; u.HighPart = d.ftLastWriteTime.dwHighDateTime; return (i64)(u.QuadPart / 10000000ull) - 11644473600ll;
}
// walks regular files without following links; f(path, size)
template <class F> static void walk_files(const fsys::path& root, F f, const std::function<bool(const fsys::path&)>& skipDir = nullptr, volatile bool* cancel = nullptr) {
    std::error_code ec; auto st = fsys::symlink_status(root, ec); if (ec) return;
    if (fsys::is_regular_file(st)) { auto sz = fsys::file_size(root, ec); if (!ec) f(root, (u64)sz); return; }
    if (!fsys::is_directory(st)) return;
    fsys::recursive_directory_iterator it(root, fsys::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        if (cancel && *cancel) return;
        const auto& e = *it; std::error_code e2; bool isdir = e.is_directory(e2) && !e.is_symlink(e2);
        if (isdir) { if (skipDir && skipDir(e.path())) it.disable_recursion_pending(); }
        else if (e.is_regular_file(e2)) { auto sz = e.file_size(e2); if (!e2) f(e.path(), (u64)sz); }
        it.increment(ec);
    }
}
static std::string lowname(const fsys::path& p) { return lower(p.filename().u8string()); }

// ------------------------------------------------------------------ temporary files cleanup
struct CleanCat { std::string id, name, desc; std::vector<fsys::path> roots; std::string prefix; bool admin = false, def = true; u64 bytes = 0, files = 0; };
struct CleanResult { u64 freed = 0, files = 0, failed = 0; };

static std::vector<CleanCat> clean_categories() {
    std::vector<CleanCat> v; fsys::path win = envp(L"WINDIR"), local = envp(L"LOCALAPPDATA"), pd = envp(L"ProgramData"), temp = envp(L"TEMP");
    auto add = [&](const char* id, const char* name, const char* desc, std::vector<fsys::path> roots, bool admin = false, bool def = true, std::string prefix = "") {
        std::vector<fsys::path> ok; std::error_code ec; for (auto& r : roots) if (!r.empty() && fsys::exists(r, ec)) ok.push_back(r);
        CleanCat c; c.id = id; c.name = name; c.desc = desc; c.roots = ok; c.admin = admin; c.def = def; c.prefix = prefix; v.push_back(c); };
    add("temp", "User temporary files", "Files programs left in %TEMP%. Those in use are skipped.", {temp, local / "Temp"});
    add("wtemp", "Windows temporary files", "C:\\Windows\\Temp (needs administrator).", {win / "Temp"}, true);
    add("wu", "Windows Update cache", "Already-applied installers in SoftwareDistribution\\Download. Windows downloads them again if needed.", {win / "SoftwareDistribution" / "Download"}, true);
    add("do", "Delivery Optimization", "Cache of downloads shared between PCs.", {win / "ServiceProfiles" / "NetworkService" / "AppData" / "Local" / "Microsoft" / "Windows" / "DeliveryOptimization" / "Cache"}, true);
    add("thumbs", "Explorer thumbnails", "thumbcache_*.db — Windows recreates it as you open folders.", {local / "Microsoft" / "Windows" / "Explorer"}, false, true, "thumbcache");
    add("dumps", "Error reports and memory dumps", "Crash dumps, Minidump, MEMORY.DMP and WER reports.", {local / "CrashDumps", win / "Minidump", win / "MEMORY.DMP", pd / "Microsoft" / "Windows" / "WER" / "ReportArchive", pd / "Microsoft" / "Windows" / "WER" / "ReportQueue", local / "Microsoft" / "Windows" / "WER"}, false);
    std::vector<fsys::path> br; std::error_code ec;
    for (auto base : {local / "Google" / "Chrome" / "User Data", local / "Microsoft" / "Edge" / "User Data", local / "BraveSoftware" / "Brave-Browser" / "User Data"}) {
        if (!fsys::exists(base, ec)) continue; for (auto& e : fsys::directory_iterator(base, ec)) { auto n = e.path().filename().u8string(); if (n == "Default" || n.rfind("Profile ", 0) == 0) for (auto s : {"Cache", "Code Cache", "GPUCache"}) br.push_back(e.path() / s); } }
    add("browser", "Browser caches (Chrome, Edge, Brave)", "Stored pages and images. Passwords, bookmarks and history are NOT touched. Close the browser first.", br, false, false);
    std::vector<fsys::path> ff; auto fp = local / "Mozilla" / "Firefox" / "Profiles"; if (fsys::exists(fp, ec)) for (auto& e : fsys::directory_iterator(fp, ec)) ff.push_back(e.path() / "cache2");
    add("firefox", "Firefox cache", "Only the cache2 folder of each profile.", ff, false, false);
    add("prefetch", "Prefetch", "Speeds up program launches; Windows recreates it with use (the first launch is slightly slower).", {win / "Prefetch"}, true, false);
    fsys::path roam = envp(L"APPDATA");
    add("logs", "Windows logs", "CBS and DISM logs (C:\\Windows\\Logs\\CBS, DISM) and old reports.", {win / "Logs" / "CBS", win / "Logs" / "DISM", win / "Panther"}, true, false);
    add("shader", "Shader cache (GPU/DirectX)", "NVIDIA, AMD and DirectX shader cache. Games rebuild it on the next start (there may be a short slowdown at first).", {local / "D3DSCache", local / "NVIDIA" / "DXCache", local / "NVIDIA" / "GLCache", local / "AMD" / "DxCache", local / "AMD" / "GLCache"}, false, false);
    add("apps", "App caches (Teams, Discord, Slack, Spotify)", "Cache folders only. Accounts and messages are NOT touched. Close the apps first.", {roam / "discord" / "Cache", roam / "discord" / "Code Cache", roam / "Slack" / "Cache", roam / "Slack" / "Code Cache", roam / "Microsoft" / "Teams" / "Cache", local / "Microsoft" / "Teams" / "Cache", local / "Spotify" / "Storage", local / "Spotify" / "Date"}, false, false);
    add("devcache", "Development caches (npm, pip, NuGet, Gradle)", "Downloaded packages that the tools fetch again if needed.", {roam / "npm-cache", local / "npm-cache", local / "pip" / "Cache", local / "NuGet" / "v3-cache", envp(L"USERPROFILE") / ".gradle" / "caches", envp(L"USERPROFILE") / ".nuget" / "packages" / ".tools"}, false, false);
    add("recent", "Recent files list and jump list shortcuts", "Clears Explorer's 'Recent' history. Does not delete your files.", {roam / "Microsoft" / "Windows" / "Recent"}, false, false);
    add("inet", "Old Internet Explorer / WebView cache", "INetCache e WebCache antigos.", {local / "Microsoft" / "Windows" / "INetCache", local / "Microsoft" / "Windows" / "WebCache"}, false, false);
    add("wlogs", "Usage and diagnostic reports", "Diagnostic .etl files and already processed Windows Defender logs.", {pd / "Microsoft" / "Diagnosis" / "ETLLogs", pd / "Microsoft" / "Windows Defender" / "Scans" / "History" / "Results" / "Quick"}, true, false);
    add("wold", "Previous Windows installation (Windows.old)", "Can be several GB. Removes the option of going back to the previous Windows version. Use only if Windows is stable.", {fsys::path(L"C:\\Windows.old")}, true, false);
    CleanCat rb; rb.id = "recycle"; rb.name = "Recycle Bin"; rb.desc = "Empties the Recycle Bin of ALL drives. Afterwards nothing can be restored from the Recycle Bin."; rb.def = false; v.push_back(rb);
    return v;
}
static bool safe_root(const fsys::path& r) { std::string s = r.u8string(); return s.size() > 8 && r.has_relative_path() && r != r.root_path(); }
static void clean_measure(CleanCat& c, Control& ctl) {
    c.bytes = c.files = 0;
    if (c.id == "recycle") { SHQUERYRBINFO q{sizeof q}; if (SHQueryRecycleBinW(nullptr, &q) == S_OK) { c.bytes = (u64)q.i64Size; c.files = (u64)q.i64NumItems; } return; }
    for (auto& r : c.roots) { if (!safe_root(r)) continue; walk_files(r, [&](const fsys::path& p, u64 sz) { if (!c.prefix.empty() && lowname(p).rfind(c.prefix, 0) != 0) return; c.bytes += sz; c.files++; }, nullptr, &ctl.cancel); }
}
static CleanResult clean_run(CleanCat& c, Control& ctl) {
    CleanResult res;
    if (c.id == "recycle") { SHEmptyRecycleBinW(nullptr, nullptr, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND); res.freed = c.bytes; res.files = c.files; return res; }
    for (auto& r : c.roots) {
        if (!safe_root(r)) continue; std::vector<fsys::path> dirs; std::error_code ec;
        if (fsys::is_directory(r, ec)) { fsys::recursive_directory_iterator it(r, fsys::directory_options::skip_permission_denied, ec), end; while (!ec && it != end) { std::error_code e2; if (it->is_directory(e2) && !it->is_symlink(e2)) dirs.push_back(it->path()); it.increment(ec); } }
        std::vector<std::pair<fsys::path, u64>> fl; walk_files(r, [&](const fsys::path& p, u64 sz) { if (c.prefix.empty() || lowname(p).rfind(c.prefix, 0) == 0) fl.push_back({p, sz}); }, nullptr, &ctl.cancel);
        for (auto& f : fl) { if (ctl.cancel) return res; std::error_code e3; SetFileAttributesW(f.first.c_str(), FILE_ATTRIBUTE_NORMAL); if (fsys::remove(f.first, e3) && !e3) { res.freed += f.second; res.files++; } else res.failed++; }
        if (c.prefix.empty()) for (auto it = dirs.rbegin(); it != dirs.rend(); ++it) { std::error_code e4; fsys::remove(*it, e4); }   // removes only folders that became empty
    }
    return res;
}

static bool skip_sys_dir(const fsys::path& p) { std::string n = lowname(p); return n == "$recycle.bin" || n == "system volume information" || n == "winsxs" || n == "windows" || n == "$windows.~bt" || n == ".git" || n == "node_modules"; }
// ------------------------------------------------------------------ filtros comuns
struct Filter {
    std::set<std::string> exts; bool invert = false;                      // extensions (without dot); invert = everything EXCEPT these
    u64 minSize = 0, maxSize = 0;                                         // 0 = no maximum
    i64 modBefore = 0, modAfter = 0;                                      // unix; 0 = ignore (modBefore: modified UP TO this date)
    std::string nameHas;                                                  // part of the name (case insensitive)
    std::vector<std::string> excludes;                                    // path fragments to ignore
    bool recursive = true, zeroOnly = false;
    bool dateUsed() const { return modBefore || modAfter; }
    bool pass_name(const fsys::path& p, u64 sz) const {
        if (zeroOnly) { if (sz) return false; } else { if (sz < minSize) return false; if (maxSize && sz > maxSize) return false; }
        if (!exts.empty()) { std::string e = lower(p.extension().u8string()); if (!e.empty()) e = e.substr(1); if ((exts.count(e) > 0) == invert) return false; }
        if (!nameHas.empty() && lowname(p).find(lower(nameHas)) == std::string::npos) return false; return true;
    }
    bool pass_date(i64 m) const { if (modBefore && m > modBefore) return false; if (modAfter && m < modAfter) return false; return true; }
    bool excluded(const fsys::path& p) const { if (excludes.empty()) return false; std::string s = lower(p.u8string()); for (auto& x : excludes) if (!x.empty() && s.find(x) != std::string::npos) return true; return false; }
};
static std::vector<std::string> split_list(const std::string& s) { std::vector<std::string> v; std::string cur; for (char c : s + ";") { if (c == ';' || c == '\n') { std::string t = trim_s(cur); if (!t.empty()) v.push_back(lower(t)); cur.clear(); } else cur += c; } return v; }
// walks applying the filter: f(path, size, mtime)  (mtime is read only if there is a date filter)
template <class F> static void walk_filtered(const fsys::path& root, const Filter& flt, volatile bool* cancel, F f) {
    auto skip = [&](const fsys::path& d) { return skip_sys_dir(d) || flt.excluded(d) || !flt.recursive; };
    if (!flt.recursive) { std::error_code ec; for (auto& e : fsys::directory_iterator(root, fsys::directory_options::skip_permission_denied, ec)) { std::error_code e2; if (!e.is_regular_file(e2)) continue; u64 sz = e.file_size(e2); if (e2 || flt.excluded(e.path()) || !flt.pass_name(e.path(), sz)) continue; i64 m = flt.dateUsed() ? unix_mtime(e.path()) : 0; if (!flt.pass_date(m)) continue; f(e.path(), sz, m); } return; }
    walk_files(root, [&](const fsys::path& p, u64 sz) { if (flt.excluded(p) || !flt.pass_name(p, sz)) return; i64 m = flt.dateUsed() ? unix_mtime(p) : 0; if (!flt.pass_date(m)) return; f(p, sz, m); }, skip, cancel);
}

// ------------------------------------------------------------------ duplicados
struct DupFile { std::string path; i64 mtime; u64 size; std::string info; double score = 0; };
struct DupGroup { u64 size = 0; std::vector<DupFile> files; std::string how; };
static std::string hash_range(const fsys::path& p, u64 from, u64 len, bool tail = false, u64 fsize = 0) {
    std::ifstream f(p, std::ios::binary); if (!f) return ""; Sha256 h; std::vector<char> b(1 << 20);
    if (tail) { u64 off = fsize > len ? fsize - len : 0; f.seekg((std::streamoff)off); } else f.seekg((std::streamoff)from);
    u64 left = len; while (left && f) { f.read(b.data(), (std::streamsize)std::min<u64>(b.size(), left)); auto n = f.gcount(); if (n <= 0) break; h.update((const u8*)b.data(), (size_t)n); left -= (u64)n; }
    return h.hex();
}
static std::string hash_full(const fsys::path& p, Control& ctl) {
    std::ifstream f(p, std::ios::binary); if (!f) return ""; Sha256 h; std::vector<char> b(1 << 20);
    while (f && !ctl.cancel) { f.read(b.data(), (std::streamsize)b.size()); auto n = f.gcount(); if (n <= 0) break; h.update((const u8*)b.data(), (size_t)n); }
    return h.hex();
}
static DupFile mkdup(const fsys::path& p, u64 sz) { return {p.u8string(), unix_mtime(p), sz}; }
static void sort_group(DupGroup& g) { std::sort(g.files.begin(), g.files.end(), [](auto& a, auto& b) { return a.mtime != b.mtime ? a.mtime < b.mtime : a.path.size() < b.path.size(); }); }
// mode 0 = identical content (SHA-256) · 1 = same name and size (fast, content not read) · 2 = same name (different sizes)
static std::vector<DupGroup> find_duplicates(const std::vector<fsys::path>& roots, const Filter& flt, int mode, Control& ctl) {
    Filter F = flt; if (F.minSize == 0 && !F.zeroOnly) F.minSize = 1;
    std::map<std::string, std::vector<std::pair<fsys::path, u64>>> bucket; u64 seen = 0; std::set<std::string> dedup;
    for (auto& r : roots) walk_filtered(r, F, &ctl.cancel, [&](const fsys::path& p, u64 sz, i64) {
        if (!dedup.insert(lower(p.u8string())).second) return; std::string key = mode == 0 ? std::to_string(sz) : mode == 1 ? lowname(p) + "|" + std::to_string(sz) : lowname(p);
        bucket[key].push_back({p, sz}); if ((++seen & 255) == 0) ctl.progress(0, 1, "Listing files… " + std::to_string(seen)); });
    std::vector<DupGroup> out;
    if (mode != 0) { for (auto& kv : bucket) if (kv.second.size() > 1) { DupGroup g; g.how = mode == 1 ? "same name and size" : "same name"; for (auto& f : kv.second) g.files.push_back(mkdup(f.first, f.second)); g.size = g.files[0].size; sort_group(g); out.push_back(std::move(g)); } }
    else {
        u64 total = 0, done = 0; for (auto& kv : bucket) if (kv.second.size() > 1) total += kv.second[0].second * kv.second.size(); if (!total) total = 1;
        for (auto& kv : bucket) {
            if (ctl.cancel) break; if (kv.second.size() < 2) continue; u64 sz = kv.second[0].second; std::map<std::string, std::vector<fsys::path>> quick;
            for (auto& f : kv.second) { std::string k = sz == 0 ? "0" : hash_range(f.first, 0, 65536); if (sz > 131072) k += hash_range(f.first, 0, 65536, true, sz); if (!k.empty()) quick[k].push_back(f.first); }
            for (auto& q : quick) {
                if (q.second.size() < 2) { done += sz; continue; } std::map<std::string, std::vector<fsys::path>> full;
                for (auto& p : q.second) { if (ctl.cancel) break; std::string h = sz <= 131072 ? hash_range(p, 0, sz) : hash_full(p, ctl); done += sz; ctl.progress(done, total, "Comparing: " + p.filename().u8string()); if (!h.empty()) full[h].push_back(p); }
                for (auto& g : full) if (g.second.size() > 1) { DupGroup dg; dg.size = sz; dg.how = "identical content"; for (auto& p : g.second) dg.files.push_back(mkdup(p, sz)); sort_group(dg); out.push_back(std::move(dg)); }
            }
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { u64 x = 0, y = 0; for (auto& f : a.files) x += f.size; for (auto& f : b.files) y += f.size; return x > y; });
    return out;
}
// which copy to keep: 0 oldest · 1 newest · 2 shortest path · 3 longest path · 4 the one in the preferred folder (otherwise the oldest)
static std::vector<std::string> split_prefer(const std::string& prefer) { std::vector<std::string> v; std::string cur; for (char c : prefer + ";") { if (c == ';') { size_t a = cur.find_first_not_of(" \t"), b = cur.find_last_not_of(" \t"); if (a != std::string::npos) v.push_back(lower(cur.substr(a, b - a + 1))); cur.clear(); } else cur += c; } return v; }
static bool in_prefer(const std::string& path, const std::vector<std::string>& pf) { std::string l = lower(path); for (auto& x : pf) if (l.find(x) != std::string::npos) return true; return false; }
// strategies 4 and 6 work with "chosen folders" (separated by ;): 4 keeps the copy inside them, 6 keeps the copy outside them (deletes the matches inside).
// Within the candidate group the highest quality one is kept (ties: the oldest). If no copy is in the candidate group, keep the best of the whole group — never delete all of them.
static size_t keep_index(const DupGroup& g, int strategy, const std::string& prefer) {
    size_t best = 0; auto pf = split_prefer(prefer);
    auto better_q = [&](size_t i, size_t j) { return g.files[i].score > g.files[j].score || (g.files[i].score == g.files[j].score && g.files[i].mtime < g.files[j].mtime); };
    if (strategy == 5) { for (size_t i = 1; i < g.files.size(); i++) if (better_q(i, best)) best = i; return best; }
    if ((strategy == 4 || strategy == 6) && !pf.empty()) {
        bool wantIn = strategy == 4; long pick = -1;
        for (size_t i = 0; i < g.files.size(); i++) if (in_prefer(g.files[i].path, pf) == wantIn && (pick < 0 || better_q(i, (size_t)pick))) pick = (long)i;
        if (pick < 0) { for (size_t i = 1; i < g.files.size(); i++) if (better_q(i, best)) best = i; return best; } return (size_t)pick;
    }
    for (size_t i = 1; i < g.files.size(); i++) { auto& a = g.files[i]; auto& b = g.files[best]; bool better = strategy == 1 ? a.mtime > b.mtime : strategy == 2 ? a.path.size() < b.path.size() : strategy == 3 ? a.path.size() > b.path.size() : a.mtime < b.mtime; if (better) best = i; }
    return best;
}
// sends to the Recycle Bin (reversible)
static bool to_recycle(const std::vector<std::string>& paths, std::string& err) {
    std::wstring list; for (auto& p : paths) { list += wide(p); list.push_back(0); } list.push_back(0);
    SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = list.c_str(); op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    int r = SHFileOperationW(&op); if (r || op.fAnyOperationsAborted) { err = "the Recycle Bin refused some files (code " + std::to_string(r) + ")"; return false; } return true;
}

// ------------------------------------------------------------------ large files / empty folders / organizing
struct BigFile { std::string path; u64 size; i64 mtime; };
static std::vector<BigFile> find_large(const fsys::path& root, u64 minSize, size_t top, Control& ctl) {
    std::vector<BigFile> v; walk_files(root, [&](const fsys::path& p, u64 sz) { if (sz >= minSize) v.push_back({p.u8string(), sz, 0}); }, skip_sys_dir, &ctl.cancel);
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.size > b.size; }); if (v.size() > top) v.resize(top); for (auto& b : v) b.mtime = unix_mtime(fsys::u8path(b.path)); return v;
}
static bool junk_file(const fsys::path& p) { std::string n = lower(p.filename().u8string()); return n == "thumbs.db" || n == "desktop.ini" || n == ".ds_store"; }
// removes the folder if it is still empty; with junk, first deletes only the known system files
static bool remove_empty_dir(const fsys::path& d, bool junk) {
    std::error_code ec; if (!fsys::is_directory(fsys::symlink_status(d, ec))) return false;
    if (junk) {
        std::vector<fsys::path> files; fsys::directory_iterator it(d, ec), end; if (ec) return false;
        for (; !ec && it != end; it.increment(ec)) { std::error_code e2; if (!it->is_regular_file(e2) || it->is_symlink(e2) || !junk_file(it->path())) return false; files.push_back(it->path()); }
        for (auto& f : files) { SetFileAttributesW(f.c_str(), FILE_ATTRIBUTE_NORMAL); fsys::remove(f, ec); }
    }
    return RemoveDirectoryW(d.c_str()) != 0;
}
static std::vector<std::string> find_empty_dirs(const fsys::path& root, Control& ctl, bool junk = false) {
    std::vector<std::string> out; std::error_code ec; std::vector<fsys::path> dirs;
    fsys::recursive_directory_iterator it(root, fsys::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end && !ctl.cancel) { std::error_code e2; if (it->is_directory(e2) && !it->is_symlink(e2)) { if (skip_sys_dir(it->path())) it.disable_recursion_pending(); else dirs.push_back(it->path()); } it.increment(ec); }
    std::set<std::string> empty;
    for (auto d = dirs.rbegin(); d != dirs.rend(); ++d) { std::error_code e3; bool ok = true; for (auto& c : fsys::directory_iterator(*d, fsys::directory_options::skip_permission_denied, e3)) { std::error_code e4; if (c.is_directory(e4) && empty.count(c.path().u8string())) continue; if (junk && c.is_regular_file(e4) && junk_file(c.path())) continue; ok = false; break; } if (ok && !e3) { empty.insert(d->u8string()); out.push_back(d->u8string()); } }
    return out;   // from the deepest to the shallowest: remove in this order
}
static const char* TYPE_DIRS[][2] = {{"Images", "jpg jpeg png gif bmp webp heic tif tiff ico psd raw cr2 nef arw dng svg"}, {"Videos", "mp4 mov avi mkv wmv flv webm 3gp m4v mpg mpeg mts m2ts"}, {"Audio", "mp3 wav flac ogg m4a aac wma opus mid"},
    {"Documents", "doc docx xls xlsx ppt pptx pdf txt rtf odt ods odp csv md epub"}, {"Archives", "zip rar 7z gz tar bz2 xz iso"}, {"Programs", "exe msi apk dll bat ps1"}};
static std::string type_dir(const std::string& ext) { for (auto& t : TYPE_DIRS) { std::string e = " " + std::string(t[1]) + " "; if (e.find(" " + ext + " ") != std::string::npos) return t[0]; } return ""; }
struct MoveOp { std::string from, to; };
static std::vector<MoveOp> plan_organize(const fsys::path& root) {
    std::vector<MoveOp> v; std::error_code ec; std::set<std::string> used;
    for (auto& e : fsys::directory_iterator(root, ec)) {
        std::error_code e2; if (!e.is_regular_file(e2)) continue; std::string ext = lower(e.path().extension().u8string()); if (!ext.empty()) ext = ext.substr(1); std::string d = type_dir(ext); if (d.empty()) continue;
        fsys::path to = root / fsys::u8path(d) / e.path().filename(); int n = 2; while (fsys::exists(to, e2) || used.count(to.u8string())) { to = root / fsys::u8path(d) / fsys::path(e.path().stem().u8string() + " (" + std::to_string(n++) + ")" + e.path().extension().u8string()); }
        used.insert(to.u8string()); v.push_back({e.path().u8string(), to.u8string()});
    }
    return v;
}
static bool apply_move(const MoveOp& m, std::string& err) {
    std::error_code ec; fsys::create_directories(fsys::u8path(m.to).parent_path(), ec); fsys::rename(fsys::u8path(m.from), fsys::u8path(m.to), ec); if (ec) { err = ec.message(); return false; } return true;
}

// ------------------------------------------------------------------ mais ferramentas
struct FoundFile { std::string path; u64 size; i64 mtime; };
static std::vector<FoundFile> find_files(const fsys::path& root, const Filter& flt, size_t top, int sortBy, Control& ctl) {   // sortBy: 0 tamanho (maior primeiro) · 1 data (mais antigo primeiro) · 2 nome
    std::vector<FoundFile> v; walk_filtered(root, flt, &ctl.cancel, [&](const fsys::path& p, u64 sz, i64 m) { v.push_back({p.u8string(), sz, m}); });
    for (auto& f : v) if (!f.mtime) f.mtime = unix_mtime(fsys::u8path(f.path));
    std::sort(v.begin(), v.end(), [&](auto& a, auto& b) { return sortBy == 0 ? a.size > b.size : sortBy == 1 ? a.mtime < b.mtime : a.path < b.path; }); if (v.size() > top) v.resize(top); return v;
}
static std::vector<std::pair<std::string, u64>> folder_sizes(const fsys::path& root, const Filter& flt, size_t top, Control& ctl) {
    std::map<std::string, u64> m; std::string rs = root.u8string();
    walk_filtered(root, flt, &ctl.cancel, [&](const fsys::path& p, u64 sz, i64) { fsys::path d = p.parent_path(); for (int guard = 0; guard < 64; guard++) { m[d.u8string()] += sz; if (d == root || d.u8string().size() <= rs.size() || d == d.parent_path()) break; d = d.parent_path(); } });
    std::vector<std::pair<std::string, u64>> v(m.begin(), m.end()); std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; }); if (v.size() > top) v.resize(top); return v;
}
static std::vector<MoveOp> plan_organize_date(const fsys::path& root, const Filter& flt) {
    std::vector<MoveOp> v; std::set<std::string> used; Filter f = flt; f.recursive = false; Control c;
    walk_filtered(root, f, nullptr, [&](const fsys::path& p, u64, i64) { i64 t = unix_mtime(p); time_t tt = (time_t)t; struct tm tmv; gmtime_s(&tmv, &tt); char y[16], ym[16]; snprintf(y, sizeof y, "%04d", tmv.tm_year + 1900); snprintf(ym, sizeof ym, "%04d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1);
        fsys::path to = root / y / ym / p.filename(); int n = 2; std::error_code e; while (fsys::exists(to, e) || used.count(to.u8string())) to = root / y / ym / fsys::path(p.stem().u8string() + " (" + std::to_string(n++) + ")" + p.extension().u8string()); used.insert(to.u8string()); v.push_back({p.u8string(), to.u8string()}); });
    return v;
}
// pattern: {n} counter (001…), {name} original name, {date} modification date (YYYY-MM-DD). "a=>b" replaces text a with b in the name.
static std::vector<MoveOp> plan_rename(const fsys::path& root, const std::string& pattern, const Filter& flt) {
    std::vector<MoveOp> v; Filter f = flt; f.recursive = false; std::vector<fsys::path> files; walk_filtered(root, f, nullptr, [&](const fsys::path& p, u64, i64) { files.push_back(p); }); std::sort(files.begin(), files.end());
    std::set<std::string> used; int n = 1; auto arrow = pattern.find("=>");
    for (auto& p : files) {
        std::string stem = p.stem().u8string(), nn;
        if (arrow != std::string::npos) { std::string a = pattern.substr(0, arrow), b = pattern.substr(arrow + 2); nn = stem; if (!a.empty()) { size_t at = 0; while ((at = nn.find(a, at)) != std::string::npos) { nn.replace(at, a.size(), b); at += b.size(); } } }
        else { nn = pattern.empty() ? "{name}" : pattern; auto rp = [&](const std::string& k, const std::string& val) { size_t at; while ((at = nn.find(k)) != std::string::npos) nn.replace(at, k.size(), val); };
            char nb[16]; snprintf(nb, sizeof nb, "%03d", n); i64 t = unix_mtime(p); time_t tt = (time_t)t; struct tm tmv; gmtime_s(&tmv, &tt); char db[16]; snprintf(db, sizeof db, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); rp("{n}", nb); rp("{name}", stem); rp("{date}", db); }
        for (char& c : nn) if (strchr("<>:\"/\\|?*", c)) c = '_'; if (nn.empty()) continue; n++;
        fsys::path to = p.parent_path() / fsys::path(nn + p.extension().u8string()); if (to == p) continue; int k = 2; std::error_code e;
        while ((fsys::exists(to, e) && lower(to.u8string()) != lower(p.u8string())) || used.count(lower(to.u8string()))) to = p.parent_path() / fsys::path(nn + " (" + std::to_string(k++) + ")" + p.extension().u8string());
        used.insert(lower(to.u8string())); v.push_back({p.u8string(), to.u8string()});
    }
    return v;
}
static std::map<std::string, std::pair<u64, u64>> stats_by_ext(const fsys::path& root, const Filter& flt, Control& ctl) {   // ext -> (files, bytes)
    std::map<std::string, std::pair<u64, u64>> m; walk_filtered(root, flt, &ctl.cancel, [&](const fsys::path& p, u64 sz, i64) { std::string e = lower(p.extension().u8string()); if (!e.empty()) e = e.substr(1); if (e.empty()) e = "(no extension)"; m[e].first++; m[e].second += sz; }); return m;
}
static bool write_csv(const std::string& path, const std::vector<std::vector<std::string>>& rows) {
    std::ofstream f(fsys::u8path(path), std::ios::binary); if (!f) return false; f << "\xEF\xBB\xBF"; for (auto& r : rows) { for (size_t i = 0; i < r.size(); i++) { std::string c = r[i]; std::string q; for (char ch : c) { if (ch == '"') q += '"'; q += ch; } f << (i ? ";" : "") << '"' << q << '"'; } f << "\r\n"; } return true;
}

}  // namespace fm
