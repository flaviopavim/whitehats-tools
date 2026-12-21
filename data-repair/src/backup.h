#pragma once
// Motor do WhiteHats Backup: tarefas agendadas, cópia para "<nome> - AAAA-MM-DD-HH-MM-SS", retenção e configuração.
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

namespace bk {
namespace fs_ = std::filesystem;
using i64 = long long; using u64 = unsigned long long;

struct Job {
    int id = 0; std::wstring name, src, dst;
    int mode = 0;            // 0 = a cada N unidades, 1 = todo dia às HH:MM
    int every = 1, unit = 1; // unit: 0 minutos, 1 horas, 2 dias
    int hh = 3, mm = 0;
    int keep = 0;            // manter só os N backups mais recentes (0 = todos)
    bool enabled = true, skipUnchanged = true;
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
inline bool is_due(const Job& j, i64 now) { return j.enabled && next_run(j) <= now; }

// ---------- assinatura (para "pular se nada mudou")
inline u64 mix(u64 x) { x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33; return x; }
inline u64 signature(const fs_::path& src, std::atomic<bool>* cancel = nullptr) {
    u64 sum = 0, cnt = 0; std::error_code ec; fs_::recursive_directory_iterator it(lp(src), fs_::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) { if (cancel && *cancel) break; std::error_code e2; if (is_reparse(it->path())) { it.disable_recursion_pending(); } else if (it->is_regular_file(e2)) { u64 sz = (u64)it->file_size(e2); auto mt = (u64)it->last_write_time(e2).time_since_epoch().count(); sum += mix(std::hash<std::wstring>()(it->path().wstring()) ^ mix(sz) ^ (mt * 31)); cnt++; } it.increment(ec); }
    return sum ^ (cnt << 48);
}
// ---------- cópia
inline void copy_tree(const fs_::path& s, const fs_::path& d, Result& r, std::atomic<bool>& cancel, const std::function<void(const std::wstring&)>& prog) {
    std::error_code ec; fs_::create_directories(d, ec); if (ec) { r.failed++; if (r.errs.size() < 20) r.errs.push_back(d.wstring()); return; }
    fs_::directory_iterator it(s, fs_::directory_options::skip_permission_denied, ec), end; if (ec) { r.failed++; if (r.errs.size() < 20) r.errs.push_back(s.wstring()); return; }
    for (; it != end && !cancel; it.increment(ec)) {
        if (ec) break; const fs_::path p = it->path(); std::error_code e2;
        if (is_reparse(p)) continue;
        if (it->is_directory(e2)) { copy_tree(p, d / p.filename(), r, cancel, prog); continue; }
        if (!it->is_regular_file(e2)) continue;
        u64 sz = (u64)it->file_size(e2); fs_::path t = d / p.filename(); SetFileAttributesW(t.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (CopyFileW(p.c_str(), t.c_str(), FALSE)) { r.files++; r.bytes += sz; if ((r.files & 63) == 0) prog(std::to_wstring(r.files)); } else { r.failed++; if (r.errs.size() < 20) r.errs.push_back(p.wstring() + L" (" + std::to_wstring(GetLastError()) + L")"); }
    }
}
inline bool is_stamped(const std::wstring& name, const std::wstring& base) {   // "<base> - AAAA-MM-DD-HH-MM-SS"
    std::wstring pre = base + L" - "; if (name.size() != pre.size() + 19 || name.compare(0, pre.size(), pre) != 0) return false;
    for (int i = 0; i < 19; i++) { wchar_t c = name[pre.size() + i]; if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16) { if (c != L'-') return false; } else if (c < L'0' || c > L'9') return false; } return true;
}
inline std::vector<fs_::path> list_backups(const fs_::path& dst, const std::wstring& base) {
    std::vector<fs_::path> v; std::error_code ec; for (auto& e : fs_::directory_iterator(dst, ec)) { std::error_code e2; if (e.is_directory(e2) && is_stamped(e.path().filename().wstring(), base)) v.push_back(e.path()); } std::sort(v.begin(), v.end()); return v;
}
inline void remove_tree(const fs_::path& p) {   // limpa atributos somente leitura antes de apagar
    std::error_code ec; for (auto& e : fs_::recursive_directory_iterator(lp(p), fs_::directory_options::skip_permission_denied, ec)) SetFileAttributesW(e.path().c_str(), FILE_ATTRIBUTE_NORMAL); fs_::remove_all(lp(p), ec);
}
inline std::wstring validate(const Job& j) {   // "" = ok
    std::error_code ec; if (j.src.empty() || !fs_::is_directory(fs_::path(j.src), ec)) return L"src"; if (j.dst.empty()) return L"dst";
    std::wstring a = norm(j.src), b = norm(j.dst); if (b.rfind(a, 0) == 0) return L"inside"; return L"";
}
inline Result run(const Job& j, bool force, std::atomic<bool>& cancel, const std::function<void(const std::wstring&)>& prog) {
    Result r; std::wstring v = validate(j); if (!v.empty()) { r.error = v; return r; }
    std::error_code ec; fs_::path src = lp(fs_::path(j.src)), dst = fs_::path(j.dst); fs_::create_directories(lp(dst), ec); if (ec) { r.error = L"mkdir"; return r; }
    r.sig = signature(fs_::path(j.src), &cancel); if (cancel) { r.cancelled = true; return r; }
    if (!force && j.skipUnchanged && j.sig && j.sig == r.sig && !list_backups(dst, base_name(j.src)).empty()) { r.ok = r.skipped = true; return r; }
    std::wstring base = base_name(fs_::path(j.src)); std::wstring nm = base + L" - " + stamp(now_s()); fs_::path fin = dst / nm; for (int k = 2; fs_::exists(lp(fin), ec); k++) { std::wstring s2 = stamp(now_s() + k - 1); fin = dst / (base + L" - " + s2); if (k > 30) break; }
    for (auto& e : fs_::directory_iterator(lp(dst), ec)) { std::wstring n = e.path().filename().wstring(); if (n.size() > 8 && n.compare(n.size() - 8, 8, L".partial") == 0 && n.rfind(base + L" - ", 0) == 0) remove_tree(e.path()); }   // sobras de execuções interrompidas
    fs_::path part = fin; part += L".partial"; copy_tree(src, lp(part), r, cancel, prog);
    if (cancel) { remove_tree(part); r.cancelled = true; return r; }
    fs_::rename(lp(part), lp(fin), ec); if (ec) { r.error = L"rename"; remove_tree(part); return r; }
    r.folder = fin.wstring(); r.ok = true;
    if (j.keep > 0) { auto all = list_backups(dst, base); while ((int)all.size() > j.keep) { remove_tree(all.front()); all.erase(all.begin()); r.removed++; } }
    return r;
}

// ---------- configuração (texto UTF-8: [settings] e vários [job])
inline fs_::path config_dir() { wchar_t b[MAX_PATH] = {}; GetEnvironmentVariableW(L"WHBK_DIR", b, MAX_PATH); if (!*b) GetEnvironmentVariableW(L"APPDATA", b, MAX_PATH), wcscat_s(b, L"\\WhiteHatsBackup"); return b; }
inline void save(const fs_::path& file, const Settings& s, const std::vector<Job>& jobs) {
    std::error_code ec; fs_::create_directories(file.parent_path(), ec); std::ostringstream o; o << "[settings]\nstartup=" << s.startup << "\nnotify=" << s.notify << "\npaused=" << s.paused << "\n";
    for (auto& j : jobs) o << "\n[job]\nid=" << j.id << "\nname=" << u8(j.name) << "\nsrc=" << u8(j.src) << "\ndst=" << u8(j.dst) << "\nmode=" << j.mode << "\nevery=" << j.every << "\nunit=" << j.unit << "\nhh=" << j.hh << "\nmm=" << j.mm << "\nkeep=" << j.keep << "\nenabled=" << j.enabled << "\nskip=" << j.skipUnchanged << "\ncreated=" << j.created << "\nlast=" << j.last << "\nsig=" << j.sig << "\nres=" << u8(j.lastRes) << "\n";
    fs_::path tmp = file; tmp += L".tmp"; { std::ofstream f(tmp, std::ios::binary); f << o.str(); } fs_::rename(tmp, file, ec); if (ec) { fs_::remove(file, ec); fs_::rename(tmp, file, ec); }
}
inline bool load(const fs_::path& file, Settings& s, std::vector<Job>& jobs) {
    std::ifstream f(file, std::ios::binary); if (!f) return false; std::string line; Job* cur = nullptr; bool inSet = false; jobs.clear();
    while (std::getline(f, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (line == "[settings]") { inSet = true; cur = nullptr; continue; } if (line == "[job]") { jobs.emplace_back(); cur = &jobs.back(); inSet = false; continue; }
        size_t e = line.find('='); if (e == std::string::npos) continue; std::string k = line.substr(0, e), v = line.substr(e + 1); auto I = [&] { return atoll(v.c_str()); };
        if (inSet) { if (k == "startup") s.startup = I(); else if (k == "notify") s.notify = I(); else if (k == "paused") s.paused = I(); }
        else if (cur) { if (k == "id") cur->id = (int)I(); else if (k == "name") cur->name = wd(v); else if (k == "src") cur->src = wd(v); else if (k == "dst") cur->dst = wd(v); else if (k == "mode") cur->mode = (int)I(); else if (k == "every") cur->every = (int)I(); else if (k == "unit") cur->unit = (int)I(); else if (k == "hh") cur->hh = (int)I(); else if (k == "mm") cur->mm = (int)I();
            else if (k == "keep") cur->keep = (int)I(); else if (k == "enabled") cur->enabled = I(); else if (k == "skip") cur->skipUnchanged = I(); else if (k == "created") cur->created = I(); else if (k == "last") cur->last = I(); else if (k == "sig") cur->sig = strtoull(v.c_str(), 0, 10); else if (k == "res") cur->lastRes = wd(v); } }
    return true;
}
}  // namespace bk
