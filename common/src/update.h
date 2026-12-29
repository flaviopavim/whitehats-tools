#pragma once
// New version notice. It is off until the user says yes: once a day it reads the current version number (a few bytes)
// from whitehats.com.br. Nothing is sent besides the request itself, and nothing is downloaded or installed.
#include <windows.h>
#include <winhttp.h>
#include <cstdlib>
#include <ctime>
#include <string>

namespace upd {

inline const wchar_t* HOST = L"whitehats.com.br";
inline const wchar_t* PATH = L"/downloads/whitehats-tools.version";
inline const wchar_t* PAGE = L"https://whitehats.com.br/baixar";
inline const wchar_t* REG = L"Software\\WhiteHatsTools";

// "1.2.3" with 2 to 4 numeric parts; anything else (an error page, for example) is not a version
inline bool valid(const std::string& v) {
    int parts = 1, digits = 0;
    for (char c : v) { if (c >= '0' && c <= '9') { if (++digits > 5) return false; } else if (c == '.' && digits) { parts++; digits = 0; } else return false; }
    return digits && parts >= 2 && parts <= 4;
}
inline bool newer(const std::string& a, const std::string& b) {
    if (!valid(a) || !valid(b)) return false;
    const char *p = a.c_str(), *q = b.c_str();
    for (int i = 0; i < 4; i++) {
        char *pe, *qe; long x = strtol(p, &pe, 10), y = strtol(q, &qe, 10); if (x != y) return x > y;
        p = *pe ? pe + 1 : pe; q = *qe ? qe + 1 : qe;
    }
    return false;
}

// version of the running program, from its VERSIONINFO resource ("" if it has none)
inline std::string mine() {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(1), (LPCWSTR)RT_VERSION); if (!r) return "";
    HGLOBAL g = LoadResource(nullptr, r); const BYTE* d = g ? (const BYTE*)LockResource(g) : nullptr; DWORD n = SizeofResource(nullptr, r);
    for (DWORD i = 0; d && i + sizeof(VS_FIXEDFILEINFO) <= n; i += 4) {
        const VS_FIXEDFILEINFO* f = (const VS_FIXEDFILEINFO*)(d + i);
        if (f->dwSignature == 0xFEEF04BD) return std::to_string(HIWORD(f->dwProductVersionMS)) + "." + std::to_string(LOWORD(f->dwProductVersionMS)) + "." + std::to_string(HIWORD(f->dwProductVersionLS));
    }
    return "";
}

inline std::string fetch() {
    std::string out;
    HINTERNET s = WinHttpOpen(L"WhiteHatsTools", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0); if (!s) return out;
    WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    HINTERNET c = WinHttpConnect(s, HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET q = c ? WinHttpOpenRequest(c, L"GET", PATH, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    DWORD status = 0, len = sizeof status;
    if (q && WinHttpSendRequest(q, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(q, nullptr) &&
        WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr) && status == 200) {
        char b[64]; DWORD got = 0; while (out.size() < 32 && WinHttpReadData(q, b, sizeof b, &got) && got) out.append(b, got);
    }
    if (q) WinHttpCloseHandle(q); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
    return valid(out) ? out : "";
}

// ---------- choices, shared by every program of the suite (HKCU)
inline bool get(const wchar_t* name, long long& v) { DWORD n = sizeof v; v = 0; return RegGetValueW(HKEY_CURRENT_USER, REG, name, RRF_RT_REG_QWORD | RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS; }
inline void set(const wchar_t* name, long long v) { RegSetKeyValueW(HKEY_CURRENT_USER, REG, name, REG_QWORD, &v, sizeof v); }
inline std::string latest() { wchar_t b[32] = {}; DWORD n = sizeof b - 2; if (RegGetValueW(HKEY_CURRENT_USER, REG, L"Latest", RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return ""; std::string s; for (wchar_t* p = b; *p; p++) s += (char)*p; return valid(s) ? s : ""; }
inline void remember(const std::string& v) { std::wstring w(v.begin(), v.end()); RegSetKeyValueW(HKEY_CURRENT_USER, REG, L"Latest", REG_SZ, w.c_str(), (DWORD)((w.size() + 1) * 2)); set(L"UpdateLast", (long long)time(nullptr)); }

// -1 = never asked, 0 = off, 1 = once a day
inline int mode() { long long v; return get(L"UpdateCheck", v) ? v != 0 : -1; }
inline void setMode(bool on) { set(L"UpdateCheck", on); }
inline bool due() { long long last; get(L"UpdateLast", last); return mode() == 1 && (long long)time(nullptr) - last > 20 * 3600; }

}  // namespace upd
