#pragma once
// Particionador interativo (incluído por gui.cpp): mapa colorido do disco "agora" e "depois de aplicar",
// arrastar a borda para redimensionar, tudo na teoria (modelo pe::Model) até clicar em Aplicar.
#include "ptedit.h"

enum { PM_DISK = 1500, PM_REFRESH, PM_MAP, PM_SIZE, PM_UNIT, PM_TRACK, PM_GO, PM_FS, PM_LABEL, PM_LTR, PM_FORMAT, PM_LETTER, PM_DELETE, PM_INITGPT, PM_INITMBR, PM_OPS, PM_UNDO, PM_DISCARD, PM_APPLY, PM_PROG, PM_STATUS, PM_DETAIL, PM_RANGE, PM_INFO, PM_WARN, PM_TIP };
static pe::Model pm; static bool pmHave = false, pmFreeSel = false, pmBusy = false, pmUpdating = false; static int pmSel = -1; static u64 pmFreeStart = 0, pmFreeSize = 0; static int pmDiskNo = -1; static Control pmctl;
static HWND pmMap, pmDisk, pmInfo, pmWarn, pmDetail, pmRange, pmSize, pmUnit, pmTrack, pmFs, pmLabel, pmLtr, pmOps, pmProg, pmStatus, pmL[8];

// ---------------------------------------------------------------- cores
static COLORREF pmLight(COLORREF c, double f) { return RGB(GetRValue(c) + (255 - GetRValue(c)) * f, GetGValue(c) + (255 - GetGValue(c)) * f, GetBValue(c) + (255 - GetBValue(c)) * f); }
static COLORREF pmDark(COLORREF c, double f) { return RGB(GetRValue(c) * (1 - f), GetGValue(c) * (1 - f), GetBValue(c) * (1 - f)); }
static COLORREF pmColor(const std::string& fs, bool hidden, const std::string& type) {
    if (hidden || type.find("EFI") != std::string::npos || type.find("ecovery") != std::string::npos || type.find("eserv") != std::string::npos) return RGB(100, 116, 139);
    if (fs == "NTFS") return RGB(37, 99, 235); if (fs == "exFAT" || fs.rfind("FAT", 0) == 0) return RGB(22, 163, 74); if (fs.rfind("ext", 0) == 0 || fs == "Btrfs" || fs == "XFS" || fs == "F2FS") return RGB(234, 88, 12);
    if (fs == "Linux swap") return RGB(202, 138, 4); if (fs == "BitLocker") return RGB(126, 34, 206); if (fs == "ReFS") return RGB(2, 132, 199); return RGB(107, 114, 128);
}
struct PSeg { RECT r; int idx; bool free; u64 start, size; };
static std::vector<PSeg> pmSegsBefore, pmSegsAfter; static bool pmDragging = false, pmHoverHandle = false; static u64 pmDragOrig = 0; static int pmDragIdx = -1;

static void pmNotify(HWND h, int ev) { SendMessage(GetParent(h), WM_COMMAND, MAKEWPARAM(PM_MAP, ev), (LPARAM)h); }
static void pmGeom(const RECT& rc, int& x0, int& bw, int& y1, int& y2, int& bh) { x0 = S(6); bw = std::max<int>(50, rc.right - 2 * S(6)); y1 = S(20); y2 = S(98); bh = S(56); }
static int pmX(u64 off, int x0, int bw) { double t = (double)std::max<u64>(pm.disk.size, 1); return x0 + (int)std::min<double>(bw, (double)off * bw / t); }
static bool pmResizable(int i, std::string* why = nullptr) { if (i < 0 || i >= (int)pm.parts.size()) return false; if (pm.disk.boot || pm.disk.system || pm.disk.readonly) { if (why) *why = "Disco protegido."; return false; } return pm.kind(pm.parts[i], why) != pe::NO; }

