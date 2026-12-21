#pragma once
// Páginas de partições (incluído por gui.cpp): Explorar partições, Backup e espelho, Conversor.
#include "clone.h"
#include "mp4fix.h"
#include "mirror.h"

static std::string partLabel(const Partition& p, u32 sector, const std::string& disk = "") {
    (void)sector; std::string s = "#" + std::to_string(p.index) + " · " + (p.fs.empty() ? p.type_name : p.fs) + " · " + fmt_size(p.size); if (p.letter) s += std::string(" · ") + p.letter + ":"; if (!p.name.empty()) s += " · " + fi::clean_name(p.name); if (!p.label.empty()) s += " · “" + p.label + "”"; if (!disk.empty()) s += "  ⟶  " + disk; return s;
}
// ================================================================== explorar partições
enum { B_DISK = 1000, B_REFRESH, B_IMAGE, B_PLIST, B_INFO, B_FLIST, B_UP, B_EXSEL, B_EXALL, B_RECOVER, B_HEX, B_PATH, B_PROG };
static HWND bDisk, bPList, bInfo, bFList, bPath, bProg, bL0, bHint; static Control bctl;
static std::shared_ptr<Device> bDev; static Layout bL; static std::vector<fi::FsInfo> bI; static int bSel = -1; static std::shared_ptr<fi::ExtFs> bExt; static std::vector<u32> bStack; static std::vector<std::string> bNames; static std::vector<fi::ExtEntry> bEnt; static std::string bSrcName; static bool bBusy = false;
static void browseSetBusy(bool b) { bBusy = b; for (int id : {B_EXSEL, B_EXALL, B_UP}) EnableWindow(ctl_(PG_BROWSE, id), !b); }
static std::string fmtTime(i64 t) { if (t <= 0) return ""; time_t x = (time_t)t; struct tm m; localtime_s(&m, &x); char b[40]; strftime(b, sizeof b, "%Y-%m-%d %H:%M", &m); return b; }
static void browseList() {
    ListView_DeleteAllItems(bFList); bEnt.clear(); std::string path = "/"; for (auto& n : bNames) path += n + "/"; setText(bPath, bExt ? path : ""); if (!bExt) return;
    bEnt = bExt->list(bStack.empty() ? 2 : bStack.back()); for (auto& e : bEnt) lvAdd(bFList, {e.name, e.type == 2 ? tr("Pasta") : e.type == 7 ? tr("Link simbólico") : tr("Arquivo"), e.type == 1 ? fmt_size(e.size) : "", fmtTime(e.mtime)});
    if (bEnt.empty()) setText(bPath, path + "   " + tr("(vazia)"));
}
static void browseShowPart() {
    bExt.reset(); bStack.clear(); bNames.clear(); ListView_DeleteAllItems(bFList); bEnt.clear(); int i = lvSel(bPList); if (i < 0 || i >= (int)bL.parts.size() || !bDev) { setText(bInfo, ""); setText(bPath, ""); return; } bSel = i; const Partition& p = bL.parts[i]; const fi::FsInfo& r = bI[i]; std::string t;
    t += "Sistema de arquivos: " + r.fs + "\r\n"; if (!r.label.empty()) t += "Rótulo: " + r.label + "\r\n"; if (!r.uuid.empty()) t += "Identificador (UUID/serial): " + r.uuid + "\r\n";
    t += "Partição: início no setor " + std::to_string(p.start / bL.sector) + " · tamanho " + fmt_size(p.size) + " · tipo na tabela: " + p.type_name + (p.name.empty() ? "" : " · nome: " + fi::clean_name(p.name)) + "\r\n";
    if (r.size && r.size + 4 * MB < p.size) t += "O sistema de arquivos ocupa " + fmt_size(r.size) + ", menos que a partição (" + fmt_size(p.size - r.size) + " sobram — não estendido).\r\n"; else if (r.size > p.size + MB) t += "⚠ O sistema de arquivos declara " + fmt_size(r.size) + ", MAIOR que a partição: tabela ou cópia incorreta.\r\n";
    if (r.hasUsage) t += "Usado: " + fmt_size(r.used) + " · livre: " + fmt_size(r.free) + "\r\n"; if (r.entropy >= 0) t += "Entropia do conteúdo: " + std::to_string(r.entropy).substr(0, 4) + " de 8\r\n"; if (!r.notes.empty()) t += "\r\n" + r.notes + "\r\n";
    if (r.browsable) { bExt = std::make_shared<fi::ExtFs>(); auto dev = bDev; u64 st = p.start, sz = p.size; std::string e; if (bExt->open([dev, st, sz](u64 o, u64 n) -> Bytes { if (o >= sz) return {}; return dev->read(st + o, std::min<u64>(n, sz - o)); }, e)) { t += "\r\nSomente leitura: navegue pelas pastas abaixo (duplo clique) e extraia para o Windows.\r\n"; browseList(); } else { t += "\r\nNão foi possível abrir como ext: " + e + "\r\n"; bExt.reset(); } }
    else if (r.family == "windows") t += "\r\nUse a página “Recuperação de arquivos” para ler/recuperar (NTFS, FAT e exFAT têm leitor completo, inclusive arquivos apagados).\r\n";
    else if (r.family == "linux" || r.family == "raw") t += "\r\nPara tentar resgatar arquivos mesmo sem leitor do sistema de arquivos, use a “Recuperação de arquivos” (varredura profunda por assinaturas).\r\n";
    setText(bInfo, t);
}
static void browseOpenSource(std::shared_ptr<Device> dev, const std::string& name) {
    thread_com([dev, name] { Layout L = parse_layout(dev->reader(), dev->size, dev->sector); if (L.parts.empty()) { Partition q; q.index = 1; q.start = 0; q.size = dev->size; q.type_name = L.style == "RAW" ? "(sem tabela — imagem de uma única partição)" : "(vazia)"; if (L.style == "RAW") L.parts.push_back(q); }
        std::vector<fi::FsInfo> infos; probeParts(*dev, L, &infos); postFn([dev, L, infos, name] { bDev = dev; bL = L; bI = infos; bSrcName = name; ListView_DeleteAllItems(bPList); bExt.reset(); ListView_DeleteAllItems(bFList); setText(bPath, "");
            for (size_t i = 0; i < L.parts.size(); i++) { auto& p = L.parts[i]; auto& r = infos[i]; lvAdd(bPList, {std::to_string(p.index), fmt_size(p.size), p.type_name, r.fs, fi::clean_name(r.label.empty() ? p.name : r.label), r.hasUsage ? fmt_size(r.used) + " / " + fmt_size(r.size) : "", r.browsable ? tr("sim (somente leitura)") : ""}); }
            setText(bHint, name + " · " + L.style + " · " + std::to_string(L.parts.size()) + " partição(ões)" + (L.issues.empty() ? "" : " · ⚠ " + L.issues[0])); if (!L.parts.empty()) { ListView_SetItemState(bPList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); } else setText(bInfo, "Nenhuma partição encontrada. Tente “Partições perdidas”."); }); });
}
static void browseLoadDisk() {
    const DiskInfo* d = diskOf(bDisk); if (!d) return; if (!gAdmin) { warn("Execute como administrador para ler discos."); return; } DiskInfo dk = *d; auto dev = std::make_shared<Device>(); std::string e; if (!dev->open(dk.path(), dk.sector, false, e)) { warn(e, "Disco"); return; } if (!dev->size) dev->size = dk.size; setText(bInfo, "Lendo partições…"); browseOpenSource(dev, dk.label());
}
static void buildBrowse() {
    int p = PG_BROWSE; building = p; pg[p].title = L"Explorar partições"; pg[p].sub = L"Lê o que dá de cada partição — Windows (NTFS, FAT, exFAT), Linux (ext2/3/4 com navegação e extração; Btrfs, XFS, F2FS, swap, LVM, RAID, LUKS reconhecidos) e RAW. Só lê.";
    bL0 = mkLbl(L"Disco:"); bDisk = mkCombo(B_DISK); diskCombos.push_back(bDisk); mkBtn(L"↻ Atualizar", B_REFRESH); mkBtn(L"Ler disco", B_PLIST, 1); mkBtn(L"Abrir imagem (.img/.vhd/.iso)…", B_IMAGE); bHint = mkLbl(L"", cMUTED);
    bPList = mkList(B_PLIST + 100); lvInit(bPList, {{L"#", 34}, {L"Tamanho", 84}, {L"Tipo na tabela", 190}, {L"Sistema de arquivos", 150}, {L"Rótulo", 120}, {L"Usado / total", 150}, {L"Navegável", 110}}, {1}); bInfo = mkInfo(B_INFO);
    bFList = mkList(B_FLIST); lvInit(bFList, {{L"Nome", 380}, {L"Tipo", 110}, {L"Tamanho", 100}, {L"Modificado", 140}}, {2}); bPath = mkLbl(L"", cMUTED); mkBtn(L"↑ Subir", B_UP); mkBtn(L"Extrair selecionados…", B_EXSEL, 1); mkBtn(L"Extrair a partição toda…", B_EXALL); mkBtn(L"Recuperação de arquivos…", B_RECOVER); mkBtn(L"Primeiro setor (hex)", B_HEX); bProg = mkLbl(L"", cMUTED);
    pg[p].layout = [](int w, int h) { const int P = PG_BROWSE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 262, L"Partições", L"1"); card(P, 24, 348, w - 48, h - 360, L"Conteúdo da partição selecionada", L"2");
        at(bL0, 38, 118, 50, 20); atc(bDisk, 90, 114, 420); at(ctl_(P, B_REFRESH), 520, 113, 100, 26); at(ctl_(P, B_PLIST), 628, 112, 110, 28); at(ctl_(P, B_IMAGE), 746, 113, 230, 26); at(bHint, 38, 146, w - 76, 20); at(bPList, 38, 170, w - 76, 160);
        int ih = 118; at(bInfo, 38, 388, w - 76, ih); at(bPath, 38, 388 + ih + 6, w - 76 - 20, 20); int ly = 388 + ih + 30; int lh = std::max(60, h - 12 - 70 - ly); at(bFList, 38, ly, w - 76, lh); int by = h - 12 - 60;
        at(ctl_(P, B_UP), 38, by, 80, 28); at(ctl_(P, B_EXSEL), 126, by, 190, 28); at(ctl_(P, B_EXALL), 324, by, 200, 28); at(ctl_(P, B_RECOVER), 532, by, 200, 28); at(ctl_(P, B_HEX), 740, by, 170, 28); at(bProg, 38, by + 34, w - 76, 20); };
    pg[p].notify = [](NMHDR* n) -> LRESULT {
        if (n->idFrom == B_PLIST + 100 && n->code == LVN_ITEMCHANGED && (((NMLISTVIEW*)n)->uNewState & LVIS_SELECTED)) browseShowPart();
        if (n->idFrom == B_FLIST && n->code == NM_DBLCLK) { int i = lvSel(bFList); if (i >= 0 && i < (int)bEnt.size() && bEnt[i].type == 2 && !bBusy) { bStack.push_back(bEnt[i].ino); bNames.push_back(bEnt[i].name); browseList(); } } return 0; };
    pg[p].cmd = [](int id, int ev) {
        if (id == B_REFRESH) refreshDisks(); else if (id == B_PLIST) browseLoadDisk();
        else if (id == B_IMAGE) { std::string f = pickFile(false, L"Imagens (*.img;*.vhd;*.iso;*.bin;*.dd;*.raw)\0*.img;*.vhd;*.iso;*.bin;*.dd;*.raw\0Todos\0*.*\0"); if (f.empty()) return; auto dev = std::make_shared<Device>(); std::string e; if (!dev->open(f, 512, false, e)) { warn(e, "Imagem"); return; } u64 pay = cl::image_payload(f); if (pay) dev->size = pay; setText(bInfo, "Lendo imagem…"); browseOpenSource(dev, f); }
        else if (id == B_UP) { if (!bStack.empty() && !bBusy) { bStack.pop_back(); bNames.pop_back(); browseList(); } }
        else if (id == B_RECOVER) showPage(PG_FILES);
        else if (id == B_HEX) { if (!bDev || bSel < 0 || bSel >= (int)bL.parts.size()) { info("Selecione uma partição.", "Partição"); return; } auto& q = bL.parts[bSel]; setText(bInfo, "Primeiro setor da partição " + std::to_string(q.index) + " (offset " + std::to_string(q.start) + ")\r\n\r\n" + hexdump(bDev->read(q.start, 512), q.start, 512)); }
        else if (id == B_EXSEL || id == B_EXALL) { if (!bExt || bBusy) { info("Selecione uma partição ext2/3/4 para extrair arquivos.", "Extrair"); return; } std::vector<fi::ExtEntry> sel; bool all = id == B_EXALL;
            if (all) sel = bExt->list(2); else { for (int i = -1; (i = ListView_GetNextItem(bFList, i, LVNI_SELECTED)) >= 0;) if (i < (int)bEnt.size()) sel.push_back(bEnt[i]); if (sel.empty()) { info("Nenhum item selecionado.", "Extrair"); return; } }
            std::string dst = pickFolder(L"Pasta de destino no Windows"); if (dst.empty()) return; bctl = Control(); bctl.hook = [](u64, u64, const std::string& m) { postFn([m] { setText(bProg, m); }); }; browseSetBusy(true); auto ext = bExt;
            thread_com([sel, dst, ext] { fi::ExtractStats st; for (auto& e : sel) fi::extract(*ext, e, fsys::u8path(dst), bctl, st); postFn([st, dst] { browseSetBusy(false); std::string t = std::to_string(st.files) + " arquivos (" + fmt_size(st.bytes) + ") em " + std::to_string(st.dirs) + " pastas" + (st.skipped ? " · ignorados (links/dispositivos/criptografados): " + std::to_string(st.skipped) : "") + (st.failed ? " · falhas: " + std::to_string(st.failed) : ""); setText(bProg, t); for (auto& n : st.notes) t += "\n" + n; info(t + "\n\nDestino: " + dst, "Extração concluída"); }); }); }
    };
}

