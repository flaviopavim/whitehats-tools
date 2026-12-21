#pragma once
// Saúde de armazenamento: SMART (SATA) / log de saúde (NVMe), teste de velocidade, varredura de superfície (setores ruins)
// e resgate de disco com defeito (cópia em várias passadas com mapa). Tudo só LÊ do disco de origem.
#include "core.h"
#include "imaging.h"
#include <winioctl.h>
#include <ntddscsi.h>
#include <random>
#include <deque>
#include <cmath>

namespace hl {

// ------------------------------------------------------------------ leitor genérico (disco físico, arquivo ou função de teste)
struct Reader {
    std::function<long(u64 off, void* buf, u32 len)> fn; u64 size = 0; u32 sector = 512; std::string name; std::shared_ptr<void> keep;
    long read(u64 off, void* buf, u32 len) const { return fn(off, buf, len); }
};
struct AlignedBuf { void* p = nullptr; size_t n = 0; AlignedBuf(size_t sz) : n(sz) { p = VirtualAlloc(0, sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); } ~AlignedBuf() { if (p) VirtualFree(p, 0, MEM_RELEASE); } u8* data() { return (u8*)p; } };
struct HandleCloser { HANDLE h; ~HandleCloser() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); } };

static bool open_reader(const std::string& path, Reader& r, std::string& err) {
    std::wstring p = wide(path); bool dev = p.rfind(L"\\\\.\\", 0) == 0;
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, dev ? FILE_FLAG_NO_BUFFERING : FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (h == INVALID_HANDLE_VALUE) { err = GetLastError() == 5 ? "acesso negado (execute como Administrador)" : "não foi possível abrir " + path; return false; }
    if (dev) { GET_LENGTH_INFORMATION li; DWORD b; if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &li, sizeof li, &b, 0)) r.size = li.Length.QuadPart;
        DISK_GEOMETRY g; if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY, 0, 0, &g, sizeof g, &b, 0) && g.BytesPerSector) r.sector = g.BytesPerSector; }
    else { LARGE_INTEGER li; GetFileSizeEx(h, &li); r.size = li.QuadPart; }
    r.name = path; r.keep = std::shared_ptr<void>(new HandleCloser{h}, [](void* q) { delete (HandleCloser*)q; });
    r.fn = [h](u64 off, void* buf, u32 len) -> long { LARGE_INTEGER li; li.QuadPart = (LONGLONG)off; if (!SetFilePointerEx(h, li, 0, FILE_BEGIN)) return -1; DWORD got = 0; if (!ReadFile(h, buf, len, &got, 0)) return -1; return (long)got; };
    return true;
}
static double now_ms() { static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }(); LARGE_INTEGER c; QueryPerformanceCounter(&c); return 1000.0 * (double)c.QuadPart / (double)f.QuadPart; }