static void pmDrawSeg(HDC dc, RECT r, COLORREF base, const std::string& l1, const std::string& l2, bool hasUse, double usedFrac, bool isNew, bool selected) {
    int w = r.right - r.left; if (w < 1) { r.right = r.left + 1; w = 1; } HBRUSH b = CreateSolidBrush(base); FillRect(dc, &r, b); DeleteObject(b);
    int sh = S(7); RECT st{r.left, r.bottom - sh, r.right, r.bottom}; HBRUSH lb = CreateSolidBrush(pmLight(base, 0.55)); FillRect(dc, &st, lb); DeleteObject(lb);
    if (hasUse) { RECT us = st; us.right = us.left + (int)(w * std::min(1.0, std::max(0.0, usedFrac))); HBRUSH db = CreateSolidBrush(pmDark(base, 0.45)); FillRect(dc, &us, db); DeleteObject(db); }
    if (isNew) { HPEN p = CreatePen(PS_DASH, 1, RGB(255, 255, 255)); HGDIOBJ op = SelectObject(dc, p); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, r.left + 2, r.top + 2, r.right - 2, r.bottom - 2); SelectObject(dc, op); DeleteObject(p); }
    HPEN bp = CreatePen(PS_SOLID, selected ? S(3) : 1, selected ? RGB(250, 204, 21) : pmDark(base, 0.35)); HGDIOBJ op = SelectObject(dc, bp); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, r.left, r.top, r.right, r.bottom); SelectObject(dc, op); DeleteObject(bp);
    if (w > S(34)) { int sv = SaveDC(dc); IntersectClipRect(dc, r.left + 2, r.top, r.right - 2, r.bottom); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255)); SelectObject(dc, fB); RECT t1{r.left + S(5), r.top + S(4), r.right - 2, r.top + S(22)}; DrawTextW(dc, W(l1).c_str(), -1, &t1, DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, fN); RECT t2{r.left + S(5), r.top + S(21), r.right - 2, r.bottom - sh}; DrawTextW(dc, W(l2).c_str(), -1, &t2, DT_SINGLELINE | DT_NOPREFIX); RestoreDC(dc, sv); }
}
static void pmPaint(HDC dc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(cCARD); FillRect(dc, &rc, bg); DeleteObject(bg); SetBkMode(dc, TRANSPARENT); pmSegsBefore.clear(); pmSegsAfter.clear();
    if (!pmHave || !pm.disk.size) { SelectObject(dc, fN); SetTextColor(dc, cMUTED); RECT t = rc; t.top = S(60); DrawTextW(dc, tr(L"Selecione um disco para ver o mapa das partições.").c_str(), -1, &t, DT_CENTER | DT_SINGLELINE); return; }
    int x0, bw, y1, y2, bh; pmGeom(rc, x0, bw, y1, y2, bh); u64 total = pm.disk.size; HBRUSH hatch = CreateHatchBrush(HS_DIAGCROSS, RGB(203, 213, 225)); HPEN grayp = CreatePen(PS_SOLID, 1, RGB(148, 163, 184));
    SelectObject(dc, fB); SetTextColor(dc, cINK); RECT c1{x0, S(2), x0 + bw, S(20)}; DrawTextW(dc, tr(L"Agora (como está no disco)").c_str(), -1, &c1, DT_SINGLELINE);
    bool chg = pm.any_change(); std::wstring cap2 = tr(L"Depois de aplicar") + (chg ? L"" : L"  —  " + tr(L"sem alterações")); SetTextColor(dc, chg ? cACCENT : cMUTED); RECT c2{x0, y2 - S(20), x0 + bw, y2 - S(2)}; DrawTextW(dc, cap2.c_str(), -1, &c2, DT_SINGLELINE);
    for (int bar = 0; bar < 2; bar++) { int y = bar ? y2 : y1; RECT full{x0, y, x0 + bw, y + bh}; HBRUSH wb = CreateSolidBrush(RGB(248, 250, 252)); FillRect(dc, &full, wb); DeleteObject(wb); SetBkColor(dc, RGB(248, 250, 252)); FillRect(dc, &full, hatch);
        HGDIOBJ op = SelectObject(dc, grayp); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, full.left, full.top, full.right, full.bottom); SelectObject(dc, op); SetBkMode(dc, TRANSPARENT);
        std::vector<int> order; if (bar == 0) { for (size_t i = 0; i < pm.parts.size(); i++) if (!pm.parts[i].isNew) order.push_back((int)i); std::sort(order.begin(), order.end(), [&](int a, int b) { return pm.parts[a].origStart < pm.parts[b].origStart; }); } else order = pm.live();
        auto& segs = bar ? pmSegsAfter : pmSegsBefore;
        if (bar) for (auto& f : pm.free_spans()) { RECT r{pmX(f.start, x0, bw), y, std::max(pmX(f.start + f.size, x0, bw), pmX(f.start, x0, bw) + 2), y + bh}; segs.push_back({r, -1, true, f.start, f.size}); bool sel = pmFreeSel && pmFreeStart == f.start;
            if (sel) { HBRUSH sb = CreateSolidBrush(RGB(254, 249, 195)); FillRect(dc, &r, sb); DeleteObject(sb); SetBkColor(dc, RGB(254, 249, 195)); FillRect(dc, &r, hatch); HPEN yp = CreatePen(PS_SOLID, S(3), RGB(250, 204, 21)); HGDIOBJ o2 = SelectObject(dc, yp); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, r.left, r.top, r.right, r.bottom); SelectObject(dc, o2); DeleteObject(yp); SetBkMode(dc, TRANSPARENT); }
            if (r.right - r.left > S(60)) { SelectObject(dc, fB); SetTextColor(dc, RGB(71, 85, 105)); RECT t{r.left + S(5), r.top + S(4), r.right - 2, r.top + S(22)}; DrawTextW(dc, tr(L"Espaço livre").c_str(), -1, &t, DT_SINGLELINE); SelectObject(dc, fN); RECT t2{r.left + S(5), r.top + S(21), r.right - 2, r.bottom}; DrawTextW(dc, W(fmt_size(f.size)).c_str(), -1, &t2, DT_SINGLELINE); } }
        for (int i : order) { const pe::EPart& e = pm.parts[i]; u64 s = bar ? e.p.start : e.origStart, z = bar ? e.p.size : e.origSize; RECT r{pmX(s, x0, bw), y, pmX(s + z, x0, bw), y + bh}; if (r.right - r.left < S(3)) r.right = r.left + S(3);
            std::string fs = bar ? (e.isNew ? (e.fmtFs.empty() ? tr("nova") : e.fmtFs) : (e.format ? e.fmtFs : (e.origFs.empty() ? e.p.type_name : e.origFs))) : (e.origFs.empty() ? e.p.type_name : e.origFs); char lt = bar ? (e.wantLetter ? e.wantLetter : 0) : e.origLetter;
            COLORREF base = e.isNew ? (e.fmtFs.empty() ? RGB(13, 148, 136) : pmDark(pmColor(e.fmtFs, false, ""), 0.0)) : pmColor(bar && e.format ? e.fmtFs : e.origFs, e.p.hidden, e.p.type_name); bool sel = bar ? (!pmFreeSel && pmSel == i) : (!pmFreeSel && pmSel == i && !e.isNew);
            std::string l1 = (lt ? std::string(1, lt) + ":  " : "") + fs; if (!e.p.label.empty() && e.p.label != "" && !e.isNew && !e.format) l1 += "  ·  " + fi::clean_name(e.p.label); double uf = (bar && e.format) || e.isNew ? 0 : (e.hasUsage && z ? (double)e.used / (double)z : 0);
            pmDrawSeg(dc, r, base, l1, fmt_size(z), e.hasUsage && !e.isNew && !(bar && e.format), uf, e.isNew, sel); segs.push_back({r, i, false, s, z});
            if (bar && e.resized() && !e.isNew) { int xo = pmX(e.origStart + e.origSize, x0, bw); HPEN dp = CreatePen(PS_DOT, 1, RGB(220, 38, 38)); HGDIOBJ o2 = SelectObject(dc, dp); MoveToEx(dc, xo, y - S(4), 0); LineTo(dc, xo, y + bh + S(4)); SelectObject(dc, o2); DeleteObject(dp); }
            if (bar && sel && pmResizable(i)) { int hx = r.right; RECT g{hx - S(6), y + S(8), hx + S(6), y + bh - S(8)}; HBRUSH wb2 = CreateSolidBrush(RGB(255, 255, 255)); FillRect(dc, &g, wb2); DeleteObject(wb2); HPEN ap = CreatePen(PS_SOLID, S(2), cACCENT); HGDIOBJ o2 = SelectObject(dc, ap); SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, g.left, g.top, g.right, g.bottom); for (int k = -1; k <= 1; k++) { MoveToEx(dc, hx + k * S(3), g.top + S(5), 0); LineTo(dc, hx + k * S(3), g.bottom - S(5)); } SelectObject(dc, o2); DeleteObject(ap); } } }
    // escala
    SelectObject(dc, fS); SetTextColor(dc, cMUTED); for (int q = 0; q <= 4; q++) { int x = x0 + (int)((double)bw * q / 4); HPEN tp = CreatePen(PS_SOLID, 1, RGB(148, 163, 184)); HGDIOBJ o2 = SelectObject(dc, tp); MoveToEx(dc, x, y2 + bh, 0); LineTo(dc, x, y2 + bh + S(4)); SelectObject(dc, o2); DeleteObject(tp);
        std::wstring t = W(q ? fmt_size(total / 4 * q) : "0"); RECT tr_{x - S(40), y2 + bh + S(4), x + S(40), y2 + bh + S(20)}; if (q == 0) { tr_.left = x; tr_.right = x + S(80); DrawTextW(dc, t.c_str(), -1, &tr_, DT_SINGLELINE | DT_LEFT); } else if (q == 4) { tr_.left = x - S(80); tr_.right = x; DrawTextW(dc, t.c_str(), -1, &tr_, DT_SINGLELINE | DT_RIGHT); } else DrawTextW(dc, t.c_str(), -1, &tr_, DT_SINGLELINE | DT_CENTER); }
    // legenda
    struct Lg { COLORREF c; const wchar_t* t; bool hatch; }; Lg lg[] = {{RGB(37, 99, 235), L"NTFS", false}, {RGB(22, 163, 74), L"FAT / exFAT", false}, {RGB(234, 88, 12), L"Linux (ext, Btrfs…)", false}, {RGB(126, 34, 206), L"BitLocker", false}, {RGB(100, 116, 139), L"EFI / reservada / oculta", false}, {RGB(107, 114, 128), L"Desconhecida / RAW", false}, {RGB(13, 148, 136), L"Nova", false}, {RGB(203, 213, 225), L"Livre", true}};
    int lx = x0, ly = y2 + bh + S(24); SelectObject(dc, fS); SetTextColor(dc, cINK); for (auto& g : lg) { RECT sq{lx, ly + S(2), lx + S(12), ly + S(14)}; if (g.hatch) { SetBkColor(dc, RGB(248, 250, 252)); FillRect(dc, &sq, hatch); SetBkMode(dc, TRANSPARENT); } else { HBRUSH sb = CreateSolidBrush(g.c); FillRect(dc, &sq, sb); DeleteObject(sb); }
        std::wstring t = tr(g.t); SIZE sz; SelectObject(dc, fS); GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz); RECT tt{lx + S(16), ly, lx + S(16) + sz.cx + S(4), ly + S(16)}; DrawTextW(dc, t.c_str(), -1, &tt, DT_SINGLELINE); lx += S(16) + sz.cx + S(18); }
    RECT n{x0, ly + S(18), x0 + bw, ly + S(34)}; SetTextColor(dc, cMUTED); DrawTextW(dc, tr(L"A faixa escura embaixo de cada partição é a parte usada; a clara é o espaço livre dentro dela. A linha vermelha pontilhada marca onde a borda estava.").c_str(), -1, &n, DT_SINGLELINE);
    DeleteObject(hatch); DeleteObject(grayp);
}
static const PSeg* pmHit(const std::vector<PSeg>& v, int x, int y) { for (auto& s : v) if (x >= s.r.left && x < s.r.right && y >= s.r.top && y < s.r.bottom) return &s; return nullptr; }
static bool pmOnHandle(int x, int y) { if (pmFreeSel || pmSel < 0 || !pmResizable(pmSel)) return false; for (auto& s : pmSegsAfter) if (!s.free && s.idx == pmSel) return std::abs(x - s.r.right) <= S(8) && y >= s.r.top && y < s.r.bottom; return false; }
static LRESULT CALLBACK pmapProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC d0 = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc); HDC dc = CreateCompatibleDC(d0); HBITMAP bm = CreateCompatibleBitmap(d0, rc.right, rc.bottom); HGDIOBJ ob = SelectObject(dc, bm); pmPaint(dc, rc); BitBlt(d0, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY); SelectObject(dc, ob); DeleteObject(bm); DeleteDC(dc); EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: { int x = (short)LOWORD(l), y = (short)HIWORD(l); if (!pmHave) return 0; SetFocus(h);
        if (pmOnHandle(x, y)) { pmDragging = true; pmDragIdx = pmSel; pmDragOrig = pm.parts[pmSel].p.size; SetCapture(h); return 0; }
        const PSeg* s = pmHit(pmSegsAfter, x, y); if (!s) s = pmHit(pmSegsBefore, x, y); if (!s) { pmSel = -1; pmFreeSel = false; } else if (s->free) { pmFreeSel = true; pmFreeStart = s->start; pmFreeSize = s->size; pmSel = -1; } else { pmFreeSel = false; pmSel = s->idx; }
        InvalidateRect(h, 0, FALSE); pmNotify(h, 1); return 0; }
    case WM_MOUSEMOVE: { int x = (short)LOWORD(l), y = (short)HIWORD(l);
        if (pmDragging) { RECT rc; GetClientRect(h, &rc); int x0, bw, y1, y2, bh; pmGeom(rc, x0, bw, y1, y2, bh); pe::EPart& e = pm.parts[pmDragIdx]; double t = (double)pm.disk.size; double end = (double)(x - x0) * t / bw; u64 sz = end > (double)e.p.start ? (u64)(end - (double)e.p.start) : 0;
            u64 mn = pm.min_size(pmDragIdx), mx = pm.max_size(pmDragIdx); sz = (sz + MB / 2) / MB * MB; if (sz < mn) sz = mn; if (sz > mx) sz = mx; sz = sz / pm.disk.sector * pm.disk.sector; if (sz != e.p.size) { e.p.size = sz; InvalidateRect(h, 0, FALSE); pmNotify(h, 2); } return 0; }
        bool hh = pmOnHandle(x, y); if (hh != pmHoverHandle) { pmHoverHandle = hh; } SetCursor(LoadCursor(0, hh ? IDC_SIZEWE : (pmHit(pmSegsAfter, x, y) || pmHit(pmSegsBefore, x, y)) ? IDC_HAND : IDC_ARROW)); return 0; }
    case WM_SETCURSOR: { POINT p; GetCursorPos(&p); ScreenToClient(h, &p); if (!pmDragging && !pmOnHandle(p.x, p.y) && !(pmHit(pmSegsAfter, p.x, p.y) || pmHit(pmSegsBefore, p.x, p.y))) break; SetCursor(LoadCursor(0, pmDragging || pmOnHandle(p.x, p.y) ? IDC_SIZEWE : IDC_HAND)); return TRUE; }
    case WM_LBUTTONUP: if (pmDragging) { ReleaseCapture(); pmDragging = false; pe::EPart& e = pm.parts[pmDragIdx]; u64 fin = e.p.size; e.p.size = pmDragOrig; std::string why; if (fin != pmDragOrig && !pm.resize(pmDragIdx, fin, why) && !why.empty()) { warn(why, "Redimensionar"); } InvalidateRect(h, 0, FALSE); pmNotify(h, 3); } return 0;
    case WM_CAPTURECHANGED: if (pmDragging) { pmDragging = false; pm.parts[pmDragIdx].p.size = pmDragOrig; InvalidateRect(h, 0, FALSE); pmNotify(h, 3); } return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- sincronização dos controles
