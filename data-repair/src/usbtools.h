#pragma once
// Ferramentas de pendrive/cartão: arquivos ocultos por vírus de atalho, teste de capacidade falsa, proteção contra gravação, chkdsk.
#include "core.h"
#include "fileman.h"
#include <shobjidl.h>
#include <shlguid.h>
#include <winioctl.h>

// o mingw não traz estas definições
#ifndef IOCTL_DISK_SET_DISK_ATTRIBUTES
#define IOCTL_DISK_GET_DISK_ATTRIBUTES CTL_CODE(IOCTL_DISK_BASE, 0x003c, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_DISK_SET_DISK_ATTRIBUTES CTL_CODE(IOCTL_DISK_BASE, 0x003d, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define DISK_ATTRIBUTE_READ_ONLY 0x2ULL
struct GET_DISK_ATTRIBUTES { DWORD Version, Reserved1; ULONGLONG Attributes; };
struct SET_DISK_ATTRIBUTES { DWORD Version; BOOLEAN Persist; BYTE Reserved1[3]; ULONGLONG Attributes, AttributesMask; DWORD Reserved2[4]; };
#endif

namespace ut {

// ---- arquivos escondidos (vírus de atalho): remove os atributos Oculto/Sistema de tudo (menos pastas do sistema)
struct UnhideResult { u64 files = 0, dirs = 0, changed = 0; std::vector<std::string> shortcuts; };
static bool shortcut_suspicious(const fsys::path& lnk) {
    IShellLinkW* sl = nullptr; if (FAILED(CoCreateInstance(CLSID_ShellLink, 0, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) return false; bool bad = false; IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) { if (SUCCEEDED(pf->Load(lnk.c_str(), STGM_READ))) { wchar_t path[MAX_PATH] = {}, args[1024] = {}; sl->GetPath(path, MAX_PATH, 0, 0); sl->GetArguments(args, 1024);
            std::wstring all = std::wstring(path) + L" " + args; for (auto& c : all) c = (wchar_t)towlower(c); for (auto k : {L"cmd.exe", L"wscript", L"cscript", L".vbs", L".bat", L"powershell", L"mshta", L".js"}) if (all.find(k) != std::wstring::npos) bad = true; } pf->Release(); } sl->Release(); return bad;
}
static UnhideResult unhide_all(const fsys::path& root, bool dryRun, Control& ctl) {
    UnhideResult r; std::error_code ec; fsys::recursive_directory_iterator it(root, fsys::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end && !ctl.cancel) {
        const fsys::path p = it->path(); std::string n = fm::lowname(p); std::error_code e2; bool isd = it->is_directory(e2);
        if (isd && (n == "system volume information" || n == "$recycle.bin" || n == "recycler")) { it.disable_recursion_pending(); it.increment(ec); continue; }
        DWORD a = GetFileAttributesW(p.c_str());
        if (a != INVALID_FILE_ATTRIBUTES) { if (isd) r.dirs++; else r.files++; if (a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) { r.changed++; if (!dryRun) SetFileAttributesW(p.c_str(), a & ~(FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)); } }
        if (!isd && n.size() > 4 && n.substr(n.size() - 4) == ".lnk" && p.parent_path() == root && shortcut_suspicious(p)) r.shortcuts.push_back(p.u8string());
        it.increment(ec);
    }
    return r;
}
// ---- teste de capacidade (detecta pendrive/cartão com capacidade falsa): grava dados pseudoaleatórios no espaço livre, lê de volta e confere
struct CapResult { u64 tested = 0, ok = 0; i64 firstBad = -1; double wMBs = 0, rMBs = 0; bool cancelled = false, fake = false; std::string err; };
static void fill_pattern(u8* b, size_t n, u64 seed, u64 off) { u64 x = seed * 0x9E3779B97F4A7C15ULL + off + 1; for (size_t i = 0; i + 8 <= n; i += 8) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; memcpy(b + i, &x, 8); } }
static CapResult capacity_test(const fsys::path& dir, u64 maxBytes, Control& ctl) {
    CapResult R; const u64 FILE_SZ = 256 * MB, CH = 4 * MB; std::error_code ec; fsys::create_directories(dir, ec);
    ULARGE_INTEGER fr{}; if (!GetDiskFreeSpaceExW(dir.c_str(), &fr, 0, 0)) { R.err = "não foi possível ler o espaço livre"; return R; }
    u64 avail = fr.QuadPart > 16 * MB ? fr.QuadPart - 8 * MB : 0; u64 target = maxBytes ? std::min(maxBytes, avail) : avail; if (target < 8 * MB) { R.err = "pouco espaço livre para testar"; return R; }
    std::vector<fsys::path> files; std::vector<u8> buf(CH); u64 written = 0; double t0 = GetTickCount64() / 1000.0;
    auto cleanup = [&] { for (auto& f : files) { SetFileAttributesW(f.c_str(), FILE_ATTRIBUTE_NORMAL); fsys::remove(f, ec); } };
    for (int idx = 0; written < target && !ctl.cancel; idx++) {
        fsys::path f = dir / ("WHDR_CAPTEST_" + std::to_string(idx) + ".bin"); files.push_back(f); HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (h == INVALID_HANDLE_VALUE) { R.err = "não foi possível criar arquivo de teste"; break; } u64 fsz = std::min(FILE_SZ, target - written); u64 w = 0; bool werr = false;
        while (w < fsz && !ctl.cancel) { u32 n = (u32)std::min(CH, fsz - w); fill_pattern(buf.data(), n, idx + 1, w); DWORD got; if (!WriteFile(h, buf.data(), n, &got, 0) || got != n) { werr = true; break; } w += n; written += n; ctl.progress(written, target * 2, "Gravando " + fmt_size(written) + " / " + fmt_size(target)); }
        FlushFileBuffers(h); CloseHandle(h); if (werr) { target = written; break; }
    }
    double t1 = GetTickCount64() / 1000.0; R.wMBs = written / (double)MB / std::max(t1 - t0, 0.001); R.tested = written;
    if (!ctl.cancel) {   // leitura sem cache para não ler da memória
        double r0 = GetTickCount64() / 1000.0; u64 done = 0; std::vector<u8> exp(CH); void* ab = VirtualAlloc(0, CH, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        for (size_t idx = 0; idx < files.size() && !ctl.cancel && R.firstBad < 0; idx++) {
            HANDLE h = CreateFileW(files[idx].c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, 0); if (h == INVALID_HANDLE_VALUE) { R.err = "falha ao reabrir arquivo de teste"; break; }
            LARGE_INTEGER sz; GetFileSizeEx(h, &sz); u64 w = 0; while (w < (u64)sz.QuadPart && !ctl.cancel) { u32 n = (u32)std::min<u64>(CH, (u64)sz.QuadPart - w); u32 rn = (n + 4095) / 4096 * 4096; DWORD got = 0; if (!ReadFile(h, ab, rn, &got, 0) || got < n) { R.firstBad = (i64)(done + w); break; }
                fill_pattern(exp.data(), n, idx + 1, w); if (memcmp(exp.data(), ab, n) != 0) { size_t k = 0; while (k < n && exp[k] == ((u8*)ab)[k]) k++; R.firstBad = (i64)(done + w + k); break; } w += n; R.ok += n; ctl.progress(target + done + w, target * 2, "Conferindo " + fmt_size(done + w) + " / " + fmt_size(target)); }
            done += (u64)sz.QuadPart; CloseHandle(h); }
        VirtualFree(ab, 0, MEM_RELEASE); double r1 = GetTickCount64() / 1000.0; R.rMBs = R.ok / (double)MB / std::max(r1 - r0, 0.001);
    }
    R.cancelled = ctl.cancel; cleanup(); R.fake = R.firstBad >= 0; return R;
}
// ---- proteção contra gravação (atributo "somente leitura" do disco no Windows; chave física não é possível alterar)
static bool disk_readonly(int disk, bool& ro) { HANDLE h = CreateFileW((L"\\\\.\\PhysicalDrive" + std::to_wstring(disk)).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return false; GET_DISK_ATTRIBUTES a{}; DWORD r; bool ok = DeviceIoControl(h, IOCTL_DISK_GET_DISK_ATTRIBUTES, 0, 0, &a, sizeof a, &r, 0); CloseHandle(h); if (ok) ro = (a.Attributes & DISK_ATTRIBUTE_READ_ONLY) != 0; return ok; }
static bool set_disk_readonly(int disk, bool ro, std::string& err) {
    HANDLE h = CreateFileW((L"\\\\.\\PhysicalDrive" + std::to_wstring(disk)).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) { err = "não foi possível abrir o disco (execute como administrador)"; return false; }
    SET_DISK_ATTRIBUTES sa{}; sa.Version = sizeof sa; sa.Persist = TRUE; sa.Attributes = ro ? DISK_ATTRIBUTE_READ_ONLY : 0; sa.AttributesMask = DISK_ATTRIBUTE_READ_ONLY; DWORD r; bool ok = DeviceIoControl(h, IOCTL_DISK_SET_DISK_ATTRIBUTES, &sa, sizeof sa, 0, 0, &r, 0); if (!ok) err = "o Windows recusou (erro " + std::to_string(GetLastError()) + ")"; CloseHandle(h); return ok;
}
// ---- chkdsk com captura de saída
static std::string run_capture(const std::wstring& cmdline, Control& ctl, const std::function<void(const std::string&)>& line) {
    SECURITY_ATTRIBUTES sa{sizeof sa, 0, TRUE}; HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 0)) return ""; SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = INVALID_HANDLE_VALUE; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{}; std::wstring c = cmdline;
    if (!CreateProcessW(0, c.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) { CloseHandle(rd); CloseHandle(wr); return ""; } CloseHandle(wr); std::string all, cur; char b[1024]; DWORD n;
    while (ReadFile(rd, b, sizeof b, &n, 0) && n) { if (ctl.cancel) { TerminateProcess(pi.hProcess, 1); break; } for (DWORD i = 0; i < n; i++) { if (b[i] == '\n' || b[i] == '\r') { if (!cur.empty()) { int wl = MultiByteToWideChar(CP_OEMCP, 0, cur.data(), (int)cur.size(), 0, 0); std::wstring w(wl, 0); MultiByteToWideChar(CP_OEMCP, 0, cur.data(), (int)cur.size(), w.data(), wl); std::string u = utf8((const char16_t*)w.data(), w.size()); all += u + "\r\n"; if (line) line(u); cur.clear(); } } else cur += b[i]; } }
    WaitForSingleObject(pi.hProcess, 5000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(rd); return all;
}
// mode: 0 somente verificar, 1 corrigir (/f /x), 2 corrigir + localizar setores defeituosos e isolá-los (/r /x)
static std::string chkdsk(char letter, int mode, Control& ctl, const std::function<void(const std::string&)>& line) {
    std::wstring c = L"chkdsk.exe "; c += (wchar_t)letter; c += L":"; if (mode == 1) c += L" /f /x"; else if (mode == 2) c += L" /r /x"; return run_capture(c, ctl, line);
}
}  // namespace ut
