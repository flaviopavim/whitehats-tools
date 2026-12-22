#pragma once
// Moves only the files with the chosen extensions from one folder to another, keeping the folder structure or
// putting everything in the destination root. Nothing is ever overwritten: repeated names get a number in front.
#include "core.h"

namespace mv {

namespace fsn = std::filesystem;
struct Plan { fsn::path from, to; u64 size = 0; };

static std::wstring lowerw(std::wstring s) { for (auto& c : s) c = towlower(c); return s; }
static bool inside(const fsn::path& child, const fsn::path& parent) {
    std::wstring c = lowerw(child.wstring()) + L"\\", p = lowerw(parent.wstring()); if (p.back() != L'\\') p += L"\\"; return c.rfind(p, 0) == 0;
}

// `exts` without dot, lower case (see split_exts). Links and junctions are not followed.
static std::vector<Plan> plan(const fsn::path& source, const fsn::path& dest, const std::set<std::string>& exts, bool keep_tree, Control& ctl) {
    std::error_code ec; fsn::path src = fsn::weakly_canonical(source, ec), dst = fsn::weakly_canonical(dest, ec);
    if (!fsn::is_directory(src, ec)) throw std::runtime_error("Choose a valid source folder.");
    if (dst.empty() || lowerw(src.wstring()) == lowerw(dst.wstring())) throw std::runtime_error("Choose a destination different from the source.");
    if (exts.empty()) throw std::runtime_error("Type or pick at least one extension.");
    std::vector<fsn::path> files; std::vector<fsn::path> todo{src};
    while (!todo.empty() && !ctl.cancel) {
        fsn::path d = todo.back(); todo.pop_back(); WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((d / L"*").c_str(), &f); if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring n = f.cFileName; if (n == L"." || n == L".." || (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue; fsn::path p = d / n;
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (!inside(p, dst)) todo.push_back(p); continue; }   // never moves what is already in the destination
            std::wstring e = p.extension().wstring(); if (e.size() > 1 && exts.count(lower(utf8((const char16_t*)e.c_str() + 1, e.size() - 1)))) files.push_back(p);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    std::sort(files.begin(), files.end());
    std::vector<Plan> out; std::set<std::wstring> taken;
    for (auto& f : files) {
        fsn::path dir = keep_tree ? dst / f.parent_path().lexically_relative(src) : dst; dir = dir.lexically_normal(); if (!dir.has_filename()) dir = dir.parent_path();
        std::wstring name = f.filename().wstring(); fsn::path to = dir / name;
        for (int n = 2; taken.count(lowerw(to.wstring())) || fsn::exists(to, ec); n++) to = dir / (std::to_wstring(n) + L"_" + name);
        taken.insert(lowerw(to.wstring())); out.push_back({f, to, (u64)fsn::file_size(f, ec)});
    }
    return out;
}
// Moves what was planned; returns how many went. Across drives Windows copies and only then deletes the source.
static size_t apply(const std::vector<Plan>& items, Control& ctl, std::vector<std::string>& errors) {
    size_t done = 0; std::error_code ec;
    for (size_t i = 0; i < items.size() && !ctl.cancel; i++) {
        const Plan& p = items[i]; fsn::create_directories(p.to.parent_path(), ec);
        if (MoveFileExW(p.from.c_str(), p.to.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) done++;   // fails rather than replace an existing file
        else errors.push_back(p.from.u8string() + " (" + std::to_string(GetLastError()) + ")");
        ctl.progress(i + 1, items.size(), "Moving…");
    }
    return done;
}

}  // namespace mv
