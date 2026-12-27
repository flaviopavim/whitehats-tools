#pragma once
#include "core.h"
#include "ntfs.h"
#include "fat.h"
#include "carve.h"
// ================================================================== Lixeira
static void scan_recycle(char letter, std::vector<Item>& out) {
    if (!letter) return; std::error_code ec; fsys::path root = std::string(1, letter) + ":\\$Recycle.Bin";
    for (auto& sid : fsys::directory_iterator(root, ec)) { std::map<std::string, fsys::path> names; std::vector<fsys::path> is;
        for (auto& f : fsys::directory_iterator(sid.path(), ec)) { std::string n = f.path().filename().u8string(), up = n; for (auto& c : up) c = (char)toupper((u8)c); names[up] = f.path(); if (up.rfind("$I", 0) == 0) is.push_back(f.path()); }
        for (auto& ip : is) { FILE* fp = _wfopen(ip.c_str(), L"rb"); if (!fp) continue; Bytes b(2048, 0); b.resize(fread(&b[0], 1, 2048, fp)); fclose(fp);
            auto info = parse_recycle_i(b); std::string up = ip.filename().u8string().substr(2); for (auto& c : up) c = (char)toupper((u8)c); auto r = names.find("$R" + up); if (!info || r == names.end()) continue;
            std::string o = info->path; if (o.size() > 1 && o[1] == ':') o = o.substr(2); auto s = o.rfind('\\'); Item it; it.source = "recycle"; it.name = s == std::string::npos ? o : o.substr(s + 1); it.path = s == std::string::npos ? "\\" : o.substr(0, s);
            it.size = info->size; it.mtime = info->when; it.src_path = r->second.u8string(); it.note = "still in the Recycle Bin, direct copy"; out.push_back(std::move(it)); } }
}

