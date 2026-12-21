// recover.exe — linha de comando: recuperação de arquivos apagados + ferramentas de disco (somente leitura na origem).
#include "engine.h"
#include "partscan.h"
#include "diskfix.h"
#include "imaging.h"

static bool wild(const char* p, const char* s) { if (!*p) return !*s; if (*p == '*') return wild(p + 1, s) || (*s && wild(p, s + 1)); return *s && (*p == '?' || *p == *s) && wild(p + 1, s + 1); }
struct Opts {
    std::string cmd, volume, out, folder; bool deep = false, deep_only = false, whole = false, keep_paths = false, keep_over = false, same = false, verbose = false, full = false, nosub = false;
    std::vector<std::string> pat; std::set<std::string> exts; int min_chance = 0; u64 min_size = 1; size_t limit = 200;
};
static bool select_item(const Item& it, const Opts& o) {
    if (it.chance < o.min_chance || it.size < o.min_size) return false;
    if (!o.pat.empty()) { bool ok = false; std::string n = lower(it.name), fp = lower(it.fullpath()); for (auto& p : o.pat) if (wild(p.c_str(), n.c_str()) || fp.find(p) != std::string::npos) ok = true; if (!ok) return false; }
    return true;
}
static void usage() {
    puts("recover.exe - recuperação de arquivos e ferramentas de disco (somente leitura no disco de origem)\n\n"
         "  recover drives                      unidades com letra\n"
         "  recover disks                       discos físicos (HD/SSD/NVMe/USB), TRIM\n"
         "  recover layout <n|imagem>           MBR/GPT de um disco (lê só)\n"
         "  recover findparts <n|imagem> [--full]   procura partições perdidas (lê só)\n"
         "  recover scan <D:|imagem> [--deep|--deep-only] [--whole-volume] [--folder \\Pasta] [--no-subfolders]\n"
         "                          [--type imagens|videos|documentos|audio|compactados] [--ext jpg,png] [-p padrão] [--min-chance N] [--min-size N] [--limit N] [-v]\n"
         "  recover recover <D:|imagem> -o <pasta em OUTRA unidade> [mesmos filtros] [--keep-paths] [--keep-overwritten] [--allow-same-drive]\n"
         "  recover selftest                    autoteste com imagens sintéticas (ver tests/)");
}

