#pragma once
// WhiteHats Converter pages (archives, video, audio, images, disk images, documents and data), part of
// WhiteHats File Manager. Include after ui.h and files_ui.h; the program's page enum has PG_ARC..PG_DOCS in a row.
#include "batch.h"
#include "diskimage.h"
#include "documents.h"
#include "textdata.h"

namespace conv_ui {
enum { V_ADD = 100, V_DIR, V_DEL, V_CLR, V_LIST, V_FMT, V_RUN, V_STOP, V_PROG, V_LOG,
       V_DEST, V_DESTBTN, V_SUB, V_O1, V_O2, V_O3, V_A, V_NOAUDIO, V_H265, V_NORM };   // the last ones: video and audio pages
static const int RES[] = {0, 2160, 1440, 1080, 720, 480, 360}, FPS[] = {0, 60, 30, 24}, KBPS[] = {0, 96, 128, 192, 256, 320}, HZ[] = {0, 44100, 48000};
static bool is_media(int p) { return p == PG_VIDEO || p == PG_AUDIO; }
struct Kind { const wchar_t* title; const wchar_t* sub; const wchar_t* filter; std::vector<std::wstring> formats; };
static const int FIRST = PG_ARC, LAST = PG_DOCS;
static Kind KINDS[LAST - FIRST + 1] = {
    {L"Compressed files", L"Turns ZIP, 7z, RAR, TAR and GZ into another format, extracts them, or compresses files and folders.", L"Compressed files\0*.zip;*.7z;*.rar;*.tar;*.gz;*.tgz;*.bz2;*.xz;*.cab;*.iso\0All files\0*.*\0", {L"zip", L"7z", L"tar.gz", L"tar.xz", L"tar.bz2", L"tar", L"gz", L"folder"}},
    {L"Video", L"Changes the video format. To get only the sound, use the Audio page.", L"Videos\0*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.m4v;*.webm;*.3gp;*.ts;*.mpg;*.flv\0All files\0*.*\0", {L"mp4", L"wmv"}},
    {L"Audio", L"Converts audio and extracts the audio from videos.", L"Audio and video\0*.mp3;*.wav;*.m4a;*.wma;*.flac;*.aac;*.ogg;*.opus;*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.webm\0All files\0*.*\0", {L"mp3", L"m4a", L"wav", L"flac", L"wma"}},
    {L"Images", L"Converts pictures. HEIC and WebP can be read when Windows has their codecs.", L"Images\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.ico\0All files\0*.*\0", {L"png", L"jpg", L"bmp", L"tif", L"gif", L"pdf"}},
    {L"Disk images", L"Converts IMG, VHD, VHDX and flat VMDK among themselves. Sectors are copied as they are: partitions and files are not changed.", L"Disk images\0*.img;*.raw;*.dd;*.bin;*.iso;*.vhd;*.vhdx;*.vmdk;*.img.gz\0All files\0*.*\0", {L"img", L"vhd", L"vhdx", L"vmdk", L"img.gz"}},
    {L"Documents and data", L"PDF, Word, text, web pages, spreadsheets, JSON and subtitles.", L"Documents and data\0*.pdf;*.doc;*.docx;*.odt;*.rtf;*.txt;*.md;*.html;*.htm;*.csv;*.tsv;*.json;*.xlsx;*.srt;*.vtt;*.jpg;*.png\0All files\0*.*\0", {L"pdf", L"docx", L"txt", L"html", L"csv", L"xlsx", L"json", L"doc", L"odt", L"rtf", L"srt", L"vtt"}},
};
struct CPage { PathList files; HWND fmt, prog, status, log, dest, destBtn, destLbl, sub, o1, o2, o3, a, noAudio, h265, norm, l1, l2, l3, la; };
static CPage cp[NPG]; static bool vBusy = false, vClose = false; static Control vctl;

static void busy(bool b) {
    vBusy = b; for (int p = FIRST; p <= LAST; p++) { for (int id : {V_ADD, V_DIR, V_DEL, V_CLR, V_RUN, V_FMT, V_DEST, V_DESTBTN, V_SUB, V_O1, V_O2, V_O3, V_A, V_NOAUDIO, V_H265, V_NORM}) EnableWindow(ctl_(p, id), !b); EnableWindow(ctl_(p, V_STOP), b); }
    if (!b && vClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
static bool can_write(const cv::fsn::path& dir) {
    std::wstring probe = (dir / (L"~wh" + std::to_wstring(GetTickCount()) + L".tmp")).wstring();
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, 0); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true;
}
static void runMedia(int p, const std::vector<std::wstring>& paths, const std::wstring& format) {
    CPage& c = cp[p]; bool video = p == PG_VIDEO, sub = checked(c.sub);
    auto pick = [](HWND h, const int* v) { return (u32)v[std::max(0, cursel(h))]; };
    cv::MediaOpts o;
    if (video) { o.maxSide = pick(c.o1, RES); o.quality = std::max(0, cursel(c.o2)); o.maxFps = pick(c.o3, FPS); o.audioKbps = pick(c.a, KBPS); o.noAudio = checked(c.noAudio); o.h265 = c.h265 && checked(c.h265) && (format == L"mp4" || format == L"mkv" || format == L"mov"); }
    else { o.audioKbps = pick(c.o1, KBPS); o.sampleRate = pick(c.o2, HZ); o.channels = std::max(0, cursel(c.o3)); o.normalize = c.norm && checked(c.norm); }
    cv::fsn::path dest = W(text(c.dest));
    if (dest.empty()) for (auto& s : paths) { std::error_code ec; if (cv::fsn::is_directory(s, ec)) { warn("Choose the destination folder."); return; } if (!can_write(cv::fsn::path(s).parent_path())) { warn("Choose the destination folder."); return; } }
    else if (!dest.is_absolute()) { warn("Choose the destination folder."); return; }
    busy(true); SetWindowTextW(c.log, L""); vctl = Control(); HWND pr = c.prog, st = c.status;
    thread([p, paths, format, dest, video, sub, o, pr, st] {
        std::string log; size_t done = 0, skipped = 0, failed = 0, total = 0;
        try {
            auto jobs = cv::plan_media(paths, dest, format, video, sub, vctl); total = jobs.size();
            for (size_t i = 0; i < jobs.size() && !vctl.cancel; i++) {
                std::string head = std::to_string(i + 1) + " / " + std::to_string(total) + "  " + jobs[i].src.u8string();
                postFn([=] { SendMessage(pr, PBM_SETPOS, (WPARAM)(100 * i / total), 0); SetWindowTextW(st, W(head).c_str()); });
                vctl.hook = [=](u64 a, u64 t, const std::string&) { if (t) postFn([=] { SendMessage(pr, PBM_SETPOS, (WPARAM)((100 * i + std::min<u64>(99, 100 * a / t)) / total), 0); }); };
                try {
                    auto out = cv::run_job(jobs[i], format, o, vctl);
                    if (out.empty()) skipped++; else { done++; log += tr(std::string("Created: ")) + out.u8string() + "\r\n"; }
                } catch (std::exception& e) { if (!vctl.cancel) failed++; log += jobs[i].src.u8string() + ": " + tr(std::string(e.what())) + "\r\n"; }
                if (log.size() > 24000) log.erase(0, log.find('\n', log.size() - 20000) + 1);
                postFn([p, log] { setText(cp[p].log, log); SendMessage(cp[p].log, EM_LINESCROLL, 0, 100000); });
            }
            if (!total) log = tr(std::string("No files of this kind were found.")) + "\r\n";
        } catch (std::exception& e) { log += tr(std::string(e.what())) + "\r\n"; }
        std::string sum = tr(std::string("Converted: ")) + std::to_string(done) + "   " + tr(std::string("Already there: ")) + std::to_string(skipped) + "   " + tr(std::string("Failed: ")) + std::to_string(failed) + "   " + tr(std::string("Total: ")) + std::to_string(total);
        postFn([p, log, sum, done, skipped, total] {
            CPage& c = cp[p]; SendMessage(c.prog, PBM_SETPOS, total && done + skipped == total ? 100 : 0, 0); SetWindowTextW(c.status, W(sum).c_str()); setText(c.log, log); SendMessage(c.log, EM_LINESCROLL, 0, 100000); busy(false);
        });
    });
}
static void run(int p) {
    CPage& c = cp[p]; if (vBusy) return; if (c.files.items.empty()) { warn("Add the files or folders."); return; }
    if (is_media(p)) { runMedia(p, c.files.items, KINDS[p - FIRST].formats[std::max(0, cursel(c.fmt))]); return; }
    auto paths = c.files.items; std::wstring format = KINDS[p - FIRST].formats[std::max(0, cursel(c.fmt))];
    std::wstring other;   // chosen only when a source folder refuses new files
    for (auto& s : paths) if (other.empty() && !can_write(cv::fsn::path(s).parent_path())) {
        warn("Windows does not allow creating files in " + cv::fsn::path(s).parent_path().u8string() + ". Choose another folder for the result.");
        std::string d = pickFolder(L"Destination folder"); if (d.empty()) return; other = W(d);
    }
    busy(true); SetWindowTextW(c.log, L""); vctl = Control(); HWND pr = c.prog, st = c.status;
    vctl.hook = [pr, st](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(pr, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(st, m); }); };
    thread([p, paths, format, other] {
        std::string log; size_t done = 0;
        for (size_t i = 0; i < paths.size() && !vctl.cancel; i++) {
            cv::fsn::path src = paths[i]; cv::fsn::path dir = !other.empty() && !can_write(src.parent_path()) ? cv::fsn::path(other) : src.parent_path();
            try {
                cv::fsn::path out = p == PG_ARC ? cv::convert_archive(src, format, dir, vctl) : p == PG_IMAGE ? (format == L"pdf" ? cv::image_to_pdf(src, dir) : cv::convert_image(src, format, dir)) : p == PG_DOCS ? cv::convert_file(src, format, dir, vctl) : p == PG_DISKIMG ? cv::convert_disk(src, format, dir, vctl) : cv::convert_media(src, format, dir, vctl);
                done++; log += tr(std::string("Created: ")) + out.u8string() + "\r\n";
            } catch (std::exception& e) { log += src.filename().u8string() + ": " + tr(std::string(e.what())) + "\r\n"; }
        }
        size_t total = paths.size();
        postFn([p, log, done, total] {
            CPage& c = cp[p]; SendMessage(c.prog, PBM_SETPOS, done == total ? 100 : 0, 0); setText(c.status, std::to_string(done) + " / " + std::to_string(total)); setText(c.log, log); busy(false);
        });
    });
}
static void build(int p) {
    building = p; pg[p].title = KINDS[p - FIRST].title; pg[p].sub = KINDS[p - FIRST].sub; CPage& c = cp[p];
    c.files.list = mkList(V_LIST); lvInit(c.files.list, {{L"Path", 620}, {L"Type", 100}});
    mkBtn(L"Add files…", V_ADD); mkBtn(L"Add folder…", V_DIR); mkBtn(L"Remove", V_DEL); mkBtn(L"Clear list", V_CLR);
    HWND l = mkLbl(L"Convert to:"); c.fmt = mkCombo(V_FMT);
    std::vector<std::wstring>& f = KINDS[p - FIRST].formats;
    if (p == PG_ARC && !cv::winrar().empty()) f.insert(f.end() - 1, L"rar");
    if (!cv::ffmpeg().empty()) { if (p == PG_VIDEO) for (auto x : {L"mkv", L"webm", L"avi", L"mov"}) f.push_back(x); if (p == PG_AUDIO) for (auto x : {L"ogg", L"opus"}) f.push_back(x); }
    for (auto& x : f) comboAdd(c.fmt, x == L"folder" ? "extract to a folder" : std::string(x.begin(), x.end())); SendMessage(c.fmt, CB_SETCURSEL, 0, 0);
    std::string hint = p == PG_ARC ? (cv::winrar().empty() ? "Creating RAR files needs WinRAR installed (RAR is a proprietary format)." : "")
        : p == PG_DOCS ? (cv::soffice().empty() && !cv::has_word() ? "PDF, DOC, ODT and RTF conversions with layout need LibreOffice (free) or Microsoft Word. Pictures to PDF and the other formats work without them." : "") : p == PG_DISKIMG ? "Changing the format does not make an ISO bootable from a USB drive, so ISO is not offered as an output." : (p == PG_VIDEO || p == PG_AUDIO) && cv::ffmpeg().empty() ? "Using the Windows codecs. Put ffmpeg.exe next to the program for more formats (MKV, WebM, OGG…)." : "";
    HWND note = mkLbl(W(hint).c_str(), cMUTED);
    if (is_media(p)) {
        auto combo = [](int id, std::initializer_list<const char*> items) { HWND h = mkCombo(id); for (auto x : items) comboAdd(h, x); SendMessage(h, CB_SETCURSEL, 0, 0); return h; };
        c.destLbl = mkLbl(L"Save in:"); c.dest = mkEdit(V_DEST); c.destBtn = mkBtn(L"Choose…", V_DESTBTN);
        SendMessageW(c.dest, EM_SETCUEBANNER, TRUE, (LPARAM)tr(L"Empty: next to each original (folders need a destination)").c_str());
        c.sub = mkCheck(L"Include subfolders", V_SUB, true);
        if (p == PG_VIDEO) {
            c.l1 = mkLbl(L"Max resolution:"); c.o1 = combo(V_O1, {"Original", "2160p (4K)", "1440p", "1080p", "720p", "480p", "360p"});
            c.l2 = mkLbl(L"Quality:"); c.o2 = combo(V_O2, {"Automatic", "High", "Medium", "Small file"});
            c.l3 = mkLbl(L"Max FPS:"); c.o3 = combo(V_O3, {"Original", "60", "30", "24"});
            c.la = mkLbl(L"Audio bitrate:"); c.a = combo(V_A, {"Automatic", "96 kbps", "128 kbps", "192 kbps", "256 kbps", "320 kbps"});
            c.noAudio = mkCheck(L"Remove audio", V_NOAUDIO);
            if (!cv::ffmpeg().empty()) c.h265 = mkCheck(L"H.265 (smaller, slower)", V_H265);
        } else {
            c.l1 = mkLbl(L"Bitrate:"); c.o1 = combo(V_O1, {"Automatic", "96 kbps", "128 kbps", "192 kbps", "256 kbps", "320 kbps"});
            c.l2 = mkLbl(L"Sample rate:"); c.o2 = combo(V_O2, {"Original", "44100 Hz", "48000 Hz"});
            c.l3 = mkLbl(L"Channels:"); c.o3 = combo(V_O3, {"Original", "Mono", "Stereo"});
            if (!cv::ffmpeg().empty()) c.norm = mkCheck(L"Normalize volume", V_NORM);
        }
    }
    mkBtn(L"Convert", V_RUN, 1); mkBtn(L"Stop", V_STOP); EnableWindow(ctl_(p, V_STOP), FALSE);
    c.prog = mk(PROGRESS_CLASSW, L"", 0, V_PROG); c.status = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX); c.log = mkInfo(V_LOG);
    pg[p].layout = [p, l, note](int w, int h) {
        pg[p].cards.clear(); CPage& c = cp[p]; int bottom = !is_media(p) ? 290 : p == PG_VIDEO ? 390 : 356, top = h - bottom - 12;
        card(p, 24, 82, w - 48, top - 90, L"Files to convert", L"1"); card(p, 24, top, w - 48, bottom, L"Convert", L"2");
        at(c.files.list, 38, 120, w - 76, std::max(80, top - 176)); int by = top - 46;
        at(ctl_(p, V_ADD), 38, by, 160, 28); at(ctl_(p, V_DIR), 206, by, 150, 28); at(ctl_(p, V_DEL), 364, by, 100, 28); at(ctl_(p, V_CLR), 472, by, 90, 28);
        int y = top + 44; at(l, 38, y + 3, 120, 20); atc(c.fmt, 166, y, 200);
        if (is_media(p)) {
            at(c.destLbl, 386, y + 3, 80, 20); at(c.dest, 470, y, std::max(120, w - 620), 24); at(c.destBtn, w - 140, y - 2, 102, 28); y += 34;
            auto field = [&](HWND lb, HWND cb, int col) { int x = 38 + col * 270; at(lb, x, y + 3, 124, 20); atc(cb, x + 128, y, 128); };
            field(c.l1, c.o1, 0); field(c.l2, c.o2, 1); field(c.l3, c.o3, 2); y += 34;
            if (p == PG_VIDEO) { field(c.la, c.a, 0); at(c.noAudio, 308, y + 2, 250, 22); if (c.h265) at(c.h265, 578, y + 2, 240, 22); y += 34; at(c.sub, 38, y, 250, 22); y += 28; }
            else { at(c.sub, 38, y, 250, 22); if (c.norm) at(c.norm, 308, y, 250, 22); y += 28; }
        } else y += 34;
        at(note, 38, y, w - 76, 36); y += 38;
        at(ctl_(p, V_RUN), 38, y, 200, 34); at(ctl_(p, V_STOP), 246, y, 80, 34); at(c.prog, 340, y + 9, w - 378, 16); y += 42; at(c.status, 38, y, w - 76, 20); at(c.log, 38, y + 24, w - 76, std::max(40, h - y - 50));
    };
    pg[p].cmd = [p](int id, int) {
        CPage& c = cp[p];
        if (id == V_ADD) for (auto& f : pickFiles(KINDS[p - FIRST].filter)) c.files.add(f);
        else if (id == V_DIR) { std::string d = pickFolder(L"Folder"); if (d.empty()) return;
            if (p == PG_ARC || is_media(p)) c.files.add(W(d)); else { std::error_code ec; for (auto& e : cv::fsn::directory_iterator(W(d), ec)) if (e.is_regular_file(ec)) c.files.add(e.path().wstring()); } }
        else if (id == V_DESTBTN) { std::string d = pickFolder(L"Destination folder"); if (!d.empty()) SetWindowTextW(c.dest, W(d).c_str()); }
        else if (id == V_DEL) c.files.removeSelected(); else if (id == V_CLR) c.files.clear(); else if (id == V_RUN) run(p); else if (id == V_STOP) vctl.cancel = true;
    };
}
// --convert <item>: from the right-click menu; only adds to the matching list
static void takeArgs(const std::vector<std::wstring>& a) {
    for (size_t i = 0; i + 1 < a.size(); i++) if (a[i] == L"--convert" && !vBusy) {
        std::wstring path = a[++i], e = cv::ext_of(path); int p = PG_ARC;
        auto is = [&](std::initializer_list<const wchar_t*> l) { for (auto x : l) if (e == x) return true; return false; };
        if (is({L"mp4", L"mkv", L"avi", L"mov", L"wmv", L"m4v", L"webm", L"3gp", L"ts", L"mpg", L"flv"})) p = PG_VIDEO;
        else if (is({L"mp3", L"wav", L"m4a", L"wma", L"flac", L"aac", L"ogg", L"opus"})) p = PG_AUDIO;
        else if (is({L"jpg", L"jpeg", L"png", L"bmp", L"gif", L"tif", L"tiff", L"webp", L"heic", L"ico"})) p = PG_IMAGE;
        if (cv::is_disk_image(e) || (path.size() > 7 && !_wcsicmp(path.c_str() + path.size() - 7, L".img.gz"))) p = PG_DISKIMG;
        if (is({L"pdf", L"doc", L"docx", L"odt", L"rtf", L"txt", L"md", L"html", L"htm", L"csv", L"tsv", L"json", L"xlsx", L"srt", L"vtt"})) p = PG_DOCS;
        cp[p].files.add(path); showPage(p);
    }
}
static void buildAll() { for (int p = FIRST; p <= LAST; p++) build(p); }
}