// ------------------------------------------------------------------ varredura de superfície
struct ScanResult {
    u64 size = 0, scanned = 0, okBlocks = 0, slowBlocks = 0, badBlocks = 0; std::vector<std::pair<u64, u64>> bad;   // faixas ruins (bytes: início, tamanho)
    std::vector<u8> map;            // 0 não lido, 1 ok, 2 lento, 3 ruim (por célula, para desenhar)
    double avgMBs = 0, minMBs = 1e18, maxMBs = 0, maxMs = 0; bool cancelled = false; u32 sector = 512;
};
static void add_bad(ScanResult& r, u64 start, u64 len) { if (!r.bad.empty() && r.bad.back().first + r.bad.back().second == start) r.bad.back().second += len; else r.bad.push_back({start, len}); }
static ScanResult scan_surface(const Reader& rd, Control& ctl, std::vector<u8>* liveMap = nullptr, u64 block = MB) {
    ScanResult r; r.size = rd.size; r.sector = rd.sector; const u64 total = rd.size; const size_t cells = 1200; r.map.assign(cells, 0); if (liveMap) liveMap->assign(cells, 0);
    AlignedBuf buf((size_t)block); double t0 = now_ms(), sumMs = 0; u64 n = 0; std::deque<double> hist; const u64 sec = std::max<u32>(rd.sector, 512);
    for (u64 pos = 0; pos < total; pos += block) {
        if (ctl.cancel) { r.cancelled = true; break; }
        u32 len = (u32)std::min<u64>(block, total - pos); len = (u32)(len / sec * sec); if (!len) break;
        double a = now_ms(); long got = rd.read(pos, buf.data(), len); double ms = now_ms() - a; u8 st = 1;
        if (got < (long)len) {   // erro: refina em pedaços de 64 KiB e depois por setor lógico (limitado)
            st = 3; const u32 piece = (u32)std::min<u64>(65536, len);
            for (u32 o = 0; o < len; o += piece) { u32 pl = std::min<u32>(piece, len - o); if (rd.read(pos + o, buf.data(), pl) >= (long)pl) continue;
                u32 step = (u32)std::max<u64>(4096, sec); bool any = false; for (u32 q = 0; q < pl; q += step) { u32 ql = std::min<u32>(step, pl - q); if (rd.read(pos + o + q, buf.data(), ql) < (long)ql) { add_bad(r, pos + o + q, ql); any = true; } }
                if (!any) add_bad(r, pos + o, pl); }
            r.badBlocks++;
        } else {
            double avg = n ? sumMs / n : 0; if (n > 16 && ms > std::max(200.0 * block / MB, 8 * avg)) { st = 2; r.slowBlocks++; } else r.okBlocks++;
            if (st == 1 || st == 2) { double mbs = (double)len / MB / std::max(ms, 0.001) * 1000.0; r.minMBs = std::min(r.minMBs, mbs); r.maxMBs = std::max(r.maxMBs, mbs); sumMs += ms; n++; }
        }
        r.maxMs = std::max(r.maxMs, ms); r.scanned = pos + len; size_t c = (size_t)((long double)pos * cells / total); if (c >= cells) c = cells - 1; if (st > r.map[c]) r.map[c] = st; if (liveMap && st > (*liveMap)[c]) (*liveMap)[c] = st;
        double el = std::max((now_ms() - t0) / 1000.0, 0.001); ctl.progress(r.scanned, total, "Lendo " + fmt_size(r.scanned) + " / " + fmt_size(total) + " · " + fmt_size((u64)(r.scanned / el)) + "/s · ruins: " + std::to_string(r.bad.size()) + " · lentos: " + std::to_string(r.slowBlocks));
    }
    double el = std::max((now_ms() - t0) / 1000.0, 0.001); r.avgMBs = (double)r.scanned / MB / el; if (r.minMBs > 1e17) r.minMBs = 0; return r;
}
static std::string scan_report(const ScanResult& r) {
    char b[400]; std::string s; snprintf(b, sizeof b, "Lido: %s de %s%s\r\nVelocidade média: %.1f MB/s (mín %.1f · máx %.1f)\r\nBlocos ok: %llu · lentos: %llu · com erro: %llu · maior latência: %.0f ms\r\n", fmt_size(r.scanned).c_str(), fmt_size(r.size).c_str(), r.cancelled ? " (cancelado)" : "", r.avgMBs, r.minMBs, r.maxMBs, (unsigned long long)r.okBlocks, (unsigned long long)r.slowBlocks, (unsigned long long)r.badBlocks, r.maxMs); s = b;
    u64 badBytes = 0; for (auto& x : r.bad) badBytes += x.second; snprintf(b, sizeof b, "Setores ilegíveis: %s em %zu faixa(s)\r\n", fmt_size(badBytes).c_str(), r.bad.size()); s += b;
    int k = 0; for (auto& x : r.bad) { if (++k > 40) { s += "…\r\n"; break; } snprintf(b, sizeof b, "  LBA %llu (byte %llu) · %s\r\n", (unsigned long long)(x.first / std::max<u32>(r.sector, 1)), (unsigned long long)x.first, fmt_size(x.second).c_str()); s += b; }
    return s;
}
// ------------------------------------------------------------------ velocidade
struct Bench { double seq[3] = {0, 0, 0}; double iops = 0, avgMs = 0, maxMs = 0; bool ok = false; };
static Bench benchmark(const Reader& rd, Control& ctl) {
    Bench b; const u64 blk = MB, span = std::min<u64>(128 * MB, rd.size / 4); if (span < 2 * MB) return b; AlignedBuf buf((size_t)blk); const u64 sec = std::max<u32>(rd.sector, 512);
    u64 pos3[3] = {0, (rd.size / 2) / MB * MB, (rd.size - span) / MB * MB};
    for (int i = 0; i < 3 && !ctl.cancel; i++) { double a = now_ms(); u64 got = 0; for (u64 o = 0; o + blk <= span; o += blk) { long g = rd.read(pos3[i] + o, buf.data(), (u32)blk); if (g < (long)blk) break; got += g; } double ms = std::max(now_ms() - a, 0.001); b.seq[i] = (double)got / MB / ms * 1000.0; ctl.progress(i + 1, 5, "Leitura sequencial " + std::to_string(i + 1) + "/3"); }
    std::mt19937_64 rng(12345); std::vector<double> lat; AlignedBuf small(4096); double t0 = now_ms();
    for (int i = 0; i < 400 && !ctl.cancel; i++) { u64 off = (rng() % (rd.size / 4096)) * 4096; off = off / sec * sec; double a = now_ms(); long g = rd.read(off, small.data(), 4096); double ms = now_ms() - a; if (g == 4096) lat.push_back(ms); b.maxMs = std::max(b.maxMs, ms); }
    double el = std::max(now_ms() - t0, 0.001); if (!lat.empty()) { double s = 0; for (double x : lat) s += x; b.avgMs = s / lat.size(); b.iops = lat.size() / el * 1000.0; } ctl.progress(5, 5, "Leitura aleatória"); b.ok = true; return b;
}
// ------------------------------------------------------------------ SMART / NVMe
struct SmartAttr { int id = 0, cur = 0, worst = 0, thresh = 0; u64 raw = 0; std::string name; };
struct Health { bool ok = false; std::string kind, verdict = "desconhecido"; int level = 0 /*0 ?,1 ok,2 atenção,3 ruim*/; std::vector<std::string> notes; std::vector<SmartAttr> attrs; std::string text; int tempC = -1; u64 hours = 0; int lifeLeft = -1; };
static const char* attr_name(int id) {
    switch (id) { case 1: return "Taxa de erros de leitura"; case 3: return "Tempo de rotação"; case 4: return "Ciclos de partida/parada"; case 5: return "Setores realocados"; case 7: return "Erros de posicionamento"; case 9: return "Horas ligado"; case 10: return "Falhas de rotação";
        case 12: return "Ciclos de energia"; case 170: return "Blocos reserva disponíveis"; case 171: return "Falhas de programação"; case 172: return "Falhas de apagamento"; case 173: return "Desgaste (apagamentos)"; case 174: return "Desligamentos inesperados";
        case 177: return "Nível de desgaste"; case 183: return "Erros de SATA"; case 184: return "Erros fim-a-fim"; case 187: return "Erros incorrigíveis"; case 188: return "Timeouts de comando"; case 190: return "Temperatura do ar"; case 191: return "Choques";
        case 192: return "Desligamentos inesperados"; case 193: return "Ciclos de estacionar cabeça"; case 194: return "Temperatura"; case 195: return "Erros corrigidos por ECC"; case 196: return "Eventos de realocação"; case 197: return "Setores pendentes (instáveis)";
        case 198: return "Setores incorrigíveis offline"; case 199: return "Erros CRC de cabo/interface"; case 200: return "Erros de gravação"; case 202: return "Vida restante (% usado)"; case 231: return "Vida restante do SSD"; case 233: return "Desgaste da mídia"; case 241: return "Total gravado (LBAs)"; case 242: return "Total lido (LBAs)"; }
    return "Atributo"; }
