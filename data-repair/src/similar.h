#pragma once
// Comparador de imagens e vídeos "semelhantes": hash perceptual (dHash) de miniaturas do Windows + resolução/duração/bitrate.
// Mantém por padrão a de maior qualidade (resolução, depois bitrate, depois tamanho do arquivo).
#include "fileman.h"
#include <shobjidl.h>
#include <propkey.h>
#include <unordered_map>
#include <cmath>
#include <thread>
#include <atomic>
#include <mutex>

namespace sm {

struct Media { std::string path; u64 size = 0; i64 mtime = 0; u32 w = 0, h = 0; double dur = 0; u64 bitrate = 0; u64 hash = 0; bool hashed = false; };

// ---- dimensões lidas direto do cabeçalho (rápido, sem decodificar)
static bool image_dims(const fsys::path& p, u32& w, u32& h) {
    std::ifstream f(p, std::ios::binary); if (!f) return false; u8 b[32] = {}; f.read((char*)b, 32); auto n = f.gcount(); if (n < 10) return false;
    if (!memcmp(b, "\x89PNG", 4) && n >= 24) { w = B32(b + 16); h = B32(b + 20); return w && h; }
    if (!memcmp(b, "GIF8", 4)) { w = R16(b + 6); h = R16(b + 8); return w && h; }
    if (b[0] == 'B' && b[1] == 'M' && n >= 26) { w = R32(b + 18); h = (u32)std::abs((int)R32(b + 22)); return w && h; }
    if (b[0] == 0xFF && b[1] == 0xD8) {   // JPEG: procura SOFn
        f.clear(); f.seekg(2); for (int guard = 0; guard < 200; guard++) { u8 m[4]; f.read((char*)m, 4); if (f.gcount() < 4 || m[0] != 0xFF) return false; u8 mk = m[1]; if (mk == 0xFF) { f.seekg(-3, std::ios::cur); continue; }
            u32 len = (m[2] << 8) | m[3]; if (mk >= 0xC0 && mk <= 0xCF && mk != 0xC4 && mk != 0xC8 && mk != 0xCC) { u8 s[5]; f.read((char*)s, 5); if (f.gcount() < 5) return false; h = (s[1] << 8) | s[2]; w = (s[3] << 8) | s[4]; return w && h; } f.seekg(len - 2, std::ios::cur); } }
    return false;
}
static bool shell_props(const fsys::path& p, Media& m) {
    IPropertyStore* ps = nullptr; if (FAILED(SHGetPropertyStoreFromParsingName(p.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&ps))) || !ps) return false; PROPVARIANT v;
    auto u = [&](const PROPERTYKEY& k) -> u64 { PropVariantInit(&v); u64 r = 0; if (SUCCEEDED(ps->GetValue(k, &v))) { if (v.vt == VT_UI4) r = v.ulVal; else if (v.vt == VT_UI8) r = v.uhVal.QuadPart; else if (v.vt == VT_I4) r = (u64)v.lVal; else if (v.vt == VT_I8) r = (u64)v.hVal.QuadPart; } PropVariantClear(&v); return r; };
    if (!m.w) { m.w = (u32)u(PKEY_Video_FrameWidth); m.h = (u32)u(PKEY_Video_FrameHeight); if (!m.w) { m.w = (u32)u(PKEY_Image_HorizontalSize); m.h = (u32)u(PKEY_Image_VerticalSize); } }
    m.dur = (double)u(PKEY_Media_Duration) / 1e7; m.bitrate = u(PKEY_Video_EncodingBitrate); ps->Release(); return true;
}
// dHash 64 bits (9x8) da miniatura que o Windows gera (funciona para imagens e vídeos, conforme os codecs instalados)
static bool thumb_hash(const fsys::path& p, u64& out) {
    IShellItemImageFactory* f = nullptr; if (FAILED(SHCreateItemFromParsingName(p.c_str(), nullptr, IID_PPV_ARGS(&f))) || !f) return false;
    HBITMAP hb = nullptr; HRESULT hr = f->GetImage(SIZE{96, 96}, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &hb); f->Release(); if (FAILED(hr) || !hb) return false;
    BITMAP bm{}; GetObject(hb, sizeof bm, &bm); int w = bm.bmWidth, h = bm.bmHeight; bool ok = w >= 8 && h >= 8;
    if (ok) { BITMAPINFO bi{}; bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32, BI_RGB}; std::vector<u8> px((size_t)w * h * 4); HDC dc = GetDC(0); ok = GetDIBits(dc, hb, 0, h, px.data(), &bi, DIB_RGB_COLORS) == h; ReleaseDC(0, dc);
        if (ok) { double g[8][9] = {}; int cnt[8][9] = {};   // média por célula (descarta bordas pretas/brancas de letterbox: usa a imagem toda, igual para todos)
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const u8* s = &px[((size_t)y * w + x) * 4]; double gr = 0.114 * s[0] + 0.587 * s[1] + 0.299 * s[2]; int cy = y * 8 / h, cx = x * 9 / w; g[cy][cx] += gr; cnt[cy][cx]++; }
            u64 hs = 0; for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { double a = g[y][x] / std::max(1, cnt[y][x]), b = g[y][x + 1] / std::max(1, cnt[y][x + 1]); hs = (hs << 1) | (a > b ? 1 : 0); } out = hs; } }
    DeleteObject(hb); return ok;
}
static int ham(u64 a, u64 b) { return __builtin_popcountll(a ^ b); }

