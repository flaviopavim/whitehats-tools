#pragma once
// WhiteHats Crypt: files and folders in a single password-protected .whz. Same format as the WhiteHats app encryption:
//   header (40 bytes): "WHCRYPT1" | flags(bit0 = gzip) | logN | r | p | salt(16) | nonce prefix(8) | chunk size(4)
//   chunks: u32 (bit 31 = last; rest = length) | ciphertext | GCM tag(16)
// Key: scrypt(password as NFKC UTF-8). AES-256-GCM over 1 MiB chunks; the header and the "last chunk" mark are authenticated.
// Content: [gzip of] an archive with the paths (names are encrypted too). Nothing is overwritten when opening.
#include "core.h"
#include <windows.h>
#include <bcrypt.h>
#include <zlib.h>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace whc {

static const u32 CHUNK = 1u << 20; static const int HEADER = 40, TAG = 16; static const u32 FINAL_BIT = 0x80000000u;
static const wchar_t* EXT = L".whz";
static const wchar_t* OLD_EXT = L".wh"; // used up to 2.6.0: still opens, never written
// length of the encrypted-file extension at the end of a name (0 if it has none)
static size_t ext_len(const std::wstring& name) {
    for (const wchar_t* e : {EXT, OLD_EXT}) { size_t n = wcslen(e); if (name.size() > n && !_wcsicmp(name.c_str() + name.size() - n, e)) return n; }
    return 0;
}

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct Result { std::wstring output; u64 files = 0, dirs = 0, bytes = 0, skipped = 0; std::vector<std::string> errors; };

