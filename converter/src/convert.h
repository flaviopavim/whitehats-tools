#pragma once
// Conversions, using only what Windows ships: bsdtar (tar.exe) for archives, Media Foundation for audio and video,
// WIC for images. If ffmpeg.exe is next to the program or on the PATH, it adds more media formats.
// The source is never changed and nothing is overwritten.
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wincodec.h>
#include <zlib.h>
#include <fstream>
#include "core.h"

namespace cv {

namespace fsn = std::filesystem;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
static void check(bool ok, const char* what) { if (!ok) throw Error(what); }
static std::wstring ext_of(const fsn::path& p) { std::wstring e = p.extension().wstring(); for (auto& c : e) c = towlower(c); return e.empty() ? e : e.substr(1); }

// "name.ext", "name (2).ext", ... in `dir`
static fsn::path free_name(const fsn::path& dir, const std::wstring& stem, const std::wstring& ext) {
    std::wstring dot = ext.empty() ? L"" : L"." + ext; fsn::path p = dir / (stem + dot); std::error_code ec;
    for (int n = 2; fsn::exists(p, ec); n++) p = dir / (stem + L" (" + std::to_wstring(n) + L")" + dot);
    return p;
}
static std::wstring stem_of(const fsn::path& src) {   // "a.tar.gz" -> "a"
    if (fsn::is_directory(src)) return src.filename().wstring();
    std::wstring s = src.stem().wstring(); if (s.size() > 4 && !_wcsicmp(s.c_str() + s.size() - 4, L".tar")) s.resize(s.size() - 4); return s;
}

// ---------------------------------------------------------------- external programs
static std::wstring quote(const std::wstring& a) {
    std::wstring q = L"\""; size_t slashes = 0;
    for (wchar_t c : a) { if (c == L'\\') slashes++; else { if (c == L'"') q.append(slashes + 1, L'\\'); slashes = 0; } q += c; }
    q.append(slashes, L'\\'); return q + L"\"";
}
static int run(const std::wstring& exe, const std::vector<std::wstring>& args, Control& ctl, std::string* output = nullptr) {
    std::wstring cmd = quote(exe); for (auto& a : args) cmd += L" " + quote(a);
    SECURITY_ATTRIBUTES sa{sizeof sa, 0, TRUE}; wchar_t tmp[MAX_PATH], log[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); GetTempFileNameW(tmp, L"whc", 0, log);
    HANDLE out = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, 0), in = CreateFileW(L"NUL", GENERIC_READ, 0, &sa, OPEN_EXISTING, 0, 0);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = in; si.hStdOutput = out; si.hStdError = out; PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, 0, &si, &pi); CloseHandle(out); CloseHandle(in);
    if (!ok) { DeleteFileW(log); throw Error("Could not start the conversion program."); }
    while (WaitForSingleObject(pi.hProcess, 150) == WAIT_TIMEOUT) if (ctl.cancel) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 5000); break; }
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (output) { std::ifstream f(fsn::path(log), std::ios::binary); output->assign(std::istreambuf_iterator<char>(f), {}); }
    DeleteFileW(log); if (ctl.cancel) throw Error("Cancelled."); return (int)code;
}
static std::wstring system_tar() { wchar_t s[MAX_PATH]; GetSystemDirectoryW(s, MAX_PATH); return std::wstring(s) + L"\\tar.exe"; }
static std::wstring winrar() {
    for (const wchar_t* v : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) { wchar_t b[MAX_PATH]; if (GetEnvironmentVariableW(v, b, MAX_PATH)) { std::wstring p = std::wstring(b) + L"\\WinRAR\\Rar.exe"; if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p; } }
    return L"";
}
static std::wstring ffmpeg() {   // full path only: never picked up from the current folder
    wchar_t me[MAX_PATH]; GetModuleFileNameW(0, me, MAX_PATH); fsn::path beside = fsn::path(me).parent_path() / L"ffmpeg.exe"; std::error_code ec; if (fsn::exists(beside, ec)) return beside.wstring();
    std::wstring path(32768, 0); path.resize(GetEnvironmentVariableW(L"PATH", path.data(), 32768)); size_t a = 0;
    while (a <= path.size()) { size_t e = path.find(L';', a); if (e == std::wstring::npos) e = path.size(); fsn::path d = path.substr(a, e - a); a = e + 1;
        if (d.is_absolute() && fsn::exists(d / L"ffmpeg.exe", ec)) return (d / L"ffmpeg.exe").wstring(); }
    return L"";
}

