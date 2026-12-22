// WhiteHats Converter — archives, video, audio, images, disk images, documents and data.
#include "convert.h"
#include "diskimage.h"
#include "documents.h"
#include "textdata.h"

#define APP_NAME L"WhiteHats Converter"
#define APP_SHORT L"Converter"
#define APP_FOOTER L"The original is never changed."

enum { PG_ARC, PG_VIDEO, PG_AUDIO, PG_IMAGE, PG_DISKIMG, PG_DOCS, NPG };
#include "ui.h"
#include "files_ui.h"

enum { V_ADD = 100, V_DIR, V_DEL, V_CLR, V_LIST, V_FMT, V_RUN, V_STOP, V_PROG, V_LOG };
struct Kind { const wchar_t* title; const wchar_t* sub; const wchar_t* filter; std::vector<std::wstring> formats; };
static Kind KINDS[NPG] = {
    {L"Compressed files", L"Turns ZIP, 7z, RAR, TAR and GZ into another format, extracts them, or compresses files and folders.", L"Compressed files\0*.zip;*.7z;*.rar;*.tar;*.gz;*.tgz;*.bz2;*.xz;*.cab;*.iso\0All files\0*.*\0", {L"zip", L"7z", L"tar.gz", L"tar.xz", L"tar.bz2", L"tar", L"gz", L"folder"}},
    {L"Video", L"Changes the video format. To get only the sound, use the Audio page.", L"Videos\0*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.m4v;*.webm;*.3gp;*.ts;*.mpg;*.flv\0All files\0*.*\0", {L"mp4", L"wmv"}},
    {L"Audio", L"Converts audio and extracts the audio from videos.", L"Audio and video\0*.mp3;*.wav;*.m4a;*.wma;*.flac;*.aac;*.ogg;*.opus;*.mp4;*.mkv;*.avi;*.mov;*.wmv;*.webm\0All files\0*.*\0", {L"mp3", L"m4a", L"wav", L"flac", L"wma"}},
    {L"Images", L"Converts pictures. HEIC and WebP can be read when Windows has their codecs.", L"Images\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.ico\0All files\0*.*\0", {L"png", L"jpg", L"bmp", L"tif", L"gif", L"pdf"}},
    {L"Disk images", L"Converts IMG, VHD, VHDX and flat VMDK among themselves. Sectors are copied as they are: partitions and files are not changed.", L"Disk images\0*.img;*.raw;*.dd;*.bin;*.iso;*.vhd;*.vhdx;*.vmdk;*.img.gz\0All files\0*.*\0", {L"img", L"vhd", L"vhdx", L"vmdk", L"img.gz"}},
    {L"Documents and data", L"PDF, Word, text, web pages, spreadsheets, JSON and subtitles.", L"Documents and data\0*.pdf;*.doc;*.docx;*.odt;*.rtf;*.txt;*.md;*.html;*.htm;*.csv;*.tsv;*.json;*.xlsx;*.srt;*.vtt;*.jpg;*.png\0All files\0*.*\0", {L"pdf", L"docx", L"txt", L"html", L"csv", L"xlsx", L"json", L"doc", L"odt", L"rtf", L"srt", L"vtt"}},
};
struct CPage { PathList files; HWND fmt, prog, status, log; };
static CPage cp[NPG]; static bool vBusy = false, vClose = false; static Control vctl;

