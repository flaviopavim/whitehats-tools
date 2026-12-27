#pragma once
// Mass renaming of files: filters choose which files, rules build the new name (the extension is kept), and the
// result is planned first so it can be reviewed. Nothing is ever overwritten. Every rename is written to a journal
// before it happens, so the last operation can be undone.
#include <windows.h>
#include <algorithm>
#include <fstream>
#include <regex>
#include <set>
#include "core.h"

namespace rn {

namespace fsn = std::filesystem;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

struct Filter {
    std::wstring exts, contains;     // "jpg, png"; text (or regular expression) that the name must contain
    bool regex = false, subfolders = true;
    u64 minKb = 0, maxKb = 0;        // 0 = no limit
    std::wstring from, to;           // modification date, YYYY-MM-DD, inclusive
};
struct Rules {
    std::wstring find, replace, prefix, suffix;
    bool regex = false, noAccents = false, lowerExt = false;
    int casing = 0;                  // 0 keep, 1 lowercase, 2 UPPERCASE, 3 Title Case
    int spaces = 0;                  // 0 keep, 1 "_", 2 "-", 3 single space
    int date = 0, number = 0;        // 0 none, 1 before the name, 2 after it
    u32 start = 1, digits = 3;       // numbering restarts in each folder
};
struct Item { fsn::path from; std::wstring to; const char* problem = nullptr; };

static std::wstring lower_of(std::wstring s) { if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size()); return s; }
static std::wstring upper_of(std::wstring s) { if (!s.empty()) CharUpperBuffW(s.data(), (DWORD)s.size()); return s; }

