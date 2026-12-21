#pragma once
// Traduções: os textos-fonte do programa estão em português e servem de chave.
// Dicionários lang/<codigo>.lang (UTF-8, "chave<TAB>valor", escapes \n \r \t \\) embutidos como RCDATA (ids 10..13)
// e substituíveis por arquivos externos em <pasta do exe>\lang\<codigo>.lang.
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <windows.h>

namespace i18n {

struct Lang { const char* code; const wchar_t* native; int res; };
static const Lang LANGS[] = {{"pt", L"Português", 0}, {"en", L"English", 10}, {"es", L"Español", 11}, {"ja", L"日本語", 12}, {"zh", L"中文", 13}};

struct State { std::string code = "en"; std::vector<std::pair<std::string, std::string>> subs; std::unordered_map<std::string, std::string> exact, memo; };
inline State& st() { static State s; return s; }

inline std::string unesc(const std::string& v) {
    std::string o; for (size_t i = 0; i < v.size(); i++) { if (v[i] == '\\' && i + 1 < v.size()) { char c = v[i + 1]; if (c == 'n') { o += '\n'; i++; continue; } if (c == 'r') { o += '\r'; i++; continue; } if (c == 't') { o += '\t'; i++; continue; } if (c == '\\') { o += '\\'; i++; continue; } } o += v[i]; } return o;
}
// chaves curtas só valem como texto inteiro; fragmentos (começam/terminam em espaço ou pontuação) ou chaves longas valem como trecho
inline bool sub_ok(const std::string& k) {
    if (k.size() >= 9) return true; if (k.empty()) return false; auto nonal = [](unsigned char c) { return c < 128 && !isalnum(c); }; return nonal(k.front()) || nonal(k.back());
}
inline void parse(const std::string& data) {
    auto& s = st(); size_t pos = 0;
    while (pos < data.size()) { size_t e = data.find('\n', pos); if (e == std::string::npos) e = data.size(); std::string line = data.substr(pos, e - pos); pos = e + 1; if (!line.empty() && line.back() == '\r') line.pop_back(); size_t t = line.find('\t'); if (t == std::string::npos || line[0] == '#') continue;
        std::string k = unesc(line.substr(0, t)), v = unesc(line.substr(t + 1)); if (k.empty() || v.empty()) continue; s.exact[k] = v; if (sub_ok(k)) s.subs.push_back({k, v}); }
    std::sort(s.subs.begin(), s.subs.end(), [](auto& a, auto& b) { return a.first.size() > b.first.size(); });
}
inline std::string slurp_res(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10)); if (!r) return ""; HGLOBAL g = LoadResource(nullptr, r); if (!g) return ""; return std::string((const char*)LockResource(g), SizeofResource(nullptr, r));
}
inline std::string slurp_file(const std::wstring& p) { HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return ""; DWORD n = GetFileSize(h, 0), rd = 0; std::string d(n, 0); ReadFile(h, d.data(), n, &rd, 0); CloseHandle(h); d.resize(rd); return d; }

inline std::string detect() {
    wchar_t b[LOCALE_NAME_MAX_LENGTH] = {}; if (!GetUserDefaultLocaleName(b, LOCALE_NAME_MAX_LENGTH)) return "en"; std::wstring l = b; for (auto& c : l) c = (wchar_t)towlower(c);
    for (auto& g : LANGS) { std::wstring c(g.code, g.code + strlen(g.code)); if (l.rfind(c, 0) == 0 && (l.size() == c.size() || l[c.size()] == L'-')) return g.code; } return "en";
}
inline std::string stored() {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) { HKEY k; if (RegOpenKeyExW(root, L"Software\\WhiteHatsDataRepair", 0, KEY_READ, &k) == ERROR_SUCCESS) { wchar_t v[16] = {}; DWORD n = sizeof v; DWORD ty; bool ok = RegQueryValueExW(k, L"Lang", 0, &ty, (BYTE*)v, &n) == ERROR_SUCCESS && ty == REG_SZ; RegCloseKey(k); if (ok) { std::string s; for (wchar_t* p = v; *p; p++) s += (char)*p; for (auto& g : LANGS) if (s == g.code) return s; } } } return "";
}
inline void store(const std::string& code) { HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\WhiteHatsDataRepair", 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) { std::wstring w(code.begin(), code.end()); RegSetValueExW(k, L"Lang", 0, REG_SZ, (const BYTE*)w.c_str(), (DWORD)((w.size() + 1) * 2)); RegCloseKey(k); } }

inline void init() {
    auto& s = st(); std::string c; { wchar_t e[8] = {}; if (GetEnvironmentVariableW(L"WHDR_LANG", e, 8)) for (wchar_t* p = e; *p; p++) c += (char)*p; } if (c.empty()) c = stored(); if (c.empty()) c = detect(); s.code = c; s.subs.clear(); s.exact.clear(); s.memo.clear(); if (c == "pt") return;
    const Lang* L = nullptr; for (auto& g : LANGS) if (c == g.code) L = &g; if (!L) return;
    std::wstring dir(MAX_PATH, 0); dir.resize(GetModuleFileNameW(nullptr, dir.data(), MAX_PATH)); dir = dir.substr(0, dir.find_last_of(L'\\')) + L"\\lang\\" + std::wstring(c.begin(), c.end()) + L".lang";
    std::string d = slurp_file(dir); if (d.empty()) d = slurp_res(L->res); parse(d);
}
// trechos que parecem caminho/extensão não são traduzidos
inline bool protect_token(const std::string& t) { return t.find(":\\") != std::string::npos || t.find("\\\\") != std::string::npos || (t.size() > 1 && t[0] == '\\') || t.find("%") != std::string::npos; }
inline std::string tr(const std::string& in) {
    auto& s = st(); if (s.code == "pt" || in.empty() || (s.exact.empty() && s.subs.empty())) return in;
    auto m = s.memo.find(in); if (m != s.memo.end()) return m->second;
    std::string out; auto e = s.exact.find(in);
    if (e != s.exact.end()) out = e->second;
    else { size_t i = 0, n = in.size(); bool tokstart = true;
        while (i < n) {
            if (tokstart) { size_t j = i; while (j < n && !isspace((unsigned char)in[j])) j++; if (j > i && protect_token(in.substr(i, j - i))) { out.append(in, i, j - i); i = j; tokstart = false; continue; } }
            bool hit = false; for (auto& kv : s.subs) { const std::string& k = kv.first; if (k.size() <= n - i && in.compare(i, k.size(), k) == 0) { out += kv.second; i += k.size(); hit = true; break; } }
            if (!hit) { out += in[i]; i++; } tokstart = i > 0 && (in[i - 1] == ' ' || in[i - 1] == '\n' || in[i - 1] == '\t'); }
    }
    if (s.memo.size() > 20000) s.memo.clear(); s.memo[in] = out; return out;
}

}  // namespace i18n
