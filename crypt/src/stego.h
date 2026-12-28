// Steganography: hides a password-encrypted .whz package inside another file.
//  * Inside the pixels (images): the bits go into the least significant bit of R, G and B; the result is a PNG.
//  * At the end of any file (video, audio, PDF, ...): the file keeps opening normally. MP4/MOV get a regular "free" box.
// Both hide the content from a casual look, not from a forensic analysis; the password is what protects it.
#pragma once
#include "whcrypt.h"
#include <fstream>
#include <wincodec.h>

namespace stg {
namespace fsys = std::filesystem;
static const char TAIL[] = "WHSTEG1!";   // ends an appended payload: [payload][u64 length]["WHSTEG1!"]
static const char HEAD[] = "WHS1";       // starts a pixel payload: ["WHS1"][u32 length][payload]
using Bytes = std::vector<u8>;

static Bytes read_all(const fsys::path& p) {
    std::ifstream f(p, std::ios::binary); if (!f) throw whc::Error("Could not read the file.");
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static void write_new(const fsys::path& p, const Bytes& b) {
    std::ofstream f(p, std::ios::binary); if (f) f.write((const char*)b.data(), (std::streamsize)b.size());
    if (!f) throw whc::Error("Could not write the result.");
}
static std::wstring lower_ext(const fsys::path& p) { std::wstring e = p.extension().wstring(); CharLowerW(e.data()); return e; }
static bool is_image(const fsys::path& p) { std::wstring e = lower_ext(p); for (const wchar_t* x : {L".png", L".bmp", L".jpg", L".jpeg", L".tif", L".tiff", L".gif"}) if (e == x) return true; return false; }

template <class T> struct Com { T* p = nullptr; ~Com() { if (p) p->Release(); } T* operator->() { return p; } T** operator&() { return &p; } };
static void ok(HRESULT hr) { if (FAILED(hr)) throw whc::Error("Windows could not process this image."); }

static Bytes load_pixels(const fsys::path& p, UINT& w, UINT& h) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Com<IWICImagingFactory> f; ok(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f));
    Com<IWICBitmapDecoder> dec; ok(f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec));
    Com<IWICBitmapFrameDecode> fr; ok(dec->GetFrame(0, &fr));
    Com<IWICFormatConverter> cv; ok(f->CreateFormatConverter(&cv));
    ok(cv->Initialize(fr.p, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    ok(cv->GetSize(&w, &h)); if ((u64)w * h > 80000000) throw whc::Error("This image is too large.");
    Bytes px((size_t)w * h * 4); ok(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data())); return px;
}
static void save_png(const fsys::path& p, Bytes& px, UINT w, UINT h) {
    Com<IWICImagingFactory> f; ok(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f));
    Com<IWICStream> st; ok(f->CreateStream(&st)); ok(st->InitializeFromFilename(p.c_str(), GENERIC_WRITE));
    Com<IWICBitmapEncoder> enc; ok(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)); ok(enc->Initialize(st.p, WICBitmapEncoderNoCache));
    Com<IWICBitmapFrameEncode> fe; ok(enc->CreateNewFrame(&fe, nullptr)); ok(fe->Initialize(nullptr)); ok(fe->SetSize(w, h));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA; ok(fe->SetPixelFormat(&fmt)); if (fmt != GUID_WICPixelFormat32bppBGRA) ok(E_FAIL);
    ok(fe->WritePixels(h, w * 4, (UINT)px.size(), px.data())); ok(fe->Commit()); ok(enc->Commit());
}
// bit n of the hidden data lives in the n-th colour byte (alpha is left alone)
static size_t slot(u64 n) { return (size_t)(n / 3 * 4 + n % 3); }
static u64 capacity(UINT w, UINT h) { u64 b = (u64)w * h * 3 / 8; return b > 8 ? b - 8 : 0; }

static void hide_in_pixels(const fsys::path& carrier, const Bytes& payload, const fsys::path& out) {
    UINT w, h; Bytes px = load_pixels(carrier, w, h);
    if (payload.size() > capacity(w, h)) throw whc::Error("The image is too small: it holds " + std::to_string(capacity(w, h) / 1024) + " KB. Use a larger image or the \"end of the file\" method.");
    Bytes data(HEAD, HEAD + 4); u32 n = (u32)payload.size(); data.insert(data.end(), (u8*)&n, (u8*)&n + 4); data.insert(data.end(), payload.begin(), payload.end());
    for (u64 i = 0; i < (u64)data.size() * 8; i++) { u8& c = px[slot(i)]; c = (u8)((c & 0xFE) | ((data[(size_t)(i / 8)] >> (i % 8)) & 1)); }
    save_png(out, px, w, h);
}
static bool from_pixels(const fsys::path& file, Bytes& payload) {
    UINT w, h; Bytes px = load_pixels(file, w, h); if (!capacity(w, h)) return false;
    auto take = [&](u64 first, size_t n) { Bytes b(n, 0); for (u64 i = 0; i < (u64)n * 8; i++) b[(size_t)(i / 8)] |= (u8)((px[slot(first * 8 + i)] & 1) << (i % 8)); return b; };
    Bytes head = take(0, 8); u32 n; memcpy(&n, head.data() + 4, 4);
    if (memcmp(head.data(), HEAD, 4) || n > capacity(w, h)) return false;
    payload = take(8, n); return true;
}

