#pragma once
// Páginas de saúde/reparo de armazenamento (incluído por gui.cpp): Saúde e diagnóstico, Resgate de disco, Pendrives e cartões, Celulares.
#include "health.h"
#include "usbtools.h"
#include "phone.h"

static void thread_com(std::function<void()> f) { thread([f] { CoInitializeEx(0, COINIT_MULTITHREADED); f(); CoUninitialize(); }); }
static bool needAdmin() { if (!gAdmin) { warn("Execute como administrador para ler discos."); return false; } return true; }
static void showPage(int i);

// ================================================================== mapa de superfície (janela própria)
static std::vector<u8> gMapCells, gLive;
static LRESULT CALLBACK mapProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); FillRect(dc, &r, brCard); HPEN pen = CreatePen(PS_SOLID, 1, cBORDER); HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, 0, 0, r.right, r.bottom); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
        size_t n = gMapCells.size(); if (n) { int cw = S(10), ch = S(10), gap = S(2); int cols = std::max(1, (int)((r.right - S(12)) / (cw + gap))); COLORREF col[4] = {RGB(209, 213, 219), RGB(34, 197, 94), RGB(250, 204, 21), RGB(220, 38, 38)};
            // agrupa as células para caber na área disponível
            int rowsMax = std::max(1, (int)((r.bottom - S(12)) / (ch + gap))); size_t slots = (size_t)cols * rowsMax; size_t per = (n + slots - 1) / slots; if (!per) per = 1;
            for (size_t s = 0; s * per < n; s++) { u8 worst = 0; bool any = false; for (size_t k = s * per; k < std::min(n, (s + 1) * per); k++) { worst = std::max(worst, gMapCells[k]); any = true; } if (!any) break; HBRUSH b = CreateSolidBrush(col[worst > 3 ? 3 : worst]); RECT q{S(6) + (int)(s % cols) * (cw + gap), S(6) + (int)(s / cols) * (ch + gap), 0, 0}; q.right = q.left + cw; q.bottom = q.top + ch; FillRect(dc, &q, b); DeleteObject(b); } }
        EndPaint(h, &ps); return 0; }
    if (m == WM_ERASEBKGND) return 1; return DefWindowProcW(h, m, w, l);
}
static std::string fmtMBs(double v) { char b[32]; snprintf(b, sizeof b, "%.1f MB/s", v); return b; }