static bool pmEditable() { return pmHave && !pmBusy && !pm.disk.boot && !pm.disk.system && !pm.disk.readonly; }
static std::string pmFsPick() { int i = cursel(pmFs); static const char* v[] = {"NTFS", "exFAT", "FAT32", ""}; return i >= 0 && i < 4 ? v[i] : ""; }
static void pmSetSizeEdit(u64 bytes) { char b[40]; if (bytes >= 1024 * MB) { snprintf(b, sizeof b, "%.2f", (double)bytes / (1024.0 * MB)); SendMessage(pmUnit, CB_SETCURSEL, 1, 0); } else { snprintf(b, sizeof b, "%llu", (unsigned long long)(bytes / MB)); SendMessage(pmUnit, CB_SETCURSEL, 0, 0); } SetWindowTextW(pmSize, W(b).c_str()); }
static u64 pmParseSize() { std::string s = trim_s(text(pmSize)); for (auto& c : s) if (c == ',') c = '.'; double v = atof(s.c_str()); if (v <= 0) return 0; return (u64)(v * (cursel(pmUnit) == 1 ? 1024.0 * MB : (double)MB)); }
static void pmRefreshOps() {
    SendMessage(pmOps, LB_RESETCONTENT, 0, 0); if (!pmHave) return; auto ops = pm.describe(); if (ops.empty()) SendMessageW(pmOps, LB_ADDSTRING, 0, (LPARAM)tr(L"(nenhuma alteração — monte o que quiser no mapa acima; nada é gravado até clicar em Aplicar)").c_str()); for (auto& o : ops) SendMessageW(pmOps, LB_ADDSTRING, 0, (LPARAM)W(o).c_str());
}
static void pmSync() {
    pmUpdating = true; bool ed = pmEditable(); bool chg = pmHave && pm.any_change(); std::string det; std::string tip; u64 mn = 0, mx = 0, cur = 0; bool sizeOk = false; const wchar_t* goText = L"Redimensionar";
    if (pmHave && pmSel >= 0 && pmSel < (int)pm.parts.size() && !pmFreeSel) { const pe::EPart& e = pm.parts[pmSel]; std::string why; pe::Kind k = pm.kind(e, &why); char lt = e.wantLetter ? e.wantLetter : 0;
        det = (e.isNew ? tr("Partição nova (ainda não existe no disco)") : tr("Partição") + " #" + std::to_string(e.orig)) + (lt ? " · " + std::string(1, lt) + ":" : "") + " · " + (e.isNew ? (e.fmtFs.empty() ? tr("sem formatar") : e.fmtFs) : (e.format ? e.fmtFs + " (" + tr("será formatada") + ")" : e.origFs)) + (e.p.label.empty() ? "" : " · “" + e.p.label + "”") + " · " + fmt_size(e.p.size) + " · " + e.p.type_name + "\r\n";
        if (e.hasUsage && !e.isNew) det += tr("Usado") + " " + fmt_size(e.used) + " · " + tr("livre") + " " + fmt_size(e.origSize > e.used ? e.origSize - e.used : 0) + " · ";
        mn = pm.min_size(pmSel); mx = pm.max_size(pmSel); cur = e.p.size; if (k == pe::NO) det += "⚠ " + tr(why); else { sizeOk = ed; det += tr("pode ir de") + " " + fmt_size(mn) + " " + tr("até") + " " + fmt_size(mx) + (k == pe::NTFS_AWARE ? " · " + tr("NTFS é ajustado junto") : k == pe::TABLE_ONLY ? " · " + tr("só a tabela é alterada") : ""); } }
    else if (pmHave && pmFreeSel) { mn = 8 * MB; mx = pmFreeSize; cur = mx; sizeOk = ed && pm.L.style != "RAW"; det = tr("Espaço livre") + " · " + fmt_size(pmFreeSize) + " · " + tr("início em") + " " + fmt_size(pmFreeStart) + "\r\n" + (pm.style == "RAW" ? "⚠ " + tr("Inicialize o disco (GPT ou MBR) para poder criar partições.") : tr("Escolha o tamanho, o sistema de arquivos e clique em Criar.")); goText = L"Criar partição aqui"; }
    else det = pmHave ? tr("Clique numa partição ou num espaço livre do mapa. Arraste a borda direita da partição selecionada para redimensionar.") : "";
    SetWindowTextW(pmDetail, W(det).c_str()); SetWindowTextW(ctl_(PG_PART, PM_GO), tr(goText).c_str()); InvalidateRect(ctl_(PG_PART, PM_GO), 0, TRUE);
    EnableWindow(pmSize, sizeOk); EnableWindow(pmUnit, sizeOk); EnableWindow(pmTrack, sizeOk && mx > mn); EnableWindow(ctl_(PG_PART, PM_GO), sizeOk);
    if (mx >= mn && mx) { pmSetSizeEdit(cur); SendMessage(pmTrack, TBM_SETPOS, TRUE, mx > mn ? (LPARAM)((double)(cur - mn) * 1000.0 / (double)(mx - mn)) : 1000); SetWindowTextW(pmRange, W(tr("mín.") + " " + fmt_size(mn) + "   ·   " + tr("máx.") + " " + fmt_size(mx)).c_str()); } else { SetWindowTextW(pmSize, L""); SetWindowTextW(pmRange, L""); SendMessage(pmTrack, TBM_SETPOS, TRUE, 0); }
    bool psel = pmHave && pmSel >= 0 && !pmFreeSel; EnableWindow(ctl_(PG_PART, PM_FORMAT), ed && psel); EnableWindow(ctl_(PG_PART, PM_LETTER), ed && psel); EnableWindow(ctl_(PG_PART, PM_DELETE), ed && psel);
    bool raw = pmHave && pm.L.style == "RAW" && pm.initStyle.empty(); EnableWindow(ctl_(PG_PART, PM_INITGPT), ed && raw); EnableWindow(ctl_(PG_PART, PM_INITMBR), ed && raw);
    EnableWindow(pmFs, ed && (psel || pmFreeSel)); EnableWindow(pmLabel, ed && (psel || pmFreeSel)); EnableWindow(pmLtr, ed && (psel || pmFreeSel));
    EnableWindow(ctl_(PG_PART, PM_UNDO), ed && pm.can_undo()); EnableWindow(ctl_(PG_PART, PM_DISCARD), ed && chg); EnableWindow(ctl_(PG_PART, PM_APPLY), ed && chg);
    if (pmHave) { std::string w; if (pm.disk.boot || pm.disk.system) w = "⚠ Disco do Windows: edição bloqueada."; else if (pm.disk.readonly) w = "⚠ Disco somente leitura."; else if (pm.L.style == "RAW") w = "Disco sem tabela de partições."; else if (!gAdmin) w = "Sem admin: só aplica como administrador."; setText(pmWarn, w); }
    pmRefreshOps(); InvalidateRect(pmMap, 0, FALSE); pmUpdating = false;
}
static void pmAfterOp(bool keepSel = false) { if (!keepSel) { pmSel = -1; pmFreeSel = false; } else if (pmSel >= (int)pm.parts.size()) pmSel = -1; pmSync(); }
static void loadPartitioner(bool force = false) {
    int ci = cursel(pmDisk); const DiskInfo* d = (ci >= 0 && ci < (int)gDisks.size()) ? &gDisks[ci] : nullptr;
    if (!d) { pmHave = false; setText(pmInfo, ""); pmSync(); return; }
    if (!force && pmHave && pm.disk.number == d->number && (pm.any_change() || pmBusy)) return;      // mantém o que foi montado
    DiskInfo dk = *d; pmDiskNo = dk.number; pmSel = -1; pmFreeSel = false; pmHave = false; setText(pmStatus, "Lendo a tabela de partições…"); pmSync();
    setText(pmInfo, (dk.name.empty() ? "?" : dk.name) + " · " + dk.kind() + (dk.serial.empty() ? "" : " · " + tr("nº de série") + " " + dk.serial) + " · " + tr("tabela") + " " + dk.style + " · " + fmt_size(dk.size) + " · " + tr("setor") + " " + std::to_string(dk.sector) + " B");
    thread([dk] { Layout L; std::string e; std::vector<fi::FsInfo> infos; read_disk_layout(dk, L, e); { Device dv; std::string e2; if (dv.open(dk.path(), dk.sector, false, e2)) probeParts(dv, L, &infos); }
        postFn([=] { if (pmDiskNo != dk.number) return; pm.load(dk, L, infos.size() == L.parts.size() ? &infos : nullptr); pmHave = true; setText(pmStatus, e.empty() ? "" : "⚠ " + e); pmSel = -1; pmFreeSel = false; pmSync(); }); });
}
static void pmBusySet(bool b) { pmBusy = b; EnableWindow(pmDisk, !b); EnableWindow(ctl_(PG_PART, PM_REFRESH), !b); pmSync(); }
static void pmApply() {
    if (pmBusy || !pmHave) return; std::string bad = pm.check(); if (!bad.empty()) { warn(bad, "Aplicar"); return; } if (!pm.any_change()) { info("Nenhuma alteração para aplicar."); return; } if (!gAdmin) { warn("Execute como administrador para ler discos."); return; }
    std::string msg = tr("Disco") + " " + std::to_string(pm.disk.number) + " — " + pm.disk.name + " — " + fmt_size(pm.disk.size) + "\r\n\r\n" + tr("Serão feitas, nesta ordem:") + "\r\n"; for (auto& o : pm.describe()) msg += "  • " + o + "\r\n";
    msg += "\r\n" + tr("Antes de gravar, um backup da tabela de partições é salvo; depois a gravação é conferida. Excluir e formatar APAGAM dados e não podem ser desfeitos. Feche os programas que usam as unidades afetadas.");
    if (!confirmDialog("Aplicar alterações", msg, L"APLICAR", "Aplicar")) return;
    pmBusySet(true); pmctl = Control(); SendMessage(pmProg, PBM_SETPOS, 0, 0); auto model = std::make_shared<pe::Model>(pm);
    thread_com([model] { std::string err, bk; std::vector<std::string> notes; try { bk = pe::apply(*model, [](int pct, const std::string& t) { postFn([=] { SendMessage(pmProg, PBM_SETPOS, pct, 0); setText(pmStatus, t); }); }, pmctl, notes); } catch (std::exception& e) { err = e.what(); }
        postFn([=] { pmBusySet(false); SendMessage(pmProg, PBM_SETPOS, 0, 0); std::string t; for (auto& n : notes) t += "\n• " + n; if (err.empty()) { setText(pmStatus, "Alterações aplicadas."); info(tr("Alterações aplicadas e conferidas.") + "\n\n" + tr("Backup da tabela:") + " " + bk + t, "Particionador"); } else { setText(pmStatus, "⚠ " + err); warn(err + t + "\n\n" + tr("O disco pode ter sido alterado parcialmente: a lista foi relida para mostrar o estado real."), "Particionador"); }
            refreshDisks(); loadPartitioner(true); }); });
}
static void buildPart() {
    int p = PG_PART; building = p; pg[p].title = L"Particionador"; pg[p].sub = L"Monte as mudanças no mapa (criar, excluir, redimensionar arrastando ou digitando, formatar, mudar letra), veja o resultado e só então clique em Aplicar.";
    pmL[0] = mkLbl(L"Disco:"); pmDisk = mkCombo(PM_DISK); diskCombos.push_back(pmDisk); mkBtn(L"↻ Atualizar", PM_REFRESH); pmWarn = mkLbl(L"", cWARN); pmInfo = mkLbl(L"", cMUTED);
    pmMap = mk(L"RcPmap", L"", WS_TABSTOP, PM_MAP);
    pmDetail = mkLbl(L"", cINK); pmL[1] = mkLbl(L"Tamanho:"); pmSize = mkEdit(PM_SIZE); pmUnit = mkCombo(PM_UNIT); comboAdd(pmUnit, "MB"); comboAdd(pmUnit, "GB"); SendMessage(pmUnit, CB_SETCURSEL, 1, 0);
    pmTrack = mk(L"msctls_trackbar32", L"", TBS_NOTICKS | TBS_HORZ | WS_TABSTOP, PM_TRACK); SendMessage(pmTrack, TBM_SETRANGE, TRUE, MAKELONG(0, 1000)); pmRange = mkLbl(L"", cMUTED); mkBtn(L"Redimensionar", PM_GO, 1);
    pmL[2] = mkLbl(L"Sistema:"); pmFs = mkCombo(PM_FS); for (auto f : {"NTFS", "exFAT", "FAT32", "(não formatar)"}) comboAdd(pmFs, f); SendMessage(pmFs, CB_SETCURSEL, 0, 0); pmL[3] = mkLbl(L"Rótulo:"); pmLabel = mkEdit(PM_LABEL); pmL[4] = mkLbl(L"Letra:"); pmLtr = mkCombo(PM_LTR); comboAdd(pmLtr, "(automática)"); for (char c = 'D'; c <= 'Z'; c++) comboAdd(pmLtr, std::string(1, c)); SendMessage(pmLtr, CB_SETCURSEL, 0, 0);
    mkBtn(L"Formatar", PM_FORMAT); mkBtn(L"Mudar letra", PM_LETTER); mkBtn(L"Excluir partição", PM_DELETE, 2); mkBtn(L"Inicializar como GPT", PM_INITGPT); mkBtn(L"Inicializar como MBR", PM_INITMBR); pmL[5] = mkLbl(L"(só para disco sem tabela — RAW)", cMUTED);
    pmOps = mk(L"LISTBOX", L"", LBS_NOINTEGRALHEIGHT | LBS_NOSEL | WS_VSCROLL | WS_BORDER, PM_OPS); SendMessage(pmOps, WM_SETFONT, (WPARAM)fN, TRUE); mkBtn(L"Desfazer última", PM_UNDO); mkBtn(L"Descartar tudo", PM_DISCARD); mkBtn(L"Aplicar", PM_APPLY, 1); pmProg = mk(PROGRESS_CLASSW, L"", PBS_SMOOTH, PM_PROG); pmStatus = mkLbl(L"", cMUTED);
    for (HWND h : {pmDetail, pmSize, pmUnit, pmTrack, pmRange, pmFs, pmLabel, pmLtr, pmInfo, pmWarn}) SendMessage(h, WM_SETFONT, (WPARAM)fN, TRUE);
    pg[p].layout = [](int w, int h) { const int P = PG_PART; pg[P].cards.clear(); card(P, 24, 78, w - 48, 84, L"Disco", L"1"); card(P, 24, 170, w - 48, 256, L"Mapa do disco — clique numa partição e arraste a borda direita para redimensionar", L"2"); card(P, 24, 434, w - 48, 190, L"Item selecionado", L"3"); card(P, 24, 632, w - 48, h - 632 - 12, L"Alterações pendentes — nada é gravado até clicar em Aplicar", L"4");
        at(pmL[0], 38, 118, 50, 20); atc(pmDisk, 90, 114, 470); at(ctl_(P, PM_REFRESH), 570, 113, 110, 26); at(pmWarn, 690, 118, std::max(100, w - 730), 20); at(pmInfo, 38, 140, w - 76, 18);
        at(pmMap, 38, 204, w - 76, 216);
        at(pmDetail, 38, 468, w - 76, 38); at(pmL[1], 38, 516, 60, 20); at(pmSize, 100, 512, 80, 24); atc(pmUnit, 188, 512, 64); at(pmTrack, 262, 510, std::max(100, w - 76 - 262 - 180), 28); at(ctl_(P, PM_GO), w - 24 - 14 - 160, 510, 160, 28); at(pmRange, 262, 538, std::max(100, w - 76 - 262 - 180), 18);
        at(pmL[2], 38, 568, 60, 20); atc(pmFs, 100, 564, 120); at(pmL[3], 232, 568, 56, 20); at(pmLabel, 290, 564, 130, 24); at(pmL[4], 432, 568, 46, 20); atc(pmLtr, 480, 564, 110); at(ctl_(P, PM_FORMAT), 604, 562, 100, 28); at(ctl_(P, PM_LETTER), 712, 562, 110, 28);
        at(ctl_(P, PM_DELETE), 38, 596, 160, 28); at(ctl_(P, PM_INITGPT), 206, 596, 170, 28); at(ctl_(P, PM_INITMBR), 384, 596, 170, 28); at(pmL[5], 562, 602, w - 600, 20);
        int RX = w - 24 - 14 - 190; at(pmOps, 38, 668, RX - 38 - 12, std::max(40, h - 12 - 668 - 52)); at(ctl_(P, PM_UNDO), RX, 668, 190, 28); at(ctl_(P, PM_DISCARD), RX, 702, 190, 28); at(ctl_(P, PM_APPLY), RX, 738, 190, 40); at(pmProg, 38, h - 12 - 44, RX - 38 - 12, 14); at(pmStatus, 38, h - 12 - 26, RX - 38 - 12, 20); };
    pg[p].cmd = [](int id, int ev) {
        if (pmUpdating) return;
        if (id == PM_REFRESH) { if (pmHave && pm.any_change() && !ask("Há alterações montadas e ainda não aplicadas. Descartá-las e reler o disco?")) return; refreshDisks(); loadPartitioner(true); }
        else if (id == PM_DISK && ev == CBN_SELCHANGE) { int ci = cursel(pmDisk); if (pmHave && pm.any_change() && ci >= 0 && ci < (int)gDisks.size() && gDisks[ci].number != pm.disk.number) { if (!ask("Há alterações montadas e ainda não aplicadas neste disco. Descartá-las e trocar de disco?")) { for (size_t i = 0; i < gDisks.size(); i++) if (gDisks[i].number == pm.disk.number) SendMessage(pmDisk, CB_SETCURSEL, i, 0); return; } } loadPartitioner(true); }
        else if (id == PM_MAP) { if (ev == 2) { if (pmDragIdx >= 0 && pmDragIdx < (int)pm.parts.size()) { u64 mn = pm.min_size(pmDragIdx), mx = pm.max_size(pmDragIdx), cur = pm.parts[pmDragIdx].p.size; pmUpdating = true; pmSetSizeEdit(cur); SendMessage(pmTrack, TBM_SETPOS, TRUE, mx > mn ? (LPARAM)((double)(cur - mn) * 1000.0 / (double)(mx - mn)) : 1000); pmUpdating = false; } } else pmAfterOp(true); }
        else if (id == 0x7F00) { if (!pmHave || (!pmFreeSel && pmSel < 0)) return; u64 mn, mx; if (pmFreeSel) { mn = 8 * MB; mx = pmFreeSize; } else { mn = pm.min_size(pmSel); mx = pm.max_size(pmSel); } u64 v = mn + (u64)((double)(mx - mn) * (double)SendMessage(pmTrack, TBM_GETPOS, 0, 0) / 1000.0); v = v / MB * MB; if (v < mn) v = mn; if (v > mx) v = mx; pmUpdating = true; pmSetSizeEdit(v); pmUpdating = false;
            if (ev == TB_ENDTRACK && !pmFreeSel) { std::string why; if (!pm.resize(pmSel, v, why) && !why.empty()) warn(why, "Redimensionar"); pmAfterOp(true); } }
        else if (id == PM_GO && pmHave) { u64 v = pmParseSize(); if (!v) { warn("Tamanho inválido."); return; } std::string why;
            if (pmFreeSel) { std::string fs = pmFsPick(), lab; try { lab = clean_label(text(pmLabel)); } catch (std::exception& e) { warn(e.what()); return; } int li = cursel(pmLtr); char lt = li > 0 ? (char)('D' + li - 1) : 0; if (!pm.create(pmFreeStart, v, fs, lab, lt, why)) { warn(why, "Criar partição"); return; } pmAfterOp(); }
            else if (pmSel >= 0) { if (!pm.resize(pmSel, v, why)) warn(why, "Redimensionar"); pmAfterOp(true); } }
        else if (id == PM_FORMAT && pmSel >= 0) { std::string fs = pmFsPick(), lab, why; if (fs.empty()) { warn("Escolha o sistema de arquivos (NTFS, exFAT ou FAT32) ao lado."); return; } try { lab = clean_label(text(pmLabel)); } catch (std::exception& e) { warn(e.what()); return; } if (!pm.format(pmSel, fs, lab, why)) warn(why, "Formatar"); pmAfterOp(true); }
        else if (id == PM_LETTER && pmSel >= 0) { int li = cursel(pmLtr); if (li <= 0) { warn("Escolha a letra no campo Letra."); return; } std::string why; if (!pm.set_letter(pmSel, (char)('D' + li - 1), why)) warn(why, "Mudar letra"); pmAfterOp(true); }
        else if (id == PM_DELETE && pmSel >= 0) { std::string why; if (!pm.remove(pmSel, why)) warn(why, "Excluir"); pmAfterOp(); }
        else if (id == PM_INITGPT || id == PM_INITMBR) { std::string why; if (!pm.initialize(id == PM_INITGPT ? "GPT" : "MBR", why)) warn(why, "Inicializar"); pmAfterOp(); }
        else if (id == PM_UNDO && pmHave) { pm.undo(); pmAfterOp(); }
        else if (id == PM_DISCARD && pmHave) { pm.discard(); pmAfterOp(); }
        else if (id == PM_APPLY) pmApply(); };
    pmSync();
}