struct SimGroup { std::vector<Media> items; int best = 0; int dist = 0; };
static double quality(const Media& m, bool video) { double px = (double)m.w * m.h; return video ? px * 1e3 + (double)m.bitrate / 1e3 + (double)m.size / 1e9 : px * 1e3 + (double)m.size / 1e3; }

static std::vector<Media> gather(const std::vector<fsys::path>& roots, const fm::Filter& flt, const std::set<std::string>& exts, bool video, Control& ctl, size_t& skipped) {
    fm::Filter f = flt; f.exts = exts; f.invert = false; if (f.minSize == 0) f.minSize = 1; std::vector<Media> v; std::set<std::string> seen;
    for (auto& r : roots) fm::walk_filtered(r, f, &ctl.cancel, [&](const fsys::path& p, u64 sz, i64 mt) { if (!seen.insert(lower(p.u8string())).second) return; Media m; m.path = p.u8string(); m.size = sz; m.mtime = mt; v.push_back(m); });
    // metadados + hash em paralelo (cada thread com seu COM)
    std::atomic<size_t> next{0}, done{0}, bad{0}; size_t total = v.size(); unsigned nt = std::max(2u, std::min(8u, std::thread::hardware_concurrency()));
    std::vector<std::thread> th; for (unsigned t = 0; t < nt; t++) th.emplace_back([&] { CoInitializeEx(0, COINIT_APARTMENTTHREADED);
        for (;;) { size_t i = next++; if (i >= total || ctl.cancel) break; Media& m = v[i]; fsys::path p = fsys::u8path(m.path); if (!m.mtime) m.mtime = fm::unix_mtime(p);
            if (!video) image_dims(p, m.w, m.h); if (video || !m.w) shell_props(p, m); m.hashed = thumb_hash(p, m.hash); if (!m.hashed) bad++; size_t d = ++done; if ((d & 15) == 0 || d == total) ctl.progress(d, total, "Analisando " + std::to_string(d) + "/" + std::to_string(total)); }
        CoUninitialize(); });
    for (auto& t : th) t.join(); skipped = bad; return v;
}
// thr = distância máxima de Hamming (0–64). Vídeos também exigem duração parecida.
static std::vector<SimGroup> find_similar(const std::vector<fsys::path>& roots, const fm::Filter& flt, bool video, int thr, Control& ctl, size_t& skipped) {
    static const std::set<std::string> IMG = {"jpg", "jpeg", "png", "bmp", "gif", "tif", "tiff", "webp", "heic", "jfif"}, VID = {"mp4", "mkv", "avi", "mov", "wmv", "webm", "m4v", "mpg", "mpeg", "flv", "3gp", "ts", "m2ts", "mts"};
    std::set<std::string> ex = video ? VID : IMG; if (!flt.exts.empty() && !flt.invert) { std::set<std::string> in; for (auto& e : flt.exts) if (ex.count(e)) in.insert(e); if (!in.empty()) ex = in; }
    auto v = gather(roots, flt, ex, video, ctl, skipped); std::vector<int> par(v.size()); for (size_t i = 0; i < par.size(); i++) par[i] = (int)i;
    std::function<int(int)> find = [&](int x) { while (par[x] != x) { par[x] = par[par[x]]; x = par[x]; } return x; }; std::vector<int> idx; for (size_t i = 0; i < v.size(); i++) if (v[i].hashed) idx.push_back((int)i);
    auto similar = [&](const Media& a, const Media& b) { if (ham(a.hash, b.hash) > thr) return false; if (!video) return true; double d = std::max(a.dur, b.dur); return d > 0 && std::fabs(a.dur - b.dur) <= std::max(1.5, d * 0.02); };
    int k = std::min(thr + 1, 16), bits = 64 / k; if (thr >= 64) k = 1;                      // pigeonhole: dois hashes a ≤thr bits de distância compartilham ao menos um dos (thr+1) pedaços
    std::vector<std::pair<int, int>> pairs; std::vector<int> exact;
    for (int c = 0; c < k; c++) { int sh = c * bits; u64 mask = (c == k - 1) ? (~0ull >> sh) : (((1ull << bits) - 1)); std::unordered_map<u64, std::vector<int>> bucket; for (int i : idx) bucket[(v[i].hash >> sh) & mask].push_back(i);
        for (auto& b : bucket) { auto& L = b.second; if (L.size() < 2) continue; if (L.size() > 4000) L.resize(4000); for (size_t x = 0; x < L.size(); x++) for (size_t y = x + 1; y < L.size(); y++) if (similar(v[L[x]], v[L[y]])) { int a = find(L[x]), bb = find(L[y]); if (a != bb) par[a] = bb; } } }
    std::map<int, std::vector<int>> grp; for (int i : idx) grp[find(i)].push_back(i); std::vector<SimGroup> out;
    for (auto& g : grp) if (g.second.size() > 1) { SimGroup sg; for (int i : g.second) sg.items.push_back(v[i]); std::sort(sg.items.begin(), sg.items.end(), [&](auto& a, auto& b) { double qa = quality(a, video), qb = quality(b, video); return qa != qb ? qa > qb : a.mtime < b.mtime; });
        sg.best = 0; for (auto& m : sg.items) sg.dist = std::max(sg.dist, ham(m.hash, sg.items[0].hash)); out.push_back(std::move(sg)); }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { u64 x = 0, y = 0; for (auto& m : a.items) x += m.size; for (auto& m : b.items) y += m.size; return x > y; });
    return out;
}
static std::string res_text(const Media& m, bool video) {
    std::string s = m.w ? std::to_string(m.w) + "x" + std::to_string(m.h) : "?"; if (video) { if (m.dur > 0) { int t = (int)(m.dur + 0.5); char b[32]; snprintf(b, sizeof b, " · %d:%02d", t / 60, t % 60); s += b; } if (m.bitrate) s += " · " + std::to_string(m.bitrate / 1000) + " kbps"; } return s;
}
// miniatura do shell para a prévia (HBITMAP; quem chama libera)
static HBITMAP preview_bitmap(const std::string& path, int sz) {
    IShellItemImageFactory* f = nullptr; if (FAILED(SHCreateItemFromParsingName(wide(path).c_str(), nullptr, IID_PPV_ARGS(&f))) || !f) return nullptr; HBITMAP hb = nullptr; if (FAILED(f->GetImage(SIZE{sz, sz}, SIIGBF_BIGGERSIZEOK, &hb))) hb = nullptr; f->Release(); return hb;
}

}  // namespace sm