// ================================================================== recuperar
static const size_t CHUNK = 4 * MB;
static void mask_realloc(FS& fs, u64 off, Bytes& d) {
    u64 p = off - ((off - fs.data_start) % fs.cs);
    for (; p < off + d.size(); p += fs.cs) if (fs.alloc_count(p, fs.cs)) { u64 a = std::max(p, off) - off, b = std::min<u64>(p + fs.cs, off + d.size()) - off; memset(&d[a], 0, b - a); }
}
static void iter_item(FS& fs, const Item& it, bool zero, u64 limit, const std::function<bool(const Bytes&)>& sink) {
    u64 want = std::min(it.size, limit);
    if (it.has_inline) { sink(it.inl.substr(0, want)); return; }
    u64 remaining = want;
    for (auto& e : it.ext) { u64 take = std::min(e.len, remaining);
        for (u64 pos = 0; pos < take;) { u64 n = std::min<u64>(CHUNK, take - pos); Bytes d;
            if (e.off < 0) d.assign(n, 0); else { d = fs.vol.read(e.off + pos, n); d.resize(n, 0); if (zero && !it.raw && !it.live && fs.has_bitmap && fs.alloc_count(e.off + pos, n)) mask_realloc(fs, e.off + pos, d); }
            if (!sink(d)) return; pos += n; }
        remaining -= take; if (!remaining) break; }
}
static std::string safe_name(std::string n) {
    for (auto& c : n) if (strchr("<>:\"/\\|?*", c) || (u8)c < 32) c = '_';
    while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back(); while (!n.empty() && n.front() == ' ') n.erase(0, 1); if (n.empty()) n = "unnamed";
    std::string st = lower(n.substr(0, n.find('.'))); static const char* res[] = {"con", "prn", "aux", "nul"}; for (auto r : res) if (st == r) n = "_" + n;
    if (st.size() == 4 && (st.rfind("com", 0) == 0 || st.rfind("lpt", 0) == 0) && isdigit((u8)st[3])) n = "_" + n; return n.substr(0, 200);
}
static fsys::path unique_path(fsys::path p) { if (!fsys::exists(p)) return p; auto stem = p.stem(), ext = p.extension(); for (int i = 2;; i++) { auto q = p.parent_path() / (stem.wstring() + L" (" + std::to_wstring(i) + L")" + ext.wstring()); if (!fsys::exists(q)) return q; } }
static bool magic_ok(const std::string& ext, const Bytes& h) {
    static const std::map<std::string, std::vector<std::string>> M = {{"jpg", {"\xff\xd8\xff"}}, {"jpeg", {"\xff\xd8\xff"}}, {"png", {"\x89PNG"}}, {"gif", {"GIF8"}}, {"bmp", {"BM"}}, {"pdf", {"%PDF"}},
        {"zip", {"PK"}}, {"docx", {"PK"}}, {"xlsx", {"PK"}}, {"pptx", {"PK"}}, {"7z", {"7z\xbc\xaf"}}, {"rar", {"Rar!"}}, {"exe", {"MZ"}}, {"dll", {"MZ"}}, {"doc", {"\xd0\xcf\x11\xe0"}}, {"xls", {"\xd0\xcf\x11\xe0"}}, {"ppt", {"\xd0\xcf\x11\xe0"}}, {"sqlite", {"SQLite format 3"}}};
    auto f = M.find(ext); if (f == M.end() || h.empty()) return true; for (auto& m : f->second) if (h.rfind(m, 0) == 0) return true; return false;
}
struct Result { bool ok = false; std::string dest; std::vector<std::string> warn; };
static Result recover_item(FS& fs, const Item& it, const fsys::path& dest, bool keep, bool zero) {
    Result res; if (it.unsupported) { res.warn.push_back(it.note); return res; }
    fsys::path folder = dest; if (keep && !it.path.empty()) { size_t s = 0; const std::string& p = it.path; while (s <= p.size()) { size_t e = p.find('\\', s); std::string part = p.substr(s, e == std::string::npos ? e : e - s); if (!part.empty()) folder /= fsys::u8path(safe_name(part)); if (e == std::string::npos) break; s = e + 1; } }
    std::error_code ec; fsys::create_directories(folder, ec); fsys::path target = unique_path(folder / fsys::u8path(safe_name(it.name))); res.dest = target.u8string();
    if (!it.src_path.empty()) { fsys::copy(fsys::u8path(it.src_path), target, fsys::copy_options::recursive, ec); res.ok = !ec; if (ec) res.warn.push_back(ec.message()); return res; }
    FILE* f = _wfopen(target.c_str(), L"wb"); if (!f) { res.warn.push_back("could not create the file"); return res; }
    Bytes head; u64 written = 0; bool werr = false; u64 bad_before = fs.vol.bad;
    iter_item(fs, it, zero, ~0ull, [&](const Bytes& b) { if (head.empty()) head = b.substr(0, 64); if (fwrite(b.data(), 1, b.size(), f) != b.size()) { werr = true; return false; } written += b.size(); return true; });
    fclose(f); if (werr) { res.warn.push_back("write error (disk full?)"); return res; }
    res.ok = true;
    if (it.mtime > 0) { HANDLE h = CreateFileW(target.c_str(), FILE_WRITE_ATTRIBUTES, 0, 0, OPEN_EXISTING, 0, 0); if (h != INVALID_HANDLE_VALUE) { u64 ft = (u64)(it.mtime * 1e7 + 116444736000000000.0); FILETIME t{(DWORD)ft, (DWORD)(ft >> 32)}; SetFileTime(h, &t, 0, &t); CloseHandle(h); } }
    if (fs.vol.bad > bad_before) res.warn.push_back("unreadable sectors were filled with zeros");
    if (it.live) { if (it.chance < 50) res.warn.push_back(it.note); return res; }
    if (written && head.find_first_not_of('\0') == std::string::npos) res.warn.push_back("the start of the file is zeroed (erased/TRIM or overwritten)");
    else if (!magic_ok(it.extn(), head)) res.warn.push_back("the content does not look like ." + it.extn() + " — probably overwritten");
    if (it.chance < 50) res.warn.push_back("low chance: some clusters were reused");
    return res;
}

