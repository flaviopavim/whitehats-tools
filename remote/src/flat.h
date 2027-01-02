#pragma once
// Flat look of the access window: colors, fonts, rounded corners and own buttons.
#include "common.h"
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

namespace ui {

const COLORREF BG = RGB(238, 240, 250), CARD = RGB(255, 255, 255), FIELD = RGB(241, 243, 250);
const COLORREF INK = RGB(30, 32, 60), MUTED = RGB(112, 116, 145), WHITE = RGB(255, 255, 255);
const COLORREF INDIGO = RGB(79, 70, 229), TEAL = RGB(13, 165, 148), ORANGE = RGB(249, 105, 45);
const COLORREF VIOLET = RGB(139, 72, 236), PINK = RGB(236, 64, 122), AMBER = RGB(245, 166, 35);
const COLORREF BLUE = RGB(35, 148, 240), GREEN = RGB(34, 190, 104), NIGHT = RGB(24, 22, 52);

inline void startup() {
    static ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput in;
    if (!token) Gdiplus::GdiplusStartup(&token, &in, nullptr);
}

inline int scale(HWND w, int v) { return MulDiv(v, GetDpiForWindow(w), 96); }

// Adjusts the size to the scale of the monitor where the window actually opened.
inline void sizeClient(HWND w, int width, int height) {
    UINT dpi = GetDpiForWindow(w);
    RECT r = { 0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96) };
    AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongW(w, GWL_STYLE), FALSE, 0, dpi);
    SetWindowPos(w, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Fonts are cached; the size is in pixels already scaled.
inline HFONT font(int px, int weight = FW_NORMAL, const wchar_t* face = L"Segoe UI") {
    static std::map<std::wstring, HFONT> cache;
    std::wstring key = std::to_wstring(px) + L"|" + std::to_wstring(weight) + face;
    HFONT& f = cache[key];
    if (!f) f = CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
    return f;
}

inline Gdiplus::Color color(COLORREF c) { return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

inline void fill(HDC dc, const RECT& r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

inline void round(HDC dc, const RECT& r, int radius, COLORREF c) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float x = (float)r.left, y = (float)r.top, w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    float d = std::min((float)radius * 2, std::min(w, h));
    Gdiplus::GraphicsPath p;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
    Gdiplus::SolidBrush b(color(c));
    g.FillPath(&b, &p);
}

inline void text(HDC dc, const std::wstring& s, RECT r, HFONT f, COLORREF c, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    HGDIOBJ old = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s.c_str(), -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

inline COLORREF shade(COLORREF c, int percent) {
    auto f = [&](int v) { return percent >= 0 ? v + (255 - v) * percent / 100 : v * (100 + percent) / 100; };
    return RGB(f(GetRValue(c)), f(GetGValue(c)), f(GetBValue(c)));
}

// Paints without flicker: draws on a memory image and copies it at once.
struct Paint {
    HWND w;
    PAINTSTRUCT ps;
    HDC screen, dc;
    HBITMAP bmp;
    HGDIOBJ old;
    RECT rc;
    explicit Paint(HWND h) : w(h) {
        screen = BeginPaint(w, &ps);
        GetClientRect(w, &rc);
        dc = CreateCompatibleDC(screen);
        bmp = CreateCompatibleBitmap(screen, std::max(1L, rc.right), std::max(1L, rc.bottom));
        old = SelectObject(dc, bmp);
    }
    ~Paint() {
        BitBlt(screen, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
        EndPaint(w, &ps);
    }
};

// ---- buttons ----
inline LRESULT CALLBACK hoverProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE && !GetPropW(h, L"hot")) {
        SetPropW(h, L"hot", (HANDLE)1);
        TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE) {
        RemovePropW(h, L"hot");
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_ERASEBKGND) return 1;
    else if (msg == WM_NCDESTROY) {
        RemovePropW(h, L"hot");
        RemoveWindowSubclass(h, hoverProc, 1);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

inline HWND makeButton(HWND parent, int id, const wchar_t* label) {
    HWND b = CreateWindowExW(0, L"BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10,
                             parent, (HMENU)(INT_PTR)id, nullptr, nullptr);
    SetWindowSubclass(b, hoverProc, 1, 0);
    return b;
}

// For WM_DRAWITEM. `behind` is the color behind the button (rounded corners).
inline void drawButton(const DRAWITEMSTRUCT& d, COLORREF bg, COLORREF fg, COLORREF behind) {
    wchar_t label[128] = {};
    GetWindowTextW(d.hwndItem, label, 128);
    COLORREF c = bg;
    if (d.itemState & ODS_DISABLED) c = shade(bg, 45);
    else if (d.itemState & ODS_SELECTED) c = shade(bg, -18);
    else if (GetPropW(d.hwndItem, L"hot")) c = shade(bg, -8);
    RECT r = d.rcItem;
    fill(d.hDC, r, behind);
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        round(d.hDC, r, scale(d.hwndItem, 10), INK);
        InflateRect(&r, -2, -2);
    }
    round(d.hDC, r, scale(d.hwndItem, 8), c);
    text(d.hDC, label, d.rcItem, font(scale(d.hwndItem, 15), FW_SEMIBOLD), fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

}  // namespace ui
