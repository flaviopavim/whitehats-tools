#pragma once
// Cryptography with the Windows CNG API: ECDH P-256, HMAC-SHA256, PBKDF2 and AES-256-GCM.
#include "common.h"

inline void randomBytes(void* p, size_t n) {
    BCryptGenRandom(nullptr, (PUCHAR)p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
}

inline Blob hmac256(const Blob& key, const std::string& data) {
    Blob out(32);
    BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, (PUCHAR)key.data(), (ULONG)key.size(),
               (PUCHAR)data.data(), (ULONG)data.size(), out.data(), 32);
    return out;
}

inline Blob sha256(const std::string& data) {
    Blob out(32);
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), out.data(), 32);
    return out;
}

// Slow on purpose: makes guessing the password expensive.
inline Blob passwordKey(const std::string& password, const Blob& salt) {
    Blob out(32);
    BCryptDeriveKeyPBKDF2(BCRYPT_HMAC_SHA256_ALG_HANDLE, (PUCHAR)password.data(), (ULONG)password.size(),
                          (PUCHAR)salt.data(), (ULONG)salt.size(), 200000, out.data(), 32, 0);
    return out;
}

inline bool equalConstTime(const uint8_t* a, const uint8_t* b, size_t n) {
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

class Ecdh {
    BCRYPT_KEY_HANDLE key = nullptr;
public:
    Blob pub;  // X || Y, 64 bytes
    Ecdh() {
        BCryptGenerateKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, &key, 256, 0);
        BCryptFinalizeKeyPair(key, 0);
        uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64];
        ULONG n = 0;
        BCryptExportKey(key, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof(blob), &n, 0);
        pub.assign(blob + sizeof(BCRYPT_ECCKEY_BLOB), blob + sizeof(blob));
    }
    ~Ecdh() { if (key) BCryptDestroyKey(key); }
    Ecdh(const Ecdh&) = delete;

    bool derive(const Blob& peer, Blob& out) {
        if (peer.size() != 64) return false;
        uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64];
        BCRYPT_ECCKEY_BLOB h = { BCRYPT_ECDH_PUBLIC_P256_MAGIC, 32 };
        memcpy(blob, &h, sizeof(h));
        memcpy(blob + sizeof(h), peer.data(), 64);
        BCRYPT_KEY_HANDLE other = nullptr;
        if (BCryptImportKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &other, blob, sizeof(blob), 0))
            return false;
        BCRYPT_SECRET_HANDLE secret = nullptr;
        bool ok = false;
        if (!BCryptSecretAgreement(key, other, &secret, 0)) {
            out.resize(32);
            ULONG n = 0;
            BCryptBuffer param = { sizeof(BCRYPT_SHA256_ALGORITHM), KDF_HASH_ALGORITHM, (PVOID)BCRYPT_SHA256_ALGORITHM };
            BCryptBufferDesc desc = { BCRYPTBUFFER_VERSION, 1, &param };
            ok = !BCryptDeriveKey(secret, BCRYPT_KDF_HASH, &desc, out.data(), 32, &n, 0);
            BCryptDestroySecret(secret);
        }
        BCryptDestroyKey(other);
        return ok;
    }
};

class Aead {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
public:
    explicit Aead(const Blob& k) {
        BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0);
        BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
        BCryptGenerateSymmetricKey(alg, &key, nullptr, 0, (PUCHAR)k.data(), (ULONG)k.size(), 0);
    }
    ~Aead() {
        if (key) BCryptDestroyKey(key);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    Aead(const Aead&) = delete;

    // encrypt: out = ciphertext(n) + tag(16). decrypt: in = ciphertext(n) + tag(16).
    bool run(bool encrypt, uint64_t counter, const uint8_t* in, size_t n, uint8_t* out) {
        uint8_t nonce[12] = {};
        memcpy(nonce + 4, &counter, 8);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = nonce;
        info.cbNonce = 12;
        info.pbTag = encrypt ? out + n : (PUCHAR)in + n;
        info.cbTag = 16;
        ULONG done = 0;
        auto fn = encrypt ? BCryptEncrypt : BCryptDecrypt;
        return !fn(key, (PUCHAR)in, (ULONG)n, &info, nullptr, 0, out, (ULONG)n, &done, 0);
    }
};
