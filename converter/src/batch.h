#pragma once
// Mass audio/video conversion: folders are searched (with their subfolders) and the same folder structure is rebuilt
// inside the destination. A file already present in the destination is skipped, so an interrupted batch can simply be
// run again. Each file is written under a temporary ".part" name, so a half converted one is never taken as done.
#include <algorithm>
#include <set>
#include "convert.h"

namespace cv {

static bool is_video_file(const fsn::path& p) { std::wstring e = ext_of(p); for (const wchar_t* k : {L"mp4", L"mkv", L"avi", L"mov", L"wmv", L"m4v", L"webm", L"3gp", L"ts", L"m2ts", L"mts", L"mpg", L"mpeg", L"flv", L"vob"}) if (e == k) return true; return false; }
static bool is_audio_file(const fsn::path& p) { std::wstring e = ext_of(p); for (const wchar_t* k : {L"mp3", L"wav", L"m4a", L"wma", L"flac", L"aac", L"ogg", L"opus", L"aif", L"aiff", L"amr"}) if (e == k) return true; return false; }

struct Job { fsn::path src, dir; std::wstring stem; bool mirrored; };   // mirrored: skip when the result already exists
static std::wstring low_w(std::wstring s) { for (auto& c : s) c = towlower(c); return s; }
static bool inside(const fsn::path& p, const fsn::path& dir) {
    std::wstring a = low_w(p.lexically_normal().wstring()), b = low_w(dir.lexically_normal().wstring());
    while (!b.empty() && b.back() == L'\\') b.pop_back();
    return a == b || (a.size() > b.size() && !a.compare(0, b.size(), b) && a[b.size()] == L'\\');
}

// items: files and folders chosen by the user; dest may be empty only when there is no folder among them
static std::vector<Job> plan_media(const std::vector<std::wstring>& items, const fsn::path& dest, const std::wstring& format, bool video, bool subfolders, Control& ctl) {
    std::error_code ec; std::vector<Job> jobs; std::set<std::wstring> taken; size_t folders = 0;
    for (auto& s : items) if (fsn::is_directory(s, ec)) {
        folders++; check(!dest.empty(), "Choose the destination folder.");
        check(!inside(dest, s), "The destination cannot be inside a source folder.");
    }
    auto add = [&](const fsn::path& src, const fsn::path& dir, bool mirrored) {   // "a.avi" and "a.mkv" become "a" and "a (2)"
        std::wstring stem = src.stem().wstring(), name = stem;
        for (int n = 2; !taken.insert(low_w((dir / (name + L"." + format)).wstring())).second; n++) name = stem + L" (" + std::to_wstring(n) + L")";
        jobs.push_back({src, dir, name, mirrored});
    };
    for (auto& s : items) {
        fsn::path root = s;
        if (!fsn::is_directory(root, ec)) { add(root, dest.empty() ? root.parent_path() : dest, !dest.empty()); continue; }
        fsn::path base = folders > 1 || items.size() > 1 ? dest / root.filename() : dest;
        std::vector<fsn::path> found;
        for (fsn::recursive_directory_iterator it(root, fsn::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
            check(!ctl.cancel, "Cancelled.");
            if (it->is_directory(ec)) { if (!subfolders) it.disable_recursion_pending(); continue; }
            if (video ? is_video_file(it->path()) : is_audio_file(it->path())) found.push_back(it->path());
        }
        std::sort(found.begin(), found.end());
        for (auto& f : found) add(f, base / f.parent_path().lexically_relative(root), true);
    }
    for (auto& j : jobs) j.dir = j.dir.lexically_normal();
    return jobs;
}

// returns the created file, or an empty path when it was already there
static fsn::path run_job(const Job& j, const std::wstring& format, const MediaOpts& o, Control& ctl) {
    std::error_code ec;
    if (j.mirrored && fsn::exists(j.dir / (j.stem + L"." + format), ec)) return {};
    fsn::create_directories(j.dir, ec); check(fsn::is_directory(j.dir, ec), "Could not create the destination folder.");
    fsn::path part = convert_media(j.src, format, j.dir, ctl, o, j.stem + L".part"), out = free_name(j.dir, j.stem, format);
    fsn::rename(part, out, ec);
    if (ec) { fsn::remove(part, ec); throw Error("Could not create the output file."); }
    return out;
}

}  // namespace cv