// ================================================================== backup e espelho
enum { K_MODE = 1100, K_REFRESH, K_SDISK, K_SPART, K_SIMG, K_SPICK, K_DDISK, K_DPART, K_DIMG, K_DPICK, K_FMT, K_VERIFY, K_NEWID, K_START, K_STOP, K_PROG, K_LOG, K_FSRC, K_FSPICK, K_FSDRV, K_FDST, K_FDPICK, K_FDDRV, K_FMIRROR, K_FSKIP, K_FTOL };
static HWND kMode, kSDisk, kSPart, kSImg, kDDisk, kDPart, kDImg, kFmt, kVerify, kNewId, kProg, kLog, kSum, kL[8], kFSrc, kFDst, kFSDrv, kFDDrv, kFL[2], kFMirror, kFSkip, kFTol; static Control kctl; static bool kBusy = false; static std::vector<Partition> kSParts, kDParts; static int kSNo = -1, kDNo = -1;
static void kLogAdd(const std::string& s) { int n = GetWindowTextLengthW(kLog); SendMessage(kLog, EM_SETSEL, n, n); SendMessageW(kLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void kLoadParts(HWND diskCombo, HWND partCombo, std::vector<Partition>* out, int* noOut) {
    SendMessage(partCombo, CB_RESETCONTENT, 0, 0); out->clear(); int i = cursel(diskCombo); if (i < 0 || i >= (int)gDisks.size() || !gAdmin) return; DiskInfo d = gDisks[i]; *noOut = d.number; bool src = partCombo == kSPart;
    thread([d, out, partCombo, src] { Layout L; std::string e; if (!read_disk_layout(d, L, e)) return; Device dv; if (dv.open(d.path(), d.sector, false, e)) probeParts(dv, L); std::sort(L.parts.begin(), L.parts.end(), [](auto& a, auto& b) { return a.start < b.start; });
        postFn([=] { HWND dc = src ? kSDisk : kDDisk; int ci = cursel(dc); if (ci < 0 || ci >= (int)gDisks.size() || gDisks[ci].number != d.number) return; *out = L.parts; SendMessage(partCombo, CB_RESETCONTENT, 0, 0); for (auto& p : *out) comboAdd(partCombo, partLabel(p, d.sector, (d.name.empty() ? "?" : d.name) + " (" + d.kind() + ")")); SendMessage(partCombo, CB_SETCURSEL, 0, 0); }); });
}
static int kModeIdx() { return std::max(0, cursel(kMode)); }
static void kUpdateUi() {
    int m = kModeIdx(); bool sImg = m == 2 || m == 3, dImg = m == 0 || m == 1, sPart = m == 0 || m == 4, dPart = m == 2 || m == 4; bool fm = m == 6, sDisk = !sImg && !fm, dDisk = !dImg && !fm; sPart = sPart && !fm; dPart = dPart && !fm;
    auto vis = [](HWND h, bool v) { ShowWindow(h, v ? SW_SHOW : SW_HIDE); };
    vis(kL[0], sDisk); vis(kSDisk, sDisk); vis(kL[1], sPart); vis(kSPart, sPart); vis(kL[2], sImg); vis(kSImg, sImg); vis(ctl_(PG_CLONE, K_SPICK), sImg);
    vis(kL[3], dDisk); vis(kDDisk, dDisk); vis(kL[4], dPart); vis(kDPart, dPart); vis(kL[5], dImg); vis(kDImg, dImg); vis(ctl_(PG_CLONE, K_DPICK), dImg); vis(kL[6], dImg); vis(kFmt, dImg); vis(kNewId, m == 3 || m == 5); vis(kFL[0], fm); vis(kFSrc, fm); vis(ctl_(PG_CLONE, K_FSPICK), fm); vis(kFSDrv, fm); vis(kFL[1], fm); vis(kFDst, fm); vis(ctl_(PG_CLONE, K_FDPICK), fm); vis(kFDDrv, fm); vis(kFMirror, fm); vis(kFSkip, fm); vis(kFTol, fm);
    setText(kSum, m == 0 ? "Cria um arquivo de imagem (backup) de UMA partição. A origem só é lida." : m == 1 ? "Cria um arquivo de imagem (backup) do disco INTEIRO, com tabela e todas as partições. A origem só é lida." : m == 2 ? "Grava uma imagem por cima de uma partição (restaurar). O conteúdo atual do destino é APAGADO." : m == 3 ? "Grava uma imagem no disco inteiro (restaurar). Tudo que está no destino é APAGADO." : m == 6 ? "Copia uma pasta, ou uma partição inteira pela letra (ex.: D:\\), para outra pasta/unidade, só o que mudou. Nada é apagado: o que sobra no destino vai para _removidos_." : m == 4 ? "Copia uma partição direto para outra (espelho) sem arquivo intermediário. O destino é APAGADO e precisa ser do mesmo tamanho ou maior." : "Espelha o disco INTEIRO em outro disco (clone). O disco de destino é APAGADO e precisa ser do mesmo tamanho ou maior.");
}
static void kBusySet(bool b) { kBusy = b; EnableWindow(ctl_(PG_CLONE, K_START), !b); EnableWindow(ctl_(PG_CLONE, K_STOP), b); }
struct KJob { int mode; DiskInfo sd, dd; Partition sp, dp; std::string img; bool vhd, verify, newIds; };
static void kRun(KJob j) {
    kctl = Control(); kctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(kProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(kSum, m); }); }; kBusySet(true); kLogAdd("Iniciando…");
    thread_com([j] { std::string result, err; try {
            bool srcImg = j.mode == 2 || j.mode == 3, dstImg = j.mode == 0 || j.mode == 1; Device src, dst; std::string e; u64 soff = 0, slen = 0, doff = 0, dlen = 0;
            if (srcImg) { u32 sec = j.dd.sector; if (!src.open(j.img, sec, false, e)) throw std::runtime_error(e); slen = cl::image_payload(j.img); src.size = slen; }
            else { if (!src.open(j.sd.path(), j.sd.sector, false, e)) throw std::runtime_error(e); if (!src.size) src.size = j.sd.size; if (j.mode == 0 || j.mode == 4) { soff = j.sp.start; slen = j.sp.size; } else slen = src.size / src.sector * src.sector; }
            if (!dstImg) { if (!dst.open(j.dd.path(), j.dd.sector, true, e)) throw std::runtime_error(e); if (!dst.size) dst.size = j.dd.size; if (j.mode == 2 || j.mode == 4) { doff = j.dp.start; dlen = j.dp.size; } else dlen = dst.size / dst.sector * dst.sector; if (dlen < slen) throw std::runtime_error("o destino (" + fmt_size(dlen) + ") é menor que a origem (" + fmt_size(slen) + ")"); }
            if (dstImg) { auto r = cl::to_image(src, soff, slen, j.img, j.vhd, kctl); if (r.cancelled) result = "Cancelado (arquivo parcial removido)."; else result = "Imagem criada: " + j.img + "\nTamanho: " + fmt_size(slen) + " · SHA-256: " + r.sha256 + (r.badBlocks ? "\n⚠ Blocos com setores ilegíveis (gravados como zero): " + std::to_string(r.badBlocks) : "") + (j.vhd ? "\nArquivo .vhd fixo: monte em Gerenciamento de Disco › Ação › Anexar VHD." : ""); }
            else { cl::VolLocks locks; locks.lock(j.dd.number, doff, slen); auto r = cl::copy_range(src, soff, dst, doff, slen, kctl, j.verify);
                if (r.cancelled) result = "Cancelado — o destino ficou incompleto/inconsistente. Refaça a cópia antes de usá-lo."; else { result = "Cópia concluída: " + fmt_size(slen) + " · SHA-256: " + r.sha256 + (r.badBlocks ? "\n⚠ Blocos de origem ilegíveis (zerados): " + std::to_string(r.badBlocks) : "") + (j.verify ? (r.verified ? "\n✔ Conferência: o destino é idêntico ao que foi lido." : "\n✖ A conferência FALHOU: o destino difere da origem.") : "");
                    if (j.mode == 3 || j.mode == 5) { std::string f = cl::fix_ids_after_disk_clone(dst, j.newIds); if (!f.empty()) result += "\n" + f; } dst.refresh(); } }
        } catch (std::exception& ex) { err = ex.what(); }
        postFn([result, err] { kBusySet(false); SendMessage(kProg, PBM_SETPOS, 0, 0); kUpdateUi(); if (!err.empty()) { kLogAdd("Falhou: " + err); warn(err, "Falhou"); } else { kLogAdd(result); info(result, "Concluído"); } refreshDisks(); }); });
}
static void kFillDrives(HWND c) {
    SendMessage(c, CB_RESETCONTENT, 0, 0); comboAdd(c, "Escolher unidade…"); DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveType(root); if (t == DRIVE_NO_ROOT_DIR || t == DRIVE_UNKNOWN) continue; wchar_t fs[32] = {}, lab[64] = {}; GetVolumeInformationW(root, lab, 64, 0, 0, 0, fs, 32); ULARGE_INTEGER tot{}, fr{}; GetDiskFreeSpaceExW(root, 0, &tot, &fr);
        comboAdd(c, std::string(1, (char)('A' + i)) + ":\\  ·  " + (fs[0] ? U8(fs) : "?") + "  ·  " + (lab[0] ? U8(lab) : std::string("(sem rótulo)")) + "  ·  " + fmt_size(tot.QuadPart) + (t == DRIVE_REMOVABLE ? "  ·  removível" : t == DRIVE_REMOTE ? "  ·  rede" : "")); }
    SendMessage(c, CB_SETCURSEL, 0, 0);
}
static void kMirrorRun(const std::string& src, const std::string& dst, mr::Opts o) {
    kctl = Control(); kctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(kProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(kSum, m); }); }; kBusySet(true); kLogAdd("Espelhando " + src + " → " + dst);
    thread_com([src, dst, o] { std::string err, out; try { auto r = mr::run(fsys::u8path(src), fsys::u8path(dst), o, kctl);
            out = std::string(r.cancelled ? "Cancelado. " : "Concluído. ") + "Copiados: " + std::to_string(r.files) + " (" + fmt_size(r.bytes) + ") · iguais (ignorados): " + std::to_string(r.skipped) + (o.mirror ? " · removidos do destino: " + std::to_string(r.removed) : "") + (r.failed ? " · FALHAS: " + std::to_string(r.failed) : "") + (r.bad ? " · setores ilegíveis zerados: " + std::to_string(r.bad) : "");
            if (!r.removedDir.empty() && r.removed) out += "\nO que não existe mais na origem foi MOVIDO (não apagado) para:\n" + r.removedDir; for (size_t i = 0; i < r.errors.size() && i < 15; i++) out += "\n⚠ " + r.errors[i]; if (r.errors.size() > 15) out += "\n… +" + std::to_string(r.errors.size() - 15) + " avisos"; } catch (std::exception& e) { err = e.what(); }
        postFn([out, err] { kBusySet(false); SendMessage(kProg, PBM_SETPOS, 0, 0); kUpdateUi(); if (!err.empty()) { kLogAdd("Falhou: " + err); warn(err, "Falhou"); } else { kLogAdd(out); info(out, "Espelho de arquivos"); } }); });
}
static void buildClone() {
    int p = PG_CLONE; building = p; pg[p].title = L"Backup e espelho de partições/discos"; pg[p].sub = L"Salva uma partição ou disco em arquivo de imagem (.img / .vhd), restaura, ou espelha direto de uma partição/disco para outro. Origem só é lida; o destino é conferido por SHA-256.";
    kL[7] = mkLbl(L"Operação:"); kMode = mkCombo(K_MODE); for (auto s : {"Partição → arquivo de imagem (backup)", "Disco inteiro → arquivo de imagem (backup)", "Arquivo de imagem → partição (restaurar)", "Arquivo de imagem → disco inteiro (restaurar)", "Partição → outra partição (espelho direto)", "Disco → outro disco (espelho/clone direto)", "Pasta ou unidade → outra pasta ou unidade (espelho de arquivos)"}) comboAdd(kMode, s); SendMessage(kMode, CB_SETCURSEL, 0, 0); mkBtn(L"↻ Atualizar discos", K_REFRESH); kSum = mkLbl(L"", cMUTED);
    kL[0] = mkLbl(L"Disco:"); kSDisk = mkCombo(K_SDISK); diskCombos.push_back(kSDisk); kL[1] = mkLbl(L"Partição:"); kSPart = mkCombo(K_SPART); kL[2] = mkLbl(L"Arquivo de imagem:"); kSImg = mkEdit(K_SIMG); mkBtn(L"Escolher…", K_SPICK);
    kL[3] = mkLbl(L"Disco:"); kDDisk = mkCombo(K_DDISK); diskCombos.push_back(kDDisk); kL[4] = mkLbl(L"Partição:"); kDPart = mkCombo(K_DPART); kL[5] = mkLbl(L"Arquivo de imagem:"); kDImg = mkEdit(K_DIMG); mkBtn(L"Escolher…", K_DPICK); kL[6] = mkLbl(L"Formato:"); kFmt = mkCombo(K_FMT); comboAdd(kFmt, "Imagem crua (.img) — qualquer ferramenta lê"); comboAdd(kFmt, "VHD fixo (.vhd) — o Windows monta direto"); SendMessage(kFmt, CB_SETCURSEL, 0, 0);
    kVerify = mkCheck(L"Conferir o destino depois de copiar (recomendado; dobra o tempo)", K_VERIFY, true); kNewId = mkCheck(L"Gerar novos identificadores do disco (evita conflito de “disco duplicado” no Windows)", K_NEWID, true); mkBtn(L"Iniciar", K_START, 2); mkBtn(L"Parar", K_STOP); EnableWindow(ctl_(p, K_STOP), FALSE); kProg = mk(PROGRESS_CLASSW, L"", 0, K_PROG); kLog = mkInfo(K_LOG);
    kFL[0] = mkLbl(L"Pasta ou unidade:"); kFSrc = mkEdit(K_FSRC); kFSDrv = mkCombo(K_FSDRV); mkBtn(L"Pasta…", K_FSPICK); kFL[1] = mkLbl(L"Pasta ou unidade:"); kFDst = mkEdit(K_FDST); kFDDrv = mkCombo(K_FDDRV); mkBtn(L"Pasta…", K_FDPICK);
    kFMirror = mkCheck(L"Espelhar: o que não existe mais na origem sai do destino (é movido para a pasta _removidos_, nunca apagado)", K_FMIRROR, true); kFSkip = mkCheck(L"Pular arquivos iguais (mesmo tamanho e data)", K_FSKIP, true); kFTol = mkCheck(L"Continuar se houver setores ilegíveis (grava zeros)", K_FTOL, true); kFillDrives(kFSDrv); kFillDrives(kFDDrv);
    pg[p].layout = [](int w, int h) { const int P = PG_CLONE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 96, L"Operação", L"1"); card(P, 24, 182, w - 48, 74, L"Origem", L"2"); card(P, 24, 264, w - 48, 106, L"Destino", L"3"); card(P, 24, 378, w - 48, h - 390, L"Execução", L"4");
        at(kL[7], 38, 118, 80, 20); atc(kMode, 120, 114, 430); at(ctl_(P, K_REFRESH), 560, 113, 150, 26); at(kSum, 38, 140, w - 76, 20);
        at(kL[0], 38, 218, 50, 20); atc(kSDisk, 90, 214, 430); at(kL[1], 540, 218, 70, 20); atc(kSPart, 612, 214, w - 48 - 612 - 4); at(kL[2], 38, 218, 130, 20); at(kSImg, 170, 214, w - 48 - 170 - 120, 24); at(ctl_(P, K_SPICK), w - 24 - 14 - 90, 213, 90, 26);
        at(kL[3], 38, 300, 50, 20); atc(kDDisk, 90, 296, 430); at(kL[4], 540, 300, 70, 20); atc(kDPart, 612, 296, w - 48 - 612 - 4); at(kL[5], 38, 300, 130, 20); at(kDImg, 170, 296, w - 48 - 170 - 120, 24); at(ctl_(P, K_DPICK), w - 24 - 14 - 90, 295, 90, 26); at(kL[6], 38, 336, 70, 20); atc(kFmt, 110, 332, 400);
        at(kVerify, 38, 416, w - 76, 20); at(kNewId, 38, 440, w - 76, 20); at(kFMirror, 38, 440, w - 76, 20); at(kFSkip, 38, 464, (w - 76) / 2, 20); at(kFTol, 38 + (w - 76) / 2, 464, (w - 76) / 2, 20); at(ctl_(P, K_START), 38, 494, 160, 34); at(ctl_(P, K_STOP), 206, 494, 80, 34); at(kProg, 300, 504, w - 48 - 300 - 14, 16); at(kLog, 38, 540, w - 76, std::max(50, h - 540 - 24));
        at(kFL[0], 38, 218, 130, 20); at(kFSrc, 170, 214, w - 48 - 170 - 240, 24); atc(kFSDrv, w - 24 - 14 - 90 - 8 - 130, 214, 130); at(ctl_(P, K_FSPICK), w - 24 - 14 - 90, 213, 90, 26);
        at(kFL[1], 38, 300, 130, 20); at(kFDst, 170, 296, w - 48 - 170 - 240, 24); atc(kFDDrv, w - 24 - 14 - 90 - 8 - 130, 296, 130); at(ctl_(P, K_FDPICK), w - 24 - 14 - 90, 295, 90, 26); };
    pg[p].cmd = [](int id, int ev) {
        if (id == K_REFRESH) refreshDisks(); else if (id == K_STOP) kctl.cancel = true; else if (id == K_MODE && ev == CBN_SELCHANGE) kUpdateUi();
        else if (id == K_SDISK && ev == CBN_SELCHANGE) kLoadParts(kSDisk, kSPart, &kSParts, &kSNo); else if (id == K_DDISK && ev == CBN_SELCHANGE) kLoadParts(kDDisk, kDPart, &kDParts, &kDNo);
        else if (id == K_SPICK) { std::string f = pickFile(false, L"Imagens (*.img;*.vhd;*.bin;*.dd;*.raw)\0*.img;*.vhd;*.bin;*.dd;*.raw\0Todos\0*.*\0"); if (!f.empty()) setText(kSImg, f); }
        else if (id == K_DPICK) { bool vhd = cursel(kFmt) == 1; std::string f = pickFile(true, vhd ? L"VHD (*.vhd)\0*.vhd\0" : L"Imagem (*.img)\0*.img\0", vhd ? L"vhd" : L"img"); if (!f.empty()) setText(kDImg, f); }
        else if (id == K_FMT && ev == CBN_SELCHANGE) { std::string f = trim_s(text(kDImg)); bool vhd = cursel(kFmt) == 1; auto dot = f.rfind('.'); if (!f.empty() && dot != std::string::npos && f.size() - dot <= 5) setText(kDImg, f.substr(0, dot) + (vhd ? ".vhd" : ".img")); }
        else if ((id == K_FSDRV || id == K_FDDRV) && ev == CBN_SELCHANGE) { HWND c = id == K_FSDRV ? kFSDrv : kFDDrv; if (cursel(c) > 0) setText(id == K_FSDRV ? kFSrc : kFDst, text(c).substr(0, 3)); }
        else if (id == K_FSPICK || id == K_FDPICK) { std::string f = pickFolder(id == K_FSPICK ? L"Pasta de origem" : L"Pasta de destino"); if (!f.empty()) setText(id == K_FSPICK ? kFSrc : kFDst, f); }
        else if (id == K_START && kModeIdx() == 6) {
            if (kBusy) return; std::string s = trim_s(text(kFSrc)), d = trim_s(text(kFDst)); while (s.size() > 3 && (s.back() == '\\' || s.back() == '/')) s.pop_back(); while (d.size() > 3 && (d.back() == '\\' || d.back() == '/')) d.pop_back();
            if (s.empty() || !fsys::is_directory(fsys::u8path(s))) { warn("Escolha a pasta ou unidade de origem (ela precisa existir).", "Espelho de arquivos"); return; } if (d.empty()) { warn("Escolha a pasta ou unidade de destino.", "Espelho de arquivos"); return; }
            try { mr::check_paths(fsys::u8path(s), fsys::u8path(d)); } catch (std::exception& e) { warn(e.what(), "Espelho de arquivos"); return; }
            mr::Opts o; o.mirror = checked(kFMirror); o.skipSame = checked(kFSkip); o.tolerant = checked(kFTol); o.verify = checked(kVerify);
            if (!ask("Espelhar\n\n  " + s + "\n  ⟶  " + d + "\n\n" + (o.mirror ? "Os arquivos do destino que não existem na origem serão MOVIDOS para a subpasta _removidos_ (nada é apagado).\n\n" : "Nada será removido do destino.\n\n") + "A origem só é lida. Continuar?", "Espelho de arquivos")) return;
            kMirrorRun(s, d, o); }
        else if (id == K_START) {
            if (kBusy) return; if (!gAdmin) { warn("Execute como administrador para ler discos."); return; } int m = kModeIdx(); KJob j{}; j.mode = m; j.vhd = cursel(kFmt) == 1; j.verify = checked(kVerify); j.newIds = checked(kNewId); bool sImg = m == 2 || m == 3, dImg = m == 0 || m == 1;
            try {
                if (!sImg) { int i = cursel(kSDisk); if (i < 0 || i >= (int)gDisks.size()) throw std::runtime_error("Selecione o disco de origem."); j.sd = gDisks[i]; if (m == 0 || m == 4) { int pi = cursel(kSPart); if (pi < 0 || pi >= (int)kSParts.size() || kSNo != j.sd.number) throw std::runtime_error("Selecione a partição de origem (aguarde a lista carregar)."); j.sp = kSParts[pi]; } }
                else { j.img = trim_s(text(kSImg)); if (j.img.empty() || !fsys::is_regular_file(fsys::u8path(j.img))) throw std::runtime_error("Escolha o arquivo de imagem de origem."); }
                if (!dImg) { int i = cursel(kDDisk); if (i < 0 || i >= (int)gDisks.size()) throw std::runtime_error("Selecione o disco de destino."); j.dd = gDisks[i]; guard_disk(j.dd); if (m == 2 || m == 4) { int pi = cursel(kDPart); if (pi < 0 || pi >= (int)kDParts.size() || kDNo != j.dd.number) throw std::runtime_error("Selecione a partição de destino (aguarde a lista carregar)."); j.dp = kDParts[pi]; } }
                else { std::string o = trim_s(text(kDImg)); if (o.empty()) throw std::runtime_error("Escolha onde salvar o arquivo de imagem."); j.img = o; }
                u64 slen = 0, dlen = 0; if (sImg) slen = cl::image_payload(j.img); else if (m == 0 || m == 4) slen = j.sp.size; else slen = j.sd.size; if (!dImg) dlen = (m == 2 || m == 4) ? j.dp.size : j.dd.size;
                if (!slen) throw std::runtime_error("A origem está vazia ou ilegível."); if (!dImg && dlen < slen) throw std::runtime_error("O destino (" + fmt_size(dlen) + ") é menor que a origem (" + fmt_size(slen) + ").");
                if (!dImg && !sImg && j.sd.number == j.dd.number) { if (m == 5) throw std::runtime_error("Origem e destino são o mesmo disco."); if (j.sp.start < j.dp.end() && j.dp.start < j.sp.end()) throw std::runtime_error("Origem e destino são a mesma partição (ou se sobrepõem)."); }
                if (dImg) { std::string lets; if (m == 0) { if (j.sp.letter) lets += j.sp.letter; } else for (auto& l : j.sd.letters) lets += l.letter; check_image_dest(j.img, slen + (j.vhd ? 512 : 0) + MB, lets); if (fsys::exists(fsys::u8path(j.img)) && !confirmDialog("Sobrescrever", "O arquivo já existe e será substituído:\n" + j.img, L"SIM", "Substituir")) return; }
                else { std::string what = (m == 2 || m == 4) ? "a partição " + partLabel(j.dp, j.dd.sector) + " do disco " + std::to_string(j.dd.number) : "TODO o disco " + j.dd.label();
                    std::string msg = "Vai gravar " + fmt_size(slen) + " e APAGAR o conteúdo atual de " + what + ".\n\nOrigem: " + (sImg ? j.img : (m == 0 || m == 4 ? partLabel(j.sp, j.sd.sector) + " do disco " + std::to_string(j.sd.number) : j.sd.label())) + "\n\n" + (j.dd.letters.empty() ? "" : "Letras do destino (serão desmontadas): " + j.dd.letters_str() + "\n\n") + "Isto NÃO pode ser desfeito. Confira bem o destino.";
                    if (!confirmDialog(m >= 4 ? "Espelhar" : "Restaurar", msg, m >= 4 ? L"ESPELHAR" : L"RESTAURAR", "Gravar")) return; }
            } catch (std::exception& e) { warn(e.what(), "Backup e espelho"); return; }
            kRun(j); }
    };
    kUpdateUi();
}