static int cmd_drives() {
    DWORD mask = GetLogicalDrives(); printf("%-4s%-22s%-8s%12s  Tipo\n", "Un.", "Rótulo", "Sist.", "Tamanho");
    for (int i = 0; i < 26; i++) if (mask & (1u << i)) { wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0}; UINT t = GetDriveTypeW(root); if (t != 2 && t != 3) continue;
        wchar_t lab[261] = {}, fsn[261] = {}; GetVolumeInformationW(root, lab, 261, 0, 0, 0, fsn, 261); ULARGE_INTEGER tot{}; GetDiskFreeSpaceExW(root, 0, &tot, 0);
        printf("%c:  %-22s%-8s%12s  %s\n", 'A' + i, utf8((const char16_t*)lab, wcslen(lab)).c_str(), utf8((const char16_t*)fsn, wcslen(fsn)).c_str(), fmt_size(tot.QuadPart).c_str(), t == 2 ? "Removível" : "Disco"); }
    return 0;
}
static int cmd_disks() {
    int t = trim_enabled(); printf("TRIM do Windows: %s\n", t < 0 ? "?" : t ? "ativo" : "desativado");
    for (auto& d : list_disks()) printf("Disco %d  %-30s %10s  %-16s %-4s %s%s\n", d.number, d.name.c_str(), fmt_size(d.size).c_str(), d.kind().c_str(), d.style.c_str(), d.letters_str().c_str(), d.boot ? "  [WINDOWS]" : "");
    return 0;
}
// "3" = disco físico 3; senão arquivo de imagem. Devolve caminho + tamanho de setor.
static std::pair<std::string, u32> disk_arg(const std::string& a) {
    if (!a.empty() && isdigit((u8)a[0])) { int n = atoi(a.c_str()); for (auto& d : list_disks()) if (d.number == n) return {d.path(), d.sector}; return {"\\\\.\\PhysicalDrive" + a, 512}; }
    return {a, 512};
}
static int cmd_layout(const Opts& o) {
    auto [path, sec] = disk_arg(o.volume); Device d; std::string err; if (!d.open(path, sec, false, err)) { fprintf(stderr, "ERRO: %s\n", err.c_str()); return 3; }
    Layout L = parse_layout(d.reader(), d.size, sec); printf("%s", describe_layout(L).c_str());
    for (auto& p : L.parts) printf("  #%d %-30s %-10s início %12llu %10s%s\n", p.index, p.type_name.c_str(), p.fs.c_str(), (unsigned long long)(p.start / sec), fmt_size(p.size).c_str(), p.hidden ? "  [oculta]" : ""); return 0;
}
static int cmd_findparts(const Opts& o) {
    auto [path, sec] = disk_arg(o.volume); Device d; std::string err; if (!d.open(path, sec, false, err)) { fprintf(stderr, "ERRO: %s\n", err.c_str()); return 3; }
    Control ctl; auto found = scan_partitions(d.reader(), d.size, ctl, o.full, sec); fprintf(stderr, "\n");
    for (auto& p : found) printf("  #%d %-6s início %12llu %10s  confiança %s%s%s\n", p.index, p.fs.c_str(), (unsigned long long)(p.start / sec), fmt_size(p.size).c_str(), p.confidence.c_str(), p.note.empty() ? "" : "  (", p.note.empty() ? "" : (p.note + ")").c_str());
    printf("%zu partição(ões) encontrada(s)\n", found.size()); return 0;
}
int selftest();

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); Opts o; if (argc < 2) { usage(); return 1; } o.cmd = argv[1];
    if (o.cmd == "shadows") { auto v = shadow_sources(); if (v.empty()) printf("Nenhuma cópia de sombra acessível (precisa de administrador, ou o Histórico do Windows/Proteção do Sistema está desligado).\n"); for (auto& x : v) printf("#%d  %s  %s  → use: recover scan %s\n", x.n, x.letter ? (std::string(1, x.letter) + ":").c_str() : "?", fmt_size(x.size).c_str(), x.spec().c_str()); return 0; }
    if (o.cmd == "drives") return cmd_drives();
    if (o.cmd == "disks") return cmd_disks();
    if (o.cmd == "selftest") return selftest();
    if (o.cmd != "scan" && o.cmd != "recover" && o.cmd != "layout" && o.cmd != "findparts") { usage(); return 1; }
    for (int i = 2; i < argc; i++) { std::string a = argv[i]; auto nx = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--deep") o.deep = true; else if (a == "--deep-only") o.deep_only = true; else if (a == "--whole-volume") o.whole = true; else if (a == "--keep-paths") o.keep_paths = true;
        else if (a == "--keep-overwritten") o.keep_over = true; else if (a == "--allow-same-drive") o.same = true; else if (a == "-v" || a == "--verbose") o.verbose = true; else if (a == "--full") o.full = true;
        else if (a == "--no-subfolders") o.nosub = true; else if (a == "--folder") o.folder = nx();
        else if (a == "--type") { auto g = group_exts(nx()); if (g.empty()) { fprintf(stderr, "tipo desconhecido (use imagens, videos, documentos, audio, compactados)\n"); return 1; } o.exts.insert(g.begin(), g.end()); }
        else if (a == "-p" || a == "--pattern") o.pat.push_back(lower(nx())); else if (a == "-o" || a == "--out") o.out = nx(); else if (a == "--min-chance") o.min_chance = atoi(nx().c_str());
        else if (a == "--min-size") o.min_size = _strtoui64(nx().c_str(), 0, 10); else if (a == "--limit") o.limit = atoi(nx().c_str());
        else if (a == "--ext") { auto e = split_exts(lower(nx())); o.exts.insert(e.begin(), e.end()); }
        else if (a[0] != '-' && o.volume.empty()) o.volume = a; else { fprintf(stderr, "opção desconhecida: %s\n", a.c_str()); return 1; } }
    if (o.volume.empty()) { usage(); return 1; }
    if (o.cmd == "layout") return cmd_layout(o);
    if (o.cmd == "findparts") return cmd_findparts(o);
    Volume vol; std::string err; if (!vol.open(o.volume, err)) { fprintf(stderr, "ERRO: %s\n", err.c_str()); return 3; }
    if (vol.letter && !is_admin()) fprintf(stderr, "AVISO: execute como Administrador.\n");
    DWORD t0 = GetTickCount(); std::unique_ptr<FS> fs = detect(vol); Control ctl;
    if (!fs->error.empty()) fprintf(stderr, "Aviso: sistema de arquivos ilegível (%s); usando só assinaturas.\n", fs->error.c_str());
    if (!o.folder.empty() && o.deep_only) fprintf(stderr, "Aviso: --folder não se aplica à varredura profunda (sem nomes de pastas).\n");
    std::vector<Item> items;
    try {
        if (!o.deep_only) { quick_scan(*fs, ctl, o.folder, o.exts, !o.nosub, items); fprintf(stderr, "\n"); }
        if (o.deep || o.deep_only) { std::vector<Item> found; deep_scan(*fs, ctl, items, o.whole, o.exts, found); for (auto& f : found) items.push_back(std::move(f)); fprintf(stderr, "\n"); }
    } catch (std::exception& e) { fprintf(stderr, "ERRO: %s\n", e.what()); return 3; }
    std::vector<const Item*> sel; for (auto& it : items) if (select_item(it, o)) sel.push_back(&it);
    std::sort(sel.begin(), sel.end(), [](auto a, auto b) { return a->chance != b->chance ? a->chance > b->chance : lower(a->fullpath()) < lower(b->fullpath()); });
    if (o.cmd == "scan") {
        printf("%zu de %zu itens (%s)\n", sel.size(), items.size(), fs->describe().c_str());
        for (size_t i = 0; i < sel.size() && i < o.limit; i++) { auto it = sel[i]; printf("%3d%%  %10s  %-16s  %s\n", it->chance, fmt_size(it->size).c_str(), fmt_time(it->mtime).c_str(), it->fullpath().c_str()); if (o.verbose && !it->note.empty()) printf("        └ %s\n", it->note.c_str()); }
        if (sel.size() > o.limit) printf("... mais %zu (use --limit)\n", sel.size() - o.limit);
    } else {
        if (o.out.empty()) { fprintf(stderr, "ERRO: informe -o <pasta>\n"); return 1; }
        fsys::path dest = fsys::absolute(fsys::u8path(o.out)); std::string drv = dest.root_name().string(); char dl = drv.empty() ? 0 : (char)toupper((u8)drv[0]);
        if (vol.same_disk_letter(dl) && !o.same) { fprintf(stderr, "ERRO: o destino está na própria unidade/disco (%c:) — gravar nela pode destruir os dados a recuperar. Use outra unidade.\n", dl); return 2; }
        std::error_code ec; fsys::create_directories(dest, ec); printf("Recuperando %zu arquivos para %s\n", sel.size(), dest.u8string().c_str()); int ok = 0, bad = 0, n = 0;
        for (auto it : sel) { n++; Result r = recover_item(*fs, *it, dest, o.keep_paths, !o.keep_over); r.ok ? ok++ : bad++;
            printf("[%d/%zu] %s %s", n, sel.size(), r.ok && r.warn.empty() ? "OK   " : r.ok ? "AVISO" : "FALHA", it->fullpath().c_str());
            if (!r.warn.empty()) { printf("  <- "); for (size_t i = 0; i < r.warn.size(); i++) printf("%s%s", i ? "; " : "", r.warn[i].c_str()); } puts(""); }
        printf("Concluído: %d gravados, %d falhas.\n", ok, bad); fprintf(stderr, "(%.1fs)\n", (GetTickCount() - t0) / 1000.0); return bad ? 1 : 0;
    }
    fprintf(stderr, "(%.1fs)\n", (GetTickCount() - t0) / 1000.0); return 0;
}
