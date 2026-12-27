#pragma once
// Windows repair with the tools Windows already has: SFC, DISM and a read-only chkdsk. The commands are a fixed list
// (nothing is built from typed text) and always run from System32.
#include <windows.h>
#include <functional>
#include <string>

namespace winfix {

struct Op {
    const char* id;
    const wchar_t* exe;
    const wchar_t* args;
    bool modifies;   // may replace system files: asks first and cannot be stopped halfway
};
static const Op OPS[] = {
    {"sfc", L"sfc.exe", L"/scannow", true},
    {"check", L"dism.exe", L"/Online /Cleanup-Image /CheckHealth", false},
    {"scan", L"dism.exe", L"/Online /Cleanup-Image /ScanHealth", false},
    {"restore", L"dism.exe", L"/Online /Cleanup-Image /RestoreHealth", true},
    {"chkdsk", L"chkdsk.exe", L"", false},   // the Windows volume, without /f or /r: read only
};
constexpr int NOPS = (int)(sizeof OPS / sizeof *OPS);

// Splits the output of a console tool into lines. SFC writes UTF-16 into a pipe, the others use the console code page;
// a carriage return alone only repaints the progress line.
class Decoder {
    std::string raw;
    std::wstring cur;
    int wide = -1;   // unknown until the first bytes arrive
    bool cr = false;
    void put(wchar_t ch, const std::function<void(const std::wstring&, bool)>& out) {
        if (ch == 0xFEFF || ch == 0) return;
        if (ch == L'\n') { if (!cur.empty()) out(cur, false); cur.clear(); cr = false; return; }
        if (ch == L'\r') { cr = true; return; }
        if (cr) { if (!cur.empty()) out(cur, true); cur.clear(); cr = false; }
        cur += ch;
    }

public:
    // out(line, transient): transient lines are progress that the next one replaces.
    void feed(const char* data, size_t n, const std::function<void(const std::wstring&, bool)>& out) {
        raw.append(data, n);
        if (wide < 0) {
            if (raw.size() < 2) return;
            wide = raw[1] == 0 || ((unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE);
        }
        if (wide) {
            size_t i = 0;
            for (; i + 1 < raw.size(); i += 2) put((wchar_t)((unsigned char)raw[i] | ((unsigned char)raw[i + 1] << 8)), out);
            raw.erase(0, i);
        } else {
            int len = MultiByteToWideChar(CP_OEMCP, 0, raw.data(), (int)raw.size(), 0, 0);
            std::wstring w((size_t)len, 0);
            MultiByteToWideChar(CP_OEMCP, 0, raw.data(), (int)raw.size(), w.data(), len);
            for (wchar_t ch : w) put(ch, out);
            raw.clear();
        }
    }
    void flush(const std::function<void(const std::wstring&, bool)>& out) {
        if (!cur.empty()) out(cur, false);
        cur.clear();
    }
};

// Runs one operation and returns the exit code (-1: it could not start). "stop" is only honoured for read-only ones.
static int run(int index, const volatile bool& stop, const std::function<void(const std::wstring&, bool)>& out) {
    const Op& op = OPS[index];
    wchar_t sys[MAX_PATH], win[MAX_PATH];
    if (!GetSystemDirectoryW(sys, MAX_PATH) || !GetWindowsDirectoryW(win, MAX_PATH)) return -1;
    std::wstring exe = std::wstring(sys) + L"\\" + op.exe, cmd = L"\"" + exe + L"\"";
    if (std::wstring(op.exe) == L"chkdsk.exe") cmd += L" " + std::wstring(win, 2);
    else cmd += L" " + std::wstring(op.args);

    SECURITY_ATTRIBUTES sa{sizeof sa, 0, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, sys, &si, &pi);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); return -1; }

    Decoder dec;
    char buf[1024];
    DWORD got = 0;
    for (;;) {
        // peeking keeps "stop" responsive while the tool is silent
        DWORD avail = 0;
        if (!PeekNamedPipe(rd, 0, 0, 0, &avail, 0)) break;
        if (stop && !op.modifies) { TerminateProcess(pi.hProcess, 1); break; }
        if (!avail) { Sleep(150); continue; }
        if (!ReadFile(rd, buf, sizeof buf, &got, 0) || !got) break;
        dec.feed(buf, got, out);
    }
    dec.flush(out);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(rd);
    return (int)code;
}

}  // namespace winfix