// ================================================================== conversor
enum { V_DISK = 1200, V_REFRESH, V_STYLE, V_TOGPT, V_TOMBR, V_VOL, V_FAT, V_LOG, V_IN, V_INPICK, V_TOVHD, V_TORAW, V_PROG, V_MSG };
static HWND vDisk, vStyle, vVol, vLog, vIn, vMsg, vProg, vL[6]; static Control vctl; static bool vBusy = false;
static void convUpdate() { int i = cursel(vDisk); if (i >= 0 && i < (int)gDisks.size()) { auto& d = gDisks[i]; setText(vStyle, "Estilo atual: " + d.style + (d.boot || d.system ? "  ·  disco do Windows: não pode ser convertido aqui" : "")); } else setText(vStyle, ""); }
static void convVolumes() { SendMessage(vVol, CB_RESETCONTENT, 0, 0); for (auto& d : gDisks) for (auto& l : d.letters) { wchar_t root[] = {(wchar_t)l.letter, L':', L'\\', 0}; wchar_t fs[32] = {}; wchar_t lab[64] = {}; GetVolumeInformationW(root, lab, 64, 0, 0, 0, fs, 32); comboAdd(vVol, std::string(1, l.letter) + ":  ·  " + (fs[0] ? U8(fs) : "?") + "  ·  " + U8(lab) + "  ·  " + fmt_size(l.size)); } SendMessage(vVol, CB_SETCURSEL, 0, 0); }
static char convVolLetter() { std::string t = text(vVol); return t.empty() ? 0 : t[0]; }
static void vBusySet(bool b) { vBusy = b; for (int id : {V_TOGPT, V_TOMBR, V_FAT, V_TOVHD, V_TORAW}) EnableWindow(ctl_(PG_CONV, id), !b); }
static void buildConv() {
    int p = PG_CONV; building = p; pg[p].title = L"Conversor de partições"; pg[p].sub = L"Converte o tipo de tabela (MBR ⇄ GPT), FAT/FAT32 → NTFS e arquivos de imagem (.img ⇄ .vhd), sempre preservando os dados.";
    vL[0] = mkLbl(L"Disco:"); vDisk = mkCombo(V_DISK); diskCombos.push_back(vDisk); mkBtn(L"↻ Atualizar", V_REFRESH); vStyle = mkLbl(L"", cMUTED); mkBtn(L"Converter para GPT…", V_TOGPT, 1); mkBtn(L"Converter para MBR…", V_TOMBR); vL[1] = mkLbl(L"Só a tabela é regravada — os dados das partições não mudam. Um backup do início/fim do disco é salvo antes (dá para desfazer em Setor zero › Restaurar). Não altera o disco do Windows.", cMUTED);
    vL[2] = mkLbl(L"Volume:"); vVol = mkCombo(V_VOL); mkBtn(L"Converter FAT/FAT32 → NTFS…", V_FAT, 1); vL[3] = mkLbl(L"Usa o conversor do próprio Windows (convert.exe), sem perder arquivos. NTFS → FAT32/exFAT e outros formatos não têm conversão segura: faça Backup, formate no Particionador e copie de volta.", cMUTED);
    vL[4] = mkLbl(L"Arquivo:"); vIn = mkEdit(V_IN); mkBtn(L"Escolher…", V_INPICK); mkBtn(L"Converter .img → .vhd", V_TOVHD); mkBtn(L"Converter .vhd → .img", V_TORAW); vL[5] = mkLbl(L"VHD fixo é a imagem crua com um rodapé de 512 bytes; o Windows monta em Gerenciamento de Disco › Anexar VHD. A conversão cria um arquivo novo ao lado do original.", cMUTED);
    vProg = mk(PROGRESS_CLASSW, L"", 0, V_PROG); vMsg = mkLbl(L"", cMUTED); vLog = mkInfo(V_LOG);
    pg[p].layout = [](int w, int h) { const int P = PG_CONV; pg[P].cards.clear(); card(P, 24, 78, w - 48, 138, L"Tabela de partições: MBR ⇄ GPT", L"1"); card(P, 24, 224, w - 48, 128, L"Sistema de arquivos: FAT/FAT32 → NTFS", L"2"); card(P, 24, 360, w - 48, 132, L"Arquivos de imagem: .img ⇄ .vhd", L"3");
        at(vL[0], 38, 118, 50, 20); atc(vDisk, 90, 114, 470); at(ctl_(P, V_REFRESH), 570, 113, 100, 26); at(vStyle, 690, 118, w - 730, 20); at(ctl_(P, V_TOGPT), 38, 150, 190, 30); at(ctl_(P, V_TOMBR), 236, 150, 190, 30); at(vL[1], 38, 184, w - 76, 28);
        at(vL[2], 38, 264, 60, 20); atc(vVol, 100, 260, 470); at(ctl_(P, V_FAT), 580, 258, 250, 30); at(vL[3], 38, 296, w - 76, 44);
        at(vL[4], 38, 402, 60, 20); at(vIn, 100, 398, w - 48 - 100 - 120, 24); at(ctl_(P, V_INPICK), w - 24 - 14 - 90, 397, 90, 26); at(ctl_(P, V_TOVHD), 38, 430, 200, 28); at(ctl_(P, V_TORAW), 246, 430, 200, 28); at(vProg, 456, 437, w - 48 - 456 - 14, 14); at(vL[5], 38, 462, w - 76, 28);
        at(vMsg, 24, 500, w - 48, 20); at(vLog, 24, 524, w - 48, std::max(40, h - 524 - 16)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == V_REFRESH) refreshDisks(); else if (id == V_DISK && ev == CBN_SELCHANGE) convUpdate();
        else if (id == V_TOGPT || id == V_TOMBR) { const DiskInfo* d = diskOf(vDisk); if (!d || !gAdmin) { if (d) warn("Execute como administrador para ler discos."); return; } if (vBusy) return; bool toGpt = id == V_TOGPT; writeFlow(*d, [toGpt](Device& dv) { return toGpt ? cl::plan_mbr_to_gpt(dv) : cl::plan_gpt_to_mbr(dv); }); }
        else if (id == V_INPICK) { std::string f = pickFile(false, L"Imagens (*.img;*.vhd)\0*.img;*.vhd\0Todos\0*.*\0"); if (!f.empty()) setText(vIn, f); }
        else if (id == V_FAT) { char c = convVolLetter(); if (!c || vBusy) { info("Selecione um volume."); return; } if (!gAdmin) { warn("Execute como administrador para ler discos."); return; } wchar_t root[] = {(wchar_t)c, L':', L'\\', 0}; wchar_t fs[32] = {}; GetVolumeInformationW(root, 0, 0, 0, 0, 0, fs, 32); std::string f = U8(fs);
            if (f != "FAT32" && f != "FAT") { warn("O volume " + std::string(1, c) + ": é " + (f.empty() ? "?" : f) + ". Só FAT/FAT32 se converte para NTFS (exFAT não é suportado pelo Windows)."); return; } wchar_t wd[MAX_PATH]; GetWindowsDirectoryW(wd, MAX_PATH); if (towupper(wd[0]) == towupper(c)) { warn("Não convertemos o volume do Windows por aqui.", "Não permitido"); return; }
            if (!confirmDialog("Converter para NTFS", std::string("O volume ") + c + ": será convertido de " + f + " para NTFS sem apagar arquivos. A conversão NÃO é reversível (NTFS não volta para FAT sem formatar). Faça backup do que for importante antes. Dispositivos antigos (câmeras, TVs, consoles, aparelhos de som) podem não ler NTFS.", L"CONVERTER", "Converter")) return;
            vBusySet(true); vctl = Control(); setText(vLog, ""); thread_com([c] { std::wstring cmd = L"convert.exe "; cmd += (wchar_t)c; cmd += L": /fs:ntfs /x"; std::string out = ut::run_capture(cmd, vctl, [](const std::string& l) { postFn([l] { setText(vMsg, l); }); }); postFn([out, c] { vBusySet(false); setText(vLog, out); setText(vMsg, ""); wchar_t root[] = {(wchar_t)c, L':', L'\\', 0}; wchar_t fs[32] = {}; GetVolumeInformationW(root, 0, 0, 0, 0, 0, fs, 32); info(std::string(U8(fs) == "NTFS" ? "Concluído: " : "Terminou, mas o volume ainda é ") + std::string(1, c) + ": — " + U8(fs) + "."); refreshDisks(); convVolumes(); }); }); }
        else if (id == V_TOVHD || id == V_TORAW) { std::string in = trim_s(text(vIn)); if (in.empty() || !fsys::is_regular_file(fsys::u8path(in)) || vBusy) { info("Escolha o arquivo de imagem."); return; } bool toVhd = id == V_TOVHD; u64 pay = cl::image_payload(in);
            fsys::path ip = fsys::u8path(in); bool isVhd = pay + 512 == (u64)fsys::file_size(ip); if (toVhd && isVhd) { info("Esse arquivo já é um VHD fixo."); return; } if (!toVhd && !isVhd) { info("Esse arquivo não é um VHD fixo."); return; }
            fsys::path op = ip; op.replace_extension(toVhd ? ".vhd" : ".img"); if (op == ip) op.replace_extension(toVhd ? ".copy.vhd" : ".copy.img"); u64 need = toVhd ? pay + 512 : pay; std::string out = op.u8string();
            try { check_image_dest(out, need + MB, ""); } catch (std::exception& e) { warn(e.what(), "Conversor"); return; } if (fsys::exists(op) && !confirmDialog("Sobrescrever", "Já existe:\n" + out, L"SIM", "Substituir")) return;
            vBusySet(true); vctl = Control(); vctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(vProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); setText(vMsg, m); }); };
            thread([in, out, pay, toVhd] { std::string err; try { FILE* f = _wfopen(wide(in).c_str(), L"rb"); FILE* o = _wfopen(wide(out).c_str(), L"wb"); if (!f || !o) { if (f) fclose(f); if (o) fclose(o); throw std::runtime_error("não foi possível abrir os arquivos"); }
                    std::vector<char> buf(4 * MB); u64 done = 0; while (done < pay && !vctl.cancel) { size_t n = (size_t)std::min<u64>(buf.size(), pay - done); if (fread(buf.data(), 1, n, f) != n || fwrite(buf.data(), 1, n, o) != n) { fclose(f); fclose(o); throw std::runtime_error("falha de leitura/gravação"); } done += n; vctl.progress(done, pay, "Convertendo " + fmt_size(done) + " / " + fmt_size(pay)); }
                    if (toVhd) { Bytes ft = cl::vhd_footer(pay); fwrite(ft.data(), 1, ft.size(), o); } fclose(f); fclose(o); } catch (std::exception& e) { err = e.what(); }
                postFn([err, out] { vBusySet(false); SendMessage(vProg, PBM_SETPOS, 0, 0); setText(vMsg, err.empty() ? "Criado: " + out : ""); if (err.empty()) info("Arquivo criado:\n" + out + "\n\nO original foi mantido."); else warn(err, "Conversor"); }); }); }
    };
}
static void partsDisksChanged() { if (kFSDrv) { kFillDrives(kFSDrv); kFillDrives(kFDDrv); } if (kSDisk) { kLoadParts(kSDisk, kSPart, &kSParts, &kSNo); kLoadParts(kDDisk, kDPart, &kDParts, &kDNo); } if (vDisk) { convUpdate(); convVolumes(); } }