// A program installed while this one is running changes PATH in the registry, not here: read it again.
static void refresh_path() {
    std::wstring all(32768, 0); all.resize(GetEnvironmentVariableW(L"PATH", all.data(), 32768));
    auto more = [&](HKEY root, const wchar_t* key) { wchar_t b[32768]; DWORD n = sizeof b; if (RegGetValueW(root, key, L"Path", RRF_RT_REG_SZ, 0, b, &n) == ERROR_SUCCESS) all += std::wstring(L";") + b; };
    more(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"); more(HKEY_CURRENT_USER, L"Environment");
    wchar_t local[MAX_PATH]; if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) all += std::wstring(L";") + local + L"\\Microsoft\\WinGet\\Links";
    SetEnvironmentVariableW(L"PATH", all.c_str());
}

// ---------------------------------------------------------------- archives
static bool is_archive(const fsn::path& p) {
    std::wstring e = ext_of(p); for (const wchar_t* k : {L"zip", L"7z", L"rar", L"tar", L"gz", L"tgz", L"bz2", L"tbz2", L"xz", L"txz", L"zst", L"cab", L"iso"}) if (e == k) return true;
    return false;
}
static void gzip_copy(const fsn::path& from, const fsn::path& to, bool pack, Control& ctl) {
    std::vector<char> buf(1 << 18); std::error_code ec; u64 total = fsn::file_size(from, ec), done = 0;
    FILE* plain = _wfopen((pack ? from : to).c_str(), pack ? L"rb" : L"wb"); check(plain, "Could not open the file.");
    gzFile z = gzopen_w((pack ? to : from).c_str(), pack ? "wb6" : "rb"); if (!z) { fclose(plain); throw Error("Could not open the file."); }
    bool ok = true;
    for (;;) {
        if (ctl.cancel) { ok = false; break; }
        int n = pack ? (int)fread(buf.data(), 1, buf.size(), plain) : gzread(z, buf.data(), (unsigned)buf.size());
        if (n < 0) { ok = false; break; } if (!n) break;
        if (pack ? gzwrite(z, buf.data(), n) != n : (int)fwrite(buf.data(), 1, n, plain) != n) { ok = false; break; }
        done += n; if (pack) ctl.progress(done, total, "Compressing…");
    }
    if (!pack && gzdirect(z)) ok = false;   // not really gzip
    if (gzclose(z) != Z_OK) ok = false; if (fclose(plain)) ok = false;
    check(ok, "The conversion failed (damaged file or disk full?).");
}
// format: zip, 7z, tar, tar.gz, tar.xz, tar.bz2, gz (single file), rar (needs WinRAR), folder
static fsn::path convert_archive(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl) {
    std::error_code ec; check(fsn::exists(src, ec), "File not found.");
    bool isDir = fsn::is_directory(src), packed = !isDir && is_archive(src); std::wstring stem = stem_of(src), se = ext_of(src);
    check(!(format == L"folder" && !packed), "This is not a compressed file.");
    check(!(format == L"rar" && winrar().empty()), "Creating RAR files needs WinRAR installed (RAR is a proprietary format).");
    if (format == L"gz" && !isDir && !packed) { fsn::path out = free_name(outDir, src.filename().wstring(), L"gz"); try { gzip_copy(src, out, true, ctl); } catch (...) { fsn::remove(out, ec); throw; } return out; }
    fsn::path work = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), L"");
    check(fsn::create_directory(work, ec), "Could not create the temporary folder.");
    fsn::path out;
    try {
        fsn::path content = work;
        if (packed) {
            ctl.progress(0, 0, "Extracting…"); std::wstring name = src.filename().wstring(); for (auto& c : name) c = towlower(c);
            bool loneGz = se == L"gz" && !(name.size() > 7 && !name.compare(name.size() - 7, 7, L".tar.gz"));
            if (loneGz) gzip_copy(src, work / src.stem(), false, ctl);
            else check(run(system_tar(), {L"-xf", src.wstring(), L"-C", work.wstring()}, ctl) == 0, "Could not extract (damaged, password-protected or unsupported file).");
        }
        if (format == L"folder") { out = free_name(outDir, stem, L""); fsn::rename(work, out); return out; }
        std::vector<std::wstring> names; fsn::path base = content;
        if (packed) for (auto& e : fsn::directory_iterator(content)) names.push_back(e.path().filename().wstring());
        else { base = src.parent_path(); names.push_back(src.filename().wstring()); }
        check(!names.empty(), "The compressed file is empty.");
        std::wstring fmt = format == L"gz" ? L"tar.gz" : format; out = free_name(outDir, stem, fmt); ctl.progress(0, 0, "Compressing…");
        std::vector<std::wstring> args; std::wstring exe;
        if (fmt == L"rar") { exe = winrar(); args = {L"a", L"-r", L"-idq", L"-ep1", L"--", out.wstring()}; for (auto& n : names) args.push_back((base / n).wstring()); }
        else { exe = system_tar(); args = {L"-a", L"-cf", out.wstring(), L"-C", base.wstring(), L"--"}; for (auto& n : names) args.push_back(n); }
        check(run(exe, args, ctl) == 0, "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove_all(work, ec); if (!out.empty()) fsn::remove_all(out, ec); throw; }
    fsn::remove_all(work, ec); return out;
}

// ---------------------------------------------------------------- audio and video
template <class T> struct Ref { T* p = nullptr; Ref() {} Ref(const Ref&) = delete; ~Ref() { if (p) p->Release(); } T** operator&() { return &p; } T* operator->() const { return p; } operator T*() const { return p; } };
static void mf(HRESULT hr, const char* what) { if (FAILED(hr)) { char b[32]; snprintf(b, sizeof b, " (0x%08lX)", (unsigned long)hr); throw Error(std::string(what) + b); } }
struct Com { Com() { CoInitializeEx(0, COINIT_MULTITHREADED); MFStartup(MF_VERSION); } ~Com() { MFShutdown(); CoUninitialize(); } };

static bool audio_only(const std::wstring& f) { return f == L"mp3" || f == L"m4a" || f == L"wav" || f == L"wma" || f == L"flac" || f == L"ogg" || f == L"opus" || f == L"aac" || f == L"aiff" || f == L"ac3" || f == L"m4b" || f == L"mp2"; }
static bool needs_ffmpeg(const std::wstring& f) { return !(f == L"mp4" || f == L"wmv" || f == L"mp3" || f == L"m4a" || f == L"wav" || f == L"wma" || f == L"flac"); }

// ---- audio tracks of a video (a film may carry one per language)
struct AudioTrack { std::string lang, title; };   // lang is the three letter code of the file, empty when it has none
static std::string lang_key(std::string l) {   // one spelling per language: "fre" and "fra" are both French
    for (auto& c : l) c = (char)tolower((unsigned char)c);
    static const char* SAME[][2] = {{"fra", "fre"}, {"deu", "ger"}, {"zho", "chi"}, {"pt", "por"}, {"en", "eng"}, {"es", "spa"}, {"ja", "jpn"}};
    for (auto& s : SAME) if (l == s[0]) return s[1];
    return l == "und" ? "" : l;
}
// key used to choose a track: its language, or its position ("#2") when the file does not say the language
static std::string track_key(const AudioTrack& t, size_t i) { std::string l = lang_key(t.lang); return l.empty() ? "#" + std::to_string(i + 1) : l; }
// reads the "Stream #0:1[0x2](eng): Audio: ..." lines that FFmpeg prints about a file
static std::vector<AudioTrack> parse_tracks(const std::string& text) {
    std::vector<AudioTrack> v; bool inAudio = false; size_t a = 0;
    while (a < text.size()) {
        size_t e = text.find('\n', a); if (e == std::string::npos) e = text.size(); std::string line = text.substr(a, e - a); a = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t s = line.find_first_not_of(' '); if (s == std::string::npos) continue;
        if (!line.compare(s, 10, "Stream #0:")) {
            size_t k = line.find(": Audio:"); inAudio = k != std::string::npos; if (!inAudio) continue;
            AudioTrack t; if (k && line[k - 1] == ')') { size_t o = line.rfind('(', k - 1); if (o != std::string::npos) t.lang = line.substr(o + 1, k - o - 2); }
            v.push_back(t);
        } else if (inAudio && !line.compare(s, 5, "title")) { size_t c = line.find(": ", s); if (c != std::string::npos && v.back().title.empty()) v.back().title = line.substr(c + 2); }
        else if (!line.compare(s, 7, "Chapter") || !line.compare(s, 7, "Program")) inAudio = false;
    }
    return v;
}
static std::vector<AudioTrack> audio_tracks(const fsn::path& src, Control& ctl) {
    std::wstring ff = ffmpeg(); check(!ff.empty(), "That option needs FFmpeg (put ffmpeg.exe next to the program).");
    std::string out; run(ff, {L"-nostdin", L"-hide_banner", L"-i", src.wstring()}, ctl, &out);   // ends with an error: there is no output file
    return parse_tracks(out);
}

// Optional settings; zero/false means "keep what the source has" (or the automatic choice).
struct MediaOpts {
    u32 maxSide = 0;      // limit of the shorter side: 1080 = "1080p", also for portrait videos; never enlarges
    int quality = 0;      // video: 0 automatic, 1 high, 2 medium, 3 small file
    u32 maxFps = 0, audioKbps = 0, sampleRate = 0, channels = 0;
    bool noAudio = false, h265 = false, normalize = false;   // h265 and normalize need FFmpeg
    bool allTracks = false; std::vector<std::string> tracks;   // video: keep every audio track, or those with these track_key() values
    bool* noTrack = nullptr;   // set when a file has none of the chosen tracks and its main audio was kept instead
};
static bool lossless(const std::wstring& f) { return f == L"wav" || f == L"flac" || f == L"aiff"; }

// FFmpeg arguments for the settings, placed between the input and the output
static std::vector<std::wstring> media_args(const std::wstring& format, const MediaOpts& o) {
    std::vector<std::wstring> a;
    auto add = [&](const std::wstring& k, const std::wstring& v) { a.push_back(k); a.push_back(v); };
    if (format == L"gif") {   // animation: no sound, few frames and a palette made from the video itself
        std::wstring side = o.maxSide ? std::to_wstring(o.maxSide) : L"100000", fps = std::to_wstring(o.maxFps && o.maxFps < 12 ? o.maxFps : 12);
        add(L"-vf", L"fps=" + fps + L",scale=w='if(gt(iw,ih),-2,trunc(min(" + side + L",iw)/2)*2)':h='if(gt(iw,ih),trunc(min(" + side + L",ih)/2)*2,-2)',split[a][b];[a]palettegen[p];[b][p]paletteuse");
        a.push_back(L"-an"); add(L"-loop", L"0"); return a;
    }
    bool audio = audio_only(format), h264 = format == L"mp4" || format == L"mkv" || format == L"mov" || format == L"m4v" || format == L"ts" || format == L"flv" || format == L"3gp", h265 = h264 && o.h265;
    if (audio) a.push_back(L"-vn");
    else {
        if (h264) { add(L"-c:v", h265 ? L"libx265" : L"libx264"); add(L"-pix_fmt", L"yuv420p"); if (h265 && format != L"mkv" && format != L"ts") add(L"-tag:v", L"hvc1"); }
        if (format == L"3gp" || format == L"flv") add(L"-c:a", L"aac");   // their own defaults are old codecs that refuse most inputs
        if (format == L"mpg") { add(L"-c:v", L"mpeg2video"); add(L"-pix_fmt", L"yuv420p"); add(L"-c:a", L"mp2"); if (!o.quality) add(L"-q:v", L"3"); }
        std::wstring side = o.maxSide ? std::to_wstring(o.maxSide) : L"100000";
        add(L"-vf", L"scale=w='if(gt(iw,ih),-2,trunc(min(" + side + L",iw)/2)*2)':h='if(gt(iw,ih),trunc(min(" + side + L",ih)/2)*2,-2)'");
        if (o.maxFps) add(L"-fpsmax", std::to_wstring(o.maxFps));
        if (o.quality) {
            int i = o.quality - 1;
            if (h264) add(L"-crf", std::to_wstring((h265 ? std::vector<int>{23, 28, 32} : std::vector<int>{19, 24, 29})[i]));
            else if (format == L"webm") { add(L"-crf", std::to_wstring(std::vector<int>{24, 33, 40}[i])); add(L"-b:v", L"0"); }
            else add(L"-q:v", std::to_wstring((format == L"mpg" ? std::vector<int>{2, 5, 9} : std::vector<int>{3, 6, 10})[i]));
        }
        if (o.noAudio) a.push_back(L"-an");
    }
    if (audio || !o.noAudio) {
        if (o.audioKbps && !lossless(format)) add(L"-b:a", std::to_wstring(o.audioKbps) + L"k");
        if (format == L"opus") add(L"-ar", L"48000"); else if (o.sampleRate) add(L"-ar", std::to_wstring(o.sampleRate));
        if (o.channels) add(L"-ac", std::to_wstring(o.channels));
        if (format == L"flv" && !o.sampleRate && !o.normalize) add(L"-ar", L"44100");
        if (o.normalize) { add(L"-af", L"loudnorm"); if (!o.sampleRate && format != L"opus") add(L"-ar", L"48000"); }   // loudnorm raises the rate to 192 kHz
    }
    return a;
}

// encoder output type closest to the wanted rate, channels and bitrate
static void pick_audio(const GUID& sub, u32 rate, u32 ch, IMFMediaType** out, u32 kbps = 0) {
    Ref<IMFCollection> all; mf(MFTranscodeGetAudioOutputAvailableTypes(sub, MFT_ENUM_FLAG_ALL, 0, &all), "This Windows has no encoder for that format."); DWORD n = 0; all->GetElementCount(&n); long long best = -1;
    for (DWORD i = 0; i < n; i++) {
        Ref<IUnknown> u; all->GetElement(i, &u); Ref<IMFMediaType> t; if (FAILED(u->QueryInterface(IID_IMFMediaType, (void**)&t))) continue;
        u32 r = MFGetAttributeUINT32(t, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0), c = MFGetAttributeUINT32(t, MF_MT_AUDIO_NUM_CHANNELS, 0), bytes = MFGetAttributeUINT32(t, MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 0), bits = MFGetAttributeUINT32(t, MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (bits != 16 || MFGetAttributeUINT32(t, MF_MT_AAC_PAYLOAD_TYPE, 0)) continue;
        long long score = (r == rate ? 2000000000ll : r == 44100 ? 1000000000ll : 0) + (c == ch ? 500000000ll : 0) + (kbps ? std::max<long long>(0, 1000000 - std::llabs((long long)bytes - kbps * 125ll)) : bytes <= 24000 ? bytes : 0);
        if (score > best) { best = score; if (*out) (*out)->Release(); *out = t.p; t.p->AddRef(); }
    }
    check(*out, "This Windows has no encoder for that format.");
}
static void media_native(const fsn::path& src, const fsn::path& out, const std::wstring& format, Control& ctl, const MediaOpts& o = {}) {
    Ref<IMFAttributes> at; mf(MFCreateAttributes(&at, 2), "Media Foundation is not available."); at->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE); at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    Ref<IMFSourceReader> rd; mf(MFCreateSourceReaderFromURL(src.c_str(), at, &rd), "Windows cannot read this file (install FFmpeg for more formats).");
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    int ai = -1, vi = -1;
    for (DWORD i = 0; i < 32; i++) { Ref<IMFMediaType> t; if (FAILED(rd->GetNativeMediaType(i, 0, &t))) continue; GUID m{}; t->GetGUID(MF_MT_MAJOR_TYPE, &m);
        if (m == MFMediaType_Audio && ai < 0) ai = (int)i; else if (m == MFMediaType_Video && vi < 0 && !audio_only(format)) vi = (int)i; }
    check(audio_only(format) ? ai >= 0 : vi >= 0, audio_only(format) ? "This file has no audio." : "This file has no video.");
    if (o.noAudio && !audio_only(format)) ai = -1;
    LONGLONG frameStep = 0, nextFrame = 0;
    Ref<IMFSinkWriter> wr; mf(MFCreateSinkWriterFromURL(out.c_str(), 0, at, &wr), "Could not create the output file.");
    DWORD wa = 0, wv = 0;
    if (vi >= 0) {
        rd->SetStreamSelection(vi, TRUE); Ref<IMFMediaType> nat; mf(rd->GetNativeMediaType(vi, 0, &nat), "Could not read the video.");
        u32 w = 0, h = 0, fn = 30, fd = 1; mf(MFGetAttributeSize(nat, MF_MT_FRAME_SIZE, &w, &h), "Could not read the video."); MFGetAttributeRatio(nat, MF_MT_FRAME_RATE, &fn, &fd); if (!fn || !fd) { fn = 30; fd = 1; }
        if (o.maxSide && std::min(w, h) > o.maxSide) { u32 m = std::min(w, h); w = (u32)(((u64)w * o.maxSide + m / 2) / m); h = (u32)(((u64)h * o.maxSide + m / 2) / m); }
        w &= ~1u; h &= ~1u;
        if (o.maxFps && fn > (u64)o.maxFps * fd) { fn = o.maxFps; fd = 1; frameStep = 10000000 / o.maxFps; }
        u32 rate = (u32)std::min<u64>(40000000, std::max<u64>(500000, (u64)w * h * fn / fd / 8));
        if (o.quality) rate = (u32)((u64)rate * (o.quality == 1 ? 150 : o.quality == 2 ? 75 : 45) / 100);
        auto make = [&](const GUID& sub, IMFMediaType** t) { MFCreateMediaType(t); (*t)->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); (*t)->SetGUID(MF_MT_SUBTYPE, sub); MFSetAttributeSize(*t, MF_MT_FRAME_SIZE, w, h); MFSetAttributeRatio(*t, MF_MT_FRAME_RATE, fn, fd); MFSetAttributeRatio(*t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1); (*t)->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); };
        Ref<IMFMediaType> ot; make(format == L"wmv" ? MFVideoFormat_WMV3 : MFVideoFormat_H264, &ot); ot->SetUINT32(MF_MT_AVG_BITRATE, rate); u32 rot = MFGetAttributeUINT32(nat, MF_MT_VIDEO_ROTATION, 0); if (rot) ot->SetUINT32(MF_MT_VIDEO_ROTATION, rot);
        mf(wr->AddStream(ot, &wv), "This Windows cannot encode that video.");
        Ref<IMFMediaType> it; make(MFVideoFormat_NV12, &it); mf(rd->SetCurrentMediaType(vi, 0, it), "Windows cannot decode this video.");
        Ref<IMFMediaType> cur; mf(rd->GetCurrentMediaType(vi, &cur), "Could not read the video."); mf(wr->SetInputMediaType(wv, cur, 0), "This Windows cannot encode that video.");
    }
    if (ai >= 0) {
        rd->SetStreamSelection(ai, TRUE); Ref<IMFMediaType> nat; mf(rd->GetNativeMediaType(ai, 0, &nat), "Could not read the audio.");
        u32 rate = MFGetAttributeUINT32(nat, MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100), ch = MFGetAttributeUINT32(nat, MF_MT_AUDIO_NUM_CHANNELS, 2); ch = ch > 1 ? 2 : 1;
        if (o.sampleRate) rate = o.sampleRate; if (o.channels) ch = o.channels;
        bool pcm = format == L"wav"; Ref<IMFMediaType> ot;
        if (!pcm) { if (rate != 48000) rate = 44100; GUID sub = format == L"mp3" ? MFAudioFormat_MP3 : format == L"wma" || format == L"wmv" ? MFAudioFormat_WMAudioV8 : format == L"flac" ? MFAudioFormat_FLAC : MFAudioFormat_AAC; pick_audio(sub, rate, ch, &ot, o.audioKbps); rate = MFGetAttributeUINT32(ot, MF_MT_AUDIO_SAMPLES_PER_SECOND, rate); ch = MFGetAttributeUINT32(ot, MF_MT_AUDIO_NUM_CHANNELS, ch); }
        Ref<IMFMediaType> it; MFCreateMediaType(&it); it->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); it->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM); it->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); it->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate); it->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, ch); it->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, ch * 2); it->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * ch * 2);
        mf(rd->SetCurrentMediaType(ai, 0, it), "Windows cannot decode this audio."); Ref<IMFMediaType> cur; mf(rd->GetCurrentMediaType(ai, &cur), "Could not read the audio.");
        mf(wr->AddStream(pcm ? cur.p : ot.p, &wa), "This Windows cannot encode that audio."); mf(wr->SetInputMediaType(wa, cur, 0), "This Windows cannot encode that audio.");
    }
    PROPVARIANT pv; PropVariantInit(&pv); u64 total = SUCCEEDED(rd->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &pv)) ? pv.uhVal.QuadPart : 0; PropVariantClear(&pv);
    mf(wr->BeginWriting(), "Could not start the conversion.");
    int open = (ai >= 0) + (vi >= 0); u64 count = 0;
    while (open) {
        check(!ctl.cancel, "Cancelled."); DWORD idx = 0, flags = 0; LONGLONG ts = 0; Ref<IMFSample> s;
        mf(rd->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &idx, &flags, &ts, &s), "The conversion failed (damaged file?).");
        check(!(flags & MF_SOURCE_READERF_ERROR), "The conversion failed (damaged file?).");
        if (s && frameStep && (int)idx == vi) { if (ts + frameStep / 4 < nextFrame) s->Release(), s.p = nullptr; else { nextFrame = std::max(nextFrame + frameStep, ts + frameStep / 2); s->SetSampleDuration(frameStep); } }   // drop frames above the FPS limit
        if (s) mf(wr->WriteSample((int)idx == vi ? wv : wa, s), "The conversion failed (damaged file or disk full?).");
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { rd->SetStreamSelection(idx, FALSE); wr->NotifyEndOfSegment((int)idx == vi ? wv : wa); open--; }
        if (++count % 64 == 0) ctl.progress(ts, total, "Converting…");
    }
    mf(wr->Finalize(), "The conversion failed (damaged file or disk full?).");
}
// -map arguments for the chosen audio tracks; empty keeps FFmpeg's own choice (one video, one audio)
static std::vector<std::wstring> map_args(const std::wstring& format, const MediaOpts& o, const std::vector<AudioTrack>& found) {
    std::vector<std::wstring> a, audio;
    if (o.allTracks) audio = {L"0:a?"};
    else for (size_t i = 0; i < found.size(); i++) for (auto& k : o.tracks) if (track_key(found[i], i) == k) { audio.push_back(L"0:a:" + std::to_wstring(i)); break; }
    if (audio.empty()) return a;
    auto add = [&](const std::wstring& k, const std::wstring& v) { a.push_back(k); a.push_back(v); };
    add(L"-map", L"0:V:0");
    for (auto& x : audio) add(L"-map", x);
    if (format == L"mkv") add(L"-map", L"0:s:0?");   // the subtitle FFmpeg would have kept by itself
    if (!o.allTracks) { add(L"-disposition:a", L"0"); add(L"-disposition:a:0", L"default"); }
    return a;
}
static fsn::path convert_media(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl, const MediaOpts& o = {}, const std::wstring& stem = L"") {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found.");
    std::wstring ff = ffmpeg(); check(!needs_ffmpeg(format) || !ff.empty(), "That format needs FFmpeg (put ffmpeg.exe next to the program).");
    bool pick = !audio_only(format) && format != L"gif" && !o.noAudio && (o.allTracks || !o.tracks.empty());
    check(!ff.empty() || (!o.h265 && !o.normalize && !pick), "That option needs FFmpeg (put ffmpeg.exe next to the program).");
    fsn::path out = free_name(outDir, stem.empty() ? src.stem().wstring() : stem, format);
    try {
        if (!ff.empty()) {
            std::vector<std::wstring> a = {L"-nostdin", L"-n", L"-loglevel", L"error", L"-i", src.wstring()};
            if (pick) {
                auto m = map_args(format, o, o.allTracks ? std::vector<AudioTrack>{} : audio_tracks(src, ctl));
                if (m.empty() && o.noTrack) *o.noTrack = true;
                a.insert(a.end(), m.begin(), m.end());
            }
            for (auto& x : media_args(format, o)) a.push_back(x); a.push_back(out.wstring());
            ctl.progress(0, 0, "Converting…"); check(run(ff, a, ctl) == 0, "The conversion failed (damaged file or unsupported format).");
        } else { Com com; media_native(src, out, format, ctl, o); }
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

// ---------------------------------------------------------------- images
// Windows icon with the usual sizes, each stored as a PNG; the proportion of the picture is kept
static void write_ico(IWICImagingFactory* f, IWICBitmapSource* src, const fsn::path& out) {
    UINT w = 0, h = 0; src->GetSize(&w, &h); check(w && h, "Windows cannot read this image.");
    Ref<IWICFormatConverter> bgra; mf(f->CreateFormatConverter(&bgra), "Windows imaging is not available.");
    mf(bgra->Initialize(src, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom), "Windows cannot read this image.");
    struct Entry { UINT w, h; std::string png; }; std::vector<Entry> all; std::error_code ec;
    fsn::path tmp = out; tmp += L".tmp";
    for (UINT size : {16u, 32u, 48u, 256u}) {
        UINT big = std::max(w, h), ew = std::max(1u, (UINT)((u64)w * size / big)), eh = std::max(1u, (UINT)((u64)h * size / big));
        Ref<IWICBitmapScaler> sc; mf(f->CreateBitmapScaler(&sc), "Windows imaging is not available."); mf(sc->Initialize(bgra, ew, eh, WICBitmapInterpolationModeFant), "The conversion failed (damaged file or disk full?).");
        {
            Ref<IWICStream> st; f->CreateStream(&st); mf(st->InitializeFromFilename(tmp.c_str(), GENERIC_WRITE), "Could not create the output file.");
            Ref<IWICBitmapEncoder> enc; mf(f->CreateEncoder(GUID_ContainerFormatPng, 0, &enc), "This Windows cannot write that format."); mf(enc->Initialize(st, WICBitmapEncoderNoCache), "Could not create the output file.");
            Ref<IWICBitmapFrameEncode> fe; mf(enc->CreateNewFrame(&fe, 0), "Could not create the output file."); mf(fe->Initialize(0), "Could not create the output file."); fe->SetSize(ew, eh);
            mf(fe->WriteSource(sc, 0), "The conversion failed (damaged file or disk full?)."); mf(fe->Commit(), "The conversion failed (damaged file or disk full?)."); mf(enc->Commit(), "The conversion failed (damaged file or disk full?).");
        }
        std::ifstream in(tmp, std::ios::binary); all.push_back({ew, eh, std::string(std::istreambuf_iterator<char>(in), {})}); in.close(); fsn::remove(tmp, ec);
    }
    std::string ico; auto put = [&](u32 v, int bytes) { for (int i = 0; i < bytes; i++) ico += (char)(v >> (8 * i)); };
    put(0, 2); put(1, 2); put((u32)all.size(), 2); u32 at = 6 + 16 * (u32)all.size();
    for (auto& e : all) { put(e.w % 256, 1); put(e.h % 256, 1); put(0, 2); put(1, 2); put(32, 2); put((u32)e.png.size(), 4); put(at, 4); at += (u32)e.png.size(); }
    for (auto& e : all) ico += e.png;
    std::ofstream o(out, std::ios::binary); check((bool)o.write(ico.data(), (std::streamsize)ico.size()), "The conversion failed (damaged file or disk full?).");
}
// one picture through FFmpeg: formats Windows cannot write (or read) by itself
static void ffmpeg_image(const fsn::path& src, const fsn::path& out) {
    std::wstring ff = ffmpeg(); check(!ff.empty(), "That format needs FFmpeg (put ffmpeg.exe next to the program)."); Control c;
    check(run(ff, {L"-nostdin", L"-n", L"-loglevel", L"error", L"-i", src.wstring(), L"-frames:v", L"1", L"-update", L"1", out.wstring()}, c) == 0, "Windows cannot read this image.");
}
static fsn::path convert_image(const fsn::path& src, const std::wstring& format, const fsn::path& outDir) {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found.");
    const GUID* kind = format == L"png" ? &GUID_ContainerFormatPng : format == L"jpg" ? &GUID_ContainerFormatJpeg : format == L"bmp" ? &GUID_ContainerFormatBmp : format == L"tif" ? &GUID_ContainerFormatTiff : format == L"gif" ? &GUID_ContainerFormatGif : nullptr;
    check(kind || format == L"ico" || format == L"webp" || format == L"tga", "Unknown format.");
    if (format == L"webp" || format == L"tga") {
        fsn::path made = free_name(outDir, src.stem().wstring(), format);
        try { ffmpeg_image(src, made); } catch (...) { fsn::remove(made, ec); throw; }
        return made;
    }
    Com com; fsn::path out = free_name(outDir, src.stem().wstring(), format);
    try {
        Ref<IWICImagingFactory> f; mf(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f), "Windows imaging is not available.");
        Ref<IWICBitmapDecoder> dec;
        if (FAILED(f->CreateDecoderFromFilename(src.c_str(), 0, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) {
            check(!ffmpeg().empty(), "Windows cannot read this image.");
            if (format != L"ico") { ffmpeg_image(src, out); return out; }
            fsn::path png = out; png += L".png";
            try { ffmpeg_image(src, png); fsn::path made = convert_image(png, format, outDir); fsn::remove(png, ec); return made; } catch (...) { fsn::remove(png, ec); throw; }
        }
        Ref<IWICBitmapFrameDecode> fr; mf(dec->GetFrame(0, &fr), "Windows cannot read this image.");
        if (format == L"ico") { write_ico(f, fr, out); return out; }
        Ref<IWICStream> st; f->CreateStream(&st); mf(st->InitializeFromFilename(out.c_str(), GENERIC_WRITE), "Could not create the output file.");
        Ref<IWICBitmapEncoder> enc; mf(f->CreateEncoder(*kind, 0, &enc), "This Windows cannot write that format."); mf(enc->Initialize(st, WICBitmapEncoderNoCache), "Could not create the output file.");
        Ref<IWICBitmapFrameEncode> fe; mf(enc->CreateNewFrame(&fe, 0), "Could not create the output file."); mf(fe->Initialize(0), "Could not create the output file.");
        UINT w = 0, h = 0; fr->GetSize(&w, &h); fe->SetSize(w, h);
        mf(fe->WriteSource(fr, 0), "The conversion failed (damaged file or disk full?)."); mf(fe->Commit(), "The conversion failed (damaged file or disk full?)."); mf(enc->Commit(), "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

}  // namespace cv
