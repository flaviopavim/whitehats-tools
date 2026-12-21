#pragma once
// Imagem (cópia setor a setor) de disco/partição para arquivo, com SHA-256. A origem só é lida.
#include "core.h"

struct Sha256 {
    u32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}; u8 buf[64]; size_t blen = 0; u64 total = 0;
    static u32 rr(u32 x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const u8* p) {
        static const u32 K[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        u32 w[64]; for (int i = 0; i < 16; i++) w[i] = B32(p + 4 * i);
        for (int i = 16; i < 64; i++) { u32 s0 = rr(w[i-15], 7) ^ rr(w[i-15], 18) ^ (w[i-15] >> 3), s1 = rr(w[i-2], 17) ^ rr(w[i-2], 19) ^ (w[i-2] >> 10); w[i] = w[i-16] + s0 + w[i-7] + s1; }
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) { u32 S1 = rr(e, 6) ^ rr(e, 11) ^ rr(e, 25), ch = (e & f) ^ (~e & g), t1 = hh + S1 + ch + K[i] + w[i], S0 = rr(a, 2) ^ rr(a, 13) ^ rr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c), t2 = S0 + mj; hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2; }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const u8* p, size_t n) { total += n; while (n) { size_t k = std::min(n, 64 - blen); memcpy(buf + blen, p, k); blen += k; p += k; n -= k; if (blen == 64) { block(buf); blen = 0; } } }
    std::string hex() { u64 bits = total * 8; u8 pad = 0x80; update(&pad, 1); u8 z = 0; while (blen != 56) update(&z, 1); u8 l[8]; for (int i = 0; i < 8; i++) l[i] = (u8)(bits >> (56 - 8 * i)); update(l, 8); char o[65]; for (int i = 0; i < 8; i++) snprintf(o + 8 * i, 9, "%08x", h[i]); return o; }
};

struct ImageResult { u64 bytes = 0, total = 0; std::vector<std::pair<u64, u64>> bad; std::string sha256; bool cancelled = false; };
// Destino não pode estar no disco de origem e precisa de espaço livre.
static void check_image_dest(const std::string& path, u64 need, const std::string& forbidden_letters) {
    fsys::path p = fsys::absolute(fsys::u8path(path)); std::string rn = p.root_name().string(); char dl = rn.empty() ? 0 : (char)toupper((u8)rn[0]);
    if (dl && forbidden_letters.find(dl) != std::string::npos) throw std::runtime_error(std::string("O destino (") + dl + ":) está no próprio disco de origem. Escolha outro disco.");
    std::error_code ec; fsys::create_directories(p.parent_path(), ec); ULARGE_INTEGER fr{}; GetDiskFreeSpaceExW(p.parent_path().c_str(), &fr, 0, 0);
    if (fr.QuadPart < need) throw std::runtime_error("Espaço insuficiente: precisa de " + fmt_size(need) + ", livre " + fmt_size(fr.QuadPart) + ".");
}
static ImageResult make_image(Volume& vol, const std::string& out, Control& ctl, u64 start, u64 length) {
    ImageResult r; r.total = length; Sha256 sha; const u64 BLK = 4 * MB; DWORD t0 = GetTickCount();
    FILE* f = _wfopen(wide(out).c_str(), L"wb"); if (!f) throw std::runtime_error("não foi possível criar " + out);
    for (u64 pos = 0; pos < length; pos += BLK) {
        if (ctl.cancel) break; u64 n = std::min(BLK, length - pos), bad0 = vol.bad; Bytes d = vol.read(start + pos, n); d.resize(n, 0);   // setores ruins viram zeros
        if (vol.bad != bad0) r.bad.push_back({start + pos, n});
        fwrite(d.data(), 1, d.size(), f); sha.update(U(d), d.size()); r.bytes = pos + n;
        double el = std::max((GetTickCount() - t0) / 1000.0, 0.001);
        ctl.progress(r.bytes, length, "Copiando " + fmt_size(r.bytes) + " / " + fmt_size(length) + " · " + fmt_size((u64)(r.bytes / el)) + "/s" + (r.bad.empty() ? "" : " · " + std::to_string(r.bad.size()) + " blocos com erro"));
    }
    fclose(f); r.cancelled = r.bytes < length; if (!r.cancelled) r.sha256 = sha.hex();
    if (FILE* lg = _wfopen(wide(out + ".log.txt").c_str(), L"w")) { fprintf(lg, "Origem: %s deslocamento %llu tamanho %llu\nCopiados: %llu bytes\nBlocos de 4 MiB com setores ilegíveis (zerados): %zu\n", vol.path.c_str(), (unsigned long long)start, (unsigned long long)length, (unsigned long long)r.bytes, r.bad.size());
        if (!r.sha256.empty()) fprintf(lg, "SHA-256: %s\n", r.sha256.c_str()); for (auto& b : r.bad) fprintf(lg, "  erro no bloco em %llu\n", (unsigned long long)b.first); fclose(lg); }
    return r;
}
