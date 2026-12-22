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

static bool audio_only(const std::wstring& f) { return f == L"mp3" || f == L"m4a" || f == L"wav" || f == L"wma" || f == L"flac" || f == L"ogg" || f == L"opus"; }
static bool needs_ffmpeg(const std::wstring& f) { return !(f == L"mp4" || f == L"wmv" || f == L"mp3" || f == L"m4a" || f == L"wav" || f == L"wma" || f == L"flac"); }

// encoder output type closest to the source rate and channels
static void pick_audio(const GUID& sub, u32 rate, u32 ch, IMFMediaType** out) {
    Ref<IMFCollection> all; mf(MFTranscodeGetAudioOutputAvailableTypes(sub, MFT_ENUM_FLAG_ALL, 0, &all), "This Windows has no encoder for that format."); DWORD n = 0; all->GetElementCount(&n); long long best = -1;
    for (DWORD i = 0; i < n; i++) {
        Ref<IUnknown> u; all->GetElement(i, &u); Ref<IMFMediaType> t; if (FAILED(u->QueryInterface(IID_IMFMediaType, (void**)&t))) continue;
        u32 r = MFGetAttributeUINT32(t, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0), c = MFGetAttributeUINT32(t, MF_MT_AUDIO_NUM_CHANNELS, 0), bytes = MFGetAttributeUINT32(t, MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 0), bits = MFGetAttributeUINT32(t, MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (bits != 16 || MFGetAttributeUINT32(t, MF_MT_AAC_PAYLOAD_TYPE, 0)) continue;
        long long score = (r == rate ? 2000000000ll : r == 44100 ? 1000000000ll : 0) + (c == ch ? 500000000ll : 0) + (bytes <= 24000 ? bytes : 0);
        if (score > best) { best = score; if (*out) (*out)->Release(); *out = t.p; t.p->AddRef(); }
    }
    check(*out, "This Windows has no encoder for that format.");
}
static void media_native(const fsn::path& src, const fsn::path& out, const std::wstring& format, Control& ctl) {
    Ref<IMFAttributes> at; mf(MFCreateAttributes(&at, 2), "Media Foundation is not available."); at->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE); at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    Ref<IMFSourceReader> rd; mf(MFCreateSourceReaderFromURL(src.c_str(), at, &rd), "Windows cannot read this file (install FFmpeg for more formats).");
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    int ai = -1, vi = -1;
    for (DWORD i = 0; i < 32; i++) { Ref<IMFMediaType> t; if (FAILED(rd->GetNativeMediaType(i, 0, &t))) continue; GUID m{}; t->GetGUID(MF_MT_MAJOR_TYPE, &m);
        if (m == MFMediaType_Audio && ai < 0) ai = (int)i; else if (m == MFMediaType_Video && vi < 0 && !audio_only(format)) vi = (int)i; }
    check(audio_only(format) ? ai >= 0 : vi >= 0, audio_only(format) ? "This file has no audio." : "This file has no video.");
    Ref<IMFSinkWriter> wr; mf(MFCreateSinkWriterFromURL(out.c_str(), 0, at, &wr), "Could not create the output file.");
    DWORD wa = 0, wv = 0;
    if (vi >= 0) {
        rd->SetStreamSelection(vi, TRUE); Ref<IMFMediaType> nat; mf(rd->GetNativeMediaType(vi, 0, &nat), "Could not read the video.");
        u32 w = 0, h = 0, fn = 30, fd = 1; mf(MFGetAttributeSize(nat, MF_MT_FRAME_SIZE, &w, &h), "Could not read the video."); MFGetAttributeRatio(nat, MF_MT_FRAME_RATE, &fn, &fd); if (!fn || !fd) { fn = 30; fd = 1; } w &= ~1u; h &= ~1u;
        u32 rate = (u32)std::min<u64>(40000000, std::max<u64>(500000, (u64)w * h * fn / fd / 8));
        auto make = [&](const GUID& sub, IMFMediaType** t) { MFCreateMediaType(t); (*t)->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); (*t)->SetGUID(MF_MT_SUBTYPE, sub); MFSetAttributeSize(*t, MF_MT_FRAME_SIZE, w, h); MFSetAttributeRatio(*t, MF_MT_FRAME_RATE, fn, fd); MFSetAttributeRatio(*t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1); (*t)->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); };
        Ref<IMFMediaType> ot; make(format == L"wmv" ? MFVideoFormat_WMV3 : MFVideoFormat_H264, &ot); ot->SetUINT32(MF_MT_AVG_BITRATE, rate); u32 rot = MFGetAttributeUINT32(nat, MF_MT_VIDEO_ROTATION, 0); if (rot) ot->SetUINT32(MF_MT_VIDEO_ROTATION, rot);
        mf(wr->AddStream(ot, &wv), "This Windows cannot encode that video.");
        Ref<IMFMediaType> it; make(MFVideoFormat_NV12, &it); mf(rd->SetCurrentMediaType(vi, 0, it), "Windows cannot decode this video.");
        Ref<IMFMediaType> cur; mf(rd->GetCurrentMediaType(vi, &cur), "Could not read the video."); mf(wr->SetInputMediaType(wv, cur, 0), "This Windows cannot encode that video.");
    }
    if (ai >= 0) {
        rd->SetStreamSelection(ai, TRUE); Ref<IMFMediaType> nat; mf(rd->GetNativeMediaType(ai, 0, &nat), "Could not read the audio.");
        u32 rate = MFGetAttributeUINT32(nat, MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100), ch = MFGetAttributeUINT32(nat, MF_MT_AUDIO_NUM_CHANNELS, 2); ch = ch > 1 ? 2 : 1;
        bool pcm = format == L"wav"; Ref<IMFMediaType> ot;
        if (!pcm) { if (rate != 48000) rate = 44100; GUID sub = format == L"mp3" ? MFAudioFormat_MP3 : format == L"wma" || format == L"wmv" ? MFAudioFormat_WMAudioV8 : format == L"flac" ? MFAudioFormat_FLAC : MFAudioFormat_AAC; pick_audio(sub, rate, ch, &ot); rate = MFGetAttributeUINT32(ot, MF_MT_AUDIO_SAMPLES_PER_SECOND, rate); ch = MFGetAttributeUINT32(ot, MF_MT_AUDIO_NUM_CHANNELS, ch); }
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
        if (s) mf(wr->WriteSample((int)idx == vi ? wv : wa, s), "The conversion failed (damaged file or disk full?).");
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { rd->SetStreamSelection(idx, FALSE); wr->NotifyEndOfSegment((int)idx == vi ? wv : wa); open--; }
        if (++count % 64 == 0) ctl.progress(ts, total, "Converting…");
    }
    mf(wr->Finalize(), "The conversion failed (damaged file or disk full?).");
}
static fsn::path convert_media(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl) {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found.");
    std::wstring ff = ffmpeg(); check(!needs_ffmpeg(format) || !ff.empty(), "That format needs FFmpeg (put ffmpeg.exe next to the program).");
    fsn::path out = free_name(outDir, src.stem().wstring(), format);
    try {
        if (!ff.empty()) {
            std::vector<std::wstring> a = {L"-nostdin", L"-n", L"-loglevel", L"error", L"-i", src.wstring()}; if (audio_only(format)) a.push_back(L"-vn"); a.push_back(out.wstring());
            ctl.progress(0, 0, "Converting…"); check(run(ff, a, ctl) == 0, "The conversion failed (damaged file or unsupported format).");
        } else { Com com; media_native(src, out, format, ctl); }
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

// ---------------------------------------------------------------- images
static fsn::path convert_image(const fsn::path& src, const std::wstring& format, const fsn::path& outDir) {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found.");
    const GUID* kind = format == L"png" ? &GUID_ContainerFormatPng : format == L"jpg" ? &GUID_ContainerFormatJpeg : format == L"bmp" ? &GUID_ContainerFormatBmp : format == L"tif" ? &GUID_ContainerFormatTiff : format == L"gif" ? &GUID_ContainerFormatGif : nullptr;
    check(kind, "Unknown format.");
    Com com; fsn::path out = free_name(outDir, src.stem().wstring(), format);
    try {
        Ref<IWICImagingFactory> f; mf(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f), "Windows imaging is not available.");
        Ref<IWICBitmapDecoder> dec; mf(f->CreateDecoderFromFilename(src.c_str(), 0, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec), "Windows cannot read this image.");
        Ref<IWICBitmapFrameDecode> fr; mf(dec->GetFrame(0, &fr), "Windows cannot read this image.");
        Ref<IWICStream> st; f->CreateStream(&st); mf(st->InitializeFromFilename(out.c_str(), GENERIC_WRITE), "Could not create the output file.");
        Ref<IWICBitmapEncoder> enc; mf(f->CreateEncoder(*kind, 0, &enc), "This Windows cannot write that format."); mf(enc->Initialize(st, WICBitmapEncoderNoCache), "Could not create the output file.");
        Ref<IWICBitmapFrameEncode> fe; mf(enc->CreateNewFrame(&fe, 0), "Could not create the output file."); mf(fe->Initialize(0), "Could not create the output file.");
        UINT w = 0, h = 0; fr->GetSize(&w, &h); fe->SetSize(w, h);
        mf(fe->WriteSource(fr, 0), "The conversion failed (damaged file or disk full?)."); mf(fe->Commit(), "The conversion failed (damaged file or disk full?)."); mf(enc->Commit(), "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

}  // namespace cv