// ================================================================== saúde e diagnóstico
enum { H_DISK = 900, H_REFRESH, H_SMART, H_BENCH, H_SCAN, H_STOP, H_PROG, H_MAP, H_RES, H_SAVE, H_VOL, H_CHK };
static HWND hDisk, hProg, hMsg, hMap, hRes, hVol, hVolLbl, hLblDisk; static Control hctl; static bool hBusy = false; static std::string hText[3];
static void healthShow() { std::string s; for (auto& t : hText) if (!t.empty()) s += t + "\r\n"; SetWindowTextW(hRes, W(tr(s)).c_str()); }
static void healthBusy(bool b) { hBusy = b; for (int id : {H_SMART, H_BENCH, H_SCAN, H_CHK, H_SAVE}) EnableWindow(ctl_(PG_HEALTH, id), !b); EnableWindow(ctl_(PG_HEALTH, H_STOP), b); }
static void healthVolumes() { SendMessage(hVol, CB_RESETCONTENT, 0, 0); int i = cursel(hDisk); if (i >= 0 && i < (int)gDisks.size()) for (auto& l : gDisks[i].letters) comboAdd(hVol, std::string(1, l.letter) + ":"); SendMessage(hVol, CB_SETCURSEL, 0, 0); }
static void buildHealth() {
    int p = PG_HEALTH; building = p; pg[p].title = L"Saúde e diagnóstico"; pg[p].sub = L"SMART / saúde NVMe, teste de velocidade e varredura de superfície para achar setores ruins. Tudo só LÊ o disco — funciona em HD, SSD, M.2, pendrive e cartão.";
    hLblDisk = mkLbl(L"Disco:"); hDisk = mkCombo(H_DISK); diskCombos.push_back(hDisk); mkBtn(L"↻ Atualizar", H_REFRESH);
    mkBtn(L"Ler saúde (SMART)", H_SMART, 1); mkBtn(L"Teste de velocidade", H_BENCH, 1); mkBtn(L"Varredura de superfície", H_SCAN, 1); mkBtn(L"Parar", H_STOP); EnableWindow(ctl_(p, H_STOP), FALSE);
    hProg = mk(PROGRESS_CLASSW, L"", 0, H_PROG); hMsg = mkLbl(L"", cMUTED); hMap = mk(L"RcMap", L"", 0, H_MAP); hRes = mkInfo(H_RES); mkBtn(L"Salvar relatório…", H_SAVE); hVolLbl = mkLbl(L"Volume:"); hVol = mkCombo(H_VOL); mkBtn(L"Isolar setores ruins no sistema de arquivos (chkdsk /r)…", H_CHK);
    pg[p].layout = [](int w, int h) { const int P = PG_HEALTH; pg[P].cards.clear(); card(P, 24, 78, w - 48, 138, L"Disco", L"1"); card(P, 24, 224, w - 48, h - 244, L"Resultado", L"2");
        at(hLblDisk, 38, 118, 50, 20); atc(hDisk, 90, 114, 560); at(ctl_(P, H_REFRESH), 660, 113, 110, 26); at(ctl_(P, H_SMART), 38, 152, 180, 30); at(ctl_(P, H_BENCH), 226, 152, 170, 30); at(ctl_(P, H_SCAN), 404, 152, 190, 30); at(ctl_(P, H_STOP), 602, 152, 70, 30);
        at(hProg, 38, 192, 300, 14); at(hMsg, 350, 190, w - 48 - 350 - 14, 20);
        at(hMap, 38, 264, w - 76, 120); at(hRes, 38, 392, w - 76, std::max(60, h - 392 - 70)); int by = h - 62; at(ctl_(P, H_SAVE), 38, by, 150, 28); at(hVolLbl, 210, by + 5, 60, 20); atc(hVol, 272, by + 1, 90); at(ctl_(P, H_CHK), 372, by, 420, 28); };
    pg[p].cmd = [](int id, int ev) {
        if (id == H_REFRESH) refreshDisks(); else if (id == H_DISK && ev == CBN_SELCHANGE) healthVolumes(); else if (id == H_STOP) hctl.cancel = true;
        else if (id == H_SAVE) { std::string f = pickFile(true, L"Texto (*.txt)\0*.txt\0", L"txt"); if (f.empty()) return; if (FILE* fp = _wfopen(W(f).c_str(), L"wb")) { std::string s; for (auto& t : hText) if (!t.empty()) s += t + "\r\n"; fwrite("\xEF\xBB\xBF", 1, 3, fp); fwrite(s.data(), 1, s.size(), fp); fclose(fp); info("Exportado."); } }
        else if (id == H_SMART || id == H_BENCH || id == H_SCAN) {
            const DiskInfo* d = diskOf(hDisk); if (!d || !needAdmin() || hBusy) return; DiskInfo dk = *d; healthBusy(true); hctl = Control(); hctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(hProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(hMsg, m); if (!gLive.empty() && gLive.size() == gMapCells.size()) { gMapCells = gLive; InvalidateRect(hMap, 0, FALSE); } }); };
            if (id == H_SMART) { hText[0].clear(); setText(hMsg, "Lendo…"); thread_com([dk] { auto H = hl::read_health(dk.number, dk.bus); postFn([H, dk] { std::string t = "=== Saúde — " + dk.label() + " ===\r\n"; if (H.ok) { t += tr("Veredito: ") + tr(H.verdict) + " (" + H.kind + ")\r\n"; for (auto& n : H.notes) t += " • " + n + "\r\n"; t += "\r\n" + H.text; } else t += H.text; hText[0] = t; healthShow(); healthBusy(false); setText(hMsg, H.ok ? H.verdict : "—"); }); }); }
            else if (id == H_BENCH) { hText[1].clear(); thread_com([dk] { hl::Reader rd; std::string e; if (!hl::open_reader(dk.path(), rd, e)) { postFn([e] { healthBusy(false); warn(e, "Disco"); }); return; } auto b = hl::benchmark(rd, hctl); postFn([b, dk] { std::string t = "=== Velocidade — " + dk.label() + " ===\r\n"; if (b.ok) { t += "Leitura sequencial (início): " + fmtMBs(b.seq[0]) + "\r\nLeitura sequencial (meio): " + fmtMBs(b.seq[1]) + "\r\nLeitura sequencial (fim): " + fmtMBs(b.seq[2]) + "\r\n"; char x[160]; snprintf(x, sizeof x, "Leitura aleatória 4K: %.0f IOPS · média %.2f ms · pior %.1f ms\r\n", b.iops, b.avgMs, b.maxMs); t += x; } else t += "Dispositivo pequeno demais para o teste ou cancelado.\r\n"; hText[1] = t; healthShow(); healthBusy(false); SendMessage(hProg, PBM_SETPOS, 0, 0); }); }); }
            else { hText[2].clear(); gMapCells.assign(1200, 0); gLive.assign(1200, 0); InvalidateRect(hMap, 0, TRUE); thread_com([dk] { hl::Reader rd; std::string e; if (!hl::open_reader(dk.path(), rd, e)) { postFn([e] { healthBusy(false); warn(e, "Disco"); }); return; } auto r = hl::scan_surface(rd, hctl, &gLive, MB);
                    postFn([r, dk] { gMapCells = r.map; InvalidateRect(hMap, 0, TRUE); hText[2] = "=== Varredura de superfície — " + dk.label() + " ===\r\n" + hl::scan_report(r) + (r.bad.empty() ? "Nenhum setor ilegível encontrado.\r\n" : "ATENÇÃO: há setores ilegíveis. Faça backup/imagem agora (Resgate de disco) e depois use “Isolar setores ruins”.\r\n"); healthShow(); healthBusy(false); SendMessage(hProg, PBM_SETPOS, 0, 0); setText(hMsg, r.cancelled ? "Cancelado" : "Concluído"); }); }); } }
        else if (id == H_CHK) { int vi = cursel(hVol); if (vi < 0) { info("Selecione um volume (o disco precisa ter uma letra)."); return; } char c = text(hVol)[0]; if (std::toupper(c) == 'C') { warn("C: não pode ser alterada.", "Não permitido"); return; } if (!needAdmin()) return;
            if (!confirmDialog("Isolar setores ruins", std::string("O chkdsk vai varrer TODO o volume ") + c + ": procurando setores defeituosos e marcá-los para o sistema de arquivos não usá-los mais (pode levar horas). Dados em setores ruins podem ser movidos/perdidos; antes disso faça uma imagem do disco (página Resgate).", L"ISOLAR", "Executar")) return;
            if (hBusy) return; healthBusy(true); hctl = Control(); thread_com([c] { std::string out = ut::chkdsk(c, 2, hctl, [](const std::string& l) { postFn([l] { setText(hMsg, l); }); }); postFn([out, c] { hText[2] += "\r\n=== chkdsk /r " + std::string(1, c) + ": ===\r\n" + out; healthShow(); healthBusy(false); }); }); }
    };
}
// ================================================================== resgate de disco com defeito
enum { R_DISK = 920, R_REFRESH, R_DEST, R_PICK, R_RETRY, R_START, R_STOP, R_PROG, R_MSG };
static HWND rDisk, rDest, rRetry, rProg, rMsg, rLbl1, rLbl2, rLbl3, rNote; static Control rctl;
static void buildRescue() {
    int p = PG_RESCUE; building = p; pg[p].title = L"Resgate de disco com defeito"; pg[p].sub = L"Cópia em várias passadas para discos que estão falhando: pega primeiro o que lê fácil, depois volta nas áreas ruins. Dá para parar e continuar depois (arquivo de mapa).";
    rLbl1 = mkLbl(L"Disco:"); rDisk = mkCombo(R_DISK); diskCombos.push_back(rDisk); mkBtn(L"↻ Atualizar", R_REFRESH); rLbl2 = mkLbl(L"Arquivo de imagem:"); rDest = mkEdit(R_DEST); mkBtn(L"Escolher…", R_PICK); rLbl3 = mkLbl(L"Novas tentativas por setor:"); rRetry = mkCombo(R_RETRY); for (auto s : {"0", "1", "2", "3", "5", "8"}) comboAdd(rRetry, s); SendMessage(rRetry, CB_SETCURSEL, 2, 0);
    rNote = mkLbl(L"O arquivo precisa ficar em OUTRO disco. Ao lado dele é criado “.map”: com ele você pode parar e continuar. Depois, abra a imagem em Recuperação de arquivos › Abrir imagem…", cMUTED);
    mkBtn(L"Iniciar / continuar resgate", R_START, 1); mkBtn(L"Parar", R_STOP); EnableWindow(ctl_(p, R_STOP), FALSE); rProg = mk(PROGRESS_CLASSW, L"", 0, R_PROG); rMsg = mkLbl(L"", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_RESCUE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 90, L"Origem", L"1"); card(P, 24, 176, w - 48, 236, L"Destino e execução", L"2");
        at(rLbl1, 38, 118, 50, 20); atc(rDisk, 90, 114, 560); at(ctl_(P, R_REFRESH), 660, 113, 110, 26); at(rLbl2, 38, 216, 130, 20); at(rDest, 170, 212, w - 48 - 170 - 120, 24); at(ctl_(P, R_PICK), w - 24 - 14 - 90, 211, 90, 26);
        at(rLbl3, 38, 250, 190, 20); atc(rRetry, 230, 246, 70); at(rNote, 38, 282, w - 76, 36); at(ctl_(P, R_START), 38, 328, 220, 32); at(ctl_(P, R_STOP), 266, 328, 70, 32); at(rProg, 350, 336, w - 48 - 350 - 14, 16); at(rMsg, 38, 376, w - 76, 20); };
    pg[p].cmd = [](int id, int ev) {
        if (id == R_REFRESH) refreshDisks(); else if (id == R_STOP) rctl.cancel = true;
        else if (id == R_PICK) { std::string f = pickFile(true, L"Imagem de disco (*.img)\0*.img\0Todos\0*.*\0", L"img"); if (!f.empty()) setText(rDest, f); }
        else if (id == R_START) { const DiskInfo* d = diskOf(rDisk); if (!d || !needAdmin()) return; DiskInfo dk = *d; std::string out = trim_s(text(rDest)); std::string lets; for (auto& l : dk.letters) lets += l.letter;
            try { if (out.empty()) throw std::runtime_error("Escolha o arquivo de imagem."); check_image_dest(out, dk.size, lets); } catch (std::exception& e) { warn(e.what(), "Imagem"); return; }
            static const int R[] = {0, 1, 2, 3, 5, 8}; int retries = R[std::max(0, cursel(rRetry))]; rctl = Control(); rctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(rProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(rMsg, m); }); };
            EnableWindow(ctl_(PG_RESCUE, R_START), FALSE); EnableWindow(ctl_(PG_RESCUE, R_STOP), TRUE);
            thread_com([dk, out, retries] { hl::Reader rd; std::string e; if (!hl::open_reader(dk.path(), rd, e)) { postFn([e] { EnableWindow(ctl_(PG_RESCUE, R_START), TRUE); EnableWindow(ctl_(PG_RESCUE, R_STOP), FALSE); warn(e, "Disco"); }); return; }
                hl::RescueResult r; std::string err; try { r = hl::rescue_image(rd, W(out), W(out + ".map"), rctl, (u32)retries); } catch (std::exception& ex) { err = ex.what(); }
                postFn([r, err, out] { EnableWindow(ctl_(PG_RESCUE, R_START), TRUE); EnableWindow(ctl_(PG_RESCUE, R_STOP), FALSE); SendMessage(rProg, PBM_SETPOS, 0, 0); if (!err.empty()) { warn(err, "Erro"); return; }
                    std::string t = std::string(r.cancelled ? "Parado (dá para continuar depois)" : "Concluído") + ": " + fmt_size(r.done) + " recuperados · " + fmt_size(r.bad) + " ilegíveis (" + std::to_string(r.badRanges.size()) + " faixas)"; setText(rMsg, t); info(t + "\n\nImagem: " + out + "\nMapa: " + out + ".map" + (r.cancelled ? "" : "\n\nAgora abra a imagem em Recuperação de arquivos › Abrir imagem…")); }); }); }
    };
}
// ================================================================== pendrives e cartões
enum { U_LET = 940, U_LREF, U_UNH, U_FIX, U_CAP, U_CAPSTOP, U_CAPSZ, U_CHK, U_CHKF, U_CHKR, U_WP, U_WPOFF, U_LOG, U_UPROG, U_GOPART, U_GOREC };
static HWND xLet, xCapSz, xLog, xProg, xMsg, xL0, xL1, xL2, xL3, xL4, xL5; static Control xctl; static bool xBusy = false; static std::vector<std::pair<char, int>> xLetters;
static void usbBusy(bool b) { xBusy = b; for (int id : {U_UNH, U_FIX, U_CAP, U_CHK, U_CHKF, U_CHKR, U_WP, U_WPOFF}) EnableWindow(ctl_(PG_USB, id), !b); EnableWindow(ctl_(PG_USB, U_CAPSTOP), b); }
static void usbLog(const std::string& s) { int n = GetWindowTextLengthW(xLog); SendMessage(xLog, EM_SETSEL, n, n); SendMessageW(xLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void usbFill() { int s = cursel(xLet); SendMessage(xLet, CB_RESETCONTENT, 0, 0); xLetters.clear(); for (size_t i = 0; i < gDisks.size(); i++) for (auto& l : gDisks[i].letters) { xLetters.push_back({l.letter, (int)i}); comboAdd(xLet, std::string(1, l.letter) + ":  ·  " + gDisks[i].name + "  ·  " + fmt_size(l.size) + "  ·  " + gDisks[i].kind()); } SendMessage(xLet, CB_SETCURSEL, s >= 0 && s < (int)xLetters.size() ? s : 0, 0); }
static bool usbSel(char& letter, int& diskNo, bool allowSystem = false) { int i = cursel(xLet); if (i < 0 || i >= (int)xLetters.size()) { info("Selecione uma unidade."); return false; } letter = xLetters[i].first; const DiskInfo& d = gDisks[xLetters[i].second]; diskNo = d.number; if (!allowSystem && (d.system || d.boot)) { warn("Este é o disco do Windows: as alterações estão bloqueadas aqui.", "Não permitido"); return false; } return true; }
static void buildUsb() {
    int p = PG_USB; building = p; pg[p].title = L"Pendrives e cartões"; pg[p].sub = L"Reparo de pendrive, cartão SD e discos externos: arquivos escondidos por vírus de atalho, capacidade falsa, erros do sistema de arquivos e proteção contra gravação.";
    xL0 = mkLbl(L"Unidade:"); xLet = mkCombo(U_LET); mkBtn(L"↻ Atualizar", U_LREF); mkBtn(L"Recuperar arquivos apagados…", U_GOREC); mkBtn(L"Formatar / particionar…", U_GOPART);
    xL1 = mkLbl(L"Os arquivos sumiram e só aparecem atalhos? É o vírus de atalho: os dados costumam estar escondidos.", cMUTED); mkBtn(L"Analisar", U_UNH); mkBtn(L"Mostrar arquivos escondidos", U_FIX, 1);
    xL2 = mkLbl(L"Detecta pendrive/cartão com capacidade falsa: grava dados no espaço livre, lê de volta e confere. Seus arquivos não são tocados.", cMUTED); xL3 = mkLbl(L"Limite (MB, 0 = todo o espaço livre):"); xCapSz = mkEdit(U_CAPSZ); SetWindowTextW(xCapSz, L"0"); mkBtn(L"Testar capacidade", U_CAP, 1); mkBtn(L"Parar", U_CAPSTOP); EnableWindow(ctl_(p, U_CAPSTOP), FALSE);
    xL4 = mkLbl(L"Sistema de arquivos (chkdsk): verifique, corrija erros ou isole setores defeituosos.", cMUTED); mkBtn(L"Somente verificar", U_CHK); mkBtn(L"Corrigir erros", U_CHKF, 1); mkBtn(L"Localizar e isolar setores ruins", U_CHKR);
    xL5 = mkLbl(L"Proteção contra gravação: se o disco aparece como somente leitura no Windows, dá para remover aqui (chave física do pendrive/cartão não).", cMUTED); mkBtn(L"Verificar", U_WP); mkBtn(L"Remover somente leitura", U_WPOFF);
    xLog = mkInfo(U_LOG); xProg = mk(PROGRESS_CLASSW, L"", 0, U_UPROG); xMsg = mkLbl(L"", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_USB; pg[P].cards.clear(); card(P, 24, 138, w - 48, 92, L"Arquivos escondidos / vírus de atalho", L"1"); card(P, 24, 238, w - 48, 112, L"Teste de capacidade (capacidade falsa)", L"2"); card(P, 24, 358, w - 48, 92, L"Reparar sistema de arquivos", L"3"); card(P, 24, 458, w - 48, 92, L"Proteção contra gravação", L"4");
        at(xL0, 24, 100, 70, 20); atc(xLet, 96, 96, 390); at(ctl_(P, U_LREF), 496, 95, 100, 26); at(ctl_(P, U_GOREC), 604, 95, 210, 26); at(ctl_(P, U_GOPART), 822, 95, 170, 26);
        at(xL1, 38, 172, w - 76, 20); at(ctl_(P, U_UNH), 38, 196, 110, 28); at(ctl_(P, U_FIX), 156, 196, 230, 28);
        at(xL2, 38, 272, w - 76, 20); at(xL3, 38, 304, 250, 20); at(xCapSz, 290, 300, 90, 24); at(ctl_(P, U_CAP), 392, 298, 170, 28); at(ctl_(P, U_CAPSTOP), 570, 298, 70, 28); at(xProg, 650, 306, w - 48 - 650 - 14, 14);
        at(xL4, 38, 392, w - 76, 20); at(ctl_(P, U_CHK), 38, 416, 150, 28); at(ctl_(P, U_CHKF), 196, 416, 150, 28); at(ctl_(P, U_CHKR), 354, 416, 250, 28);
        at(xL5, 38, 492, w - 76, 20); at(ctl_(P, U_WP), 38, 516, 100, 28); at(ctl_(P, U_WPOFF), 146, 516, 210, 28); at(xMsg, 370, 520, w - 48 - 370 - 14, 20); at(xLog, 24, 560, w - 48, std::max(60, h - 560 - 16)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == U_LREF) refreshDisks(); else if (id == U_CAPSTOP) xctl.cancel = true; else if (id == U_GOPART) showPage(PG_PART); else if (id == U_GOREC) showPage(PG_FILES);
        else if (id == U_UNH || id == U_FIX) { char c; int dn; if (!usbSel(c, dn, true) || xBusy) return; bool fix = id == U_FIX; if (fix && !confirmDialog("Mostrar arquivos escondidos", std::string("Vai remover os atributos Oculto e Sistema de todos os arquivos e pastas de ") + c + ":. Nenhum arquivo é apagado ou movido.", L"CONFIRMAR", "Executar")) return;
            usbBusy(true); xctl = Control(); thread_com([c, fix] { fsys::path root = fsys::u8path(std::string(1, c) + ":\\"); auto r = ut::unhide_all(root, !fix, xctl); postFn([r, fix, c] { usbBusy(false); usbLog(std::string(fix ? "Corrigido em " : "Analisado em ") + c + ": — " + std::to_string(r.files) + " arquivos, " + std::to_string(r.dirs) + " pastas; escondidos: " + std::to_string(r.changed) + (fix ? " (agora visíveis)" : ""));
                    for (auto& s : r.shortcuts) usbLog("  Atalho suspeito (chama cmd/script): " + s); if (!r.shortcuts.empty()) usbLog("  Dica: apague esses atalhos .lnk do pendrive; eles são o vírus. Os seus arquivos reais são as pastas escondidas."); }); }); }
        else if (id == U_CAP) { char c; int dn; if (!usbSel(c, dn, true) || xBusy) return; u64 lim = (u64)_atoi64(text(xCapSz).c_str()) * MB; if (!confirmDialog("Teste de capacidade", std::string("Vai gravar arquivos de teste no espaço livre de ") + c + ": e depois apagá-los. Em pendrives lentos pode levar bastante tempo. Seus arquivos não são alterados.", L"CONFIRMAR", "Executar")) return;
            usbBusy(true); xctl = Control(); xctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(xProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(xMsg, m); }); }; usbLog(std::string("Testando ") + c + ":…");
            thread_com([c, lim] { auto r = ut::capacity_test(fsys::u8path(std::string(1, c) + ":\\") / "WhiteHats_TesteCapacidade", lim, xctl); postFn([r, c] { usbBusy(false); SendMessage(xProg, PBM_SETPOS, 0, 0); setText(xMsg, "");
                    if (!r.err.empty()) { usbLog("Erro: " + r.err); return; } char b[300]; snprintf(b, sizeof b, " — gravados %s (%.1f MB/s) · conferidos %s (%.1f MB/s)", fmt_size(r.tested).c_str(), r.wMBs, fmt_size(r.ok).c_str(), r.rMBs);
                    if (r.fake) usbLog("RESULTADO: CAPACIDADE FALSA OU MÍDIA DEFEITUOSA — dados voltaram diferentes a partir de " + fmt_size((u64)r.firstBad) + b); else if (r.cancelled) usbLog(std::string("Cancelado") + b); else usbLog(std::string("RESULTADO: OK — toda a área testada guardou e devolveu os dados corretamente") + b); }); }); }
        else if (id == U_CHK || id == U_CHKF || id == U_CHKR) { char c; int dn; if (!usbSel(c, dn) || xBusy || !needAdmin()) return; int mode = id == U_CHK ? 0 : id == U_CHKF ? 1 : 2;
            if (mode && !confirmDialog(mode == 1 ? "Corrigir erros" : "Isolar setores ruins", std::string("O chkdsk vai ") + (mode == 1 ? "corrigir erros do sistema de arquivos" : "varrer todo o volume atrás de setores ruins e isolá-los (pode levar horas)") + " em " + c + ":. Se houver arquivos importantes, faça backup/imagem antes.", L"CONFIRMAR", "Executar")) return;
            usbBusy(true); xctl = Control(); usbLog(std::string("chkdsk ") + c + ":…"); thread_com([c, mode] { ut::chkdsk(c, mode, xctl, [](const std::string& l) { postFn([l] { usbLog(l); }); }); postFn([] { usbBusy(false); usbLog("—"); }); }); }
        else if (id == U_WP || id == U_WPOFF) { char c; int dn; if (!usbSel(c, dn) || xBusy) return; bool ro = false; if (!ut::disk_readonly(dn, ro)) { usbLog("Não foi possível ler os atributos do disco (execute como administrador)."); return; }
            if (id == U_WP) { usbLog(std::string("Disco ") + std::to_string(dn) + (ro ? ": SOMENTE LEITURA (atributo do Windows)." : ": gravável (atributo do Windows). Se ainda não grava, a chave física/o cartão pode estar travado ou a mídia falhou.")); return; }
            if (!ro) { usbLog("O atributo somente leitura já está desligado."); return; } if (!needAdmin()) return; std::string e; if (ut::set_disk_readonly(dn, false, e)) usbLog("Somente leitura removido."); else usbLog("Falhou: " + e); }
    };
}
// ================================================================== celulares / tablets (MTP)
enum { M_DEV = 960, M_REF, M_INFO, M_LIST, M_UP, M_COPY, M_BKP, M_STOPP, M_PPROG, M_PMSG, M_PATH };
static HWND mDev, mList, mPath, mInfo, mProg, mMsg, mL0, mL1; static std::vector<ph::Dev> mDevs; static ph::Session* mSess = nullptr; static std::vector<ph::Obj> mObjs; static std::vector<std::wstring> mStack; static std::vector<std::wstring> mNames; static std::atomic<bool> mCancel{false}; static bool mBusy = false;
static void phoneBusy(bool b) { mBusy = b; for (int id : {M_COPY, M_BKP, M_REF, M_INFO}) EnableWindow(ctl_(PG_PHONE, id), !b); EnableWindow(ctl_(PG_PHONE, M_STOPP), b); }
static void phoneList() {
    ListView_DeleteAllItems(mList); mObjs.clear(); if (!mSess) return; std::wstring parent = mStack.empty() ? std::wstring(WPD_DEVICE_OBJECT_ID) : mStack.back(); mObjs = mSess->list(parent);
    std::wstring path = L"\\"; for (auto& n : mNames) path += n + L"\\"; SetWindowTextW(mPath, path.c_str());
    for (auto& o : mObjs) { std::string t = o.storage ? "Armazenamento" : o.folder ? "Pasta" : "Arquivo"; char tm[40] = ""; if (o.mtime) { time_t tt = (time_t)o.mtime; struct tm x; localtime_s(&x, &tt); strftime(tm, 40, "%Y-%m-%d %H:%M", &x); }
        lvAdd(mList, {U8(o.name), tr(t), o.folder ? "" : fmt_size(o.size), tm}); }
}
static void phoneOpen() {
    delete mSess; mSess = nullptr; mStack.clear(); mNames.clear(); ListView_DeleteAllItems(mList); int i = cursel(mDev); if (i < 0 || i >= (int)mDevs.size()) { setText(mInfo, "Nenhum celular/dispositivo encontrado.\r\n\r\nNo Android: conecte o cabo, desbloqueie a tela e escolha “Transferência de arquivos” (MTP) na notificação USB. No iPhone: toque em “Confiar”."); return; }
    auto* s = new ph::Session; std::wstring err; if (!s->open(mDevs[i].id, err)) { delete s; setText(mInfo, U8(err)); return; } mSess = s; auto I = s->info(); std::string t = U8(mDevs[i].name) + "\r\n";
    if (!I.model.empty()) t += "Modelo: " + U8(I.model) + "  ·  Fabricante: " + U8(I.maker) + "\r\n"; if (!I.firmware.empty()) t += "Versão: " + U8(I.firmware) + "\r\n"; if (!I.serial.empty()) t += "Série: " + U8(I.serial) + "\r\n"; if (I.battery >= 0) t += "Bateria: " + std::to_string(I.battery) + "%\r\n";
    for (size_t k = 0; k < I.storages.size(); k++) t += "Armazenamento “" + U8(I.storages[k]) + "”: " + fmt_size(I.space[k].first) + " no total · " + fmt_size(I.space[k].second) + " livres\r\n"; setText(mInfo, t); phoneList();
}
static void phoneRefresh() { mDevs = ph::list_devices(); SendMessage(mDev, CB_RESETCONTENT, 0, 0); for (auto& d : mDevs) comboAdd(mDev, U8(d.name) + (d.maker.empty() ? "" : "  ·  " + U8(d.maker))); SendMessage(mDev, CB_SETCURSEL, 0, 0); phoneOpen(); }
static void buildPhone() {
    int p = PG_PHONE; building = p; pg[p].title = L"Celulares e tablets"; pg[p].sub = L"Conecte o aparelho por USB (modo “Transferência de arquivos”). Veja armazenamento e bateria, navegue pelas pastas e faça backup de fotos, vídeos e arquivos.";
    mL0 = mkLbl(L"Dispositivo:"); mDev = mkCombo(M_DEV); mkBtn(L"↻ Procurar", M_REF); mInfo = mkInfo(M_INFO); mPath = mkLbl(L"\\", cMUTED); mList = mkList(M_LIST); lvInit(mList, {{L"Nome", 360}, {L"Tipo", 110}, {L"Tamanho", 100}, {L"Modificado", 140}}, {2}); ListView_SetExtendedListViewStyle(mList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    mkBtn(L"↑ Subir", M_UP); mkBtn(L"Copiar selecionados para o PC…", M_COPY); mkBtn(L"Backup completo do aparelho…", M_BKP, 1); mkBtn(L"Parar", M_STOPP); EnableWindow(ctl_(p, M_STOPP), FALSE); mProg = mk(PROGRESS_CLASSW, L"", 0, M_PPROG); mMsg = mkLbl(L"", cMUTED);
    mL1 = mkLbl(L"Arquivos apagados do aparelho não podem ser lidos por USB. Se estavam no cartão SD, tire o cartão e use Recuperação de arquivos. Backups repetidos só copiam o que falta.", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_PHONE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 160, L"Dispositivo", L"1"); card(P, 24, 246, w - 48, h - 266, L"Arquivos do aparelho", L"2");
        at(mL0, 38, 118, 90, 20); atc(mDev, 130, 114, 520); at(ctl_(P, M_REF), 660, 113, 110, 26); at(mInfo, 38, 148, w - 76, 80);
        at(ctl_(P, M_UP), 38, 284, 80, 26); at(mPath, 126, 289, w - 76 - 100, 20); at(mList, 38, 316, w - 76, std::max(80, h - 316 - 106)); int by = h - 80; at(ctl_(P, M_COPY), 38, by, 240, 28); at(ctl_(P, M_BKP), 286, by, 240, 28); at(ctl_(P, M_STOPP), 534, by, 70, 28); at(mProg, 616, by + 7, w - 48 - 616 - 14, 14); at(mMsg, 38, by + 32, w - 76, 20); at(mL1, 38, by + 50, w - 76, 20); };
    pg[p].notify = [](NMHDR* n) -> LRESULT { if (n->idFrom != M_LIST) return 0; if (n->code == NM_DBLCLK) { int i = lvSel(mList); if (i >= 0 && i < (int)mObjs.size() && mObjs[i].folder) { mStack.push_back(mObjs[i].id); mNames.push_back(mObjs[i].name); phoneList(); } } return 0; };
    pg[p].cmd = [](int id, int ev) {
        if (id == M_REF) phoneRefresh(); else if (id == M_DEV && ev == CBN_SELCHANGE) phoneOpen(); else if (id == M_STOPP) mCancel = true;
        else if (id == M_UP) { if (!mStack.empty()) { mStack.pop_back(); mNames.pop_back(); phoneList(); } }
        else if (id == M_COPY || id == M_BKP) { if (!mSess || mBusy) { info("Conecte e abra um dispositivo primeiro."); return; } std::vector<ph::Obj> sel; bool all = id == M_BKP; std::wstring parent;
            if (!all) { for (int i = -1; (i = ListView_GetNextItem(mList, i, LVNI_SELECTED)) >= 0;) if (i < (int)mObjs.size()) sel.push_back(mObjs[i]); if (sel.empty()) { info("Nenhum item selecionado."); return; } } else parent = WPD_DEVICE_OBJECT_ID;
            std::string dst = pickFolder(L"Pasta de destino no computador"); if (dst.empty()) return; int di = cursel(mDev); std::wstring devName = di >= 0 && di < (int)mDevs.size() ? ph::safe_name(mDevs[di].name) : L"Celular"; std::wstring devId = mDevs[di].id;
            fsys::path base = fsys::u8path(dst); if (all) base /= devName; mCancel = false; phoneBusy(true); setText(mMsg, "Copiando…"); SendMessage(mProg, PBM_SETMARQUEE, 1, 30); SetWindowLongW(mProg, GWL_STYLE, GetWindowLongW(mProg, GWL_STYLE) | PBS_MARQUEE); SendMessage(mProg, PBM_SETMARQUEE, 1, 30);
            thread_com([=] { ph::Session s; std::wstring err; ph::Stats st; if (!s.open(devId, err)) { postFn([err] { phoneBusy(false); warn(U8(err), "Erro"); }); return; } auto prog = [](const std::wstring& n) { postFn([n] { setText(mMsg, "Copiando: " + U8(n)); }); };
                if (all) s.backup(parent, base, mCancel, st, prog); else for (auto& o : sel) { if (mCancel) break; fsys::path p = base / ph::safe_name(o.name); if (o.folder) s.backup(o.id, p, mCancel, st, prog); else { unsigned long long b = 0; if (s.copy_file(o, p, mCancel, b)) { st.files++; st.bytes += b; } else st.failed++; } }
                postFn([st, base] { phoneBusy(false); SetWindowLongW(mProg, GWL_STYLE, GetWindowLongW(mProg, GWL_STYLE) & ~PBS_MARQUEE); SendMessage(mProg, PBM_SETPOS, 0, 0); std::string t = std::string(mCancel ? "Parado" : "Concluído") + ": " + std::to_string(st.files) + " arquivos copiados (" + fmt_size(st.bytes) + ") · " + std::to_string(st.skipped) + " já existiam · " + std::to_string(st.failed) + " falhas"; setText(mMsg, t);
                    for (auto& e : st.errs) t += "\n" + U8(e); info(t + "\n\nDestino: " + base.u8string()); }); }); }
    };
}
static void registerStorageClasses(HINSTANCE hi) { WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = mapProc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = 0; wc.lpszClassName = L"RcMap"; RegisterClassExW(&wc); }
static void storageDisksChanged() { if (hLblDisk) healthVolumes(); if (xLet) usbFill(); }