static std::wstring strip_accents(const std::wstring& s) {
    int n = NormalizeString(NormalizationD, s.c_str(), (int)s.size(), nullptr, 0); if (n <= 0) return s;
    std::wstring d(n, 0); n = NormalizeString(NormalizationD, s.c_str(), (int)s.size(), d.data(), n); if (n <= 0) return s;
    std::wstring o; for (int i = 0; i < n; i++) if (d[i] < 0x300 || d[i] > 0x36F) o += d[i];
    return o;
}
static std::wstring title_case(std::wstring s) {
    s = lower_of(s); bool start = true;
    for (auto& c : s) { if (start && IsCharAlphaW(c)) CharUpperBuffW(&c, 1); start = wcschr(L" _-.([{", c) != nullptr; }
    return s;
}
static bool valid_name(const std::wstring& n) {
    if (n.empty() || n.size() > 255 || n.back() == L'.' || n.back() == L' ') return false;
    for (wchar_t c : n) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return false;
    std::wstring base = upper_of(n.substr(0, n.find(L'.')));
    if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL") return false;
    return !(base.size() == 4 && (!base.compare(0, 3, L"COM") || !base.compare(0, 3, L"LPT")) && iswdigit(base[3]));
}
static std::wregex make_regex(const std::wstring& e) {
    try { return std::wregex(e, std::regex::icase); } catch (std::regex_error&) { throw Error("Invalid regular expression."); }
}
static bool good_date(const std::wstring& d) {
    if (d.size() != 10 || d[4] != L'-' || d[7] != L'-') return false;
    for (int i : {0, 1, 2, 3, 5, 6, 8, 9}) if (!iswdigit(d[i])) return false;
    return true;
}
static std::wstring local_date(const FILETIME& ft) {
    SYSTEMTIME utc{}, t{}; FileTimeToSystemTime(&ft, &utc); SystemTimeToTzSpecificLocalTime(nullptr, &utc, &t);
    wchar_t b[16]; swprintf(b, 16, L"%04u-%02u-%02u", t.wYear, t.wMonth, t.wDay); return b;
}
// renaming inside Windows or the installed programs would only break things
static bool protected_folder(const fsn::path& dir) {
    std::wstring d = lower_of(dir.lexically_normal().wstring()) + L"\\";
    for (const wchar_t* v : {L"SystemRoot", L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432"}) {
        wchar_t b[MAX_PATH]; if (!GetEnvironmentVariableW(v, b, MAX_PATH)) continue;
        std::wstring p = lower_of(b) + L"\\"; if (!d.compare(0, p.size(), p)) return true;
    }
    return false;
}

// the new name of one file; `n` is its number inside its folder
static std::wstring new_name(const fsn::path& file, const Rules& r, const std::wregex* find, u32 n, const std::wstring& date) {
    std::wstring stem = file.stem().wstring(), ext = file.extension().wstring();
    if (!r.find.empty()) {
        if (find) stem = std::regex_replace(stem, *find, r.replace);
        else {   // plain text, ignoring case
            std::wstring low = lower_of(stem), what = lower_of(r.find), out; size_t at = 0, hit;
            while ((hit = low.find(what, at)) != std::wstring::npos) { out += stem.substr(at, hit - at) + r.replace; at = hit + what.size(); }
            stem = out + stem.substr(at);
        }
    }
    if (r.noAccents) stem = strip_accents(stem);
    if (r.spaces) {
        std::wstring o, sep = r.spaces == 1 ? L"_" : r.spaces == 2 ? L"-" : L" "; bool gap = false;
        for (wchar_t c : stem) { if (c == L' ' || c == L'\t') { gap = true; continue; } if (gap && !o.empty()) o += sep; gap = false; o += c; }
        stem = o;
    }
    if (r.casing) stem = r.casing == 1 ? lower_of(stem) : r.casing == 2 ? upper_of(stem) : title_case(stem);
    stem = r.prefix + stem + r.suffix;
    auto join = [](const std::wstring& a, const std::wstring& b) { return a.empty() ? b : b.empty() ? a : a + L" - " + b; };
    if (r.date) stem = r.date == 1 ? join(date, stem) : join(stem, date);
    if (r.number) {
        std::wstring num = std::to_wstring(n); if (num.size() < r.digits) num.insert(0, r.digits - num.size(), L'0');
        stem = r.number == 1 ? join(num, stem) : join(stem, num);
    }
    return stem + (r.lowerExt ? lower_of(ext) : ext);
}

// marks what cannot be done; a file that keeps its name may block another one, so repeat until nothing changes
static void check_conflicts(std::vector<Item>& items) {
    std::set<std::wstring> targets;
    for (auto& i : items) {
        if (!valid_name(i.to)) i.problem = "Invalid name";
        else if (!targets.insert(lower_of((i.from.parent_path() / i.to).wstring())).second) i.problem = "Two files would get the same name";
    }
    for (bool again = true; again;) {
        again = false; std::set<std::wstring> leaving;
        for (auto& i : items) if (!i.problem) leaving.insert(lower_of(i.from.wstring()));
        for (auto& i : items) if (!i.problem) {
            fsn::path to = i.from.parent_path() / i.to; std::error_code ec;
            if (fsn::exists(to, ec) && !leaving.count(lower_of(to.wstring()))) { i.problem = "A file with this name already exists"; again = true; }
        }
    }
}

// only the files whose name would change are returned
static std::vector<Item> plan(const fsn::path& folder, const Filter& f, const Rules& r, Control& ctl) {
    std::error_code ec; if (!folder.is_absolute() || !fsn::is_directory(folder, ec)) throw Error("Choose a folder.");
    if (protected_folder(folder)) throw Error("Renaming inside Windows or Program Files is not allowed.");
    for (auto* d : {&f.from, &f.to}) if (!d->empty() && !good_date(*d)) throw Error("Write dates as YYYY-MM-DD.");
    std::set<std::wstring> exts; std::wstring cur;
    for (wchar_t c : f.exts + L",") { if (iswalnum(c) || c == L'_' || c == L'-') cur += c; else if (c == L',' || c == L';' || c == L' ') { if (!cur.empty()) exts.insert(L"." + lower_of(cur)); cur.clear(); } }
    std::wregex nameRe, findRe; if (f.regex && !f.contains.empty()) nameRe = make_regex(f.contains); if (r.regex && !r.find.empty()) findRe = make_regex(r.find);
    std::wstring needle = lower_of(f.contains);

    struct Found { fsn::path path; std::wstring date; }; std::vector<Found> found;
    auto consider = [&](const fsn::directory_entry& e) {
        WIN32_FILE_ATTRIBUTE_DATA a{}; if (!GetFileAttributesExW(e.path().c_str(), GetFileExInfoStandard, &a)) return;
        if (a.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) return;
        std::wstring name = e.path().filename().wstring(); u64 size = ((u64)a.nFileSizeHigh << 32) | a.nFileSizeLow; std::wstring date = local_date(a.ftLastWriteTime);
        if (!exts.empty() && !exts.count(lower_of(e.path().extension().wstring()))) return;
        if (!f.contains.empty() && (f.regex ? !std::regex_search(name, nameRe) : lower_of(name).find(needle) == std::wstring::npos)) return;
        if ((f.minKb && size < f.minKb * 1024) || (f.maxKb && size > f.maxKb * 1024)) return;
        if ((!f.from.empty() && date < f.from) || (!f.to.empty() && date > f.to)) return;
        found.push_back({e.path(), date});
    };
    if (f.subfolders) for (fsn::recursive_directory_iterator it(folder, fsn::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) { if (ctl.cancel) throw Error("Cancelled."); consider(*it); }
    else for (fsn::directory_iterator it(folder, fsn::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) consider(*it);

    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { std::wstring x = lower_of(a.path.parent_path().wstring()), y = lower_of(b.path.parent_path().wstring()); return x != y ? x < y : lower_of(a.path.filename().wstring()) < lower_of(b.path.filename().wstring()); });
    std::vector<Item> out; fsn::path dir; u32 n = r.start;
    for (auto& x : found) {
        if (x.path.parent_path() != dir) { dir = x.path.parent_path(); n = r.start; }
        std::wstring to = new_name(x.path, r, r.regex && !r.find.empty() ? &findRe : nullptr, n++, x.date);
        if (to != x.path.filename().wstring()) out.push_back({x.path, to});
    }
    check_conflicts(out);
    return out;
}

// ---------------------------------------------------------------- apply and undo
// Two steps (first to temporary names) so that swaps, shifted numbering and case-only changes work.
static size_t move_all(const std::vector<std::pair<fsn::path, fsn::path>>& moves, Control& ctl) {
    std::vector<std::pair<fsn::path, size_t>> parked; size_t done = 0; std::wstring tag = L".wh-ren-" + std::to_wstring(GetCurrentProcessId()) + L"-";
    for (size_t i = 0; i < moves.size() && !ctl.cancel; i++) {
        fsn::path tmp = moves[i].first.parent_path() / (tag + std::to_wstring(i));
        if (MoveFileExW(moves[i].first.c_str(), tmp.c_str(), 0)) parked.push_back({tmp, i});
    }
    for (auto& p : parked) {
        if (MoveFileExW(p.first.c_str(), moves[p.second].second.c_str(), 0)) done++;   // fails instead of overwriting
        else MoveFileExW(p.first.c_str(), moves[p.second].first.c_str(), 0);          // back to the old name
        ctl.progress(done, parked.size(), "Renaming…");
    }
    return done;
}
static size_t apply(const std::vector<Item>& items, const fsn::path& journal, Control& ctl) {
    std::vector<std::pair<fsn::path, fsn::path>> moves;
    for (auto& i : items) if (!i.problem) moves.push_back({i.from, i.from.parent_path() / i.to});
    if (moves.empty()) return 0;
    std::error_code ec; fsn::create_directories(journal.parent_path(), ec);
    {
        std::ofstream j(journal, std::ios::binary | std::ios::trunc);
        for (auto& m : moves) j << m.first.u8string() << '\t' << m.second.u8string() << '\n';
        if (!j.flush()) throw Error("Could not write the undo journal, so nothing was renamed.");
    }
    return move_all(moves, ctl);
}
static size_t undo(const fsn::path& journal, Control& ctl) {
    std::vector<std::pair<fsn::path, fsn::path>> moves; std::string line;
    {
        std::ifstream j(journal, std::ios::binary);
        while (std::getline(j, line)) {
            size_t t = line.find('\t'); if (t == std::string::npos) continue;
            fsn::path from = fsn::u8path(line.substr(0, t)), to = fsn::u8path(line.substr(t + 1)); std::error_code ec;
            if (fsn::exists(to, ec)) moves.push_back({to, from});
        }
    }
    if (moves.empty()) throw Error("There is nothing to undo.");
    size_t done = move_all(moves, ctl); std::error_code ec; if (done == moves.size()) fsn::remove(journal, ec);
    return done;
}

}  // namespace rn
