#pragma once
// WhiteHats Converter pages (archives, video, audio, images, disk images, documents and data), part of
// WhiteHats File Manager. Include after ui.h and files_ui.h; the program's page enum has PG_ARC..PG_DOCS in a row.
#include "batch.h"
#include "diskimage.h"
#include "documents.h"
#include "textdata.h"

namespace conv_ui {
enum { V_ADD = 100, V_DIR, V_DEL, V_CLR, V_LIST, V_FMT, V_RUN, V_STOP, V_PROG, V_LOG,
       V_DEST, V_DESTBTN, V_SUB, V_O1, V_O2, V_O3, V_A, V_NOAUDIO, V_H265, V_NORM, V_TRACKS, V_PICKT, V_GETFF };   // the last ones: video and audio pages
static const int RES[] = {0, 2160, 1440, 1080, 720, 480, 360}, FPS[] = {0, 60, 30, 24}, KBPS[] = {0, 96, 128, 192, 256, 320}, HZ[] = {0, 44100, 48000};
static bool is_media(int p) { return p == PG_VIDEO || p == PG_AUDIO; }
struct Kind { const wchar_t* title; const wchar_t* sub; const wchar_t* filter; std::vector<std::wstring> formats; };
static const int FIRST = PG_ARC, LAST = PG_DOCS;
static Kind KINDS[LAST - FIRST + 1] = {
    {L"Compressed files", L"Turns ZIP, 7z, RAR, TAR and GZ into another format, extracts them, or compresses files and folders.", L"Compressed files\0*.zip;*.7z;*.rar;*.tar;*.gz;*.tgz;*.bz2;*.xz;*.cab;*.iso\0All files\0*.*\0", {L"zip", L"7z", L"tar.gz", L"tar.xz", L"tar.bz2", L"tar", L"gz", L"folder"}},
    {L"Video", L"Changes the video format. To get only the sound, use the Audio page.", L"Videos\0*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.m4v;*.webm;*.3gp;*.ts;*.mpg;*.flv\0All files\0*.*\0", {L"mp4", L"wmv"}},
    {L"Audio", L"Converts audio and extracts the audio from videos.", L"Audio and video\0*.mp3;*.wav;*.m4a;*.wma;*.flac;*.aac;*.ogg;*.opus;*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.webm\0All files\0*.*\0", {L"mp3", L"m4a", L"wav", L"flac", L"wma"}},
    {L"Images", L"Converts pictures. HEIC and WebP can be read when Windows has their codecs.", L"Images\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.ico;*.tga;*.psd;*.ppm;*.jxr;*.dds;*.avif\0All files\0*.*\0", {L"png", L"jpg", L"bmp", L"tif", L"gif", L"ico", L"pdf"}},
    {L"Disk images", L"Converts IMG, VHD, VHDX and flat VMDK among themselves. Sectors are copied as they are: partitions and files are not changed.", L"Disk images\0*.img;*.raw;*.dd;*.bin;*.iso;*.vhd;*.vhdx;*.vmdk;*.img.gz\0All files\0*.*\0", {L"img", L"vhd", L"vhdx", L"vmdk", L"img.gz"}},
    {L"Documents and data", L"PDF, Word, text, web pages, spreadsheets, JSON and subtitles.", L"Documents and data\0*.pdf;*.doc;*.docx;*.odt;*.rtf;*.txt;*.md;*.html;*.htm;*.csv;*.tsv;*.json;*.xlsx;*.srt;*.vtt;*.ass;*.jpg;*.png\0All files\0*.*\0", {L"pdf", L"docx", L"txt", L"html", L"md", L"csv", L"tsv", L"xlsx", L"json", L"xml", L"yaml", L"sql", L"doc", L"odt", L"rtf", L"srt", L"vtt", L"ass"}},
};
// what each output format is for, shown under the format list
static const std::map<std::wstring, const wchar_t*> ABOUT = {
    {L"m4v", L"M4V: the MP4 used by Apple devices."},
    {L"mpg", L"MPG (MPEG-2): for DVD players and old equipment."},
    {L"ts", L"TS: broadcast TV and streaming format."},
    {L"flv", L"FLV: the old Flash video, still used in some streaming."},
    {L"3gp", L"3GP: for old mobile phones."},
    {L"aac", L"AAC: like M4A, without the file wrapper."},
    {L"m4b", L"M4B: audiobook; players remember where you stopped."},
    {L"aiff", L"AIFF: no quality loss, very big; Apple's WAV. The bitrate choice does not apply."},
    {L"ac3", L"AC3 (Dolby Digital): for home theaters and DVD."},
    {L"mp2", L"MP2: used in radio, TV and DVD."},
    {L"ico", L"ICO: a Windows icon (16, 32, 48 and 256 pixels)."},
    {L"webp", L"WebP: small pictures for web sites."},
    {L"tga", L"TGA: used in games and 3D programs."},
    {L"md", L"MD (Markdown): simple formatted text, used in documentation."},
    {L"tsv", L"TSV: a table in text, columns separated by tabs."},
    {L"xml", L"XML: data for programs and integrations."},
    {L"yaml", L"YAML: data that is easy to read, used in settings files."},
    {L"sql", L"SQL: commands that load the table into a database."},
    {L"ass", L"ASS: subtitles with style and position."},
    {L"zip", L"ZIP: opens on any computer and phone, with no extra program."},
    {L"7z", L"7z: smaller than ZIP; needs 7-Zip or Windows 11 to open."},
    {L"tar.gz", L"TAR.GZ: usual on Linux and servers."},
    {L"tar.xz", L"TAR.XZ: very small but slow to create; usual on Linux."},
    {L"tar.bz2", L"TAR.BZ2: an older Linux format."},
    {L"tar", L"TAR: puts files together without compressing them."},
    {L"gz", L"GZ: compresses a single file."},
    {L"folder", L"Extracts the content into a folder."},
    {L"rar", L"RAR: the WinRAR format."},
    {L"mp4", L"MP4: plays on almost everything (TV, phone, computer, internet)."},
    {L"wmv", L"WMV: an old Windows format."},
    {L"mkv", L"MKV: keeps several audio tracks and subtitles; not every TV plays it."},
    {L"webm", L"WebM: made for web pages."},
    {L"avi", L"AVI: an old format for old players; bigger files."},
    {L"mov", L"MOV: the Apple format (iPhone, Mac)."},
    {L"mp3", L"MP3: plays everywhere. Small file, loses a little quality."},
    {L"m4a", L"M4A (AAC): sounds better than MP3 at the same size."},
    {L"wav", L"WAV: no quality loss, very big file. The bitrate choice does not apply."},
    {L"flac", L"FLAC: no quality loss, about half the size of WAV. The bitrate choice does not apply."},
    {L"wma", L"WMA: the Windows audio format."},
    {L"ogg", L"OGG: a free format, common in games."},
    {L"opus", L"Opus: excellent for voice in small files."},
    {L"png", L"PNG: no quality loss, keeps transparency. Good for screenshots and logos."},
    {L"jpg", L"JPG: small files for photos; loses a little quality and has no transparency."},
    {L"bmp", L"BMP: not compressed, very big."},
    {L"tif", L"TIF: for printing and scanning; big files."},
    {L"gif", L"GIF: only 256 colors. A video becomes a short silent animation."},
    {L"pdf", L"PDF: looks the same on any device; good for sending and printing."},
    {L"img", L"IMG: an exact copy of a disk, sector by sector."},
    {L"vhd", L"VHD: a virtual disk that Windows opens (up to 2 TB)."},
    {L"vhdx", L"VHDX: the newer virtual disk of Windows and Hyper-V."},
    {L"vmdk", L"VMDK: the virtual disk of VMware and VirtualBox."},
    {L"img.gz", L"IMG.GZ: a compressed disk copy, to keep or send."},
    {L"docx", L"DOCX: a Word document."},
    {L"txt", L"TXT: plain text, with no formatting."},
    {L"html", L"HTML: a web page."},
    {L"csv", L"CSV: a table saved as text; opens in Excel."},
    {L"xlsx", L"XLSX: an Excel spreadsheet."},
    {L"json", L"JSON: data for programs."},
    {L"doc", L"DOC: the old Word format."},
    {L"odt", L"ODT: a LibreOffice document."},
    {L"rtf", L"RTF: formatted text that almost any editor opens."},
    {L"srt", L"SRT: video subtitles."},
    {L"vtt", L"VTT: subtitles for web videos."},
};
struct CPage { PathList files; HWND fmt, prog, status, log, dest, destBtn, destLbl, sub, o1, o2, o3, a, noAudio, h265, norm, l1, l2, l3, la, about, help, trLbl, tracks, pickt, trSum, note, getff; bool more; std::vector<std::string> chosen; };
static CPage cp[NPG]; static bool vBusy = false, vClose = false; static Control vctl;

static void busy(bool b) {
    vBusy = b; for (int p = FIRST; p <= LAST; p++) { for (int id : {V_ADD, V_DIR, V_DEL, V_CLR, V_RUN, V_FMT, V_DEST, V_DESTBTN, V_SUB, V_O1, V_O2, V_O3, V_A, V_NOAUDIO, V_H265, V_NORM, V_TRACKS, V_PICKT, V_GETFF}) EnableWindow(ctl_(p, id), !b); EnableWindow(ctl_(p, V_STOP), b); }
    if (!b && cv::ffmpeg().empty()) EnableWindow(cp[PG_VIDEO].tracks, FALSE);
    if (!b) EnableWindow(cp[PG_VIDEO].pickt, cursel(cp[PG_VIDEO].tracks) == 2);
    if (!b && vClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
static bool can_write(const cv::fsn::path& dir) {
    std::wstring probe = (dir / (L"~wh" + std::to_wstring(GetTickCount()) + L".tmp")).wstring();
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, 0); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true;
}
// ---- choosing the audio tracks of the videos
static std::string lang_name(const std::string& k) {
    static const char* N[][2] = {{"por", "Portuguese"}, {"eng", "English"}, {"spa", "Spanish"}, {"fre", "French"}, {"ger", "German"}, {"ita", "Italian"}, {"jpn", "Japanese"}, {"chi", "Chinese"}, {"kor", "Korean"}, {"rus", "Russian"}, {"hin", "Hindi"}, {"ara", "Arabic"}};
    for (auto& n : N) if (k == n[0]) return tr(std::string(n[1]));
    if (!k.empty() && k[0] == '#') return tr(std::string("Track without language, number")) + " " + k.substr(1);
    return k;
}
struct Found { std::string key, label; };
// a small window with one check box per language found; false when cancelled
static bool pickDialog(const std::vector<Found>& found, std::vector<std::string>& chosen) {
    static bool regd = false; if (!regd) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = confirmProc; wc.hInstance = hInst; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = brCard; wc.lpszClassName = L"WhPick"; RegisterClassExW(&wc); regd = true; }
    ConfirmCtx c; int w = S(560), h = S(400); RECT r; GetWindowRect(hMain, &r);
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WhPick", tr(L"Choose the audio tracks").c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, r.left + (r.right - r.left - w) / 2, r.top + S(100), w, h, hMain, 0, hInst, 0);
    SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&c); EnableWindow(hMain, FALSE);
    auto sub = [&](const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int ww, int hh, int id) { HWND k = CreateWindowExW(0, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(ww), S(hh), d, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(k, WM_SETFONT, (WPARAM)fN, TRUE); return k; };
    sub(L"STATIC", tr(L"Check what stays in the new videos. A file that has none of the checked ones keeps its main audio."), 0, 16, 12, 520, 40, 0);
    HWND list = sub(WC_LISTVIEWW, L"", LVS_REPORT | WS_TABSTOP | WS_BORDER, 16, 58, 520, 250, 11); lvInit(list, {{L"Audio", 490}}); ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
    for (size_t i = 0; i < found.size(); i++) { lvAdd(list, {found[i].label}); if (std::find(chosen.begin(), chosen.end(), found[i].key) != chosen.end()) ListView_SetCheckState(list, (int)i, TRUE); }
    sub(L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 346, 320, 90, 28, IDOK); sub(L"BUTTON", tr(L"Cancel"), WS_TABSTOP, 444, 320, 90, 28, IDCANCEL);
    SetFocus(list); MSG mm;
    while (!c.done && GetMessage(&mm, 0, 0, 0)) { if (!IsDialogMessage(d, &mm)) { TranslateMessage(&mm); DispatchMessage(&mm); } }
    if (c.ok) { chosen.clear(); for (size_t i = 0; i < found.size(); i++) if (ListView_GetCheckState(list, (int)i)) chosen.push_back(found[i].key); }
    EnableWindow(hMain, TRUE); DestroyWindow(d); SetForegroundWindow(hMain); return c.ok;
}
static void showTracks() {
    CPage& c = cp[PG_VIDEO]; int m = cursel(c.tracks); EnableWindow(c.pickt, m == 2);
    std::string s = m == 0 ? tr(std::string("Only the main audio of each video stays.")) : m == 1 ? tr(std::string("Every audio track stays.")) : "";
    if (m == 2) { if (c.chosen.empty()) s = tr(std::string("Nothing chosen yet: add the videos and press Choose.")); else { s = tr(std::string("Stays:")) + " "; for (size_t i = 0; i < c.chosen.size(); i++) s += (i ? ", " : "") + lang_name(c.chosen[i]); } }
    SetWindowTextW(c.trSum, W(s).c_str());
}
// reads the tracks of every video in the list, then asks which ones stay
static void chooseTracks() {
    CPage& c = cp[PG_VIDEO]; if (vBusy) return; if (c.files.items.empty()) { warn("Add the files or folders."); return; }
    auto items = c.files.items; bool sub = checked(c.sub); HWND pr = c.prog, st = c.status; busy(true); vctl = Control();
    thread([items, sub, pr, st] {
        std::map<std::string, std::pair<size_t, std::string>> seen; size_t total = 0; std::string err;
        try {
            std::vector<cv::fsn::path> files; std::error_code ec;
            for (auto& s : items) {
                if (!cv::fsn::is_directory(s, ec)) { files.push_back(s); continue; }
                for (cv::fsn::recursive_directory_iterator it(s, cv::fsn::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
                    if (it->is_directory(ec)) { if (!sub) it.disable_recursion_pending(); } else if (cv::is_video_file(it->path())) files.push_back(it->path());
                }
            }
            for (size_t i = 0; i < files.size() && !vctl.cancel; i++) {
                std::string head = std::to_string(i + 1) + " / " + std::to_string(files.size()) + "  " + files[i].u8string();
                postFn([=] { SendMessage(pr, PBM_SETPOS, (WPARAM)(100 * i / files.size()), 0); SetWindowTextW(st, W(head).c_str()); });
                auto t = cv::audio_tracks(files[i], vctl); total++; std::set<std::string> here;
                for (size_t n = 0; n < t.size(); n++) { auto& e = seen[cv::track_key(t[n], n)]; if (here.insert(cv::track_key(t[n], n)).second) e.first++; if (e.second.empty()) e.second = t[n].title; }
            }
        } catch (std::exception& e) { if (!vctl.cancel) err = e.what(); }
        bool stopped = vctl.cancel;
        postFn([seen, total, err, stopped] {
            CPage& c = cp[PG_VIDEO]; SendMessage(c.prog, PBM_SETPOS, 0, 0); SetWindowTextW(c.status, L""); busy(false);
            if (stopped || vClose) return;
            if (!err.empty()) { warn(err); return; }
            std::vector<Found> found;
            for (auto& s : seen) found.push_back({s.first, lang_name(s.first) + (s.second.second.empty() ? "" : " (" + s.second.second + ")") + "  —  " + tr(std::string("videos:")) + " " + std::to_string(s.second.first) + " / " + std::to_string(total)});
            if (found.empty()) { warn("No audio was found in these videos."); return; }
            if (pickDialog(found, c.chosen)) showTracks();
        });
    });
}
static void runMedia(int p, const std::vector<std::wstring>& paths, const std::wstring& format) {
    CPage& c = cp[p]; bool video = p == PG_VIDEO, sub = checked(c.sub);
    auto pick = [](HWND h, const int* v) { return (u32)v[std::max(0, cursel(h))]; };
    cv::MediaOpts o;
    if (video) { o.maxSide = pick(c.o1, RES); o.quality = std::max(0, cursel(c.o2)); o.maxFps = pick(c.o3, FPS); o.audioKbps = pick(c.a, KBPS); o.noAudio = checked(c.noAudio); o.h265 = c.h265 && checked(c.h265) && (format == L"mp4" || format == L"mkv" || format == L"mov");
        int m = cursel(c.tracks); o.allTracks = m == 1; if (m == 2) o.tracks = c.chosen;
        if (m == 2 && c.chosen.empty() && !o.noAudio) { warn("Choose the audio tracks."); return; } }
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
                    bool missed = false; cv::MediaOpts one = o; one.noTrack = &missed;
                    auto out = cv::run_job(jobs[i], format, one, vctl);
                    if (missed) log += tr(std::string("None of the chosen audio tracks, kept the main one: ")) + jobs[i].src.u8string() + "\r\n";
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
static void showAbout(int p) {
    int i = std::max(0, cursel(cp[p].fmt)); auto it = ABOUT.find(KINDS[p - FIRST].formats[i]);
    SetWindowTextW(cp[p].about, it == ABOUT.end() ? L"" : tr(it->second).c_str());
}
static const char* NEEDS_FF = "More formats, audio track choice and other options need FFmpeg, a free program that is not included.";
// turns on everything that depends on FFmpeg: called when the page is built and again after installing it
static void useFfmpeg(int p) {
    CPage& c = cp[p]; bool have = !cv::ffmpeg().empty(), used = p == PG_VIDEO || p == PG_AUDIO || p == PG_IMAGE || p == PG_DOCS;
    if (!used) return;
    std::vector<std::wstring>& f = KINDS[p - FIRST].formats;
    if (have && !c.more) {
        c.more = true; std::vector<std::wstring> add;
        if (p == PG_VIDEO) add = {L"mkv", L"webm", L"avi", L"mov", L"m4v", L"mpg", L"ts", L"flv", L"3gp", L"gif"};
        if (p == PG_AUDIO) add = {L"ogg", L"opus", L"aac", L"m4b", L"aiff", L"ac3", L"mp2"};
        if (p == PG_IMAGE) add = {L"webp", L"tga"};
        for (auto& x : add) { f.push_back(x); comboAdd(c.fmt, std::string(x.begin(), x.end())); }   // at the end: the choice made so far stays
    }
    ShowWindow(c.getff, have ? SW_HIDE : SW_SHOW);
    if (p == PG_VIDEO) {
        ShowWindow(c.h265, have ? SW_SHOW : SW_HIDE); EnableWindow(c.tracks, have);
        if (have) showTracks(); else { EnableWindow(c.pickt, FALSE); SetWindowTextW(c.trSum, tr(L"Choosing audio tracks needs FFmpeg.").c_str()); }
    }
    if (p == PG_AUDIO) ShowWindow(c.norm, have ? SW_SHOW : SW_HIDE);
    if (p == PG_VIDEO || p == PG_AUDIO) SetWindowTextW(c.note, have ? L"" : W(tr(std::string(NEEDS_FF))).c_str());
}
// installs FFmpeg with winget, the package installer of Windows, in its own window so everything it does is visible
static void installFfmpeg(int p) {
    if (vBusy) return;
    wchar_t local[MAX_PATH] = {}; GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    std::wstring winget = std::wstring(local) + L"\\Microsoft\\WindowsApps\\winget.exe";
    if (GetFileAttributesW(winget.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (ask("This Windows has no winget to install it for you. Open the FFmpeg download page?")) ShellExecuteW(0, L"open", L"https://www.gyan.dev/ffmpeg/builds/", 0, 0, SW_SHOWNORMAL);
        return;
    }
    if (!ask("FFmpeg is a free program (GPL license), made by another project. Windows will download it from the internet with winget (package Gyan.FFmpeg, more than 100 MB), in a window of its own that may ask you to accept the terms. Install it?")) return;
    std::wstring cmd = L"\"" + winget + L"\" install --id Gyan.FFmpeg -e --source winget";
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(winget.c_str(), cmd.data(), 0, 0, FALSE, CREATE_NEW_CONSOLE, 0, 0, &si, &pi)) { warn("Could not start winget."); return; }
    CloseHandle(pi.hThread); busy(true); EnableWindow(ctl_(p, V_STOP), FALSE); vctl = Control(); setText(cp[p].status, "Installing FFmpeg…");
    HANDLE process = pi.hProcess;
    thread([p, process] {
        while (WaitForSingleObject(process, 200) == WAIT_TIMEOUT && !vctl.cancel) {}   // closing the program leaves winget running
        CloseHandle(process);
        postFn([p] {
            SetWindowTextW(cp[p].status, L""); busy(false); if (vClose) return;
            cv::refresh_path(); for (int q = FIRST; q <= LAST; q++) useFfmpeg(q); PostMessage(hMain, WM_SIZE, 0, 0);
            if (cv::ffmpeg().empty()) warn("FFmpeg was not installed. You can try again, or download it and put ffmpeg.exe next to this program."); else info("FFmpeg is installed. The new formats and options are already available.");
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
    for (auto& x : f) comboAdd(c.fmt, x == L"folder" ? "extract to a folder" : std::string(x.begin(), x.end())); SendMessage(c.fmt, CB_SETCURSEL, 0, 0);
    c.about = mkLbl(L"", cACCENT, SS_NOPREFIX); showAbout(p);
    std::string hint = p == PG_ARC ? (cv::winrar().empty() ? "Creating RAR files needs WinRAR installed (RAR is a proprietary format)." : "")
        : p == PG_DOCS ? (cv::soffice().empty() && !cv::has_word() ? "PDF, DOC, ODT and RTF conversions with layout need LibreOffice (free) or Microsoft Word. Pictures to PDF and the other formats work without them." : "") : p == PG_DISKIMG ? "Changing the format does not make an ISO bootable from a USB drive, so ISO is not offered as an output." : "";
    c.note = mkLbl(W(hint).c_str(), cMUTED); c.more = false;
    c.getff = mkBtn(L"Install FFmpeg (free)…", V_GETFF); ShowWindow(c.getff, SW_HIDE);
    if (is_media(p)) {
        auto combo = [](int id, std::initializer_list<const char*> items) { HWND h = mkCombo(id); for (auto x : items) comboAdd(h, x); SendMessage(h, CB_SETCURSEL, 0, 0); return h; };
        c.destLbl = mkLbl(L"Save in:"); c.dest = mkEdit(V_DEST); c.destBtn = mkBtn(L"Choose…", V_DESTBTN);
        SendMessageW(c.dest, EM_SETCUEBANNER, TRUE, (LPARAM)tr(L"Empty: next to each original (folders need a destination)").c_str());
        c.sub = mkCheck(L"Include subfolders", V_SUB, true);
        if (p == PG_VIDEO) {
            c.l1 = mkLbl(L"Max resolution:"); c.o1 = combo(V_O1, {"Original (keeps the size)", "2160p = 3840×2160 (4K)", "1440p = 2560×1440 (2K)", "1080p = 1920×1080 (Full HD)", "720p = 1280×720 (HD)", "480p = 854×480 (DVD)", "360p = 640×360 (small)"});
            c.l2 = mkLbl(L"Quality:"); c.o2 = combo(V_O2, {"Automatic (recommended)", "High (looks best, bigger file)", "Medium (balanced)", "Small file (loses detail)"});
            c.l3 = mkLbl(L"Frames per second:"); c.o3 = combo(V_O3, {"Original", "60 (very smooth)", "30 (standard)", "24 (cinema)"});
            c.la = mkLbl(L"Audio quality:"); c.a = combo(V_A, {"Automatic (recommended)", "96 kbps (voice)", "128 kbps (good)", "192 kbps (very good)", "256 kbps (excellent)", "320 kbps (best, bigger file)"});
            c.noAudio = mkCheck(L"Remove audio", V_NOAUDIO);
            c.trLbl = mkLbl(L"Audio tracks:"); c.tracks = combo(V_TRACKS, {"Main one only", "All of them", "Choose by language"});
            c.pickt = mkBtn(L"Choose…", V_PICKT); c.trSum = mkLbl(L"", cMUTED, SS_ENDELLIPSIS | SS_NOPREFIX);
            c.help = mkLbl(L"Resolution and frames per second only go down: a small video is never enlarged. 1080p is the height; a vertical video stays vertical.", cMUTED);
            c.h265 = mkCheck(L"H.265 (smaller, slower, newer devices)", V_H265);
        } else {
            c.l1 = mkLbl(L"Quality (bitrate):"); c.o1 = combo(V_O1, {"Automatic (recommended)", "96 kbps (voice)", "128 kbps (good)", "192 kbps (very good)", "256 kbps (excellent)", "320 kbps (best, bigger file)"});
            c.l2 = mkLbl(L"Sample rate:"); c.o2 = combo(V_O2, {"Original", "44100 Hz (CD, music)", "48000 Hz (video)"});
            c.l3 = mkLbl(L"Channels:"); c.o3 = combo(V_O3, {"Original", "Mono (same sound on both sides)", "Stereo (left and right)"});
            c.help = mkLbl(L"The bitrate is how much data each second uses: higher sounds better and makes a bigger file. A better setting cannot restore what the original lost.", cMUTED);
            c.norm = mkCheck(L"Same loudness in all files", V_NORM);
        }
    }
    mkBtn(L"Convert", V_RUN, 1); mkBtn(L"Stop", V_STOP); EnableWindow(ctl_(p, V_STOP), FALSE);
    c.prog = mk(PROGRESS_CLASSW, L"", 0, V_PROG); c.status = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX); c.log = mkInfo(V_LOG);
    useFfmpeg(p);
    pg[p].layout = [p, l](int w, int h) {
        pg[p].cards.clear(); CPage& c = cp[p]; HWND note = c.note; bool hinted = GetWindowTextLengthW(note) > 0, offer = (GetWindowLongW(c.getff, GWL_STYLE) & WS_VISIBLE) != 0; int bottom = !is_media(p) ? 290 : (p == PG_VIDEO ? 448 : 380) + (hinted ? 0 : -30), top = h - bottom - 12;
        card(p, 24, 82, w - 48, top - 90, L"Files to convert", L"1"); card(p, 24, top, w - 48, bottom, L"Convert", L"2");
        at(c.files.list, 38, 120, w - 76, std::max(80, top - 176)); int by = top - 46;
        at(ctl_(p, V_ADD), 38, by, 160, 28); at(ctl_(p, V_DIR), 206, by, 150, 28); at(ctl_(p, V_DEL), 364, by, 100, 28); at(ctl_(p, V_CLR), 472, by, 90, 28);
        int y = top + 44; at(l, 38, y + 3, 120, 20); atc(c.fmt, 166, y, 200);
        if (is_media(p)) {
            at(c.destLbl, 386, y + 3, 80, 20); at(c.dest, 470, y, std::max(120, w - 620), 24); at(c.destBtn, w - 140, y - 2, 102, 28); y += 34;
            at(c.about, 38, y - 4, w - 76, 20); y += 22; int col3 = (w - 76) / 3;
            auto field = [&](HWND lb, HWND cb, int col) { int x = 38 + col * col3; at(lb, x, y + 3, 124, 20); atc(cb, x + 128, y, col3 - 140); };
            field(c.l1, c.o1, 0); field(c.l2, c.o2, 1); field(c.l3, c.o3, 2); y += 34;
            if (p == PG_VIDEO) { field(c.la, c.a, 0); at(c.noAudio, 38 + col3, y + 2, col3 - 12, 22); if (c.h265) at(c.h265, 38 + 2 * col3, y + 2, col3, 22); y += 34;
                at(c.trLbl, 38, y + 3, 124, 20); atc(c.tracks, 166, y, col3 - 140); at(c.pickt, 38 + col3, y - 2, 102, 28); at(c.trSum, 38 + col3 + 114, y + 3, w - 76 - col3 - 114, 20); y += 34; at(c.sub, 38, y, 250, 22); y += 28; }
            else { at(c.sub, 38, y, 250, 22); if (c.norm) at(c.norm, 38 + col3, y, col3, 22); y += 28; }
            at(c.help, 38, y, w - 76, 20); y += 24;
        } else { at(c.about, 386, y + 3, w - 424, 20); y += 34; }
        at(note, 38, y, w - 76, 36); y += hinted || !is_media(p) ? 38 : 8;
        at(ctl_(p, V_RUN), 38, y, 200, 34); at(ctl_(p, V_STOP), 246, y, 80, 34); at(c.getff, 340, y, 240, 34); at(c.prog, offer ? 594 : 340, y + 9, offer ? w - 632 : w - 378, 16); y += 42; at(c.status, 38, y, w - 76, 20); at(c.log, 38, y + 24, w - 76, std::max(40, h - y - 50));
    };
    pg[p].cmd = [p](int id, int ev) {
        CPage& c = cp[p];
        if (id == V_FMT && ev == CBN_SELCHANGE) showAbout(p);
        else if (id == V_TRACKS) { if (ev == CBN_SELCHANGE) { showTracks(); if (cursel(c.tracks) == 2 && c.chosen.empty() && !c.files.items.empty()) chooseTracks(); } }
        else if (id == V_PICKT) chooseTracks();
        else if (id == V_GETFF) installFfmpeg(p);
        else if (id == V_ADD) for (auto& f : pickFiles(KINDS[p - FIRST].filter)) c.files.add(f);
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
        if (is({L"mp4", L"mkv", L"avi", L"mov", L"wmv", L"m4v", L"webm", L"3gp", L"ts", L"m2ts", L"mts", L"mpg", L"mpeg", L"flv", L"vob"})) p = PG_VIDEO;
        else if (is({L"mp3", L"wav", L"m4a", L"wma", L"flac", L"aac", L"ogg", L"opus", L"aiff", L"aif", L"ac3", L"m4b", L"mp2", L"amr"})) p = PG_AUDIO;
        else if (is({L"jpg", L"jpeg", L"png", L"bmp", L"gif", L"tif", L"tiff", L"webp", L"heic", L"ico", L"tga", L"psd", L"ppm", L"jxr", L"dds", L"avif"})) p = PG_IMAGE;
        if (cv::is_disk_image(e) || (path.size() > 7 && !_wcsicmp(path.c_str() + path.size() - 7, L".img.gz"))) p = PG_DISKIMG;
        if (is({L"pdf", L"doc", L"docx", L"odt", L"rtf", L"txt", L"md", L"html", L"htm", L"csv", L"tsv", L"json", L"xlsx", L"srt", L"vtt", L"ass"})) p = PG_DOCS;
        cp[p].files.add(path); showPage(p);
    }
}
static void buildAll() { for (int p = FIRST; p <= LAST; p++) build(p); }
}