static void busy(bool b) {
    vBusy = b; for (int p = 0; p < NPG; p++) { for (int id : {V_ADD, V_DIR, V_DEL, V_CLR, V_RUN, V_FMT}) EnableWindow(ctl_(p, id), !b); EnableWindow(ctl_(p, V_STOP), b); }
    if (!b && vClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
static bool can_write(const cv::fsn::path& dir) {
    std::wstring probe = (dir / (L"~wh" + std::to_wstring(GetTickCount()) + L".tmp")).wstring();
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, 0); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true;
}
static void run(int p) {
    CPage& c = cp[p]; if (vBusy) return; if (c.files.items.empty()) { warn("Add the files or folders."); return; }
    auto paths = c.files.items; std::wstring format = KINDS[p].formats[std::max(0, cursel(c.fmt))];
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
    building = p; pg[p].title = KINDS[p].title; pg[p].sub = KINDS[p].sub; CPage& c = cp[p];
    c.files.list = mkList(V_LIST); lvInit(c.files.list, {{L"Path", 620}, {L"Type", 100}});
    mkBtn(L"Add files…", V_ADD); mkBtn(L"Add folder…", V_DIR); mkBtn(L"Remove", V_DEL); mkBtn(L"Clear list", V_CLR);
    HWND l = mkLbl(L"Convert to:"); c.fmt = mkCombo(V_FMT);
    std::vector<std::wstring>& f = KINDS[p].formats;
    if (p == PG_ARC && !cv::winrar().empty()) f.insert(f.end() - 1, L"rar");
    if (!cv::ffmpeg().empty()) { if (p == PG_VIDEO) for (auto x : {L"mkv", L"webm", L"avi", L"mov"}) f.push_back(x); if (p == PG_AUDIO) for (auto x : {L"ogg", L"opus"}) f.push_back(x); }
    for (auto& x : f) comboAdd(c.fmt, x == L"folder" ? "extract to a folder" : std::string(x.begin(), x.end())); SendMessage(c.fmt, CB_SETCURSEL, 0, 0);
    std::string hint = p == PG_ARC ? (cv::winrar().empty() ? "Creating RAR files needs WinRAR installed (RAR is a proprietary format)." : "")
        : p == PG_DOCS ? (cv::soffice().empty() && !cv::has_word() ? "PDF, DOC, ODT and RTF conversions with layout need LibreOffice (free) or Microsoft Word. Pictures to PDF and the other formats work without them." : "") : p == PG_DISKIMG ? "Changing the format does not make an ISO bootable from a USB drive, so ISO is not offered as an output." : (p == PG_VIDEO || p == PG_AUDIO) && cv::ffmpeg().empty() ? "Using the Windows codecs. Put ffmpeg.exe next to the program for more formats (MKV, WebM, OGG…)." : "";
    HWND note = mkLbl(W(hint).c_str(), cMUTED);
    mkBtn(L"Convert", V_RUN, 1); mkBtn(L"Stop", V_STOP); EnableWindow(ctl_(p, V_STOP), FALSE);
    c.prog = mk(PROGRESS_CLASSW, L"", 0, V_PROG); c.status = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX); c.log = mkInfo(V_LOG);
    pg[p].layout = [p, l, note](int w, int h) {
        pg[p].cards.clear(); CPage& c = cp[p]; int bottom = 290, top = h - bottom - 12;
        card(p, 24, 82, w - 48, top - 90, L"Files to convert", L"1"); card(p, 24, top, w - 48, bottom, L"Convert", L"2");
        at(c.files.list, 38, 120, w - 76, std::max(80, top - 176)); int by = top - 46;
        at(ctl_(p, V_ADD), 38, by, 160, 28); at(ctl_(p, V_DIR), 206, by, 150, 28); at(ctl_(p, V_DEL), 364, by, 100, 28); at(ctl_(p, V_CLR), 472, by, 90, 28);
        int y = top + 44; at(l, 38, y + 3, 120, 20); atc(c.fmt, 166, y, 200); y += 34; at(note, 38, y, w - 76, 36); y += 38;
        at(ctl_(p, V_RUN), 38, y, 200, 34); at(ctl_(p, V_STOP), 246, y, 80, 34); at(c.prog, 340, y + 9, w - 378, 16); y += 42; at(c.status, 38, y, w - 76, 20); at(c.log, 38, y + 24, w - 76, std::max(40, h - y - 50));
    };
    pg[p].cmd = [p](int id, int) {
        CPage& c = cp[p];
        if (id == V_ADD) for (auto& f : pickFiles(KINDS[p].filter)) c.files.add(f);
        else if (id == V_DIR) { std::string d = pickFolder(L"Folder"); if (d.empty()) return;
            if (p == PG_ARC) c.files.add(W(d)); else { std::error_code ec; for (auto& e : cv::fsn::directory_iterator(W(d), ec)) if (e.is_regular_file(ec)) c.files.add(e.path().wstring()); } }
        else if (id == V_DEL) c.files.removeSelected(); else if (id == V_CLR) c.files.clear(); else if (id == V_RUN) run(p); else if (id == V_STOP) vctl.cancel = true;
    };
}
// --convert <item>: from the right-click menu; only adds to the matching list
static void showPage(int i);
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

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"CONVERT", -1}, {L"Compressed files", PG_ARC}, {L"Video", PG_VIDEO}, {L"Audio", PG_AUDIO}, {L"Images", PG_IMAGE}, {L"Disk images", PG_DISKIMG}, {L"Documents and data", PG_DOCS}};
static const wchar_t* PAGE_NAMES[] = {L"archives", L"video", L"audio", L"images", L"diskimages", L"documents"};
static void appInit(HINSTANCE) {
    singleStart(L"WhiteHatsConverter.single"); for (int p = 0; p < NPG; p++) build(p);
    gOnArgs = takeArgs; gCanClose = [] { if (!vBusy) return true; vClose = true; vctl.cancel = true; return false; };
}
static void appStart() { takeArgs(argvW()); }
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { vctl.cancel = true; }
#include "ui_main.h"
