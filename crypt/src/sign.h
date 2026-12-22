// File signatures: ECDSA on the P-384 curve over SHA-384, both from Windows (CNG). The private key is stored
// encrypted with a password (PBKDF2-SHA-256 + AES-256-GCM). Not compatible with PGP and not post-quantum.
#pragma once
#include "codecs.h"

namespace sig {
using cdc::Bytes; using cdc::W16; using cdc::fail;
namespace fsys = std::filesystem;

struct Key {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE k = nullptr;
    Key() { if (BCryptOpenAlgorithmProvider(&a, BCRYPT_ECDSA_P384_ALGORITHM, nullptr, 0)) fail("Windows cryptography failed."); }
    ~Key() { if (k) BCryptDestroyKey(k); if (a) BCryptCloseAlgorithmProvider(a, 0); }
    Bytes exportAs(const wchar_t* type) { ULONG n = 0; BCryptExportKey(k, nullptr, type, nullptr, 0, &n, 0); Bytes b(n); if (!n || BCryptExportKey(k, nullptr, type, b.data(), n, &n, 0)) fail("Windows cryptography failed."); return b; }
    void import(const wchar_t* type, const Bytes& b) { if (BCryptImportKeyPair(a, nullptr, type, &k, (PUCHAR)b.data(), (ULONG)b.size(), 0)) fail("This key is not valid."); }
};
static std::vector<std::string> lines_of(const fsys::path& p, const char* magic, size_t n) {
    std::ifstream f(p, std::ios::binary); std::vector<std::string> v; std::string l;
    while (v.size() < n && std::getline(f, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); v.push_back(l.substr(0, 4096)); }
    if (v.size() < n || v[0] != magic) fail("This is not a WhiteHats key or signature file."); return v;
}
static Bytes b64(const std::string& s) { return cdc::unbase64(cdc::from_utf8(s)); }
static std::string b64(const Bytes& b) { return cdc::to_utf8(cdc::base64(b)); }
static void write(const fsys::path& p, const std::string& text) {
    std::error_code ec; if (fsys::exists(p, ec)) fail("A file with this name already exists.");
    std::ofstream f(p, std::ios::binary); f << text; if (!f) fail("Could not write the result.");
}
// Short identifier of a public key, to compare by phone or in person.
static std::string fingerprint(const Bytes& pub) {
    std::string h = cdc::to_utf8(cdc::hex(cdc::hash_of(BCRYPT_SHA256_ALGORITHM, pub))).substr(0, 32), o;
    for (size_t i = 0; i < h.size(); i++) { if (i && i % 4 == 0) o += ' '; o += (char)toupper((unsigned char)h[i]); } return o;
}
static Bytes digest_of(const fsys::path& file, const std::string& when) {
    std::ifstream f(file, std::ios::binary); if (!f) fail("Could not read the file.");
    Bytes d = cdc::cng_hash(BCRYPT_SHA384_ALGORITHM, [&](u8* b, size_t n) { f.read((char*)b, (std::streamsize)n); return (size_t)f.gcount(); });
    std::string head = "WHSIG1\n" + when + "\n"; d.insert(d.begin(), head.begin(), head.end());
    return cdc::hash_of(BCRYPT_SHA384_ALGORITHM, d);
}

// Creates <folder>\<name>.whkey (private, keep it) and <name>.whpub (give it to whoever checks your signatures).
static std::string create_keys(const fsys::path& folder, const W16& name, const W16& password) {
    if (password.size() < 8) fail("The password needs at least 8 characters.");
    Key k; if (BCryptGenerateKeyPair(k.a, &k.k, 384, 0) || BCryptFinalizeKeyPair(k.k, 0)) fail("Windows cryptography failed.");
    Bytes pub = k.exportAs(BCRYPT_ECCPUBLIC_BLOB), priv = k.exportAs(BCRYPT_ECCPRIVATE_BLOB), salt(16), iv(12); cdc::random(salt.data(), 16); cdc::random(iv.data(), 12);
    Bytes sealed = cdc::crypt_bytes("GCM", true, cdc::pbkdf2_sha256(cdc::bytes_of(password), salt, 32), iv, priv); SecureZeroMemory(priv.data(), priv.size());
    fsys::path base = folder / name;
    write(base.wstring() + L".whkey", "WHKEY1\n" + b64(salt) + "\n" + b64(iv) + "\n" + b64(sealed) + "\n" + b64(pub) + "\n");
    write(base.wstring() + L".whpub", "WHPUB1\n" + b64(pub) + "\n");
    return fingerprint(pub);
}
// Writes <file>.whsig next to the file (or in outDir).
static W16 sign(const fsys::path& file, const fsys::path& keyFile, const W16& password, const fsys::path& outDir = {}) {
    auto l = lines_of(keyFile, "WHKEY1", 5); Bytes priv;
    try { priv = cdc::crypt_bytes("GCM", false, cdc::pbkdf2_sha256(cdc::bytes_of(password), b64(l[1]), 32), b64(l[2]), b64(l[3])); } catch (std::runtime_error&) { fail("Wrong password or damaged key."); }
    Key k; k.import(BCRYPT_ECCPRIVATE_BLOB, priv); SecureZeroMemory(priv.data(), priv.size());
    SYSTEMTIME t; GetSystemTime(&t); char when[32]; snprintf(when, sizeof when, "%04d-%02d-%02d %02d:%02d:%02d UTC", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    Bytes d = digest_of(file, when); ULONG n = 0; BCryptSignHash(k.k, nullptr, d.data(), (ULONG)d.size(), nullptr, 0, &n, 0); Bytes s(n);
    if (!n || BCryptSignHash(k.k, nullptr, d.data(), (ULONG)d.size(), s.data(), n, &n, 0)) fail("Windows cryptography failed.");
    fsys::path out = (outDir.empty() ? file.parent_path() : outDir) / (file.filename().wstring() + L".whsig");
    std::error_code ec; for (int i = 2; fsys::exists(out, ec); i++) out = out.parent_path() / (file.filename().wstring() + L" (" + std::to_wstring(i) + L").whsig");
    write(out, "WHSIG1\n" + b64(Bytes(k.exportAs(BCRYPT_ECCPUBLIC_BLOB))) + "\n" + b64(s) + "\n" + when + "\n");
    return out.wstring();
}
struct Check { bool intact = false, trusted = false; std::string signer, when; };
// intact: the file is exactly what was signed. trusted: and the signer is the public key given by the caller.
static Check verify(const fsys::path& file, const fsys::path& sigFile, const fsys::path& pubFile = {}) {
    auto l = lines_of(sigFile, "WHSIG1", 4); Bytes pub = b64(l[1]), s = b64(l[2]); Key k; k.import(BCRYPT_ECCPUBLIC_BLOB, pub);
    Bytes d = digest_of(file, l[3]); Check c; c.signer = fingerprint(pub); c.when = l[3];
    c.intact = !BCryptVerifySignature(k.k, nullptr, d.data(), (ULONG)d.size(), s.data(), (ULONG)s.size(), 0);
    if (!pubFile.empty()) c.trusted = c.intact && b64(lines_of(pubFile, "WHPUB1", 2)[1]) == pub;
    return c;
}
}
