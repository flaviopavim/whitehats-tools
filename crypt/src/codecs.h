// Hashes, text encodings, classic ciphers and password-based text encryption.
// The text methods give the same results as the tools on the WhiteHats website (same "wh1"/"wh2" format).
#pragma once
#include "whcrypt.h"
#include <fstream>
#include <zlib.h>
#include <functional>
#include <memory>
#include <numeric>

namespace cdc {
using Bytes = std::vector<u8>;
using W16 = std::wstring;
static void fail(const char* m) { throw std::runtime_error(m); }

// ---------------------------------------------------------------- helpers
static std::string to_utf8(const W16& s) { return whc::u8s(s); }
static W16 from_utf8(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); W16 w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w;
}
static Bytes bytes_of(const W16& s) { std::string u = to_utf8(s); return Bytes(u.begin(), u.end()); }
static W16 text_of(const Bytes& b) { return from_utf8(std::string(b.begin(), b.end())); }
static W16 hex(const Bytes& b, const wchar_t* sep = L"") {
    static const wchar_t* d = L"0123456789abcdef"; W16 o; for (size_t i = 0; i < b.size(); i++) { if (i) o += sep; o += d[b[i] >> 4]; o += d[b[i] & 15]; } return o;
}
static int hexval(wchar_t c) { if (c >= '0' && c <= '9') return c - '0'; c |= 32; return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static Bytes unhex(const W16& s) {
    W16 h; for (size_t i = 0; i < s.size(); i++) { wchar_t c = s[i]; if (c == '0' && i + 1 < s.size() && (s[i + 1] | 32) == 'x') { i++; continue; } if (iswspace(c) || c == ':' || c == ',' || c == '-') continue; if (hexval(c) < 0) fail("Invalid hexadecimal text."); h += c; }
    if (h.size() % 2) fail("Invalid hexadecimal text.");
    Bytes b; for (size_t i = 0; i < h.size(); i += 2) b.push_back((u8)(hexval(h[i]) * 16 + hexval(h[i + 1]))); return b;
}
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static W16 base64(const Bytes& b, bool url = false) {
    W16 o; u32 v = 0; int bits = 0; for (u8 c : b) { v = (v << 8) | c; bits += 8; while (bits >= 6) { bits -= 6; o += (wchar_t)B64[(v >> bits) & 63]; } }
    if (bits) o += (wchar_t)B64[(v << (6 - bits)) & 63];
    if (url) for (auto& c : o) c = c == '+' ? L'-' : c == '/' ? L'_' : c; else while (o.size() % 4) o += L'=';
    return o;
}
static Bytes unbase64(const W16& s) {
    Bytes o; u32 v = 0; int bits = 0;
    for (wchar_t c : s) {
        if (iswspace(c) || c == '=') continue; if (c == '-') c = '+'; if (c == '_') c = '/';
        const char* p = c < 128 ? strchr(B64, (char)c) : nullptr; if (!p || !c) fail("Invalid Base64 text.");
        v = (v << 6) | (u32)(p - B64); bits += 6; if (bits >= 8) { bits -= 8; o.push_back((u8)(v >> bits)); }
    }
    return o;
}
static W16 strip_accents(const W16& s) {
    int n = NormalizeString(NormalizationD, s.data(), (int)s.size(), nullptr, 0); if (n <= 0) return s;
    W16 d(n, 0); n = NormalizeString(NormalizationD, s.data(), (int)s.size(), d.data(), n); if (n <= 0) return s; d.resize(n);
    W16 o; for (wchar_t c : d) if (c < 0x300 || c > 0x36F) o += c; return o;
}
static std::vector<W16> split(const W16& s, const wchar_t* seps) { std::vector<W16> v; W16 cur; for (wchar_t c : s) if (wcschr(seps, c)) { if (!cur.empty()) v.push_back(cur); cur.clear(); } else cur += c; if (!cur.empty()) v.push_back(cur); return v; }
static W16 join(const std::vector<W16>& v, const wchar_t* sep) { W16 o; for (size_t i = 0; i < v.size(); i++) { if (i) o += sep; o += v[i]; } return o; }
static bool latin(wchar_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static int mod(int a, int m) { return ((a % m) + m) % m; }
template <class F> static W16 map_alpha(const W16& t, F f) {
    W16 o = t; int n = 0; for (auto& c : o) if (latin(c)) { wchar_t base = c <= 'Z' ? 'A' : 'a'; c = (wchar_t)(base + mod(f(c - base, n++), 26)); } return o;
}
static W16 letters(const W16& s) { W16 o; for (wchar_t c : strip_accents(s)) if (latin(c)) o += (wchar_t)towupper(c); return o; }

// ---------------------------------------------------------------- hashes
static Bytes cng_hash(const wchar_t* alg, const std::function<size_t(u8*, size_t)>& read, const Bytes* key = nullptr) {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_HASH_HANDLE h = nullptr; DWORD len = 0, got = 0;
    if (BCryptOpenAlgorithmProvider(&a, alg, nullptr, key ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0)) fail("Windows does not offer this algorithm.");
    BCryptGetProperty(a, BCRYPT_HASH_LENGTH, (PUCHAR)&len, 4, &got, 0);
    Bytes out(len), buf(1 << 16); bool ok = !BCryptCreateHash(a, &h, nullptr, 0, key ? (PUCHAR)key->data() : nullptr, key ? (ULONG)key->size() : 0, 0);
    for (size_t n; ok && (n = read(buf.data(), buf.size()));) ok = !BCryptHashData(h, buf.data(), (ULONG)n, 0);
    ok = ok && !BCryptFinishHash(h, out.data(), len, 0);
    if (h) BCryptDestroyHash(h); BCryptCloseAlgorithmProvider(a, 0); if (!ok) fail("Windows cryptography failed."); return out;
}
static std::function<size_t(u8*, size_t)> mem_reader(const Bytes& data) {
    auto pos = std::make_shared<size_t>(0);
    return [&data, pos](u8* b, size_t n) { size_t k = std::min(n, data.size() - *pos); if (k) memcpy(b, data.data() + *pos, k); *pos += k; return k; };
}
static Bytes hash_of(const wchar_t* alg, const Bytes& d, const Bytes* key = nullptr) { return cng_hash(alg, mem_reader(d), key); }

// SHA-3 (FIPS 202): Windows only offers it from 24H2 on, so it is implemented here.
struct Sha3 {
    u64 s[25] = {}; size_t rate, pos = 0, outLen;
    explicit Sha3(int bits) : rate(200 - bits / 4), outLen(bits / 8) {}
    static u64 rol(u64 x, int n) { return n ? (x << n) | (x >> (64 - n)) : x; }
    void permute() {
        static const u64 RC[24] = {0x1, 0x8082, 0x800000000000808aULL, 0x8000000080008000ULL, 0x808b, 0x80000001, 0x8000000080008081ULL, 0x8000000000008009ULL, 0x8a, 0x88, 0x80008009, 0x8000000a, 0x8000808b, 0x800000000000008bULL, 0x8000000000008089ULL, 0x8000000000008003ULL, 0x8000000000008002ULL, 0x8000000000000080ULL, 0x800a, 0x800000008000000aULL, 0x8000000080008081ULL, 0x8000000000008080ULL, 0x80000001, 0x8000000080008008ULL};
        static const int ROT[25] = {0, 1, 62, 28, 27, 36, 44, 6, 55, 20, 3, 10, 43, 25, 39, 41, 45, 15, 21, 8, 18, 2, 61, 56, 14};
        for (u64 rc : RC) {
            u64 c[5], d[5], b[25];
            for (int x = 0; x < 5; x++) c[x] = s[x] ^ s[x + 5] ^ s[x + 10] ^ s[x + 15] ^ s[x + 20];
            for (int x = 0; x < 5; x++) d[x] = c[(x + 4) % 5] ^ rol(c[(x + 1) % 5], 1);
            for (int x = 0; x < 5; x++) for (int y = 0; y < 5; y++) b[y + 5 * ((2 * x + 3 * y) % 5)] = rol(s[x + 5 * y] ^ d[x], ROT[x + 5 * y]);
            for (int x = 0; x < 5; x++) for (int y = 0; y < 5; y++) s[x + 5 * y] = b[x + 5 * y] ^ (~b[(x + 1) % 5 + 5 * y] & b[(x + 2) % 5 + 5 * y]);
            s[0] ^= rc;
        }
    }
    void byte(size_t i, u8 v) { s[i / 8] ^= (u64)v << (8 * (i % 8)); }
    void update(const u8* d, size_t n) { for (size_t i = 0; i < n; i++) { byte(pos++, d[i]); if (pos == rate) { permute(); pos = 0; } } }
    Bytes final() { byte(pos, 0x06); byte(rate - 1, 0x80); permute(); Bytes o(outLen); for (size_t i = 0; i < outLen; i++) o[i] = (u8)(s[i / 8] >> (8 * (i % 8))); return o; }
};

struct Digest { const char* name; W16 value; };
// All digests of a text or a file. With a key, the HMAC of the SHA family instead.
static std::vector<Digest> digests(const std::function<std::function<size_t(u8*, size_t)>()>& source, const Bytes& key = {}) {
    std::vector<Digest> v;
    auto cng = [&](const char* name, const wchar_t* alg) { v.push_back({name, hex(cng_hash(alg, source(), key.empty() ? nullptr : &key))}); };
    cng("MD5", BCRYPT_MD5_ALGORITHM); cng("SHA-1", BCRYPT_SHA1_ALGORITHM); cng("SHA-256", BCRYPT_SHA256_ALGORITHM); cng("SHA-384", BCRYPT_SHA384_ALGORITHM); cng("SHA-512", BCRYPT_SHA512_ALGORITHM);
    if (key.empty()) {
        Sha3 a(256), b(512); uLong crc = crc32(0, nullptr, 0), ad = adler32(0, nullptr, 0); Bytes buf(1 << 16); auto read = source();
        for (size_t n; (n = read(buf.data(), buf.size()));) { a.update(buf.data(), n); b.update(buf.data(), n); crc = crc32(crc, buf.data(), (uInt)n); ad = adler32(ad, buf.data(), (uInt)n); }
        v.push_back({"SHA3-256", hex(a.final())}); v.push_back({"SHA3-512", hex(b.final())});
        wchar_t t[16]; swprintf(t, 16, L"%08lx", (unsigned long)crc); v.push_back({"CRC32", t}); swprintf(t, 16, L"%08lx", (unsigned long)ad); v.push_back({"Adler-32", t});
    }
    return v;
}

// ---------------------------------------------------------------- password-based encryption ("wh1"/"wh2", as on the website)
static void random(u8* p, size_t n) { if (BCryptGenRandom(nullptr, p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) fail("Windows cryptography failed."); }
static Bytes pbkdf2_sha256(const Bytes& pw, const Bytes& salt, size_t len) {
    BCRYPT_ALG_HANDLE a = nullptr; Bytes out(len);
    bool ok = !BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) && !BCryptDeriveKeyPBKDF2(a, (PUCHAR)pw.data(), (ULONG)pw.size(), (PUCHAR)salt.data(), (ULONG)salt.size(), 600000, out.data(), (ULONG)len, 0);
    if (a) BCryptCloseAlgorithmProvider(a, 0); if (!ok) fail("Windows cryptography failed."); return out;
}
// mode: "GCM", "CBC" or "CHACHA". The authenticated modes keep the 16-byte tag at the end.
static Bytes crypt_bytes(const std::string& mode, bool enc, const Bytes& key, const Bytes& iv, const Bytes& in) {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE k = nullptr; Bytes out; ULONG got = 0; NTSTATUS st = -1;
    if (!BCryptOpenAlgorithmProvider(&a, mode == "CHACHA" ? L"CHACHA20_POLY1305" : BCRYPT_AES_ALGORITHM, nullptr, 0)) {
        if (mode == "GCM") BCryptSetProperty(a, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
        if (!BCryptGenerateSymmetricKey(a, &k, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0)) {
            if (mode == "CBC") {
                Bytes v = iv; out.resize(in.size() + 16);
                st = enc ? BCryptEncrypt(k, (PUCHAR)in.data(), (ULONG)in.size(), nullptr, v.data(), 16, out.data(), (ULONG)out.size(), &got, BCRYPT_BLOCK_PADDING)
                         : BCryptDecrypt(k, (PUCHAR)in.data(), (ULONG)in.size(), nullptr, v.data(), 16, out.data(), (ULONG)out.size(), &got, BCRYPT_BLOCK_PADDING);
                out.resize(got);
            } else if (enc || in.size() >= 16) {
                size_t n = enc ? in.size() : in.size() - 16; u8 tag[16] = {}, none = 0; if (!enc) memcpy(tag, in.data() + n, 16); out.resize(n);
                BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info; BCRYPT_INIT_AUTH_MODE_INFO(info); info.pbNonce = (PUCHAR)iv.data(); info.cbNonce = (ULONG)iv.size(); info.pbTag = tag; info.cbTag = 16;
                PUCHAR pi = n ? (PUCHAR)in.data() : &none, po = n ? out.data() : &none;
                st = enc ? BCryptEncrypt(k, pi, (ULONG)n, &info, nullptr, 0, po, (ULONG)n, &got, 0) : BCryptDecrypt(k, pi, (ULONG)n, &info, nullptr, 0, po, (ULONG)n, &got, 0);
                if (enc) out.insert(out.end(), tag, tag + 16);
            }
        }
    }
    if (k) BCryptDestroyKey(k); if (a) BCryptCloseAlgorithmProvider(a, 0);
    if (st) fail(enc ? "Encryption failed." : "Could not decrypt: wrong password or damaged text.");
    return out;
}
struct Modern { const wchar_t* id; const char* mode; int bytes, iv; };
static const Modern MODERN[] = {{L"aes-256-gcm", "GCM", 32, 12}, {L"aes-192-gcm", "GCM", 24, 12}, {L"aes-128-gcm", "GCM", 16, 12}, {L"aes-256-cbc", "CBC", 32, 16}, {L"chacha20-poly1305", "CHACHA", 32, 12}};
static W16 seal_text(int algo, const W16& plain, const W16& password) {
    if (password.empty()) fail("Type the password."); const Modern& m = MODERN[algo]; Bytes salt(16), iv(m.iv); random(salt.data(), 16); random(iv.data(), iv.size());
    Bytes c = crypt_bytes(m.mode, true, pbkdf2_sha256(bytes_of(password), salt, m.bytes), iv, bytes_of(plain));
    W16 tail = base64(salt, true) + L"." + base64(iv, true) + L"." + base64(c, true);
    return algo == 0 ? L"wh1." + tail : L"wh2." + W16(m.id) + L"." + tail;
}
static W16 open_text(const W16& token, const W16& password) {
    if (password.empty()) fail("Type the password."); auto p = split(token, L". \r\n\t"); int algo = -1; size_t first = 0;
    if (p.size() == 4 && p[0] == L"wh1") { algo = 0; first = 1; }
    else if (p.size() == 5 && p[0] == L"wh2") { for (int i = 0; i < 5; i++) if (p[1] == MODERN[i].id) algo = i; first = 2; }
    if (algo < 0) fail("Invalid encrypted text: it must start with wh1 or wh2.");
    Bytes salt = unbase64(p[first]), iv = unbase64(p[first + 1]), data = unbase64(p[first + 2]); const Modern& m = MODERN[algo];
    if (salt.size() != 16 || iv.size() != (size_t)m.iv || data.size() < 16) fail("Invalid encrypted text: wrong sizes.");
    return text_of(crypt_bytes(m.mode, false, pbkdf2_sha256(bytes_of(password), salt, m.bytes), iv, data));
}

// ---------------------------------------------------------------- encodings and classic ciphers
static const wchar_t* MORSE[][2] = {{L"A", L".-"}, {L"B", L"-..."}, {L"C", L"-.-."}, {L"D", L"-.."}, {L"E", L"."}, {L"F", L"..-."}, {L"G", L"--."}, {L"H", L"...."}, {L"I", L".."}, {L"J", L".---"}, {L"K", L"-.-"}, {L"L", L".-.."}, {L"M", L"--"}, {L"N", L"-."}, {L"O", L"---"}, {L"P", L".--."}, {L"Q", L"--.-"}, {L"R", L".-."}, {L"S", L"..."}, {L"T", L"-"}, {L"U", L"..-"}, {L"V", L"...-"}, {L"W", L".--"}, {L"X", L"-..-"}, {L"Y", L"-.--"}, {L"Z", L"--.."},
    {L"0", L"-----"}, {L"1", L".----"}, {L"2", L"..---"}, {L"3", L"...--"}, {L"4", L"....-"}, {L"5", L"....."}, {L"6", L"-...."}, {L"7", L"--..."}, {L"8", L"---.."}, {L"9", L"----."},
    {L".", L".-.-.-"}, {L",", L"--..--"}, {L"?", L"..--.."}, {L"'", L".----."}, {L"!", L"-.-.--"}, {L"/", L"-..-."}, {L"(", L"-.--."}, {L")", L"-.--.-"}, {L"&", L".-..."}, {L":", L"---..."}, {L";", L"-.-.-."}, {L"=", L"-...-"}, {L"+", L".-.-."}, {L"-", L"-....-"}, {L"_", L"..--.-"}, {L"\"", L".-..-."}, {L"$", L"...-..-"}, {L"@", L".--.-."}};
static const wchar_t* NATO[] = {L"Alfa", L"Bravo", L"Charlie", L"Delta", L"Echo", L"Foxtrot", L"Golf", L"Hotel", L"India", L"Juliett", L"Kilo", L"Lima", L"Mike", L"November", L"Oscar", L"Papa", L"Quebec", L"Romeo", L"Sierra", L"Tango", L"Uniform", L"Victor", L"Whiskey", L"X-ray", L"Yankee", L"Zulu"};
static const wchar_t* DIGITS[] = {L"Zero", L"Wun", L"Too", L"Tree", L"Fower", L"Fife", L"Six", L"Seven", L"Ait", L"Niner"};
static const W16 BRAILLE = L"\u2801\u2803\u2809\u2819\u2811\u280b\u281b\u2813\u280a\u281a\u2805\u2807\u280d\u281d\u2815\u280f\u281f\u2817\u280e\u281e\u2825\u2827\u283a\u282d\u283d\u2835";
static const char* B32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
static const char* B58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";

static W16 numbers(const Bytes& b, int base) {
    W16 o; int width = base == 2 ? 8 : base == 8 ? 3 : 1;
    for (size_t i = 0; i < b.size(); i++) { W16 n; int v = b[i]; do { n.insert(n.begin(), (wchar_t)(L'0' + v % base)); v /= base; } while (v); while ((int)n.size() < width) n.insert(n.begin(), L'0'); if (i) o += L' '; o += n; }
    return o;
}
static Bytes unnumbers(const W16& s, int base) {
    Bytes b; for (auto& t : split(s, L" ,\r\n\t")) { int v = 0; for (wchar_t c : t) { if (c < '0' || c >= '0' + base) fail("Invalid number for this format."); v = v * base + (c - '0'); if (v > 255) fail("Invalid number for this format."); } b.push_back((u8)v); }
    return b;
}
static W16 base32(const Bytes& b) {
    W16 o; u32 v = 0; int bits = 0; for (u8 c : b) { v = (v << 8) | c; bits += 8; while (bits >= 5) { bits -= 5; o += (wchar_t)B32[(v >> bits) & 31]; } }
    if (bits) o += (wchar_t)B32[(v << (5 - bits)) & 31]; while (o.size() % 8) o += L'='; return o;
}
static Bytes unbase32(const W16& s) {
    Bytes o; u32 v = 0; int bits = 0;
    for (wchar_t c : s) { if (iswspace(c) || c == '=') continue; const char* p = c < 128 && c ? strchr(B32, toupper((char)c)) : nullptr; if (!p) fail("Invalid Base32 text."); v = (v << 5) | (u32)(p - B32); bits += 5; if (bits >= 8) { bits -= 8; o.push_back((u8)(v >> bits)); } }
    return o;
}
static W16 base58(const Bytes& b) {
    size_t zeros = 0; while (zeros < b.size() && !b[zeros]) zeros++; std::vector<int> d;   // base-58 digits, least significant first
    for (size_t i = zeros; i < b.size(); i++) { int carry = b[i]; for (auto& x : d) { carry += x << 8; x = carry % 58; carry /= 58; } while (carry) { d.push_back(carry % 58); carry /= 58; } }
    W16 o(zeros, L'1'); for (auto it = d.rbegin(); it != d.rend(); ++it) o += (wchar_t)B58[*it]; return o;
}
static Bytes unbase58(const W16& s) {
    std::vector<int> d; size_t zeros = 0; bool lead = true;
    for (wchar_t c : s) {
        if (iswspace(c)) continue; const char* p = c < 128 && c ? strchr(B58, (char)c) : nullptr; if (!p) fail("Invalid Base58 text.");
        if (lead && c == '1') { zeros++; continue; } lead = false;
        int carry = (int)(p - B58); for (auto& x : d) { carry += x * 58; x = carry & 255; carry >>= 8; } while (carry) { d.push_back(carry & 255); carry >>= 8; }
    }
    Bytes o(zeros, 0); for (auto it = d.rbegin(); it != d.rend(); ++it) o.push_back((u8)*it); return o;
}
static W16 base85(const Bytes& b) {
    W16 o; for (size_t i = 0; i < b.size(); i += 4) {
        size_t n = std::min<size_t>(4, b.size() - i); u64 v = 0; for (size_t j = 0; j < 4; j++) v = v * 256 + (j < n ? b[i + j] : 0);
        if (!v && n == 4) { o += L'z'; continue; }
        wchar_t c[5]; for (int j = 4; j >= 0; j--) { c[j] = (wchar_t)(33 + v % 85); v /= 85; } o.append(c, n + 1);
    }
    return o;
}
static Bytes unbase85(const W16& in) {
    W16 s; for (wchar_t c : in) if (!iswspace(c)) s += c; if (s.rfind(L"<~", 0) == 0) s = s.substr(2); if (s.size() >= 2 && s.substr(s.size() - 2) == L"~>") s.resize(s.size() - 2);
    Bytes o; std::vector<int> g;
    auto flush = [&] { size_t real = g.size(); while (g.size() < 5) g.push_back(84); u64 v = 0; for (int d : g) v = v * 85 + d; if (v > 0xffffffffULL) fail("Invalid Ascii85 text."); for (size_t j = 0; j + 1 < real; j++) o.push_back((u8)(v >> (24 - 8 * j))); g.clear(); };
    for (wchar_t c : s) { if (c == 'z' && g.empty()) { o.insert(o.end(), 4, 0); continue; } if (c < 33 || c > 117) fail("Invalid Ascii85 text."); g.push_back(c - 33); if (g.size() == 5) flush(); }
    if (g.size() == 1) fail("Invalid Ascii85 text."); if (!g.empty()) flush(); return o;
}
static W16 upper(W16 s) { for (auto& c : s) c = (wchar_t)towupper(c); return s; }
static W16 square25(const W16& key) { W16 o; for (wchar_t c : letters(key) + L"ABCDEFGHIKLMNOPQRSTUVWXYZ") { if (c == 'J') c = 'I'; if (o.find(c) == W16::npos) o += c; } return o; }
static std::vector<int> key_numbers(const W16& key) { std::vector<int> v; for (wchar_t c : letters(key)) v.push_back(c - 'A'); if (v.empty()) fail("Type a key with letters."); return v; }
static int key_int(const W16& key, int def) { return key.empty() ? def : _wtoi(key.c_str()); }
static W16 rc4(const W16& text, const W16& key, bool decrypt, bool isXor) {
    Bytes k = bytes_of(key); if (k.empty()) fail("Type a key.");
    Bytes d = decrypt ? unhex(text) : bytes_of(text);
    if (isXor) for (size_t i = 0; i < d.size(); i++) d[i] ^= k[i % k.size()];
    else {
        u8 S[256]; for (int i = 0; i < 256; i++) S[i] = (u8)i; for (int i = 0, j = 0; i < 256; i++) { j = (j + S[i] + k[i % k.size()]) & 255; std::swap(S[i], S[j]); }
        for (size_t n = 0, a = 0, b = 0; n < d.size(); n++) { a = (a + 1) & 255; b = (b + S[a]) & 255; std::swap(S[a], S[b]); d[n] ^= S[(S[a] + S[b]) & 255]; }
    }
    return decrypt ? text_of(d) : hex(d, L" ");
}

struct Method { const char* name; const char* key; };   // key: hint for the key field, or null when the method has none
static const Method METHODS[] = {
    {"Binary", 0}, {"Octal", 0}, {"Decimal (bytes)", 0}, {"Hexadecimal", 0}, {"Base64", 0}, {"Base64 URL-safe", 0}, {"Base32", 0}, {"Base58", 0}, {"Ascii85 (Base85)", 0}, {"Morse code", 0},
    {"NATO phonetic alphabet", 0}, {"A1Z26 (letters to numbers)", 0}, {"Braille", 0}, {"Unicode escape (\\u)", 0}, {"HTML entities", 0}, {"URL (percent-encoding)", 0}, {"Reversed text", 0}, {"Leetspeak (1337)", 0},
    {"ROT13", 0}, {"ROT5 (numbers)", 0}, {"ROT18", 0}, {"ROT47", 0}, {"Caesar cipher", "shift (3)"}, {"Atbash", 0}, {"Affine cipher", "a,b (5,8)"}, {"Keyword substitution", "keyword"}, {"Bacon cipher", 0}, {"Polybius square", "keyword (optional)"},
    {"Vigen\xC3\xA8re", "keyword"}, {"Beaufort", "keyword"}, {"Autokey", "keyword"}, {"Playfair", "keyword"}, {"Rail fence", "rails (3)"}, {"Columnar transposition", "keyword"}, {"XOR with a key", "key"}, {"RC4 (legacy)", "key"},
    {"AES-256-GCM", "password"}, {"AES-192-GCM", "password"}, {"AES-128-GCM", "password"}, {"AES-256-CBC", "password"}, {"ChaCha20-Poly1305", "password"}};
enum { M_BIN, M_OCT, M_DEC, M_HEX, M_B64, M_B64U, M_B32, M_B58, M_B85, M_MORSE, M_NATO, M_A1Z26, M_BRAILLE, M_UNI, M_HTML, M_URL, M_REV, M_LEET, M_ROT13, M_ROT5, M_ROT18, M_ROT47, M_CAESAR, M_ATBASH, M_AFFINE, M_KEYWORD, M_BACON, M_POLYBIUS, M_VIGENERE, M_BEAUFORT, M_AUTOKEY, M_PLAYFAIR, M_RAIL, M_COLUMNAR, M_XOR, M_RC4, M_MODERN, M_COUNT = M_MODERN + 5 };
static_assert(sizeof METHODS / sizeof *METHODS == M_COUNT, "method list");
// 0 = only an encoding (no secrecy), 1 = classic or obsolete cipher (breakable), 2 = real encryption
static int strength(int m) { return m >= M_MODERN ? 2 : (m >= M_ROT13 ? 1 : 0); }

static W16 run(int m, const W16& t, const W16& key, bool dec) {
    if (m >= M_MODERN) return dec ? open_text(t, key) : seal_text(m - M_MODERN, t, key);
    W16 o;
    switch (m) {
    case M_BIN: return dec ? text_of(unnumbers(t, 2)) : numbers(bytes_of(t), 2);
    case M_OCT: return dec ? text_of(unnumbers(t, 8)) : numbers(bytes_of(t), 8);
    case M_DEC: return dec ? text_of(unnumbers(t, 10)) : numbers(bytes_of(t), 10);
    case M_HEX: return dec ? text_of(unhex(t)) : hex(bytes_of(t), L" ");
    case M_B64: case M_B64U: return dec ? text_of(unbase64(t)) : base64(bytes_of(t), m == M_B64U);
    case M_B32: return dec ? text_of(unbase32(t)) : base32(bytes_of(t));
    case M_B58: return dec ? text_of(unbase58(t)) : base58(bytes_of(t));
    case M_B85: return dec ? text_of(unbase85(t)) : base85(bytes_of(t));
    case M_MORSE: {
        std::vector<W16> words;
        if (!dec) { for (auto& w : split(upper(strip_accents(t)), L" \r\n\t")) { std::vector<W16> v; for (wchar_t c : w) for (auto& e : MORSE) if (c == e[0][0]) v.push_back(e[1]); if (!v.empty()) words.push_back(join(v, L" ")); } return join(words, L" / "); }
        for (auto& w : split(t, L"/|\r\n")) { W16 word; for (auto& code : split(w, L" \t")) { const wchar_t* ch = L"?"; for (auto& e : MORSE) if (code == e[1]) ch = e[0]; word += ch; } if (!word.empty()) words.push_back(word); }
        return join(words, L" ");
    }
    case M_NATO: {
        std::vector<W16> words;
        if (!dec) { for (auto& w : split(upper(strip_accents(t)), L" \r\n\t")) { std::vector<W16> v; for (wchar_t c : w) if (c >= 'A' && c <= 'Z') v.push_back(NATO[c - 'A']); else if (c >= '0' && c <= '9') v.push_back(DIGITS[c - '0']); if (!v.empty()) words.push_back(join(v, L" ")); } return join(words, L" / "); }
        for (auto& w : split(t, L"/")) { W16 word; for (auto& s : split(w, L" \r\n\t")) { wchar_t ch = '?'; for (int i = 0; i < 26; i++) if (!_wcsicmp(s.c_str(), NATO[i])) ch = (wchar_t)('A' + i); for (int i = 0; i < 10; i++) if (!_wcsicmp(s.c_str(), DIGITS[i])) ch = (wchar_t)('0' + i); word += ch; } words.push_back(word); }
        return join(words, L" ");
    }
    case M_A1Z26: {
        std::vector<W16> words;
        if (!dec) { for (auto& w : split(upper(strip_accents(t)), L" \r\n\t")) { std::vector<W16> v; for (wchar_t c : w) if (c >= 'A' && c <= 'Z') v.push_back(std::to_wstring(c - 64)); if (!v.empty()) words.push_back(join(v, L"-")); } return join(words, L" "); }
        for (auto& w : split(t, L" /\r\n\t")) { W16 word; for (auto& n : split(w, L"-,")) { int v = _wtoi(n.c_str()); if (v < 1 || v > 26) fail("Numbers must be between 1 and 26."); word += (wchar_t)(64 + v); } words.push_back(word); }
        return join(words, L" ");
    }
    case M_BRAILLE: {
        bool num = false;
        if (!dec) { for (wchar_t c : strip_accents(t)) { c = (wchar_t)towlower(c); if (c >= '0' && c <= '9') { if (!num) o += L'\u283c'; o += BRAILLE[c == '0' ? 9 : c - '1']; num = true; continue; } num = false; if (c >= 'a' && c <= 'z') o += BRAILLE[c - 'a']; else if (c == ' ' || c == '\n' || c == '\r') o += c; } return o; }
        for (wchar_t c : t) { if (c == L'\u283c') { num = true; continue; } size_t i = BRAILLE.find(c); if (i == W16::npos) { num = false; o += c; } else if (num) o += i < 9 ? (wchar_t)('1' + i) : i == 9 ? L'0' : L'?'; else o += (wchar_t)('a' + i); }
        return o;
    }
    case M_UNI: {
        if (!dec) { for (wchar_t c : t) { wchar_t b[8]; swprintf(b, 8, L"\\u%04x", c); o += b; } return o; }
        for (size_t i = 0; i < t.size(); i++) {
            int len = i + 1 < t.size() && t[i] == '\\' ? (t[i + 1] == 'u' ? 4 : t[i + 1] == 'x' ? 2 : 0) : 0; int v = 0; bool good = len && i + 1 + len < t.size();
            for (int k = 0; good && k < len; k++) { int h = hexval(t[i + 2 + k]); if (h < 0) good = false; else v = v * 16 + h; }
            if (good) { o += (wchar_t)v; i += 1 + len; } else o += t[i];
        }
        return o;
    }
    case M_HTML: {
        if (!dec) { for (size_t i = 0; i < t.size(); i++) { u32 c = t[i]; if (c >= 0xD800 && c < 0xDC00 && i + 1 < t.size()) c = 0x10000 + ((c - 0xD800) << 10) + (t[++i] - 0xDC00); if (c > 126 || (c < 128 && strchr("&<>\"'", (int)c) && c)) o += L"&#" + std::to_wstring(c) + L";"; else o += (wchar_t)c; } return o; }
        for (size_t i = 0; i < t.size(); i++) {
            size_t end = t[i] == '&' ? t.find(L';', i) : W16::npos; if (end == W16::npos || end - i > 10) { o += t[i]; continue; }
            W16 n = t.substr(i + 1, end - i - 1); u32 c = n == L"amp" ? '&' : n == L"lt" ? '<' : n == L"gt" ? '>' : n == L"quot" ? '"' : n == L"apos" ? '\'' : n == L"nbsp" ? ' ' : 0;
            if (!c && n.size() > 1 && n[0] == '#') c = (n[1] | 32) == 'x' ? wcstoul(n.c_str() + 2, nullptr, 16) : wcstoul(n.c_str() + 1, nullptr, 10);
            if (!c || c > 0x10FFFF) { o += t[i]; continue; }
            if (c > 0xFFFF) { c -= 0x10000; o += (wchar_t)(0xD800 + (c >> 10)); o += (wchar_t)(0xDC00 + (c & 0x3FF)); } else o += (wchar_t)c; i = end;
        }
        return o;
    }
    case M_URL: {
        if (!dec) { for (u8 c : bytes_of(t)) if (isalnum(c) || (c && strchr("-_.!~*'()", c))) o += (wchar_t)c; else { wchar_t b[4]; swprintf(b, 4, L"%%%02X", c); o += b; } return o; }
        Bytes b, in = bytes_of(t); for (size_t i = 0; i < in.size(); i++) if (in[i] == '%') { if (i + 2 >= in.size() || hexval(in[i + 1]) < 0 || hexval(in[i + 2]) < 0) fail("Invalid percent-encoding."); b.push_back((u8)(hexval(in[i + 1]) * 16 + hexval(in[i + 2]))); i += 2; } else b.push_back(in[i]);
        return text_of(b);
    }
    case M_REV: o.assign(t.rbegin(), t.rend()); for (size_t i = 0; i + 1 < o.size(); i++) if (o[i] >= 0xDC00 && o[i] < 0xE000 && o[i + 1] >= 0xD800 && o[i + 1] < 0xDC00) std::swap(o[i], o[i + 1]); return o;
    case M_LEET: { const wchar_t* from = L"aeiostbg"; const wchar_t* to = L"43105789"; o = t; for (auto& c : o) { const wchar_t* p = wcschr(dec ? to : from, dec ? c : (wchar_t)towlower(c)); if (p && c) c = (dec ? from : to)[p - (dec ? to : from)]; } return o; }
    case M_ROT13: return map_alpha(t, [](int x, int) { return x + 13; });
    case M_ROT5: case M_ROT18: o = m == M_ROT18 ? map_alpha(t, [](int x, int) { return x + 13; }) : t; for (auto& c : o) if (c >= '0' && c <= '9') c = (wchar_t)('0' + (c - '0' + 5) % 10); return o;
    case M_ROT47: o = t; for (auto& c : o) if (c >= '!' && c <= '~') c = (wchar_t)(33 + (c - 33 + 47) % 94); return o;
    case M_CAESAR: { int k = key_int(key, 3) % 26; return map_alpha(t, [&](int x, int) { return x + (dec ? -k : k); }); }
    case M_ATBASH: return map_alpha(t, [](int x, int) { return 25 - x; });
    case M_AFFINE: {
        auto p = split(key.empty() ? W16(L"5,8") : key, L", "); int a = p.empty() ? 5 : _wtoi(p[0].c_str()), b = p.size() > 1 ? _wtoi(p[1].c_str()) : 0, inv = 0;
        for (int i = 1; i < 26; i++) if (mod(a * i, 26) == 1) inv = i; if (!inv) fail("The first number must have no common factor with 26 (1, 3, 5, 7, 9, 11, 15, 17, 19, 21, 23 or 25).");
        return map_alpha(t, [&](int x, int) { return dec ? inv * (x - b) : a * x + b; });
    }
    case M_KEYWORD: {
        if (letters(key).empty()) fail("Type a key with letters."); W16 a; for (wchar_t c : letters(key) + L"ABCDEFGHIJKLMNOPQRSTUVWXYZ") if (a.find(c) == W16::npos) a += c;
        return map_alpha(t, [&](int x, int) { return dec ? (int)a.find((wchar_t)('A' + x)) : (int)(a[x] - 'A'); });
    }
    case M_BACON: {
        if (!dec) { std::vector<W16> v; for (wchar_t c : letters(t)) { W16 g; for (int i = 4; i >= 0; i--) g += ((c - 'A') >> i) & 1 ? L'B' : L'A'; v.push_back(g); } return join(v, L" "); }
        W16 bits; for (wchar_t c : upper(t)) if (c == 'A' || c == '0') bits += L'0'; else if (c == 'B' || c == '1') bits += L'1';
        if (bits.size() % 5) fail("The length must be a multiple of 5.");
        for (size_t i = 0; i < bits.size(); i += 5) { int v = 0; for (int k = 0; k < 5; k++) v = v * 2 + (bits[i + k] - '0'); o += v < 26 ? (wchar_t)('A' + v) : L'?'; } return o;
    }
    case M_POLYBIUS: {
        W16 sq = square25(key); std::vector<W16> words;
        if (!dec) { for (auto& w : split(upper(strip_accents(t)), L" \r\n\t")) { std::vector<W16> v; for (wchar_t c : w) { size_t i = sq.find(c == 'J' ? L'I' : c); if (i != W16::npos) v.push_back(std::to_wstring(i / 5 + 1) + std::to_wstring(i % 5 + 1)); } if (!v.empty()) words.push_back(join(v, L" ")); } return join(words, L" / "); }
        for (auto& w : split(t, L"/")) { W16 d, word; for (wchar_t c : w) if (iswdigit(c)) d += c; for (size_t i = 0; i + 1 < d.size(); i += 2) { int r = d[i] - '0', c = d[i + 1] - '0'; word += r >= 1 && r <= 5 && c >= 1 && c <= 5 ? sq[(r - 1) * 5 + c - 1] : L'?'; } words.push_back(word); }
        return join(words, L" ");
    }
    case M_VIGENERE: { auto k = key_numbers(key); return map_alpha(t, [&](int x, int n) { return dec ? x - k[n % k.size()] : x + k[n % k.size()]; }); }
    case M_BEAUFORT: { auto k = key_numbers(key); return map_alpha(t, [&](int x, int n) { return k[n % k.size()] - x; }); }
    case M_AUTOKEY: { auto k = key_numbers(key); return map_alpha(t, [&](int x, int n) { int y = mod(dec ? x - k[n] : x + k[n], 26); k.push_back(dec ? y : x); return y; }); }
    case M_PLAYFAIR: {
        W16 sq = square25(key), s = letters(t); for (auto& c : s) if (c == 'J') c = 'I';
        std::vector<W16> pairs;
        if (dec) { if (s.size() % 2) fail("Playfair text has an even number of letters."); for (size_t i = 0; i < s.size(); i += 2) pairs.push_back(s.substr(i, 2)); }
        else for (size_t i = 0; i < s.size();) { wchar_t a = s[i], b = i + 1 < s.size() ? s[i + 1] : 0; if (!b || a == b) { pairs.push_back(W16{a, a == 'X' ? L'Q' : L'X'}); i++; } else { pairs.push_back(W16{a, b}); i += 2; } }
        int d = dec ? 4 : 1; std::vector<W16> out;
        for (auto& p : pairs) { int i = (int)sq.find(p[0]), j = (int)sq.find(p[1]), r1 = i / 5, c1 = i % 5, r2 = j / 5, c2 = j % 5;
            if (r1 == r2) out.push_back({sq[r1 * 5 + (c1 + d) % 5], sq[r2 * 5 + (c2 + d) % 5]}); else if (c1 == c2) out.push_back({sq[((r1 + d) % 5) * 5 + c1], sq[((r2 + d) % 5) * 5 + c2]}); else out.push_back({sq[r1 * 5 + c2], sq[r2 * 5 + c1]}); }
        return join(out, L" ");
    }
    case M_RAIL: case M_COLUMNAR: {
        std::vector<size_t> order(t.size()); std::iota(order.begin(), order.end(), 0); std::vector<int> group(t.size());
        if (m == M_RAIL) { int rails = std::max(1, key_int(key, 3)), r = 0, dir = 1; for (size_t i = 0; i < t.size(); i++) { group[i] = r; if (rails > 1) { if (r == 0) dir = 1; else if (r == rails - 1) dir = -1; r += dir; } } }
        else { W16 k; for (wchar_t c : upper(key)) if (!iswspace(c)) k += c; if (k.size() < 2) fail("The keyword needs at least 2 characters.");
            std::vector<size_t> cols(k.size()); std::iota(cols.begin(), cols.end(), 0); std::stable_sort(cols.begin(), cols.end(), [&](size_t a, size_t b) { return k[a] < k[b]; });
            std::vector<int> rank(k.size()); for (size_t i = 0; i < cols.size(); i++) rank[cols[i]] = (int)i; for (size_t i = 0; i < t.size(); i++) group[i] = rank[i % k.size()]; }
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return group[a] < group[b]; });
        o = t; for (size_t i = 0; i < order.size(); i++) if (dec) o[order[i]] = t[i]; else o[i] = t[order[i]];
        return o;
    }
    case M_XOR: return rc4(t, key, dec, true);
    case M_RC4: return rc4(t, key, dec, false);
    }
    return o;
}
}