static void hide_at_end(const fsys::path& carrier, const Bytes& payload, const fsys::path& out) {
    std::error_code ec; fsys::copy_file(carrier, out, ec); if (ec) throw whc::Error("Could not write the result.");
    std::ofstream f(out, std::ios::binary | std::ios::app); std::wstring e = lower_ext(carrier);
    u64 n = payload.size();
    if (e == L".mp4" || e == L".mov" || e == L".m4v" || e == L".m4a") {   // 64-bit "free" box, ignored by players
        u64 size = 16 + n + 16; u8 box[16] = {0, 0, 0, 1, 'f', 'r', 'e', 'e'}; for (int i = 0; i < 8; i++) box[8 + i] = (u8)(size >> (56 - 8 * i));
        f.write((const char*)box, 16);
    }
    f.write((const char*)payload.data(), (std::streamsize)n); f.write((const char*)&n, 8); f.write(TAIL, 8);
    if (!f) throw whc::Error("Could not write the result.");
}
static bool from_end(const fsys::path& file, Bytes& payload) {
    std::ifstream f(file, std::ios::binary | std::ios::ate); if (!f) throw whc::Error("Could not read the file.");
    u64 size = (u64)f.tellg(), n = 0; char magic[8]; if (size < 16) return false;
    f.seekg((std::streamoff)(size - 16)); f.read((char*)&n, 8); f.read(magic, 8);
    if (memcmp(magic, TAIL, 8) || n > size - 16 || n > (1ull << 31)) return false;
    payload.resize((size_t)n); f.seekg((std::streamoff)(size - 16 - n)); f.read((char*)payload.data(), (std::streamsize)n); return (bool)f;
}

// Private folder under %TEMP% for the intermediate files; removed on the way out.
struct TempDir {
    fsys::path dir;
    TempDir() { u8 r[8]; whc::random_bytes(r, 8); std::wstring n = L"whsteg-"; for (u8 c : r) { n += L"0123456789abcdef"[c >> 4]; n += L"0123456789abcdef"[c & 15]; } dir = fsys::temp_directory_path() / n; fsys::create_directories(dir); }
    ~TempDir() { std::error_code ec; fsys::remove_all(dir, ec); }
};

// Hides files and/or a message inside `carrier`. pixels = true writes a PNG with the data inside the image.
static std::wstring hide(const std::wstring& carrier, std::vector<std::wstring> secrets, const std::string& message, const std::wstring& password, bool pixels, const std::wstring& outDir, Control& ctl) {
    TempDir tmp; fsys::path c = carrier;
    if (!message.empty()) { fsys::path m = tmp.dir / L"message.txt"; write_new(m, Bytes(message.begin(), message.end())); secrets.push_back(m.wstring()); }
    if (secrets.empty()) throw whc::Error("Add a file or type a message.");
    fsys::path inner = tmp.dir / L"out"; fsys::create_directories(inner);
    Bytes payload = read_all(whc::encrypt(secrets, password, true, ctl, 16, inner.wstring()).output);
    std::wstring dir = outDir.empty() ? whc::parent_of(whc::full_path(carrier)) : outDir;
    fsys::path out = whc::unique_path(dir + L"\\" + c.stem().wstring() + L" (hidden)", pixels ? L".png" : c.extension().wstring());
    try { if (pixels) hide_in_pixels(c, payload, out); else hide_at_end(c, payload, out); }
    catch (...) { std::error_code ec; fsys::remove(out, ec); throw; }
    return out.wstring();
}

// Recovers what was hidden in `file` into a new folder inside `outDir` (or next to the file). Returns that folder.
static std::wstring reveal(const std::wstring& file, const std::wstring& password, const std::wstring& outDir, Control& ctl) {
    Bytes payload;
    if (!from_end(file, payload) && !(is_image(file) && from_pixels(file, payload))) throw whc::Error("Nothing hidden by WhiteHats was found in this file.");
    TempDir tmp; fsys::path pack = tmp.dir / (fsys::path(file).stem().wstring() + L".whz"); write_new(pack, payload);
    return whc::decrypt(pack.wstring(), password, ctl, outDir.empty() ? whc::parent_of(whc::full_path(file)) : outDir).output;
}
}
