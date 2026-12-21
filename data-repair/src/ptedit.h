#pragma once
// Edição de partições "na teoria": o usuário cria/exclui/redimensiona/formata num modelo em memória (com desfazer),
// vê o resultado e só então manda APLICAR — aí a tabela é gravada (com backup + conferência) e os sistemas de arquivos ajustados.
// Redimensionar: só a borda DIREITA (início fixo). NTFS é encolhido/estendido junto com a partição (FSCTL_SHRINK/EXTEND_VOLUME).
#include "partitioner.h"
#include "fsinfo.h"

namespace pe {

struct EPart {
    int orig = 0; Partition p; u64 origStart = 0, origSize = 0; std::string origFs, origLabel; char origLetter = 0;
    bool isNew = false, deleted = false, format = false, hasUsage = false; u64 used = 0, fsSize = 0;
    std::string fmtFs, fmtLabel; char wantLetter = 0;
    bool resized() const { return !isNew && !deleted && p.size != origSize; }
    bool relettered() const { return !isNew && !deleted && wantLetter && wantLetter != origLetter; }
};
// como o redimensionamento de cada formato é tratado
enum Kind { NO = 0, NTFS_AWARE = 1, TABLE_ONLY = 2, FREE = 3 };

struct Model {
    DiskInfo disk; Layout L; std::vector<EPart> parts; std::vector<std::vector<EPart>> hist; std::vector<std::string> histNote; std::vector<std::string> opsText; std::string style, initStyle;
    // ---------------------------------------------------------------- carga
    void load(const DiskInfo& d, const Layout& layout, const std::vector<fi::FsInfo>* infos = nullptr) {
        disk = d; L = layout; style = L.style; initStyle.clear(); parts.clear(); hist.clear(); histNote.clear(); opsText.clear();
        for (size_t i = 0; i < L.parts.size(); i++) { EPart e; e.orig = L.parts[i].index; e.p = L.parts[i]; e.origStart = e.p.start; e.origSize = e.p.size; e.origFs = e.p.fs; e.origLabel = e.p.label; e.origLetter = e.p.letter; e.wantLetter = e.p.letter;
            if (infos && i < infos->size()) { auto& r = (*infos)[i]; e.hasUsage = r.hasUsage; e.used = r.used; e.fsSize = r.size; if (e.origFs.empty()) e.origFs = r.fs; } parts.push_back(e); }
    }
    // ---------------------------------------------------------------- geometria
    u64 hi() const { u64 tail = (u64)34 * disk.sector; u64 h = disk.size > tail ? (disk.size - tail) / MB * MB : 0; if (style == "MBR") h = std::min(h, 2ull * 1024 * 1024 * 1024 * 1024 - MB); return h; }
    std::vector<int> live() const { std::vector<int> v; for (size_t i = 0; i < parts.size(); i++) if (!parts[i].deleted) v.push_back((int)i); std::sort(v.begin(), v.end(), [&](int a, int b) { return parts[a].p.start < parts[b].p.start; }); return v; }
    std::vector<FreeSpan> free_spans() const {
        std::vector<FreeSpan> out; u64 pos = MB; u64 h = hi();
        for (int i : live()) { u64 s = parts[i].p.start, e = parts[i].p.end(); if (s > pos) { u64 a = (pos + MB - 1) / MB * MB, b = s / MB * MB; if (b > a) out.push_back({a, b - a}); } pos = std::max(pos, e); }
        if (h > pos) { u64 a = (pos + MB - 1) / MB * MB; if (h > a) out.push_back({a, h - a}); } return out;
    }
    u64 limit_end(int i) const { u64 e = hi(); u64 s = parts[i].p.start; for (int j : live()) if (j != i && parts[j].p.start > s) { e = std::min(e, parts[j].p.start); break; } return e; }
    u64 max_size(int i) const { u64 e = limit_end(i); u64 s = parts[i].p.start; u64 m = e > s ? e - s : 0; return m / disk.sector * disk.sector; }
    Kind kind(const EPart& e, std::string* why = nullptr) const {
        auto no = [&](const char* w) { if (why) *why = w; return NO; };
        if (e.isNew) return FREE; const std::string& f = e.origFs; if (e.p.logical) return no("Partições lógicas (estendida) não são redimensionadas aqui.");
        if (f == "NTFS") return NTFS_AWARE; if (f == "vazio" || f.empty()) return TABLE_ONLY;
        if (f == "ext2/3/4" || f == "Btrfs" || f == "XFS" || f == "F2FS" || f == "Linux swap") return TABLE_ONLY;
        if (f == "BitLocker") return no("Volume criptografado com BitLocker: o Windows não permite redimensionar por aqui. Descriptografe antes.");
        if (f == "FAT32" || f == "FAT16" || f == "FAT12" || f == "exFAT") return no("O Windows não redimensiona FAT/exFAT sem apagar. Alternativa: crie outra partição, copie os arquivos (Backup e espelho › arquivos) e formate.");
        if (f == "ReFS") return no("ReFS não pode ser encolhido; para crescer, use o Gerenciamento de Disco.");
        return no("Sistema de arquivos não reconhecido: por segurança não redimensiono para não perder dados.");
    }
    u64 min_size(int i) const {
        const EPart& e = parts[i]; if (e.isNew) return 8 * MB; Kind k = kind(e);
        if (k == NTFS_AWARE) return e.hasUsage ? std::min(e.origSize, ((e.used + std::max<u64>(128 * MB, e.used / 20)) + MB - 1) / MB * MB) : e.origSize;
        if (k == TABLE_ONLY) { u64 fsz = e.fsSize ? (e.fsSize + MB - 1) / MB * MB : (e.origFs == "vazio" ? 8 * MB : e.origSize); return std::min(fsz, e.origSize); } return e.origSize;
    }
    // ---------------------------------------------------------------- histórico
    void snap(const std::string& note) { hist.push_back(parts); histNote.push_back(note); }
    bool can_undo() const { return !hist.empty() || !initStyle.empty(); }
    std::string undo() { if (hist.empty()) { if (initStyle.empty()) return ""; std::string s = "Inicializar como " + initStyle; style = L.style; initStyle.clear(); return s; } parts = hist.back(); hist.pop_back(); std::string n = histNote.back(); histNote.pop_back(); return n; }
    void discard() { if (!hist.empty()) { parts = hist.front(); hist.clear(); histNote.clear(); } style = L.style; initStyle.clear(); }
    // ---------------------------------------------------------------- operações
    bool initialize(const std::string& st, std::string& why) {
        if (L.style != "RAW") { why = "O disco já tem tabela de partições."; return false; } if (st == "MBR" && disk.size > 2ull * 1024 * 1024 * 1024 * 1024) { why = "Disco com mais de 2 TiB: use GPT."; return false; } style = initStyle = st; return true;
    }
    bool resize(int i, u64 sz, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) { why = "Partição marcada para exclusão."; return false; } std::string w; Kind k = kind(e, &w); if (k == NO) { why = w; return false; }
        sz = sz / disk.sector * disk.sector; if (sz % MB && e.p.start % MB == 0) sz = (sz + MB / 2) / MB * MB;   // arredonda para MiB quando o início está alinhado
        u64 mn = min_size(i), mx = max_size(i); if (sz > mx && sz - mx < MB) sz = mx; if (sz < mn) { why = "Menor que o mínimo (" + fmt_size(mn) + (e.hasUsage ? ": dados já ocupados + folga" : "") + ")."; return false; } if (sz > mx) { why = "Maior que o espaço livre depois da partição (máximo " + fmt_size(mx) + ")."; return false; }
        if (sz == e.p.size) return true; if (k == TABLE_ONLY && sz < e.origSize && e.origFs != "vazio" && e.fsSize && sz < e.fsSize) { why = "Menor que o sistema de arquivos (" + fmt_size(e.fsSize) + ")."; return false; }
        snap("Redimensionar"); e.p.size = sz; return true;
    }
    bool create(u64 spanStart, u64 size, const std::string& fs, const std::string& label, char letter, std::string& why) {
        if (style == "RAW") { why = "Inicialize o disco (GPT ou MBR) primeiro."; return false; } bool found = false; FreeSpan sp{0, 0}; for (auto& f : free_spans()) if (f.start == spanStart) { sp = f; found = true; } if (!found) { why = "Espaço livre não encontrado."; return false; }
        if (!size || size > sp.size) size = sp.size; size = size / MB * MB; if (size < 8 * MB) { why = "O mínimo é 8 MB."; return false; }
        if (style == "MBR") { int n = 0; for (int i : live()) if (!parts[i].p.logical) n++; if (n >= 4) { why = "O MBR comporta só 4 partições primárias (use GPT)."; return false; } for (int i : live()) if (parts[i].p.logical) { why = "O disco tem partições lógicas (estendida): não dá para criar aqui."; return false; } }
        if (letter) { if (!valid_letter(letter)) { why = "Letra inválida (use D–Z)."; return false; } if (letter_taken(letter, -1)) { why = std::string("A letra ") + (char)toupper(letter) + ": já está em uso."; return false; } }
        snap("Criar"); EPart e; e.isNew = true; e.p.start = spanStart; e.p.size = size; e.p.fs = fs; e.p.label = label; e.p.name = "Basic data partition"; e.p.type_id = style == "GPT" ? GPT_BASIC : ""; e.p.type_name = fs.empty() ? "Dados" : fs; e.origFs = ""; e.fmtFs = fs; e.fmtLabel = label; e.wantLetter = (char)toupper(letter); e.format = !fs.empty(); parts.push_back(e); return true;
    }
    bool remove(int i, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) return true; if (e.p.logical) { why = "Partições lógicas não são excluídas aqui."; return false; } snap("Excluir"); if (e.isNew) parts.erase(parts.begin() + i); else e.deleted = true; return true;
    }
    bool format(int i, const std::string& fs, const std::string& label, std::string& why) {
        EPart& e = parts[i]; if (e.deleted) { why = "Partição marcada para exclusão."; return false; } if (fs.empty()) { why = "Escolha o sistema de arquivos."; return false; }
        snap("Formatar"); e.format = true; e.fmtFs = fs; e.fmtLabel = label; if (e.isNew) { e.p.fs = fs; e.p.label = label; e.p.type_name = fs; } return true;
    }
    bool letter_taken(char l, int except) const { l = (char)toupper(l); if (letter_in_use(l)) { for (size_t i = 0; i < parts.size(); i++) if ((int)i != except && !parts[i].deleted && toupper(parts[i].origLetter) == l && parts[i].wantLetter == parts[i].origLetter) return true; bool mine = except >= 0 && toupper(parts[except].origLetter) == l; if (!mine) return true; }
        for (size_t i = 0; i < parts.size(); i++) if ((int)i != except && !parts[i].deleted && toupper(parts[i].wantLetter) == l) return true; return false; }
    bool set_letter(int i, char l, std::string& why) {
        EPart& e = parts[i]; if (!valid_letter(l)) { why = "Letra inválida (use D–Z)."; return false; } if (letter_taken(l, i)) { why = std::string("A letra ") + (char)toupper(l) + ": já está em uso."; return false; }
        if (e.origLetter == 'C' || e.origLetter == 'c') { why = "C: não pode ser alterada."; return false; } snap("Letra"); e.wantLetter = (char)toupper(l); return true;
    }
    // ---------------------------------------------------------------- resultado
    bool table_changed() const { if (!initStyle.empty()) return true; for (auto& e : parts) if (e.isNew || e.deleted || e.resized()) return true; return false; }
    bool any_change() const { if (table_changed()) return true; for (auto& e : parts) if (e.format || e.relettered()) return true; return false; }
    std::vector<Partition> final_parts() const {
        std::vector<Partition> out; int idx = 1; for (int i : live()) { Partition q = parts[i].p; q.index = idx++; q.letter = 0; out.push_back(q); } return out;
    }
    std::string check() const {
        if (disk.boot || disk.system) return "Este é o disco do Windows. Por segurança o programa não altera as partições dele (use o Gerenciamento de Disco ou a mídia de instalação).";
        if (disk.readonly) return "Disco somente leitura.";
        if (style == "RAW" && !live().empty()) return "Disco sem tabela: inicialize-o primeiro."; if (style == "RAW" && any_change()) return "Disco sem tabela: inicialize-o antes de criar partições.";
        if (table_changed() && style == "MBR") { int n = 0; for (int i : live()) { if (parts[i].p.logical) return "O disco tem partições lógicas (estendida): este programa não regrava esse tipo de MBR — use o Gerenciamento de Disco."; n++; } if (n > 4) return "O MBR comporta no máximo 4 partições primárias."; }
        return "";
    }
    // tabela nova (para o plano de escrita)
    Plan plan(Device& d) const {
        if (!initStyle.empty() && table_changed() && final_parts().empty()) return plan_new_table(d, initStyle);
        auto fp = final_parts(); return style == "GPT" ? plan_write_gpt(d, fp, L.disk_guid) : plan_write_mbr(d, fp);
    }
    std::vector<std::string> describe() const {
        std::vector<std::string> v; if (!initStyle.empty()) v.push_back(tr_("Inicializar o disco como") + " " + initStyle);
        for (auto& e : parts) { std::string n = e.isNew ? "" : "#" + std::to_string(e.orig) + (e.origLetter ? std::string(" (") + e.origLetter + ":)" : "");
            if (e.deleted) v.push_back(tr_("Excluir partição") + " " + n + " · " + (e.origFs.empty() ? "?" : e.origFs) + " · " + fmt_size(e.origSize));
            else if (e.isNew) v.push_back(tr_("Criar partição") + " · " + fmt_size(e.p.size) + " · " + (e.fmtFs.empty() ? tr_("sem formatar") : e.fmtFs) + (e.fmtLabel.empty() ? "" : " “" + e.fmtLabel + "”") + (e.wantLetter ? std::string(" · ") + e.wantLetter + ":" : ""));
            else { if (e.resized()) v.push_back(tr_("Redimensionar partição") + " " + n + ": " + fmt_size(e.origSize) + " → " + fmt_size(e.p.size) + (kind(e) == NTFS_AWARE ? " (" + tr_("NTFS ajustado junto") + ")" : " (" + tr_("só a tabela") + ")"));
                if (e.format) v.push_back(tr_("Formatar partição") + " " + n + " " + tr_("como") + " " + e.fmtFs + (e.fmtLabel.empty() ? "" : " “" + e.fmtLabel + "”") + " — " + tr_("APAGA os dados"));
                if (e.relettered()) v.push_back(tr_("Mudar letra de") + " " + n + " " + tr_("para") + " " + e.wantLetter + ":"); } }
        return v;
    }
    static std::string tr_(const std::string& s) { return trfn ? trfn(s) : s; }
    static inline std::function<std::string(const std::string&)> trfn;
};