static HANDLE open_phys(int n, DWORD access) { std::wstring p = L"\\\\.\\PhysicalDrive" + std::to_wstring(n); return CreateFileW(p.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); }
struct AtaBuf { ATA_PASS_THROUGH_EX ap; u8 data[512]; };
static bool ata_smart(HANDLE h, u8 feature, u8* out512) {
    AtaBuf b{}; b.ap.Length = sizeof(ATA_PASS_THROUGH_EX); b.ap.AtaFlags = ATA_FLAGS_DATA_IN | ATA_FLAGS_DRDY_REQUIRED; b.ap.DataTransferLength = 512; b.ap.TimeOutValue = 5; b.ap.DataBufferOffset = offsetof(AtaBuf, data);
    b.ap.CurrentTaskFile[0] = feature; b.ap.CurrentTaskFile[1] = 1; b.ap.CurrentTaskFile[2] = 1; b.ap.CurrentTaskFile[3] = 0x4F; b.ap.CurrentTaskFile[4] = 0xC2; b.ap.CurrentTaskFile[5] = 0xA0; b.ap.CurrentTaskFile[6] = 0xB0;
    DWORD r = 0; if (!DeviceIoControl(h, IOCTL_ATA_PASS_THROUGH, &b, sizeof b, &b, sizeof b, &r, 0)) return false; memcpy(out512, b.data, 512); return true;
}
static void parse_smart(const u8* v, const u8* t, Health& H) {
    for (int i = 0; i < 30; i++) { const u8* a = v + 2 + i * 12; if (!a[0]) continue; SmartAttr s; s.id = a[0]; s.cur = a[3]; s.worst = a[4]; for (int k = 5; k >= 0; k--) s.raw = (s.raw << 8) | a[5 + k]; s.name = attr_name(s.id);
        if (t) for (int j = 0; j < 30; j++) if (t[2 + j * 12] == a[0]) s.thresh = t[2 + j * 12 + 1]; H.attrs.push_back(s); }
}
static void judge_smart(Health& H) {
    int lvl = 1; auto note = [&](int l, const std::string& m) { H.notes.push_back(m); lvl = std::max(lvl, l); };
    for (auto& a : H.attrs) {
        if (a.thresh && a.cur && a.cur <= a.thresh && a.id != 194) note(3, std::string(a.name) + ": valor " + std::to_string(a.cur) + " abaixo do limite " + std::to_string(a.thresh) + " (falha SMART)");
        u64 raw16 = a.raw & 0xFFFF; if (a.id == 5 && a.raw > 0) note(a.raw > 50 ? 3 : 2, "Setores realocados: " + std::to_string(a.raw));
        if ((a.id == 197 || a.id == 198) && a.raw > 0) note(3, a.name + ": " + std::to_string(a.raw) + " (setores instáveis — faça backup agora)");
        if ((a.id == 187 || a.id == 196) && a.raw > 0) note(2, a.name + ": " + std::to_string(a.raw));
        if (a.id == 199 && a.raw > 0) note(2, "Erros CRC de interface: " + std::to_string(a.raw) + " (troque o cabo/porta)");
        if (a.id == 194 || a.id == 190) { H.tempC = (int)(a.raw & 0xFF); if (H.tempC >= 60) note(3, "Temperatura alta: " + std::to_string(H.tempC) + " °C"); else if (H.tempC >= 50) note(2, "Temperatura elevada: " + std::to_string(H.tempC) + " °C"); }
        if (a.id == 9) H.hours = a.raw & 0xFFFFFFFF; (void)raw16;
        if ((a.id == 231 || a.id == 233 || a.id == 177 || a.id == 202) && a.cur) { int left = a.id == 202 ? 100 - a.cur : a.cur; H.lifeLeft = left; if (left <= 10) note(3, "Vida restante do SSD: " + std::to_string(left) + "%"); else if (left <= 30) note(2, "Vida restante do SSD: " + std::to_string(left) + "%"); }
    }
    H.level = lvl; H.verdict = lvl == 1 ? "BOM" : lvl == 2 ? "ATENÇÃO" : "RUIM — faça backup agora"; if (H.notes.empty()) H.notes.push_back("Nenhum indicador de problema nos atributos SMART lidos.");
}
// NVMe: log de saúde (página 0x02) via IOCTL_STORAGE_QUERY_PROPERTY
struct NvmeProt { DWORD ProtocolType, DataType, RequestValue, RequestSubValue, DataOffset, DataLength, FixedReturn, SubValue2, SubValue3, SubValue4; };
static bool nvme_health(HANDLE h, u8* out512) {
    struct Q { DWORD PropertyId, QueryType; NvmeProt p; u8 data[512]; } q{}; q.PropertyId = 50 /*StorageDeviceProtocolSpecificProperty*/; q.QueryType = 0; q.p.ProtocolType = 3 /*Nvme*/; q.p.DataType = 2 /*LogPage*/; q.p.RequestValue = 2 /*Health*/; q.p.RequestSubValue = 0xFFFFFFFF;
    q.p.DataOffset = sizeof(NvmeProt); q.p.DataLength = 512; std::vector<u8> buf(sizeof(Q) + 64, 0); memcpy(buf.data(), &q, sizeof(Q)); DWORD r = 0;
    if (!DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, buf.data(), (DWORD)sizeof(Q), buf.data(), (DWORD)buf.size(), &r, 0)) return false;
    // saída: STORAGE_PROTOCOL_DATA_DESCRIPTOR { Version, Size, NvmeProt } e depois os dados em 8 + DataOffset
    const NvmeProt* pd = (const NvmeProt*)(buf.data() + 8); size_t off = 8 + pd->DataOffset; if (off + 512 > buf.size()) return false; memcpy(out512, buf.data() + off, 512); return true;
}
static u64 le128(const u8* p) { u64 v = 0; for (int i = 7; i >= 0; i--) v = (v << 8) | p[i]; return v; }
static Health read_health(int disk, const std::string& bus) {
    Health H; HANDLE h = open_phys(disk, GENERIC_READ | GENERIC_WRITE); if (h == INVALID_HANDLE_VALUE) h = open_phys(disk, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE) { H.text = "Não foi possível abrir o disco (execute como Administrador)."; return H; } HandleCloser hc{h}; u8 b[512];
    if (bus == "NVMe" && nvme_health(h, b)) {
        H.ok = true; H.kind = "NVMe"; int cw = b[0]; int temp = (b[1] | (b[2] << 8)) - 273; int spare = b[3], thr = b[4], used = b[5]; u64 mediaErr = le128(b + 160), poh = le128(b + 128 - 16), unsafe = le128(b + 144 - 16), cycles = le128(b + 112 - 16), wr = le128(b + 48), rdu = le128(b + 32);
        // offsets NVMe: 96 power cycles, 112 power-on hours, 128 unsafe shutdowns, 144 media errors, 160 error log entries
        cycles = le128(b + 96); poh = le128(b + 112); unsafe = le128(b + 128); mediaErr = le128(b + 144); u64 errLog = le128(b + 160);
        H.tempC = temp; H.hours = poh; H.lifeLeft = 100 - used; int lvl = 1; auto note = [&](int l, const std::string& m) { H.notes.push_back(m); lvl = std::max(lvl, l); };
        if (cw & 1) note(3, "Aviso crítico: capacidade reserva abaixo do limite"); if (cw & 2) note(3, "Aviso crítico: temperatura fora do limite"); if (cw & 4) note(3, "Aviso crítico: confiabilidade degradada"); if (cw & 8) note(3, "Aviso crítico: mídia em somente leitura"); if (cw & 0x10) note(2, "Aviso crítico: memória volátil de backup falhou");
        if (used >= 90) note(3, "Desgaste usado: " + std::to_string(used) + "%"); else if (used >= 70) note(2, "Desgaste usado: " + std::to_string(used) + "%"); if (spare < thr || spare < 10) note(3, "Reserva disponível baixa: " + std::to_string(spare) + "%");
        if (mediaErr > 0) note(2, "Erros de integridade de mídia: " + std::to_string(mediaErr)); if (temp >= 70) note(3, "Temperatura alta: " + std::to_string(temp) + " °C"); else if (temp >= 60) note(2, "Temperatura elevada: " + std::to_string(temp) + " °C");
        if (H.notes.empty()) H.notes.push_back("Nenhum indicador de problema no log de saúde NVMe."); H.level = lvl; H.verdict = lvl == 1 ? "BOM" : lvl == 2 ? "ATENÇÃO" : "RUIM — faça backup agora";
        char t[700]; snprintf(t, sizeof t, "Temperatura: %d °C\r\nDesgaste usado: %d%% (vida restante %d%%)\r\nReserva disponível: %d%% (limite %d%%)\r\nHoras ligado: %llu\r\nCiclos de energia: %llu · desligamentos inesperados: %llu\r\nErros de mídia: %llu · entradas no log de erros: %llu\r\nDados lidos: %s · gravados: %s\r\n", temp, used, 100 - used, spare, thr, (unsigned long long)poh, (unsigned long long)cycles, (unsigned long long)unsafe, (unsigned long long)mediaErr, (unsigned long long)errLog, fmt_size(rdu * 512000).c_str(), fmt_size(wr * 512000).c_str()); H.text = t; return H;
    }
    u8 v[512], t[512]; if (ata_smart(h, 0xD0, v)) {
        H.ok = true; H.kind = "SATA/ATA"; bool th = ata_smart(h, 0xD1, t); parse_smart(v, th ? t : nullptr, H); judge_smart(H); char l[200]; for (auto& a : H.attrs) { snprintf(l, sizeof l, "%3d  %-34s atual %3d  pior %3d  limite %3d  bruto %llu\r\n", a.id, a.name.c_str(), a.cur, a.worst, a.thresh, (unsigned long long)a.raw); H.text += l; } return H;
    }
    STORAGE_PREDICT_FAILURE pf{}; DWORD r = 0; if (DeviceIoControl(h, IOCTL_STORAGE_PREDICT_FAILURE, 0, 0, &pf, sizeof pf, &r, 0)) { H.ok = true; H.kind = "ATA (status geral)"; H.level = pf.PredictFailure ? 3 : 1; H.verdict = pf.PredictFailure ? "RUIM — o disco prevê falha" : "BOM (o disco não prevê falha)"; H.notes.push_back(pf.PredictFailure ? "O próprio disco sinalizou falha iminente (SMART)." : "Sem previsão de falha informada pelo disco. Atributos detalhados não estão disponíveis neste dispositivo."); return H; }
    H.text = "Este dispositivo não expõe SMART/saúde ao Windows (comum em pendrives, cartões SD e muitos adaptadores USB). Use a varredura de superfície e o teste de velocidade para avaliar."; return H;
}
// ------------------------------------------------------------------ resgate de disco com defeito (várias passadas + mapa)
struct Run { u64 start, len; char st; };
struct RunMap {
    std::vector<Run> v;
    void init(u64 total) { v.clear(); if (total) v.push_back({0, total, '?'}); }
    void set(u64 s, u64 l, char st) {
        if (!l) return; std::vector<Run> o; u64 e = s + l; for (auto& r : v) { u64 re = r.start + r.len; if (re <= s || r.start >= e) { o.push_back(r); continue; } if (r.start < s) o.push_back({r.start, s - r.start, r.st}); if (re > e) o.push_back({e, re - e, r.st}); }
        o.push_back({s, l, st}); std::sort(o.begin(), o.end(), [](const Run& a, const Run& b) { return a.start < b.start; }); v.clear(); for (auto& r : o) { if (!v.empty() && v.back().st == r.st && v.back().start + v.back().len == r.start) v.back().len += r.len; else v.push_back(r); }
    }
    u64 sum(char st) const { u64 s = 0; for (auto& r : v) if (r.st == st) s += r.len; return s; }
    void save(const std::wstring& path) const { FILE* f = _wfopen(path.c_str(), L"w"); if (!f) return; fprintf(f, "# WhiteHats rescue map (? nao tentado, * falhou em bloco grande, & falhou em bloco medio, - setor ilegivel, + ok)\n"); for (auto& r : v) fprintf(f, "0x%llX 0x%llX %c\n", (unsigned long long)r.start, (unsigned long long)r.len, r.st); fclose(f); }
    bool load(const std::wstring& path, u64 total) { FILE* f = _wfopen(path.c_str(), L"r"); if (!f) return false; std::vector<Run> t; char line[200]; while (fgets(line, sizeof line, f)) { if (line[0] == '#') continue; unsigned long long a, b; char c; if (sscanf(line, "%llx %llx %c", &a, &b, &c) == 3) t.push_back({a, b, c}); } fclose(f); u64 sum = 0; for (auto& r : t) sum += r.len; if (sum != total) return false; v = t; return true; }
};
struct RescueResult { u64 total = 0, done = 0, bad = 0; bool cancelled = false; std::vector<std::pair<u64, u64>> badRanges; };
static RescueResult rescue_image(const Reader& rd, const std::wstring& img, const std::wstring& mapFile, Control& ctl, u32 retries = 2) {
    RescueResult R; R.total = rd.size; RunMap M; if (!M.load(mapFile, rd.size) || GetFileAttributesW(img.c_str()) == INVALID_FILE_ATTRIBUTES) M.init(rd.size);
    HANDLE hf = CreateFileW(img.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (hf == INVALID_HANDLE_VALUE) throw std::runtime_error("não foi possível criar a imagem");
    HandleCloser hc{hf}; { LARGE_INTEGER sz; sz.QuadPart = (LONGLONG)rd.size; SetFilePointerEx(hf, sz, 0, FILE_BEGIN); SetEndOfFile(hf); }
    const u64 sec = std::max<u32>(rd.sector, 512); const u64 BIG = MB, MID = 64 * 1024; AlignedBuf buf((size_t)BIG); DWORD lastSave = GetTickCount(); double t0 = now_ms();
    auto put = [&](u64 off, u32 len) { LARGE_INTEGER li; li.QuadPart = (LONGLONG)off; SetFilePointerEx(hf, li, 0, FILE_BEGIN); DWORD w; WriteFile(hf, buf.data(), len, &w, 0); };
    auto report = [&](const char* pass) { R.done = M.sum('+'); double el = std::max((now_ms() - t0) / 1000.0, 0.001); ctl.progress(R.done + M.sum('-'), rd.size, std::string(pass) + " · recuperado " + fmt_size(R.done) + " · ilegível " + fmt_size(M.sum('-')) + " · pendente " + fmt_size(M.sum('?') + M.sum('*') + M.sum('&')) + " · " + fmt_size((u64)(R.done / el)) + "/s");
        if (GetTickCount() - lastSave > 20000) { M.save(mapFile); lastSave = GetTickCount(); } };
    auto tryRange = [&](u64 off, u64 len) -> bool { u32 l = (u32)(len / sec * sec); if (!l) l = (u32)sec; long g = rd.read(off, buf.data(), l); if (g >= (long)l) { put(off, l); return true; } return false; };
    // passada 1: blocos grandes; na 1ª varredura pula a área em volta de erros e volta nela na 2ª
    for (int sweep = 0; sweep < 2 && !ctl.cancel; sweep++) {
        u64 pos = 0; int fails = 0;
        while (pos < rd.size && !ctl.cancel) {
            const Run* cur = nullptr; for (auto& r : M.v) if (pos >= r.start && pos < r.start + r.len) { cur = &r; break; } if (!cur) break;
            if (cur->st != '?') { pos = cur->start + cur->len; continue; }
            u64 end = cur->start + cur->len; u64 len = std::min<u64>(BIG, end - pos); if (len > sec) len = len / sec * sec;
            if (tryRange(pos, len)) { M.set(pos, len, '+'); fails = 0; pos += len; }
            else { M.set(pos, len, '*'); fails++; pos += len; if (sweep == 0 && fails >= 2) { pos += 8 * BIG; fails = 0; } }
            report(sweep ? "Passada 1b" : "Passada 1");
        }
        bool any = false; for (auto& r : M.v) if (r.st == '?') any = true; if (!any) break;
    }
    // passada 2: blocos médios nas áreas que falharam
    for (size_t round = 0; round < 1 && !ctl.cancel; round++) { std::vector<Run> todo; for (auto& r : M.v) if (r.st == '*') todo.push_back(r);
        for (auto& r : todo) for (u64 pos = r.start; pos < r.start + r.len && !ctl.cancel; pos += MID) { u64 len = std::min<u64>(MID, r.start + r.len - pos); if (tryRange(pos, len)) M.set(pos, len, '+'); else M.set(pos, len, '&'); report("Passada 2 (blocos de 64 KiB)"); } }
    // passada 3: setor a setor com novas tentativas
    { std::vector<Run> todo; for (auto& r : M.v) if (r.st == '&') todo.push_back(r);
        for (auto& r : todo) for (u64 pos = r.start; pos < r.start + r.len && !ctl.cancel; pos += sec) { u64 len = std::min<u64>(sec, r.start + r.len - pos); bool ok = false; for (u32 a = 0; a <= retries && !ok && !ctl.cancel; a++) ok = tryRange(pos, len); M.set(pos, len, ok ? '+' : '-'); report("Passada 3 (setor a setor)"); } }
    M.save(mapFile); R.done = M.sum('+'); R.bad = M.sum('-'); R.cancelled = ctl.cancel; for (auto& r : M.v) if (r.st == '-') R.badRanges.push_back({r.start, r.len}); return R;
}
}  // namespace hl
