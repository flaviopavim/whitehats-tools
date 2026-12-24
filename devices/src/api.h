#pragma once
// Client of the WhiteHats device API (https://whitehats.com.br/api) and the helpers that prepare a board.
// Self-contained (WinHTTP + DPAPI), so the tests can use it without the window.
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dv {

// ------------------------------------------------------------------ JSON (what the API needs, no more)
struct Json {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    std::string s;   // text of a string or number
    bool b = false;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json& operator[](const char* key) const { static const Json none; for (auto& kv : obj) if (kv.first == key) return kv.second; return none; }
    std::string str() const { return type == STR || type == NUM ? s : type == BOOL ? (b ? "true" : "false") : std::string(); }
};

struct Parser {
    const std::string& t; size_t i = 0; int depth = 0;
    void fail() { throw std::runtime_error("The server answered something that is not valid JSON."); }
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }
    bool eat(char c) { ws(); if (i < t.size() && t[i] == c) { i++; return true; } return false; }
    unsigned hex4() { if (i + 4 > t.size()) fail(); unsigned v = (unsigned)strtoul(t.substr(i, 4).c_str(), nullptr, 16); i += 4; return v; }
    static void put(std::string& o, unsigned c) {
        if (c < 0x80) o += (char)c; else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    std::string string() {
        if (!eat('"')) fail();
        std::string o;
        while (i < t.size() && t[i] != '"') {
            if (t[i] != '\\') { o += t[i++]; continue; }
            if (++i >= t.size()) fail();
            char c = t[i++];
            if (c == 'n') o += '\n'; else if (c == 't') o += '\t'; else if (c == 'r') o += '\r'; else if (c == 'b') o += '\b'; else if (c == 'f') o += '\f';
            else if (c == 'u') { unsigned u = hex4(); if (u >= 0xD800 && u < 0xDC00 && t.compare(i, 2, "\\u") == 0) { i += 2; u = 0x10000 + ((u - 0xD800) << 10) + (hex4() - 0xDC00); } put(o, u); }
            else o += c;
        }
        if (i >= t.size()) fail();
        i++;
        return o;
    }
    Json value() {
        ws(); if (i >= t.size() || ++depth > 64) fail();
        Json v;
        if (t[i] == '{') { i++; v.type = Json::OBJ; if (!eat('}')) { do { std::string k = string(); if (!eat(':')) fail(); v.obj.push_back({k, value()}); } while (eat(',')); if (!eat('}')) fail(); } }
        else if (t[i] == '[') { i++; v.type = Json::ARR; if (!eat(']')) { do v.arr.push_back(value()); while (eat(',')); if (!eat(']')) fail(); } }
        else if (t[i] == '"') { v.type = Json::STR; v.s = string(); }
        else if (t.compare(i, 4, "true") == 0) { i += 4; v.type = Json::BOOL; v.b = true; }
        else if (t.compare(i, 5, "false") == 0) { i += 5; v.type = Json::BOOL; }
        else if (t.compare(i, 4, "null") == 0) i += 4;
        else { size_t a = i; while (i < t.size() && strchr("+-.eE0123456789", t[i])) i++; if (a == i) fail(); v.type = Json::NUM; v.s = t.substr(a, i - a); }
        depth--;
        return v;
    }
};
inline Json parse(const std::string& text) { Parser p{text}; Json v = p.value(); p.ws(); if (p.i != text.size()) p.fail(); return v; }

inline std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}

inline std::wstring widen(const std::string& s) { if (s.empty()) return {}; int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }
inline std::string narrow(const std::wstring& w) { if (w.empty()) return {}; int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, 0, 0); return s; }

// ------------------------------------------------------------------ server address
struct Server { std::string host; int port = 443; bool https = true; };

