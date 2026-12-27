#pragma once
// The preview window of "File recovery": shows an image, the text or the first bytes of a found file.
#include "preview.h"
#include <wincodec.h>

static HWND pvWnd, pvText, pvNote; static HBITMAP pvBmp; static int pvW, pvH;

// Decodes an image held in memory into a bitmap no larger than maxw x maxh (on a white background).
static HBITMAP pvDecode(const Bytes& d, int maxw, int maxh, int& w, int& h) {
    HRESULT com = CoInitializeEx(0, COINIT_MULTITHREADED); HBITMAP out = nullptr;
    IWICImagingFactory* f = nullptr; IWICStream* st = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICBitmapScaler* sc = nullptr; IWICFormatConverter* cv = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)d.data(), (DWORD)d.size()))
        && SUCCEEDED(f->CreateDecoderFromStream(st, 0, WICDecodeMetadataCacheOnDemand, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr))) {
        UINT iw = 0, ih = 0; fr->GetSize(&iw, &ih);
        if (iw && ih) {
            double k = std::min({1.0, (double)maxw / iw, (double)maxh / ih}); w = std::max(1, (int)(iw * k)); h = std::max(1, (int)(ih * k));
            if (SUCCEEDED(f->CreateBitmapScaler(&sc)) && SUCCEEDED(sc->Initialize(fr, w, h, WICBitmapInterpolationModeFant)) && SUCCEEDED(f->CreateFormatConverter(&cv))
                && SUCCEEDED(cv->Initialize(sc, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom))) {
                BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}; void* bits = nullptr; out = CreateDIBSection(0, &bi, DIB_RGB_COLORS, &bits, 0, 0);
                if (out && SUCCEEDED(cv->CopyPixels(0, w * 4, w * h * 4, (BYTE*)bits))) {
                    u8* p = (u8*)bits; for (size_t i = 0; i < (size_t)w * h; i++, p += 4) { u8 white = 255 - p[3]; p[0] += white; p[1] += white; p[2] += white; }
                } else if (out) { DeleteObject(out); out = nullptr; }
            }
        }
    }
    for (IUnknown* x : std::initializer_list<IUnknown*>{cv, sc, fr, dec, st, f}) if (x) x->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return out;
}
static void pvLayout() {
    RECT r; GetClientRect(pvWnd, &r); MoveWindow(pvNote, S(10), S(8), r.right - S(20), S(36), TRUE); MoveWindow(pvText, S(10), S(50), r.right - S(20), r.bottom - S(60), TRUE);
}
static LRESULT CALLBACK pvProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SIZE && pvText) { pvLayout(); InvalidateRect(h, 0, TRUE); return 0; }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        if (pvBmp) { RECT r; GetClientRect(h, &r); HDC mem = CreateCompatibleDC(dc); HGDIOBJ old = SelectObject(mem, pvBmp);
            int aw = r.right - S(20), ah = r.bottom - S(60); double k = std::min({1.0, (double)aw / pvW, (double)ah / pvH}); int dw = (int)(pvW * k), dh = (int)(pvH * k);
            SetStretchBltMode(dc, HALFTONE); StretchBlt(dc, S(10) + (aw - dw) / 2, S(50) + (ah - dh) / 2, dw, dh, mem, 0, 0, pvW, pvH, SRCCOPY); SelectObject(mem, old); DeleteDC(mem); }
        EndPaint(h, &ps); return 0;
    }
    if (m == WM_CTLCOLORSTATIC) { SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
    if (m == WM_CLOSE) { ShowWindow(h, SW_HIDE); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static void pvCreate() {
    if (pvWnd) return;
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = pvProc; wc.hInstance = GetModuleHandleW(0); wc.lpszClassName = L"RcPreview"; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = (HICON)SendMessage(hMain, WM_GETICON, ICON_BIG, 0); RegisterClassExW(&wc);
    pvWnd = CreateWindowExW(0, L"RcPreview", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(860), S(640), hMain, 0, wc.hInstance, 0);
    pvNote = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 0, 0, 0, 0, pvWnd, 0, wc.hInstance, 0);
    pvText = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, 0, 0, 0, pvWnd, 0, wc.hInstance, 0);
    SendMessage(pvText, EM_SETLIMITTEXT, 1 << 22, 0); SendMessage(pvNote, WM_SETFONT, (WPARAM)fS, 0); pvLayout();
}
// Runs on the UI thread with the decoded content.
static void pvShow(const std::string& name, const std::string& note, const pv::Preview& p, HBITMAP bmp, int w, int h) {
    pvCreate(); if (pvBmp) DeleteObject(pvBmp); pvBmp = bmp; pvW = w; pvH = h;
    bool image = bmp != nullptr;
    std::string n = note; if (p.partial) n += " · " + tr("Only the beginning of the file is shown.");
    if (p.kind == "image" && !bmp) n += " · " + tr("The image is damaged or in a format that cannot be shown.");
    SetWindowTextW(pvWnd, W(tr("Preview") + " — " + name).c_str()); SetWindowTextW(pvNote, W(n).c_str());
    SendMessage(pvText, WM_SETFONT, (WPARAM)(p.kind == "hex" ? (HFONT)GetStockObject(ANSI_FIXED_FONT) : fS), 0);
    SetWindowTextW(pvText, W(p.kind == "text" ? tr(p.text) : p.text).c_str()); ShowWindow(pvText, image ? SW_HIDE : SW_SHOW);
    ShowWindow(pvWnd, SW_SHOWNORMAL); pvLayout(); InvalidateRect(pvWnd, 0, TRUE); SetForegroundWindow(pvWnd);
}