// ================================================================== aplicar (Windows)
#ifndef WHDR_NO_WIN_RESIZE
struct ShrinkInfo { int type; u64 flags; i64 sectors; };
static const DWORD FSCTL_SHRINK_ = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 132, METHOD_BUFFERED, FILE_SPECIAL_ACCESS);
static const DWORD FSCTL_EXTEND_ = CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 478, METHOD_BUFFERED, FILE_ANY_ACCESS);
static HANDLE open_volume_rw(const std::wstring& volname) {
    std::wstring n = volname; if (n.size() > 1 && n.back() == L'\\') n.pop_back(); return CreateFileW(n.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
}
static std::string werr(DWORD e) { return " (erro " + std::to_string(e) + ")"; }
static void shrink_ntfs(const DiskInfo& d, const EPart& e) {
    std::wstring vn = find_volume(d.number, e.origStart, 4000); if (vn.empty()) throw std::runtime_error("Não achei o volume NTFS da partição " + std::to_string(e.orig) + " para encolher (ele precisa estar montado).");
    HANDLE h = open_volume_rw(vn); if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("Não foi possível abrir o volume para encolher o NTFS" + werr(GetLastError())); DWORD r; ShrinkInfo si{1 /*prepare*/, 0, (i64)(e.p.size / d.sector)};
    if (!DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0)) { DWORD er = GetLastError(); CloseHandle(h); throw std::runtime_error("O Windows não conseguiu encolher o NTFS até " + fmt_size(e.p.size) + " (arquivos imóveis, como pagefile ou MFT, impedem)" + werr(er) + ". Escolha um tamanho maior. Nada foi alterado."); }
    si.type = 2; /*commit*/ if (!DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0)) { DWORD er = GetLastError(); si.type = 3; DeviceIoControl(h, FSCTL_SHRINK_, &si, sizeof si, 0, 0, &r, 0); CloseHandle(h); throw std::runtime_error("Falha ao confirmar o encolhimento do NTFS" + werr(er)); }
    CloseHandle(h);
}
static void extend_ntfs(const DiskInfo& d, const EPart& e) {
    std::wstring vn = find_volume(d.number, e.origStart, 12000); if (vn.empty()) throw std::runtime_error("O Windows não remontou o volume da partição " + std::to_string(e.orig) + " depois de aumentá-la (atualize a lista e use ‘Estender’ no Gerenciamento de Disco).");
    HANDLE h = open_volume_rw(vn); if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("Não foi possível abrir o volume para estender o NTFS" + werr(GetLastError())); DWORD r; i64 n = (i64)(e.p.size / d.sector); bool ok = DeviceIoControl(h, FSCTL_EXTEND_, &n, sizeof n, 0, 0, &r, 0);
    if (!ok) { n--; ok = DeviceIoControl(h, FSCTL_EXTEND_, &n, sizeof n, 0, 0, &r, 0); } DWORD er = GetLastError(); CloseHandle(h); if (!ok) throw std::runtime_error("A partição foi aumentada, mas o NTFS não estendeu" + werr(er) + ". Use ‘Estender volume’ no Gerenciamento de Disco.");
}
using Prog = std::function<void(int, const std::string&)>;
// Executa tudo; devolve o caminho do backup do setor zero/GPT. Lança erro com mensagem clara (o que já foi feito fica no texto).
static std::string apply(const Model& m, const Prog& prog, Control& ctl, std::vector<std::string>& notes) {
    std::string bad = m.check(); if (!bad.empty()) throw std::runtime_error(bad); if (!m.any_change()) throw std::runtime_error("Nada a aplicar.");
    Layout cur; std::string err; if (!read_disk_layout(m.disk, cur, err)) throw std::runtime_error(err);
    if (cur.parts.size() != m.L.parts.size() || cur.style != m.L.style) throw std::runtime_error("O disco mudou desde que foi lido. Atualize a lista e refaça as alterações.");
    for (size_t i = 0; i < cur.parts.size(); i++) if (cur.parts[i].start != m.L.parts[i].start || cur.parts[i].size != m.L.parts[i].size) throw std::runtime_error("O disco mudou desde que foi lido. Atualize a lista e refaça as alterações.");
    int total = 2; for (auto& e : m.parts) { if (e.resized()) total += 2; if (e.isNew) total += 3; else if (e.format) total += 2; if (e.relettered()) total++; if (e.deleted && e.origLetter) total++; } int done = 0; auto step = [&](const std::string& t) { prog(std::min(99, 100 * done / total), t); done++; };
    std::string backup;
    // 1) NTFS: encolher o sistema de arquivos ANTES de diminuir a partição
    for (auto& e : m.parts) if (e.resized() && e.p.size < e.origSize && m.kind(e) == NTFS_AWARE) { if (ctl.cancel) throw std::runtime_error("Cancelado antes de gravar — nada foi alterado."); step("Encolhendo o NTFS da partição " + std::to_string(e.orig)); shrink_ntfs(m.disk, e); }
    for (auto& e : m.parts) if (e.deleted && e.origLetter) { step(std::string("Desmontando ") + e.origLetter + ":"); dismount_letter(e.origLetter); }
    // 2) tabela
    if (m.table_changed()) { step("Gravando a tabela de partições (com backup)"); Device d; std::string er; if (!d.open(m.disk.path(), m.disk.sector, true, er)) throw std::runtime_error("Não foi possível abrir o disco para escrita: " + er); Plan pl = m.plan(d); backup = apply_plan(d, pl); notes.push_back("Backup da tabela: " + backup); Sleep(1500); }
    // 3) NTFS: estender depois de aumentar a partição
    for (auto& e : m.parts) if (e.resized() && e.p.size > e.origSize && m.kind(e) == NTFS_AWARE) { step("Estendendo o NTFS da partição " + std::to_string(e.orig)); extend_ntfs(m.disk, e); }
    for (auto& e : m.parts) if (e.resized() && m.kind(e) == TABLE_ONLY) notes.push_back("Partição " + std::to_string(e.orig) + ": só a tabela foi alterada" + (e.p.size > e.origSize ? " — estenda o sistema de arquivos no próprio sistema (ex.: resize2fs no Linux)." : "."));
    // 4) novas partições e formatações
    for (auto& e : m.parts) { if (e.deleted) continue;
        if (e.isNew && !e.format && !e.wantLetter) continue;
        if (e.isNew || e.format || e.relettered()) { if (ctl.cancel) { notes.push_back("Cancelado: as etapas restantes (formatar/letras) não foram feitas."); break; }
            std::wstring vn; char letter = e.origLetter;
            if (e.relettered() && letter && !e.isNew) { step(std::string("Mudando a letra ") + letter + ": → " + e.wantLetter + ":"); change_letter(letter, e.wantLetter); letter = e.wantLetter; }
            else if (!letter) { vn = find_volume(m.disk.number, e.isNew ? e.p.start : e.origStart); if (vn.empty()) { notes.push_back("O Windows não criou o volume da partição " + (e.isNew ? std::string("nova") : std::to_string(e.orig)) + ": formate/dê letra pela lista."); continue; } char l = e.wantLetter ? e.wantLetter : first_free_letter(); if (!l) throw std::runtime_error("Sem letras livres."); step(std::string("Atribuindo a letra ") + l + ":"); assign_letter(vn, l); letter = l; }
            if (e.format && !e.fmtFs.empty()) { step("Formatando " + std::string(1, letter) + ": como " + e.fmtFs); std::string lab = clean_label(e.fmtLabel); format_volume(std::wstring(1, (wchar_t)letter) + L":\\", e.fmtFs, lab, true, [&](int pct) { prog(std::min(99, (100 * done) / total), "Formatando " + std::string(1, letter) + ": " + std::to_string(pct) + "%"); }); } } }
    prog(100, "Concluído"); return backup;
}
#endif
}  // namespace pe