// ================================================================== reparar vídeos (MP4/MOV sem índice)
enum { VR_BROKEN = 1300, VR_PBROKEN, VR_REF, VR_PREF, VR_OUT, VR_POUT, VR_RUN, VR_FOLDER, VR_STOP, VR_PROG, VR_LOG, VR_INFO, VR_AUDIO };
static HWND vrBroken, vrRef, vrOut, vrProg, vrLog, vrInfo, vrAudio, vrL[4]; static Control vrctl; static bool vrBusy = false;
static void vrLogAdd(const std::string& s) { int n = GetWindowTextLengthW(vrLog); SendMessage(vrLog, EM_SETSEL, n, n); SendMessageW(vrLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void vrBusySet(bool b) { vrBusy = b; for (int id : {VR_RUN, VR_FOLDER, VR_PBROKEN, VR_PREF, VR_POUT}) EnableWindow(ctl_(PG_VREPAIR, id), !b); EnableWindow(ctl_(PG_VREPAIR, VR_STOP), b); }
static std::string vrDefaultOut(const std::string& in) { fsys::path p = fsys::u8path(in); std::string ext = p.extension().u8string(); if (ext.empty()) ext = ".mp4"; return (p.parent_path() / fsys::u8path(p.stem().u8string() + "_reparado" + ext)).u8string(); }
static void vrShowRef() { std::string f = trim_s(text(vrRef)); if (f.empty()) { setText(vrInfo, ""); return; } auto r = mf::read_reference(f); if (!r.ok) { setText(vrInfo, "⚠ " + tr(r.err)); return; } char b[160]; snprintf(b, sizeof b, "%s · %ux%u · %.2f fps", r.hevc ? "H.265" : "H.264", r.w, r.h, (double)r.timescale / r.delta); setText(vrInfo, tr("Referência válida: ") + b); }
static std::string vrSummary(const mf::Result& r) { char b[200]; snprintf(b, sizeof b, " · %llu quadros · %llu quadros-chave · %.1f s", (unsigned long long)r.samples, (unsigned long long)r.keyframes, r.seconds); std::string x = b; if (r.audioFrames) x += " · " + tr("áudio: ") + std::to_string(r.audioFrames) + " " + tr("quadros"); else if (!r.audioNote.empty()) x += " · " + tr(r.audioNote); return x; }
static void buildVRepair() {
    int p = PG_VREPAIR; building = p; pg[p].title = L"Reparar vídeos (MP4/MOV)"; pg[p].sub = L"Conserta vídeos que não abrem por falta do índice (moov) — comum em vídeos recuperados ou gravações interrompidas. Usa um vídeo bom da MESMA câmera/celular como modelo.";
    vrL[0] = mkLbl(L"Vídeo danificado:"); vrBroken = mkEdit(VR_BROKEN); mkBtn(L"Escolher…", VR_PBROKEN); vrL[1] = mkLbl(L"Vídeo de referência (que abre normalmente):"); vrRef = mkEdit(VR_REF); mkBtn(L"Escolher…", VR_PREF); vrInfo = mkLbl(L"", cMUTED);
    vrL[2] = mkLbl(L"Salvar como:"); vrOut = mkEdit(VR_OUT); mkBtn(L"Escolher…", VR_POUT); mkBtn(L"Reparar", VR_RUN, 1); mkBtn(L"Reparar todos de uma pasta…", VR_FOLDER); mkBtn(L"Parar", VR_STOP); EnableWindow(ctl_(p, VR_STOP), FALSE);
    vrAudio = mkCheck(L"Recuperar também o áudio (a referência precisa ter áudio)", VR_AUDIO, true);
    vrL[3] = mkLbl(L"A referência fornece codec, resolução, fps e o formato do áudio; o programa procura os quadros de vídeo e de áudio dentro dos dados do arquivo e refaz o índice. Vídeo H.264/H.265. O áudio é separado pelo padrão de início de quadro da referência (AAC é experimental: pode haver pequenos estalos); PCM e G.711 são exatos. Vídeos com quadros B podem ficar com a reprodução irregular. O original nunca é alterado.", cMUTED);
    vrProg = mk(PROGRESS_CLASSW, L"", 0, VR_PROG); vrLog = mkInfo(VR_LOG);
    pg[p].layout = [](int w, int h) { const int P = PG_VREPAIR; pg[P].cards.clear(); card(P, 24, 78, w - 48, 306, L"Arquivos", L"1"); card(P, 24, 392, w - 48, h - 404, L"Resultado", L"2");
        int ex = 130; at(vrL[0], 38, 120, 200, 20); at(vrBroken, 38, 142, w - 76 - 100, 24); at(ctl_(P, VR_PBROKEN), w - 24 - 14 - 90, 141, 90, 26);
        at(vrL[1], 38, 174, 400, 20); at(vrRef, 38, 196, w - 76 - 100, 24); at(ctl_(P, VR_PREF), w - 24 - 14 - 90, 195, 90, 26); at(vrInfo, 38, 224, w - 76, 20);
        at(vrL[2], 38, 252, 100, 20); at(vrOut, 140, 250, w - 76 - 102 - 100, 24); at(ctl_(P, VR_POUT), w - 24 - 14 - 90, 249, 90, 26); (void)ex;
        at(ctl_(P, VR_RUN), 38, 436, 140, 32); at(ctl_(P, VR_FOLDER), 186, 436, 220, 32); at(ctl_(P, VR_STOP), 414, 436, 80, 32); at(vrProg, 506, 444, w - 48 - 506 - 14, 16);
        at(vrAudio, 38, 282, w - 76, 22); at(vrL[3], 38, 310, w - 76, 66); at(vrLog, 38, 480, w - 76, std::max(60, h - 480 - 24)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == VR_PBROKEN) { std::string f = pickFile(false, L"Vídeos (*.mp4;*.mov;*.m4v;*.3gp)\0*.mp4;*.mov;*.m4v;*.3gp\0Todos\0*.*\0"); if (!f.empty()) { setText(vrBroken, f); setText(vrOut, vrDefaultOut(f)); } }
        else if (id == VR_PREF) { std::string f = pickFile(false, L"Vídeos (*.mp4;*.mov;*.m4v;*.3gp)\0*.mp4;*.mov;*.m4v;*.3gp\0Todos\0*.*\0"); if (!f.empty()) { setText(vrRef, f); vrShowRef(); } }
        else if (id == VR_POUT) { std::string f = pickFile(true, L"MP4 (*.mp4)\0*.mp4\0", L"mp4"); if (!f.empty()) setText(vrOut, f); }
        else if (id == VR_STOP) vrctl.cancel = true;
        else if (id == VR_RUN || id == VR_FOLDER) {
            if (vrBusy) return; std::string ref = trim_s(text(vrRef)); if (ref.empty() || !fsys::is_regular_file(fsys::u8path(ref))) { info("Escolha o vídeo de referência (um vídeo bom da mesma câmera/celular).", "Reparar vídeos"); return; }
            auto rr = mf::read_reference(ref); if (!rr.ok) { warn(tr(rr.err), "Referência"); return; }
            vrctl = Control(); vrctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(vrProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); }); };
            if (id == VR_RUN) { std::string in = trim_s(text(vrBroken)), out = trim_s(text(vrOut)); if (in.empty() || !fsys::is_regular_file(fsys::u8path(in))) { info("Escolha o vídeo danificado.", "Reparar vídeos"); return; } if (out.empty()) out = vrDefaultOut(in);
                std::error_code ec; if (fsys::equivalent(fsys::u8path(in), fsys::u8path(out), ec)) { warn("O arquivo de saída não pode ser o próprio original.", "Reparar vídeos"); return; }
                if (fsys::exists(fsys::u8path(out)) && !confirmDialog("Sobrescrever", "Já existe:\n" + out, L"SIM", "Substituir")) return;
                vrBusySet(true); vrLogAdd("Reparando: " + in);
                bool wantA = checked(vrAudio); thread([in, out, ref, wantA] { auto r = mf::repair(in, ref, out, vrctl, wantA); postFn([=] { vrBusySet(false); SendMessage(vrProg, PBM_SETPOS, 0, 0); if (r.ok) { vrLogAdd("✔ Criado: " + out + vrSummary(r)); info(tr("Vídeo reparado:\n") + out + "\n" + vrSummary(r) + "\n\n" + tr("Abra no seu player. Se a imagem ficar estranha ou travada, tente outra referência da mesma câmera."), "Reparado"); } else { vrLogAdd("✖ " + r.err); warn(tr(r.err), "Não foi possível reparar"); } }); }); }
            else { std::string dir = pickFolder(L"Pasta com os vídeos danificados"); if (dir.empty()) return; vrBusySet(true); vrLogAdd("Procurando vídeos sem índice em: " + dir);
                bool wantA = checked(vrAudio); thread([dir, ref, wantA] { std::vector<fsys::path> files; std::error_code ec; for (auto& e : fsys::recursive_directory_iterator(fsys::u8path(dir), fsys::directory_options::skip_permission_denied, ec)) { if (!e.is_regular_file(ec)) continue; std::string x = lower(e.path().extension().u8string()); if (x == ".mp4" || x == ".mov" || x == ".m4v" || x == ".3gp") if (e.path().parent_path().filename() != L"reparados") files.push_back(e.path()); }
                    int ok = 0, fail = 0, skip = 0; size_t i = 0; for (auto& f : files) { if (vrctl.cancel) break; i++; std::string fs8 = f.u8string(); if (mf::inspect(fs8).ok) { skip++; continue; }
                        fsys::path od = f.parent_path() / L"reparados"; fsys::create_directories(od, ec); std::string out = (od / f.filename()).u8string(); auto r = mf::repair(fs8, ref, out, vrctl, wantA);
                        postFn([=] { SendMessage(vrProg, PBM_SETPOS, (WPARAM)(100 * i / std::max<size_t>(1, files.size())), 0); vrLogAdd((r.ok ? "✔ " : "✖ ") + fs8 + (r.ok ? vrSummary(r) : " — " + r.err)); }); (r.ok ? ok : fail)++; }
                    postFn([=] { vrBusySet(false); SendMessage(vrProg, PBM_SETPOS, 0, 0); std::string m = std::to_string(ok) + " reparados, " + std::to_string(fail) + " falhas, " + std::to_string(skip) + " já tinham índice (ignorados)."; vrLogAdd(m); info(m + "\n\n" + tr("Os arquivos reparados ficam na subpasta “reparados” ao lado de cada original."), "Reparar vídeos"); }); }); }
        }
    };
}
