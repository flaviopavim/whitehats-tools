#pragma once
// Optical and old removable media: CD, DVD, Blu-ray (data and audio), floppy, Zip etc.
// Sector by sector rescue, ddrescue style (several passes, retries, a map that allows STOPPING and RESUMING later),
// audio CD track extraction to WAV. Only READS the media. Does not break copy protection (CSS/AACS): protected discs stay unreadable.
#include "imaging.h"
#include "disk.h"

namespace oc {

struct Drive { char letter = 0; std::string kind, name, label, fs, media; u64 size = 0; u32 sector = 2048; bool ready = false, audio = false; std::string text() const { std::string s = std::string(1, letter) + ": · " + kind; if (!name.empty()) s += " · " + name; if (!ready) return s + " · no media"; if (!media.empty()) s += " · " + media; if (!label.empty()) s += " · “" + label + "”"; if (audio) s += " · audio CD"; else if (size) s += " · " + fmt_size(size); return s; } };

static const DWORD IOCTL_TOC = CTL_CODE(2, 0x0000, METHOD_BUFFERED, FILE_READ_ACCESS), IOCTL_RAW = CTL_CODE(2, 0x000F, METHOD_OUT_DIRECT, FILE_READ_ACCESS), IOCTL_CONFIG = CTL_CODE(2, 0x0016, METHOD_BUFFERED, FILE_READ_ACCESS);
static std::string profile_name(int p) {
    switch (p) { case 0x08: return "CD-ROM"; case 0x09: return "CD-R"; case 0x0A: return "CD-RW"; case 0x10: return "DVD-ROM"; case 0x11: return "DVD-R"; case 0x12: return "DVD-RAM"; case 0x13: case 0x14: return "DVD-RW"; case 0x15: case 0x16: return "DVD-R DL"; case 0x1A: return "DVD+RW"; case 0x1B: return "DVD+R"; case 0x2A: return "DVD+RW DL"; case 0x2B: return "DVD+R DL";
    case 0x40: return "BD-ROM"; case 0x41: case 0x42: return "BD-R"; case 0x43: return "BD-RE"; case 0x50: return "HD DVD-ROM"; case 0x51: return "HD DVD-R"; } return ""; }
static std::string guess_media(u64 size) { if (!size) return ""; if (size <= 900ull * MB) return "CD"; if (size <= 9ull * 1024 * MB) return "DVD"; return "Blu-ray"; }
struct Track { int no; bool audio; u64 start, sectors; };
static std::vector<Track> read_toc(char letter, std::string& err) {
    std::vector<Track> out; std::wstring dv = L"\\\\.\\"; dv += (wchar_t)toupper(letter); dv += L":"; HANDLE h = CreateFileW(dv.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "Access denied — run as administrator." : "Could not open the drive."; return out; }
    alignas(8) u8 toc[804] = {}; DWORD r; if (!DeviceIoControl(h, IOCTL_TOC, 0, 0, toc, sizeof toc, &r, 0)) { err = "Could not read the disc's table of contents (TOC): is there a CD in the drive?"; CloseHandle(h); return out; } CloseHandle(h);
    int first = toc[2], last = toc[3], n = (R16(toc) >> 8 | (R16(toc) & 0xFF) << 8) - 2; n /= 8; auto lba = [&](const u8* t) { return (u64)((t[5] * 60 + t[6]) * 75 + t[7]) - 150; };
    for (int i = 0; i < n && i < 100; i++) { const u8* t = toc + 4 + 8 * i; int no = t[2]; if (no == 0xAA || no < first || no > last) continue; u64 st = lba(t), en = st; for (int k = 0; k < n; k++) { const u8* u = toc + 4 + 8 * k; if (u[2] == no + 1 || (no == last && u[2] == 0xAA)) en = lba(u); } out.push_back({no, (t[1] & 4) == 0, st, en > st ? en - st : 0}); }
    return out;
}
static std::vector<Drive> list_drives() {
    std::vector<Drive> out; DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) {
        wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveTypeW(root); if (t != DRIVE_CDROM && t != DRIVE_REMOVABLE) continue;
        Drive d; d.letter = (char)('A' + i); d.kind = t == DRIVE_CDROM ? "CD/DVD/Blu-ray" : (i < 2 ? "Floppy" : "Removable");
        wchar_t lab[64] = {}, fs[32] = {}; DWORD ser, ml, fl; if (GetVolumeInformationW(root, lab, 64, &ser, &ml, &fl, fs, 32)) { d.ready = true; d.label = utf8((const char16_t*)lab, wcslen(lab)); d.fs = utf8((const char16_t*)fs, wcslen(fs)); if (d.fs == "CDFS" && d.label.empty()) d.label = ""; }
        wchar_t dv[] = {L'\\', L'\\', L'.', L'\\', (wchar_t)(L'A' + i), L':', 0}; HANDLE h = CreateFileW(dv, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h != INVALID_HANDLE_VALUE) { DWORD r; STORAGE_PROPERTY_QUERY q{}; q.PropertyId = StorageDeviceProperty; q.QueryType = PropertyStandardQuery; alignas(8) u8 buf[1024];
            if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &r, 0)) { auto* dd = (STORAGE_DEVICE_DESCRIPTOR*)buf; auto str = [&](DWORD o) { return o && o < sizeof buf ? trim_s((const char*)buf + o) : std::string(); }; d.name = trim_s(str(dd->VendorIdOffset) + " " + str(dd->ProductIdOffset)); }
            GET_LENGTH_INFORMATION li; if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &r, 0)) d.size = li.Length.QuadPart; alignas(8) u8 gb[256]; if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, 0, 0, gb, sizeof gb, &r, 0)) { auto* g = (DISK_GEOMETRY_EX*)gb; if (g->Geometry.BytesPerSector) d.sector = g->Geometry.BytesPerSector; if (!d.size) d.size = g->DiskSize.QuadPart; d.ready = d.ready || d.size > 0; }
            if (t == DRIVE_CDROM) { struct { u32 feature, req; u64 res[2]; } in{0, 1, {0, 0}}; alignas(8) u8 o[64] = {}; if (DeviceIoControl(h, IOCTL_CONFIG, &in, sizeof in, o, sizeof o, &r, 0) && r >= 8) d.media = profile_name(o[6] << 8 | o[7]); if (d.media.empty()) d.media = guess_media(d.size); d.sector = 2048; }
            CloseHandle(h); }
        if (t == DRIVE_CDROM && d.ready) { std::string e; auto toc = read_toc(d.letter, e); bool a = false, dat = false; for (auto& k : toc) (k.audio ? a : dat) = true; d.audio = a && !dat; if (d.audio) d.size = 0; }
        out.push_back(d);
    }
    return out;
}