// Passwords and tokens only travel over HTTPS; plain HTTP is accepted for a server on this computer.
inline Server parseServer(std::string url) {
    while (!url.empty() && (url.back() == ' ' || url.back() == '/')) url.pop_back();
    while (!url.empty() && url.front() == ' ') url.erase(0, 1);
    Server s;
    if (url.rfind("https://", 0) == 0) url.erase(0, 8);
    else if (url.rfind("http://", 0) == 0) { url.erase(0, 7); s.https = false; s.port = 80; }
    size_t slash = url.find('/'); if (slash != std::string::npos) url.erase(slash);
    size_t colon = url.rfind(':');
    if (colon != std::string::npos) { s.port = atoi(url.c_str() + colon + 1); url.erase(colon); }
    s.host = url;
    bool bad = s.host.empty() || s.port < 1 || s.port > 65535;
    for (char c : s.host) if (!(isalnum((unsigned char)c) || c == '.' || c == '-')) bad = true;
    if (bad) throw std::runtime_error("Type the address of the server, for example https://whitehats.com.br");
    if (!s.https && s.host != "localhost" && s.host != "127.0.0.1") throw std::runtime_error("Only https:// addresses are accepted.");
    return s;
}

// ------------------------------------------------------------------ HTTP
struct Response { int status = 0; std::string body; };
struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };

// cert, when given, receives the certificate of the server (the caller frees it)
inline Response request(const Server& s, const char* method, const std::string& path, const std::string& token, const std::string& body, PCCERT_CONTEXT* cert = nullptr) {
    auto fail = [&]() { throw std::runtime_error("Could not reach " + s.host + ". Check the address and your connection (error " + std::to_string(GetLastError()) + ")."); };
    Handle ses{WinHttpOpen(L"WhiteHats-Devices/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0)}; if (!ses.h) fail();
    WinHttpSetTimeouts(ses.h, 10000, 10000, 15000, 15000);
    Handle con{WinHttpConnect(ses.h, widen(s.host).c_str(), (INTERNET_PORT)s.port, 0)}; if (!con.h) fail();
    Handle req{WinHttpOpenRequest(con.h, widen(method).c_str(), widen(path).c_str(), 0, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, s.https ? WINHTTP_FLAG_SECURE : 0)}; if (!req.h) fail();
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;   // a redirect must not carry the token elsewhere
    WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    std::wstring headers = L"Accept: application/json\r\nContent-Type: application/json\r\n";
    if (!token.empty()) headers += L"Authorization: Bearer " + widen(token) + L"\r\n";
    if (!WinHttpSendRequest(req.h, headers.c_str(), (DWORD)-1, body.empty() ? nullptr : (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) || !WinHttpReceiveResponse(req.h, 0)) fail();
    if (cert) { DWORD n = sizeof *cert; if (!WinHttpQueryOption(req.h, WINHTTP_OPTION_SERVER_CERT_CONTEXT, cert, &n)) fail(); }
    Response r; DWORD st = 0, n = sizeof st;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &st, &n, 0); r.status = (int)st;
    for (;;) {
        DWORD avail = 0; if (!WinHttpQueryDataAvailable(req.h, &avail)) fail();
        if (!avail) break;
        size_t at = r.body.size(); if (at + avail > 8u << 20) throw std::runtime_error("The answer of the server is too big.");
        r.body.resize(at + avail); DWORD got = 0; if (!WinHttpReadData(req.h, r.body.data() + at, avail, &got)) fail(); r.body.resize(at + got);
    }
    return r;
}

struct ApiError : std::runtime_error { int status; ApiError(int s, const std::string& m) : std::runtime_error(m), status(s) {} };

// Sends a request to /api/... and returns the decoded answer. Errors carry the message of the server.
inline Json call(const std::string& server, const char* method, const std::string& path, const std::string& token = "", const std::string& body = "") {
    Response r = request(parseServer(server), method, "/api/" + path, token, body);
    Json j;
    try { if (!r.body.empty()) j = parse(r.body); } catch (std::exception&) { if (r.status < 300) throw; }
    if (r.status >= 200 && r.status < 300) return j;
    std::string m = j["message"].str();
    const Json& errors = j["errors"];
    if (!errors.obj.empty() && !errors.obj[0].second.arr.empty()) m = errors.obj[0].second.arr[0].str();
    if (m.empty()) m = "The server refused the request (HTTP " + std::to_string(r.status) + ").";
    throw ApiError(r.status, m);
}

// ------------------------------------------------------------------ commands
// action: "on", "off" or "toggle". The names light01 and relay1 keep the wording the site and the Alexa skill use.
inline std::string outputCommand(const std::string& name, const std::string& action) {
    for (const char* kind : {"light", "relay"}) {
        size_t n = strlen(kind);
        if (name.size() > n && name.compare(0, n, kind) == 0 && name.find_first_not_of("0123456789", n) == std::string::npos) return std::string(kind) + " " + name.substr(n) + " " + action;
    }
    if (name == "door") return "door " + std::string(action == "on" ? "open" : action == "off" ? "close" : "toggle");
    return name + " " + action;
}

// ------------------------------------------------------------------ preparing a board
struct Output { std::string name; int pin; bool activeLow, pwm; };

// one output per line: "name pin [low] [pwm]"
inline std::vector<Output> parseOutputs(const std::string& text) {
    std::vector<Output> v; size_t pos = 0;
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos); pos = e + 1;
        std::vector<std::string> w; std::string cur;
        for (char c : line + " ") { if (isspace((unsigned char)c)) { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += (char)tolower((unsigned char)c); }
        if (w.empty()) continue;
        std::string bad = "Invalid output line: " + line.substr(0, line.find('\r'));
        if (w.size() < 2) throw std::runtime_error(bad);
        Output o{w[0], 0, false, false};
        bool nameOk = o.name.size() <= 31 && islower((unsigned char)o.name[0]);   // the API only keeps readings with these names
        for (char c : o.name) if (!(islower((unsigned char)c) || isdigit((unsigned char)c) || c == '_')) nameOk = false;
        for (const char* reserved : {"status", "reboot", "pulse", "pwm", "custom", "rssi", "uptime", "heap", "light", "relay"}) if (o.name == reserved) nameOk = false;
        if (!nameOk || w[1].size() > 2 || w[1].find_first_not_of("0123456789") != std::string::npos) throw std::runtime_error(bad);
        o.pin = atoi(w[1].c_str());
        for (size_t i = 2; i < w.size(); i++) { if (w[i] == "low") o.activeLow = true; else if (w[i] == "pwm") o.pwm = true; else throw std::runtime_error(bad); }
        for (auto& p : v) if (p.name == o.name || p.pin == o.pin) throw std::runtime_error("Two outputs use the same name or pin.");
        v.push_back(o);
    }
    if (v.empty() || v.size() > 24) throw std::runtime_error("List from 1 to 24 outputs.");
    return v;
}

// text of a C string literal (quotes included)
inline std::string cText(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 32 || c == 127) { char b[8]; snprintf(b, sizeof b, "\\%03o", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}

struct Board { std::string ssid, wifiPassword, server, label, apiKey, rootPem; std::vector<Output> outputs; };

// secrets.h of the sketch in devices/firmware
inline std::string secretsHeader(const Board& b) {
    Server s = parseServer(b.server);
    if (!s.https) throw std::runtime_error("The board needs an https:// server.");
    if (b.ssid.empty()) throw std::runtime_error("Type the name of the Wi-Fi network.");
    if (b.label.size() < 2 || b.label.size() > 60) throw std::runtime_error("The name of the device needs 2 to 60 characters.");
    if (b.apiKey.rfind("whk_", 0) != 0) throw std::runtime_error("Create or paste the API key of this device.");
    if (b.rootPem.find("-----BEGIN CERTIFICATE-----") == std::string::npos || b.rootPem.find(")PEM") != std::string::npos) throw std::runtime_error("Get the root certificate of the server.");
    std::string o = "// Written by WhiteHats Devices. It holds your Wi-Fi password and the key of this device: never publish it.\n#pragma once\n\n";
    o += "#define WIFI_SSID " + cText(b.ssid) + "\n#define WIFI_PASS " + cText(b.wifiPassword) + "\n\n";
    o += "#define WH_HOST " + cText(s.host) + "\n#define WH_PORT " + std::to_string(s.port) + "\n#define WH_DEVICE_LABEL " + cText(b.label) + "\n\n";
    o += "#define WH_API_KEY " + cText(b.apiKey) + "\n#define WH_EMAIL \"\"\n#define WH_PASSWORD \"\"\n\n";
    o += "// {name, pin, active low, pwm}\n#define WH_OUTPUTS";
    for (auto& p : b.outputs) o += " \\\n  {" + cText(p.name) + ", " + std::to_string(p.pin) + ", " + (p.activeLow ? "true" : "false") + ", " + (p.pwm ? "true" : "false") + ", false},";
    std::string pem; for (char c : b.rootPem) if (c != '\r') pem += c;
    if (pem.back() != '\n') pem += '\n';
    o += "\n\nstatic const char WH_ROOT_CA[] PROGMEM = R\"PEM(\n" + pem + ")PEM\";\n";
    return o;
}

// The root certificate that signs the server, in PEM: the board uses it to be sure it talks to the right server.
inline std::string rootCertificate(const std::string& server) {
    Server s = parseServer(server);
    if (!s.https) throw std::runtime_error("The board needs an https:// server.");
    PCCERT_CONTEXT cert = nullptr;
    request(s, "GET", "/api/v1/openapi.json", "", "", &cert);
    CERT_CHAIN_PARA para{}; para.cbSize = sizeof para; PCCERT_CHAIN_CONTEXT chain = nullptr; std::string pem;
    if (CertGetCertificateChain(nullptr, cert, nullptr, cert->hCertStore, &para, 0, nullptr, &chain) && chain->cChain && chain->rgpChain[0]->cElement) {
        auto* simple = chain->rgpChain[0];
        PCCERT_CONTEXT root = simple->rgpElement[simple->cElement - 1]->pCertContext;
        DWORD n = 0; CryptBinaryToStringA(root->pbCertEncoded, root->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, nullptr, &n);
        pem.resize(n); if (n && CryptBinaryToStringA(root->pbCertEncoded, root->cbCertEncoded, CRYPT_STRING_BASE64HEADER | CRYPT_STRING_NOCR, pem.data(), &n)) pem.resize(n); else pem.clear();
    }
    if (chain) CertFreeCertificateChain(chain);
    CertFreeCertificateContext(cert);
    if (pem.empty()) throw std::runtime_error("Could not read the root certificate of the server.");
    return pem;
}

// ------------------------------------------------------------------ saved session
// Only the token is kept (never the password), encrypted by Windows for the current user (DPAPI).
struct Session { std::string server = "https://whitehats.com.br", token, who; };

inline bool saveSession(const std::filesystem::path& file, const Session& s) {
    std::string plain = s.server + "\n" + s.token + "\n" + s.who;
    DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()}, out{};
    if (!CryptProtectData(&in, L"WhiteHats Devices", 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    std::error_code ec; std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc); f.write((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData); SecureZeroMemory(plain.data(), plain.size());
    return (bool)f.flush();
}
inline bool loadSession(const std::filesystem::path& file, Session& s) {
    std::ifstream f(file, std::ios::binary); if (!f) return false;
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    DATA_BLOB in{(DWORD)data.size(), (BYTE*)data.data()}, out{};
    if (!CryptUnprotectData(&in, 0, 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    std::string plain((const char*)out.pbData, out.cbData); SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData);
    size_t a = plain.find('\n'), b = a == std::string::npos ? a : plain.find('\n', a + 1);
    if (b == std::string::npos) return false;
    s.server = plain.substr(0, a); s.token = plain.substr(a + 1, b - a - 1); s.who = plain.substr(b + 1);
    return true;
}

}  // namespace dv