// ---------------------------------------------------------------- caminhos
static std::wstring full_path(const std::wstring& p) {
    std::wstring b(32768, 0); DWORD n = GetFullPathNameW(p.c_str(), (DWORD)b.size(), b.data(), nullptr); b.resize(n);
    while (b.size() > 3 && b.back() == L'\\') b.pop_back(); return b;
}
// \\?\ prefix to accept long paths
static std::wstring lp(const std::wstring& p) {
    if (p.rfind(L"\\\\?\\", 0) == 0) return p;
    if (p.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    return L"\\\\?\\" + p;
}
static bool exists(const std::wstring& p) { return GetFileAttributesW(lp(p).c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::wstring parent_of(const std::wstring& p) { auto s = p.find_last_of(L'\\'); return s == std::wstring::npos ? L"." : p.substr(0, s); }
static std::wstring name_of(const std::wstring& p) { auto s = p.find_last_of(L'\\'); return s == std::wstring::npos ? p : p.substr(s + 1); }
static std::string u8s(const std::wstring& w) { return utf8((const char16_t*)w.data(), w.size()); }
// primeiro nome livre: "x.whz", "x (1).whz"...
static std::wstring unique_path(const std::wstring& base, const std::wstring& ext) {
    for (int i = 0; i < 1000; i++) { std::wstring c = base + (i ? L" (" + std::to_wstring(i) + L")" : L"") + ext; if (!exists(c)) return c; }
    throw Error("Could not pick a free name.");
}
static std::wstring default_output(const std::vector<std::wstring>& roots) {
    std::wstring dir = parent_of(roots[0]);
    if (roots.size() == 1) { std::wstring n = name_of(roots[0]); if (n.empty() || n.back() == L':') n = L"WhiteHats"; return unique_path(dir + L"\\" + n, EXT); }
    return unique_path(dir + L"\\WhiteHats-" + std::to_wstring(roots.size()) + L"-items", EXT);
}

// Can files be created in this folder? (Public Desktop, Program Files and read-only media say no.)
static bool can_write(const std::wstring& dir) {
    std::wstring probe = dir + L"\\~wh" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()) + L".tmp";
    HANDLE h = CreateFileW(lp(probe).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true;
}
// same file name, in another folder
static std::wstring moved_to(const std::wstring& path, const std::wstring& dir) { return dir.empty() ? path : full_path(dir) + L"\\" + name_of(path); }

struct Handle {
    HANDLE h; explicit Handle(HANDLE x = INVALID_HANDLE_VALUE) : h(x) {} ~Handle() { close(); }
    void close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
    Handle(const Handle&) = delete; Handle& operator=(const Handle&) = delete;
};
static void write_all(HANDLE h, const void* d, size_t n) {
    const u8* p = (const u8*)d; while (n) { DWORD w = 0, part = (DWORD)std::min<size_t>(n, 1u << 24); if (!WriteFile(h, p, part, &w, nullptr) || !w) throw Error("Could not write (check free space and permissions)."); p += w; n -= w; }
}

// ---------------------------------------------------------------- password, key and cipher
static std::string password_bytes(const std::wstring& pw) {
    if (pw.empty()) return {};
    int n = NormalizeString(NormalizationKC, pw.data(), (int)pw.size(), nullptr, 0); if (n <= 0) return u8s(pw);
    std::wstring o(n, 0); n = NormalizeString(NormalizationKC, pw.data(), (int)pw.size(), o.data(), n); if (n <= 0) return u8s(pw);
    o.resize(n); std::string r = u8s(o); SecureZeroMemory(o.data(), o.size() * 2); return r;
}
static void random_bytes(u8* p, size_t n) { if (BCryptGenRandom(nullptr, p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) throw Error("Could not generate random numbers."); }

static void pbkdf2(const std::string& pw, const u8* salt, size_t ns, u8* out, size_t n) {
    BCRYPT_ALG_HANDLE a = nullptr; if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0) throw Error("Windows cryptography failed.");
    NTSTATUS s = BCryptDeriveKeyPBKDF2(a, (PUCHAR)pw.data(), (ULONG)pw.size(), (PUCHAR)salt, (ULONG)ns, 1, out, (ULONG)n, 0);
    BCryptCloseAlgorithmProvider(a, 0); if (s != 0) throw Error("Windows cryptography failed.");
}
static void salsa8(u32 B[16]) {
    u32 x[16]; memcpy(x, B, 64);
    #define WH_R(a, b) (((a) << (b)) | ((a) >> (32 - (b))))
    for (int i = 0; i < 8; i += 2) {
        x[4] ^= WH_R(x[0] + x[12], 7); x[8] ^= WH_R(x[4] + x[0], 9); x[12] ^= WH_R(x[8] + x[4], 13); x[0] ^= WH_R(x[12] + x[8], 18);
        x[9] ^= WH_R(x[5] + x[1], 7); x[13] ^= WH_R(x[9] + x[5], 9); x[1] ^= WH_R(x[13] + x[9], 13); x[5] ^= WH_R(x[1] + x[13], 18);
        x[14] ^= WH_R(x[10] + x[6], 7); x[2] ^= WH_R(x[14] + x[10], 9); x[6] ^= WH_R(x[2] + x[14], 13); x[10] ^= WH_R(x[6] + x[2], 18);
        x[3] ^= WH_R(x[15] + x[11], 7); x[7] ^= WH_R(x[3] + x[15], 9); x[11] ^= WH_R(x[7] + x[3], 13); x[15] ^= WH_R(x[11] + x[7], 18);
        x[1] ^= WH_R(x[0] + x[3], 7); x[2] ^= WH_R(x[1] + x[0], 9); x[3] ^= WH_R(x[2] + x[1], 13); x[0] ^= WH_R(x[3] + x[2], 18);
        x[6] ^= WH_R(x[5] + x[4], 7); x[7] ^= WH_R(x[6] + x[5], 9); x[4] ^= WH_R(x[7] + x[6], 13); x[5] ^= WH_R(x[4] + x[7], 18);
        x[11] ^= WH_R(x[10] + x[9], 7); x[8] ^= WH_R(x[11] + x[10], 9); x[9] ^= WH_R(x[8] + x[11], 13); x[10] ^= WH_R(x[9] + x[8], 18);
        x[12] ^= WH_R(x[15] + x[14], 7); x[13] ^= WH_R(x[12] + x[15], 9); x[14] ^= WH_R(x[13] + x[12], 13); x[15] ^= WH_R(x[14] + x[13], 18);
    }
    #undef WH_R
    for (int i = 0; i < 16; i++) B[i] += x[i];
}
static void block_mix(const u32* B, u32* Y, u32 r) {
    u32 X[16]; memcpy(X, B + (2 * r - 1) * 16, 64);
    for (u32 i = 0; i < 2 * r; i++) { for (int k = 0; k < 16; k++) X[k] ^= B[i * 16 + k]; salsa8(X); memcpy(Y + (i / 2 + (i & 1) * r) * 16, X, 64); }
}
static std::vector<u8> scrypt(const std::string& pw, const u8* salt, size_t ns, int logN, u32 r, u32 p, size_t len) {
    u64 N = 1ull << logN; size_t words = 32 * (size_t)r; std::vector<u8> B((size_t)p * 128 * r);
    pbkdf2(pw, salt, ns, B.data(), B.size());
    std::vector<u32> V((size_t)N * words), X(words), Y(words);
    for (u32 i = 0; i < p; i++) {
        memcpy(X.data(), B.data() + i * 128 * r, words * 4);
        for (u64 j = 0; j < N; j++) { memcpy(&V[(size_t)j * words], X.data(), words * 4); block_mix(X.data(), Y.data(), r); X.swap(Y); }
        for (u64 j = 0; j < N; j++) { u64 k = X[(2 * r - 1) * 16] & (N - 1); for (size_t w = 0; w < words; w++) X[w] ^= V[(size_t)k * words + w]; block_mix(X.data(), Y.data(), r); X.swap(Y); }
        memcpy(B.data() + i * 128 * r, X.data(), words * 4);
    }
    std::vector<u8> out(len); pbkdf2(pw, B.data(), B.size(), out.data(), len);
    SecureZeroMemory(V.data(), V.size() * 4); SecureZeroMemory(B.data(), B.size()); return out;
}

struct Gcm {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE k = nullptr;
    explicit Gcm(std::vector<u8>& key) {
        bool ok = BCryptOpenAlgorithmProvider(&a, BCRYPT_AES_ALGORITHM, nullptr, 0) == 0 && BCryptSetProperty(a, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0) == 0 && BCryptGenerateSymmetricKey(a, &k, nullptr, 0, key.data(), (ULONG)key.size(), 0) == 0;
        SecureZeroMemory(key.data(), key.size()); if (!ok) throw Error("Windows cryptography failed.");
    }
    ~Gcm() { if (k) BCryptDestroyKey(k); if (a) BCryptCloseAlgorithmProvider(a, 0); }
    // header + "last" byte = authenticated data; nonce = prefix + counter
    bool run(bool enc, const u8* header, u32 counter, bool final, const u8* in, u32 n, u8* out, u8* tag) {
        u8 nonce[12]; memcpy(nonce, header + 28, 8); for (int i = 0; i < 4; i++) nonce[8 + i] = (u8)(counter >> (24 - 8 * i));
        u8 aad[HEADER + 1]; memcpy(aad, header, HEADER); aad[HEADER] = final ? 1 : 0;
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info; BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = nonce; info.cbNonce = 12; info.pbAuthData = aad; info.cbAuthData = sizeof aad; info.pbTag = tag; info.cbTag = TAG;
        u8 none = 0; ULONG got = 0; PUCHAR pin = n ? (PUCHAR)in : &none, pout = n ? out : &none;
        NTSTATUS s = enc ? BCryptEncrypt(k, pin, n, &info, nullptr, 0, pout, n, &got, 0) : BCryptDecrypt(k, pin, n, &info, nullptr, 0, pout, n, &got, 0);
        return s == 0;
    }
};

// ---------------------------------------------------------------- cifrar
struct Sealer {
    HANDLE out; Gcm& gcm; const u8* header; std::vector<u8> buf, ct; u32 counter = 0;
    Sealer(HANDLE o, Gcm& g, const u8* h) : out(o), gcm(g), header(h), ct(CHUNK) { buf.reserve(CHUNK); }
    void seal(bool final) {
        u8 tag[TAG], head[4]; u32 n = (u32)buf.size();
        if (!gcm.run(true, header, counter++, final, buf.data(), n, ct.data(), tag)) throw Error("Encryption failed.");
        u32 w = n | (final ? FINAL_BIT : 0); for (int i = 0; i < 4; i++) head[i] = (u8)(w >> (24 - 8 * i));
        write_all(out, head, 4); write_all(out, ct.data(), n); write_all(out, tag, TAG); buf.clear();
    }
    void put(const u8* d, size_t n) { while (n) { size_t part = std::min<size_t>(n, CHUNK - buf.size()); buf.insert(buf.end(), d, d + part); d += part; n -= part; if (buf.size() == CHUNK) seal(false); } }
};
struct Packer {   // pacote -> [gzip] -> blocos cifrados
    Sealer& s; bool gz; z_stream z{}; std::vector<u8> zb;
    Packer(Sealer& sl, bool compress) : s(sl), gz(compress), zb(1u << 18) { if (gz && deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) != Z_OK) throw Error("Could not start compression."); }
    ~Packer() { if (gz) deflateEnd(&z); }
    void flush_z(int mode) { do { z.next_out = zb.data(); z.avail_out = (uInt)zb.size(); if (deflate(&z, mode) == Z_STREAM_ERROR) throw Error("Compression failed."); s.put(zb.data(), zb.size() - z.avail_out); } while (z.avail_out == 0); }
    void put(const void* d, size_t n) { if (!gz) { s.put((const u8*)d, n); return; } z.next_in = (Bytef*)d; z.avail_in = (uInt)n; flush_z(Z_NO_FLUSH); }
    void finish() { if (gz) { z.next_in = nullptr; z.avail_in = 0; flush_z(Z_FINISH); } s.seal(true); }
    void entry(u8 type, const std::string& name, double ms, u64 size) {
        if (name.size() > 65535) throw Error("Path too long.");
        std::string h; h += (char)type; h += (char)(name.size() >> 8); h += (char)name.size(); h += name;
        u64 bits; memcpy(&bits, &ms, 8); for (int i = 7; i >= 0; i--) h += (char)(bits >> (8 * i));
        if (type == 1) for (int i = 7; i >= 0; i--) h += (char)(size >> (8 * i));
        put(h.data(), h.size());
    }
};

static double ft_ms(const FILETIME& f) { u64 t = ((u64)f.dwHighDateTime << 32) | f.dwLowDateTime; return t ? ((double)t - 116444736000000000.0) / 1e4 : 0; }
// symbolic link or junction: neither followed nor stored (cloud placeholders are reparse points too, but they are included)
static bool is_link(const WIN32_FIND_DATAW& d) { return (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 == IO_REPARSE_TAG_SYMLINK || d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT); }
static bool stat_of(const std::wstring& p, WIN32_FIND_DATAW& d) { HANDLE h = FindFirstFileW(lp(p).c_str(), &d); if (h == INVALID_HANDLE_VALUE) return false; FindClose(h); return true; }
static std::vector<std::wstring> children(const std::wstring& p, bool& ok) {
    std::vector<std::wstring> v; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((lp(p) + L"\\*").c_str(), &d); ok = h != INVALID_HANDLE_VALUE; if (!ok) return v;
    do { if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) v.push_back(d.cFileName); } while (FindNextFileW(h, &d));
    FindClose(h); std::sort(v.begin(), v.end()); return v;
}
static void check_cancel(Control& c) { if (c.cancel) throw Error("Cancelled."); }

static u64 total_size(const std::wstring& p, Control& c) {
    check_cancel(c); WIN32_FIND_DATAW d; if (!stat_of(p, d) || is_link(d)) return 0;
    if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return ((u64)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    u64 n = 0; bool ok; for (auto& k : children(p, ok)) n += total_size(p + L"\\" + k, c); return n;
}

struct Walk {
    Packer& pk; Control& ctl; Result& r; std::wstring skip; u64 total; std::vector<u8> buf = std::vector<u8>(1u << 18);
    void go(const std::wstring& path, const std::string& rel) {
        check_cancel(ctl); if (!_wcsicmp(path.c_str(), skip.c_str())) return;
        WIN32_FIND_DATAW d; if (!stat_of(path, d)) { r.errors.push_back(rel + ": could not be read"); return; }
        if (is_link(d)) { r.skipped++; return; }
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            bool ok; auto kids = children(path, ok); if (!ok) { r.errors.push_back(rel + ": could not be read"); return; }
            pk.entry(2, rel, ft_ms(d.ftLastWriteTime), 0); r.dirs++;
            for (auto& k : kids) go(path + L"\\" + k, rel + "/" + u8s(k));
            return;
        }
        Handle f(CreateFileW(lp(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        if (!f) { r.errors.push_back(rel + ": could not be read (in use or no permission)"); return; }
        LARGE_INTEGER sz{}; if (!GetFileSizeEx(f.h, &sz)) { r.errors.push_back(rel + ": could not be read"); return; }
        u64 left = (u64)sz.QuadPart; pk.entry(1, rel, ft_ms(d.ftLastWriteTime), left); bool bad = false;
        while (left) {
            check_cancel(ctl); DWORD want = (DWORD)std::min<u64>(left, buf.size()), got = 0;
            if (!bad && (!ReadFile(f.h, buf.data(), want, &got, nullptr) || !got)) { bad = true; r.errors.push_back(rel + ": the file changed or failed while being read"); }
            if (bad) { memset(buf.data(), 0, want); got = want; }   // pad with zeros so the archive stays valid
            pk.put(buf.data(), got); left -= got; r.bytes += got; ctl.progress(r.bytes, std::max(total, r.bytes), rel);
        }
        r.files++;
    }
};

static Result encrypt(const std::vector<std::wstring>& paths, const std::wstring& password, bool compress, Control& ctl, int logN = 16, const std::wstring& outDir = L"", const std::wstring& outFile = L"") {
    if (paths.empty()) throw Error("Nothing to encrypt.");
    std::vector<std::wstring> roots; for (auto& p : paths) { roots.push_back(full_path(p)); if (!exists(roots.back())) throw Error("Not found: " + u8s(roots.back())); }
    Result r; r.output = default_output(roots);
    if (!outDir.empty()) { std::wstring n = name_of(r.output); r.output = unique_path(full_path(outDir) + L"\\" + n.substr(0, n.size() - wcslen(EXT)), EXT); }
    if (!outFile.empty()) { r.output = full_path(outFile); if (exists(r.output)) throw Error("Could not pick a free name."); }
    std::wstring tmp = r.output + L".part";
    u64 total = 0; for (auto& p : roots) total += total_size(p, ctl);

    u8 header[HEADER] = {}; memcpy(header, "WHCRYPT1", 8); header[8] = compress ? 1 : 0; header[9] = (u8)logN; header[10] = 8; header[11] = 1;
    random_bytes(header + 12, 16); random_bytes(header + 28, 8); for (int i = 0; i < 4; i++) header[36 + i] = (u8)(CHUNK >> (24 - 8 * i));
    std::string pw = password_bytes(password); auto key = scrypt(pw, header + 12, 16, logN, 8, 1, 32); SecureZeroMemory(pw.data(), pw.size());
    Gcm gcm(key);

    Handle out(CreateFileW(lp(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!out) throw Error("Could not create the .whz file in this folder.");
    try {
        write_all(out.h, header, HEADER);
        Sealer sl(out.h, gcm, header); Packer pk(sl, compress); Walk w{pk, ctl, r, tmp, total};
        std::set<std::wstring> names;
        for (auto& p : roots) {
            std::wstring base = name_of(p); if (base.empty() || base.back() == L':') base = base.substr(0, 1);
            std::wstring n = base; for (int i = 1;; i++) { std::wstring low = n; CharLowerW(low.data()); if (names.insert(low).second) break; n = base + L" (" + std::to_wstring(i) + L")"; }
            w.go(p, u8s(n));
        }
        u8 end = 0; pk.put(&end, 1); pk.finish(); out.close();
        if (!MoveFileW(lp(tmp).c_str(), lp(r.output).c_str())) throw Error("Could not create the .whz file in this folder.");
    } catch (...) { out.close(); DeleteFileW(lp(tmp).c_str()); throw; }
    return r;
}

// ---------------------------------------------------------------- decifrar
struct Opener {   // blocos cifrados -> texto claro
    HANDLE f; Gcm& gcm; const u8* header; std::vector<u8> ct, pt; u32 counter = 0; bool done = false; u64 read_bytes = HEADER;
    Opener(HANDLE h, Gcm& g, const u8* hd) : f(h), gcm(g), header(hd), ct(CHUNK) {}
    size_t read_some(u8* d, size_t n) { size_t got = 0; while (got < n) { DWORD r = 0; if (!ReadFile(f, d + got, (DWORD)(n - got), &r, nullptr) || !r) break; got += r; } read_bytes += got; return got; }
    void need(u8* d, size_t n) { if (read_some(d, n) != n) throw Error("The file is incomplete or corrupted."); }
    bool next() {
        if (done) return false;
        u8 head[4], tag[TAG]; need(head, 4); u32 w = B32(head), n = w & ~FINAL_BIT; bool final = (w & FINAL_BIT) != 0;
        if (n > CHUNK) throw Error("The file is corrupted.");
        need(ct.data(), n); need(tag, TAG); pt.resize(n);
        if (!gcm.run(false, header, counter, final, ct.data(), n, pt.data(), tag)) throw Error(counter == 0 ? "Wrong password (or the file was changed)." : "The file was changed or is corrupted.");
        counter++; if (final) { u8 extra; if (read_some(&extra, 1)) throw Error("There is data after the end of the file."); done = true; }
        return true;
    }
};
struct Source {   // archive stream: decompresses when needed
    Opener& o; bool gz; z_stream z{}; size_t pos = 0; bool zend = false;
    Source(Opener& op, bool compressed) : o(op), gz(compressed) { if (gz && inflateInit2(&z, 31) != Z_OK) throw Error("Could not start decompression."); }
    ~Source() { if (gz) inflateEnd(&z); }
    size_t some(u8* d, size_t n) {
        if (!gz) { while (pos >= o.pt.size()) { if (!o.next()) return 0; pos = 0; } size_t part = std::min(n, o.pt.size() - pos); memcpy(d, o.pt.data() + pos, part); pos += part; return part; }
        z.next_out = d; z.avail_out = (uInt)n;
        while (z.avail_out && !zend) {
            if (!z.avail_in) { if (!o.next()) break; z.next_in = o.pt.data(); z.avail_in = (uInt)o.pt.size(); if (!z.avail_in) continue; }
            int s = inflate(&z, Z_NO_FLUSH); if (s == Z_STREAM_END) zend = true; else if (s != Z_OK && s != Z_BUF_ERROR) throw Error("The file is corrupted.");
            if (z.avail_out < n) break;
        }
        return n - z.avail_out;
    }
    void exact(void* d, size_t n) { u8* p = (u8*)d; while (n) { size_t g = some(p, n); if (!g) throw Error("The file is incomplete or corrupted."); p += g; n -= g; } }
    u64 be(int bytes) { u8 b[8]; exact(b, bytes); u64 v = 0; for (int i = 0; i < bytes; i++) v = v << 8 | b[i]; return v; }
};

static bool reserved_name(const std::wstring& p) {
    std::wstring b = p.substr(0, p.find(L'.')); CharUpperW(b.data()); while (!b.empty() && b.back() == L' ') b.pop_back();
    if (b == L"CON" || b == L"PRN" || b == L"AUX" || b == L"NUL" || b == L"CONIN$" || b == L"CONOUT$") return true;
    return b.size() == 4 && (b.compare(0, 3, L"COM") == 0 || b.compare(0, 3, L"LPT") == 0) && iswdigit(b[3]);
}
// validates the path of an archive entry; rejects anything that could escape the destination folder
static std::wstring safe_rel(const std::string& name) {
    const char* bad = "The file contains an unsafe path and was not opened.";
    if (name.empty() || name.size() > 4000 || name.find('\0') != std::string::npos) throw Error(bad);
    std::wstring w = wide(name), out, part;
    if (w.find(L'\\') != std::wstring::npos || w.find(L':') != std::wstring::npos || w[0] == L'/') throw Error(bad);
    for (size_t i = 0; i <= w.size(); i++) {
        if (i < w.size() && w[i] != L'/') { if (w[i] < 32 || wcschr(L"<>\"|?*", w[i])) throw Error(bad); part += w[i]; continue; }
        if (part.empty() || part == L"." || part == L".." || part.back() == L'.' || part.back() == L' ' || reserved_name(part)) throw Error(bad);
        out += (out.empty() ? L"" : L"\\") + part; part.clear();
    }
    return out;
}
static void make_dirs(const std::wstring& root, const std::wstring& rel) {
    for (size_t i = 0; i <= rel.size(); i++) if (i == rel.size() || rel[i] == L'\\') {
        std::wstring p = lp(root + L"\\" + rel.substr(0, i));
        if (!CreateDirectoryW(p.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) throw Error("Could not create the folders at the destination.");
    }
}
static void remove_tree(const std::wstring& p) {
    bool ok; for (auto& k : children(p, ok)) { std::wstring c = p + L"\\" + k; DWORD a = GetFileAttributesW(lp(c).c_str()); if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) remove_tree(c); else DeleteFileW(lp(c).c_str()); }
    RemoveDirectoryW(lp(p).c_str());
}

// Optional choice of what to extract. map() receives each entry and returns where it goes inside the new folder
// ("" = leave it out). With dry = true nothing is written: the whole file is only read and authenticated.
struct Pick { std::function<std::wstring(const std::wstring& rel, bool dir, u64 size)> map; std::wstring folder; bool dry = false; };

static Result decrypt(const std::wstring& file, const std::wstring& password, Control& ctl, const std::wstring& outDir = L"", const Pick* pick = nullptr) {
    std::wstring src = full_path(file);
    Handle f(CreateFileW(lp(src).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!f) throw Error("Could not open the file.");
    u8 header[HEADER]; DWORD got = 0;
    if (!ReadFile(f.h, header, HEADER, &got, nullptr) || got != HEADER || memcmp(header, "WHCRYPT1", 8)) throw Error("This is not a WhiteHats .whz file.");
    int logN = header[9]; u32 r_ = header[10], p = header[11];
    // out-of-range parameters are rejected: a malicious file must not be able to demand unlimited memory
    if (logN < 10 || logN > 18 || r_ < 1 || r_ > 16 || p < 1 || p > 4 || B32(header + 36) != CHUNK || (1ull << logN) * 128 * r_ > (512ull << 20)) throw Error("The file is corrupted.");
    LARGE_INTEGER sz{}; GetFileSizeEx(f.h, &sz);
    std::string pw = password_bytes(password); auto key = scrypt(pw, header + 12, 16, logN, r_, p, 32); SecureZeroMemory(pw.data(), pw.size());
    Gcm gcm(key); Opener op(f.h, gcm, header); Source s(op, header[8] & 1);

    std::wstring base = name_of(src); base.resize(base.size() - ext_len(base));
    Result res; std::vector<u8> buf(1u << 18);
    bool created = false;
    try {
        u8 type; s.exact(&type, 1);   // the first chunk checks the password before anything is created
        bool dry = pick && pick->dry;
        if (!dry) {
            res.output = unique_path((outDir.empty() ? parent_of(src) : full_path(outDir)) + L"\\" + (pick && !pick->folder.empty() ? pick->folder : base + L" (decrypted)"), L"");
            if (!CreateDirectoryW(lp(res.output).c_str(), nullptr)) throw Error("Could not create the folders at the destination.");
            created = true;
        }
        while (type) {
            check_cancel(ctl); if (type != 1 && type != 2) throw Error("The file is corrupted.");
            std::string name((size_t)s.be(2), 0); s.exact(name.data(), name.size());
            u64 bits = s.be(8); double ms; memcpy(&ms, &bits, 8);
            std::wstring rel = safe_rel(name);
            u64 left = type == 1 ? s.be(8) : 0;
            if (pick && pick->map) { std::wstring to = pick->map(rel, type == 2, left); if (!dry) rel = to; }
            if (dry || rel.empty()) {
                while (left) { check_cancel(ctl); size_t n = s.some(buf.data(), (size_t)std::min<u64>(left, buf.size())); if (!n) throw Error("The file is incomplete or corrupted."); left -= n; ctl.progress(std::min<u64>(op.read_bytes, sz.QuadPart), sz.QuadPart, name); }
                if (dry) { if (type == 1) res.files++; else res.dirs++; }   // left-out entries are not counted
            }
            else if (type == 2) { make_dirs(res.output, rel); res.dirs++; }
            else {
                if (rel.find(L'\\') != std::wstring::npos) make_dirs(res.output, parent_of(rel));
                std::wstring target = res.output + L"\\" + rel;
                Handle out(CreateFileW(lp(target).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));   // nunca sobrescreve
                if (!out) throw Error("Could not write (check free space and permissions).");
                while (left) { check_cancel(ctl); size_t n = s.some(buf.data(), (size_t)std::min<u64>(left, buf.size())); if (!n) throw Error("The file is incomplete or corrupted."); write_all(out.h, buf.data(), n); left -= n; res.bytes += n; ctl.progress(std::min<u64>(op.read_bytes, sz.QuadPart), sz.QuadPart, name); }
                if (ms > 0 && ms < 4e12) { u64 t = (u64)(ms * 1e4) + 116444736000000000ull; FILETIME ft{(DWORD)t, (DWORD)(t >> 32)}; SetFileTime(out.h, nullptr, nullptr, &ft); }
                res.files++;
            }
            s.exact(&type, 1);
        }
        // consume the rest: confirms the final chunk (a truncated file is detected) and the end of the compressed stream
        u8 extra; if (s.some(&extra, 1)) throw Error("There is data after the end of the file.");
        while (op.next()) {}
        if (!op.done) throw Error("The file is incomplete or corrupted.");
    } catch (...) { if (created) remove_tree(res.output); throw; }   // never leave a half-written folder behind
    return res;
}

}  // namespace whc