// ================================================================== resgate setor a setor
struct Opts { u32 chunkSectors = 64, retries = 3; bool skipBad = true; };
struct Result { bool ok = false, cancelled = false, complete = false; std::string err, sha256; u64 total = 0, good = 0, bad = 0, pending = 0; std::vector<std::pair<u64, u64>> badRanges; };
enum : u8 { ST_NEW = 0, ST_OK = 1, ST_FAIL = 2, ST_BAD = 3, ST_SKIP = 4 };

static std::string map_path(const std::string& out) { return out + ".mapa"; }
static void save_map(const std::string& path, const std::vector<u8>& st, u64 size, u32 sec) {
    FILE* f = _wfopen(wide(path).c_str(), L"w"); if (!f) return; fprintf(f, "WHDR-MAP 1 %llu %u\n", (unsigned long long)size, sec); size_t i = 0; while (i < st.size()) { size_t j = i; while (j < st.size() && st[j] == st[i]) j++; fprintf(f, "%llu %llu %d\n", (unsigned long long)i * sec, (unsigned long long)(j - i) * sec, (int)st[i]); i = j; } fclose(f);
}
static bool load_map(const std::string& path, std::vector<u8>& st, u64 size, u32 sec) {
    FILE* f = _wfopen(wide(path).c_str(), L"r"); if (!f) return false; unsigned long long sz; unsigned s; if (fscanf(f, "WHDR-MAP 1 %llu %u\n", &sz, &s) != 2 || sz != size || s != sec) { fclose(f); return false; }
    unsigned long long a, b; int k; while (fscanf(f, "%llu %llu %d\n", &a, &b, &k) == 3) for (u64 i = a / sec; i < (a + b) / sec && i < st.size(); i++) st[i] = (u8)k; fclose(f); return true;
}
// Reads the whole `devPath` (e.g. \\.\E:) into `outPath` (.iso/.img file). Resumable through the .mapa file next to the output.
static Result rescue(const std::string& devPath, u64 size, u32 sec, const std::string& outPath, const Opts& o, Control& ctl) {
    Result R; R.total = size; if (!size || !sec) { R.err = "Unknown media size (is there a disc in the drive?)."; return R; }
    HANDLE in = CreateFileW(wide(devPath).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, 0); if (in == INVALID_HANDLE_VALUE) { R.err = GetLastError() == 5 ? "Access denied — run as administrator." : "Could not open " + devPath; return R; }
    u64 ns = size / sec; std::vector<u8> st(ns, ST_NEW); bool resumed = load_map(map_path(outPath), st, size / sec * sec, sec) && fsys::exists(fsys::u8path(outPath));
    HANDLE out = CreateFileW(wide(outPath).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, 0, resumed ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (out == INVALID_HANDLE_VALUE) { CloseHandle(in); R.err = "Could not create " + outPath; return R; }
    if (!resumed) { std::fill(st.begin(), st.end(), ST_NEW); LARGE_INTEGER e; e.QuadPart = (LONGLONG)(ns * sec); SetFilePointerEx(out, e, 0, FILE_BEGIN); SetEndOfFile(out); }
    u32 cs = std::max<u32>(1, o.chunkSectors); Bytes buf((size_t)cs * sec, '\0'); DWORD t0 = GetTickCount(), lastSave = t0; std::string err; auto count = [&](u8 k) { u64 n = 0; for (u8 x : st) if (x == k) n++; return n; };
    auto rd = [&](u64 s0, u32 n, DWORD& e) -> bool { LARGE_INTEGER p; p.QuadPart = (LONGLONG)(s0 * sec); SetFilePointerEx(in, p, 0, FILE_BEGIN); DWORD got = 0; if (!ReadFile(in, buf.data(), n * sec, &got, 0) || got != n * sec) { e = GetLastError(); return false; } return true; };
    auto wr = [&](u64 s0, u32 n, bool zero) { LARGE_INTEGER p; p.QuadPart = (LONGLONG)(s0 * sec); SetFilePointerEx(out, p, 0, FILE_BEGIN); DWORD w = 0; if (zero) { Bytes z((size_t)n * sec, '\0'); WriteFile(out, z.data(), (DWORD)z.size(), &w, 0); } else WriteFile(out, buf.data(), n * sec, &w, 0); };
    auto fatal = [&](DWORD e) { return e == ERROR_NOT_READY || e == ERROR_NO_MEDIA_IN_DRIVE || e == ERROR_MEDIA_CHANGED || e == ERROR_DEVICE_NOT_CONNECTED || e == ERROR_INVALID_HANDLE; };
    auto prog = [&](const char* ph) { u64 g = 0, b = 0; for (u8 x : st) { if (x == ST_OK) g++; else if (x == ST_BAD) b++; } double el = std::max((GetTickCount() - t0) / 1000.0, 0.001); ctl.progress(g + b, ns, std::string(ph) + " · read " + fmt_size(g * sec) + " of " + fmt_size(ns * sec) + (b ? " · unreadable: " + fmt_size(b * sec) : "") + " · " + fmt_size((u64)(g * sec / el)) + "/s"); if (GetTickCount() - lastSave > 5000) { save_map(map_path(outPath), st, ns * sec, sec); lastSave = GetTickCount(); } };
    // pass 1: large blocks; repeated failures skip an area (we come back to it later)
    int fails = 0; for (u64 s = 0; s < ns && !ctl.cancel && err.empty(); ) { if (st[s] != ST_NEW) { s++; continue; } u32 n = (u32)std::min<u64>(cs, ns - s); u32 k = 0; while (k < n && st[s + k] == ST_NEW) k++; n = k; DWORD e = 0;
        if (rd(s, n, e)) { wr(s, n, false); for (u32 i = 0; i < n; i++) st[s + i] = ST_OK; fails = 0; s += n; }
        else { if (fatal(e)) { err = "The media was removed or the drive is not ready. Reinsert the disc and continue (progress was saved)."; break; } for (u32 i = 0; i < n; i++) st[s + i] = ST_FAIL; fails++; s += n; if (o.skipBad && fails >= 3) { u64 skip = std::min<u64>(cs * 8ull, ns - s); u64 q = 0; while (q < skip && st[s + q] == ST_NEW) { st[s + q] = ST_SKIP; q++; } s += q; fails = 0; } }
        prog("Pass 1: reading"); }
    // pass 2: skipped areas, in blocks
    for (u64 s = 0; s < ns && !ctl.cancel && err.empty(); ) { if (st[s] != ST_SKIP) { s++; continue; } u32 n = 0; while (n < cs && s + n < ns && st[s + n] == ST_SKIP) n++; DWORD e = 0;
        if (rd(s, n, e)) { wr(s, n, false); for (u32 i = 0; i < n; i++) st[s + i] = ST_OK; } else { if (fatal(e)) { err = "The media was removed or the drive is not ready. Reinsert the disc and continue."; break; } for (u32 i = 0; i < n; i++) st[s + i] = ST_FAIL; } s += n; prog("Pass 2: skipped areas"); }
    // pass 3: sector by sector, with retries
    for (u64 s = 0; s < ns && !ctl.cancel && err.empty(); s++) { if (st[s] != ST_FAIL) continue; bool ok = false; DWORD e = 0; for (u32 t = 0; t <= o.retries && !ok && !ctl.cancel; t++) { ok = rd(s, 1, e); if (!ok) { if (fatal(e)) { err = "The media was removed or the drive is not ready. Reinsert the disc and continue."; break; } Sleep(30); } }
        if (!err.empty()) break; if (ok) { wr(s, 1, false); st[s] = ST_OK; } else if (!ctl.cancel) { wr(s, 1, true); st[s] = ST_BAD; } prog("Pass 3: problem sectors"); }
    save_map(map_path(outPath), st, ns * sec, sec); R.cancelled = ctl.cancel; R.good = count(ST_OK) * sec; R.bad = count(ST_BAD) * sec; R.pending = (count(ST_NEW) + count(ST_FAIL) + count(ST_SKIP)) * sec;
    { size_t i = 0; while (i < st.size() && R.badRanges.size() < 200) { if (st[i] == ST_BAD) { size_t j = i; while (j < st.size() && st[j] == ST_BAD) j++; R.badRanges.push_back({i * sec, (j - i) * sec}); i = j; } else i++; } }
    CloseHandle(in); CloseHandle(out); if (!err.empty()) { R.err = err; return R; } R.ok = true; R.complete = !R.cancelled && R.pending == 0;
    if (R.complete) { std::error_code ec; if (!R.bad) fsys::remove(fsys::u8path(map_path(outPath)), ec);
        FILE* f = _wfopen(wide(outPath).c_str(), L"rb"); if (f) { Sha256 sh; Bytes b(4 * MB, '\0'); size_t k; u64 done = 0; while (!ctl.cancel && (k = fread(b.data(), 1, b.size(), f)) > 0) { sh.update(U(b), k); done += k; ctl.progress(done, ns * sec, "Computing SHA-256…"); } fclose(f); if (!ctl.cancel) R.sha256 = sh.hex(); } }
    return R;
}

// ================================================================== audio CD -> WAV
struct RipResult { bool ok = false; std::string err; int tracks = 0; u64 badSectors = 0; std::vector<std::string> files, notes; };
static RipResult rip_audio(char letter, const std::string& outDir, bool onlyOk, Control& ctl) {
    RipResult R; std::string e; auto toc = read_toc(letter, e); if (toc.empty()) { R.err = e.empty() ? "The disc has no tracks." : e; return R; }
    std::wstring dv = L"\\\\.\\"; dv += (wchar_t)toupper(letter); dv += L":"; HANDLE h = CreateFileW(dv.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) { R.err = "Could not open the drive."; return R; }
    std::error_code ec; fsys::create_directories(fsys::u8path(outDir), ec); u64 totalSec = 0; for (auto& t : toc) if (t.audio) totalSec += t.sectors; u64 doneSec = 0; const u32 N = 8;
    for (auto& t : toc) { if (!t.audio) { R.notes.push_back("Track " + std::to_string(t.no) + " is a data track (use “Copy disc to image”)."); continue; } if (ctl.cancel) break;
        char nm[64]; snprintf(nm, sizeof nm, "Track %02d.wav", t.no); std::string path = outDir + "\\" + nm; FILE* f = _wfopen(wide(path).c_str(), L"wb"); if (!f) { R.notes.push_back(std::string("Could not create ") + nm); continue; } u32 dlen = (u32)(t.sectors * 2352); u8 hd[44] = {'R', 'I', 'F', 'F'}; u32 v = 36 + dlen; memcpy(hd + 4, &v, 4); memcpy(hd + 8, "WAVEfmt ", 8); v = 16; memcpy(hd + 16, &v, 4); u16 s16 = 1; memcpy(hd + 20, &s16, 2); s16 = 2; memcpy(hd + 22, &s16, 2); v = 44100; memcpy(hd + 24, &v, 4); v = 176400; memcpy(hd + 28, &v, 4); s16 = 4; memcpy(hd + 32, &s16, 2); s16 = 16; memcpy(hd + 34, &s16, 2); memcpy(hd + 36, "data", 4); memcpy(hd + 40, &dlen, 4); fwrite(hd, 1, 44, f);
        u64 bad = 0; Bytes buf((size_t)N * 2352, '\0'); for (u64 s = 0; s < t.sectors && !ctl.cancel; s += N) { u32 n = (u32)std::min<u64>(N, t.sectors - s); struct { LARGE_INTEGER off; DWORD cnt; DWORD mode; } ri; ri.off.QuadPart = (LONGLONG)((t.start + s) * 2048); ri.cnt = n; ri.mode = 2 /*CDDA*/; DWORD got = 0; bool ok = DeviceIoControl(h, IOCTL_RAW, &ri, sizeof ri, buf.data(), n * 2352, &got, 0) && got == n * 2352;
            if (!ok) { for (u32 k = 0; k < n; k++) { bool ok1 = false; for (int tr = 0; tr < 4 && !ok1; tr++) { ri.off.QuadPart = (LONGLONG)((t.start + s + k) * 2048); ri.cnt = 1; ok1 = DeviceIoControl(h, IOCTL_RAW, &ri, sizeof ri, &buf[(size_t)k * 2352], 2352, &got, 0) && got == 2352; } if (!ok1) { memset(&buf[(size_t)k * 2352], 0, 2352); bad++; } } }
            fwrite(buf.data(), 1, (size_t)n * 2352, f); doneSec += n; ctl.progress(doneSec, totalSec, std::string(nm) + " · " + std::to_string(100 * doneSec / std::max<u64>(totalSec, 1)) + "%"); }
        fclose(f); R.files.push_back(path); R.tracks++; R.badSectors += bad; if (bad) R.notes.push_back(std::string(nm) + ": " + std::to_string(bad) + " unreadable sector(s) (silence in their place)."); (void)onlyOk; }
    CloseHandle(h); if (ctl.cancel) { R.err = "Cancelled."; return R; } R.ok = R.tracks > 0; if (!R.ok) R.err = "No audio track found."; return R;
}
}  // namespace oc
