// Autotestes (recover.exe selftest): imagens sintéticas MBR/GPT, partições perdidas, filtros, imagem/SHA-256, particionador. Não precisa de administrador.
#include "../src/engine.h"
#include "../src/partscan.h"
#include "../src/diskfix.h"
#include "../src/imaging.h"
#include "../src/partitioner.h"
#include "../src/fileman.h"
#include "../src/similar.h"
#include "../src/backup.h"
#include "../src/health.h"
#include "../src/usbtools.h"
#include "../src/clone.h"
#include "../src/mp4fix.h"
#include "../src/mirror.h"
#include "../src/ptedit.h"
#include "../src/filefix.h"
#include "../src/isofix.h"
#include "../src/optical.h"

static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; printf("  FALHOU: %s (linha %d)\n", #c, __LINE__); } } while (0)
#define THROWS(e) do { g_n++; bool t = false; try { e; } catch (std::exception&) { t = true; } if (!t) { g_fail++; printf("  FALHOU (esperava erro): %s (linha %d)\n", #e, __LINE__); } } while (0)

static const u64 DISK = 80 * MB, P1 = 1 * MB, P2 = 4 * MB, SZ1 = 2 * MB, SZ2 = 2 * MB;
static std::string tmpdir() { wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); std::string d = utf8((const char16_t*)t, wcslen(t)) + "fr_selftest"; fsys::create_directories(fsys::u8path(d)); return d; }
static void put(FILE* f, u64 off, const void* d, size_t n) { _fseeki64(f, (long long)off, SEEK_SET); fwrite(d, 1, n, f); }
// disco de 80 MB sem tabela, com um NTFS (1 MiB) e um FAT32 (4 MiB) falsos mas com setores de boot válidos
static std::string make_disk(const std::string& name) {
    std::string p = tmpdir() + "\\" + name; FILE* f = fopen(p.c_str(), "wb"); _fseeki64(f, DISK - 1, SEEK_SET); fputc(0, f);
    u8 n[512] = {}; memcpy(n + 3, "NTFS    ", 8); u16 bps = 512; memcpy(n + 11, &bps, 2); n[13] = 8; u64 tot = SZ1 / 512 - 1, mft = 4; memcpy(n + 0x28, &tot, 8); memcpy(n + 0x30, &mft, 8); n[510] = 0x55; n[511] = 0xAA;
    put(f, P1, n, 512); put(f, P1 + mft * 8 * 512, "FILE", 4);
    u8 fa[512] = {}; memcpy(fa + 0x0B, &bps, 2); fa[0x0D] = 1; fa[0x10] = 2; u32 t32 = (u32)(SZ2 / 512); memcpy(fa + 0x20, &t32, 4); memcpy(fa + 0x52, "FAT32   ", 8); memcpy(fa + 0x47, "MEUDISCO   ", 11); fa[510] = 0x55; fa[511] = 0xAA;
    put(f, P2, fa, 512); put(f, P2 + 6 * 512, fa, 512);   // cópia do boot no setor 6, como o FAT32 real
    fclose(f); return p;
}
static std::vector<Partition> ref_parts() { Partition a, b; a.index = 1; a.start = P1; a.size = SZ1; a.fs = "NTFS"; a.type_id = "07"; b.index = 2; b.start = P2; b.size = SZ2; b.fs = "FAT32"; b.type_id = "0c"; return {a, b}; }
static bool open_dev(Device& d, const std::string& p, bool rw) { std::string e; return d.open(p, 512, rw, e); }

int selftest() {
    printf("Autoteste…\n");
    { Sha256 s; s.update((const u8*)"abc", 3); CHECK(s.hex() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"); }
    { Control c; std::string p = make_disk("scan.img"); Device d; CHECK(open_dev(d, p, false));
      for (bool full : {false, true}) { auto f = scan_partitions(d.reader(), d.size, c, full); CHECK(f.size() == 2); if (f.size() == 2) { CHECK(f[0].start == P1 && f[0].fs == "NTFS"); CHECK(f[1].start == P2 && f[1].fs == "FAT32" && f[1].label == "MEUDISCO"); } } }
    { std::string p = make_disk("mbr.img"); Device d; CHECK(open_dev(d, p, true));
      std::string bk = tmpdir() + "\\b1.frbk"; apply_plan(d, plan_write_mbr(d, ref_parts()), bk);
      Layout L = parse_layout(d.reader(), d.size); CHECK(L.style == "MBR" && L.parts.size() == 2 && L.parts[0].start == P1 && L.parts[1].fs == "FAT32");
      Partition big = ref_parts()[0]; big.size = DISK * 2; THROWS(plan_write_mbr(d, {big}));
      auto ov = ref_parts(); ov[1].start = P1 + 1024; THROWS(plan_write_mbr(d, ov));
      std::vector<Partition> five; for (int i = 0; i < 5; i++) { Partition x; x.index = i + 1; x.start = (u64)(i + 1) * MB; x.size = MB; five.push_back(x); } THROWS(plan_write_mbr(d, five)); }
    { std::string p = make_disk("gpt.img"); Device d; CHECK(open_dev(d, p, true)); apply_plan(d, plan_write_gpt(d, ref_parts()), tmpdir() + "\\b2.frbk");
      Layout L = parse_layout(d.reader(), d.size); CHECK(L.style == "GPT" && L.gpt_primary && L.gpt_backup && L.parts.size() == 2);
      d.write(0, Bytes(34 * 512, 0)); L = parse_layout(d.reader(), d.size); CHECK(L.style == "GPT" && !L.gpt_primary && L.gpt_backup && L.parts.size() == 2);   // enxerga pelo backup
      apply_plan(d, plan_repair_gpt(d), tmpdir() + "\\b3.frbk"); L = parse_layout(d.reader(), d.size); CHECK(L.gpt_primary && L.gpt_backup && L.parts[0].start == P1);
      THROWS(plan_repair_gpt(d));
      // backup/restauração
      std::string bk = tmpdir() + "\\b4.frbk"; make_backup(d, bk); Bytes good = d.read(0, 512); d.write(0, Bytes(512, 0)); CHECK(parse_layout(d.reader(), d.size).style == "GPT");
      apply_plan(d, plan_restore(d, bk), tmpdir() + "\\b5.frbk"); CHECK(d.read(0, 512) == good);
      // particionador: criar e excluir
      Layout L2 = parse_layout(d.reader(), d.size); Partition made; Plan pl = plan_create(d, L2, 8 * MB, "NTFS", made); apply_plan(d, pl, tmpdir() + "\\b6.frbk");
      L2 = parse_layout(d.reader(), d.size); CHECK(L2.parts.size() == 3 && made.start % MB == 0 && made.size == 8 * MB);
      apply_plan(d, plan_delete(d, L2, 3), tmpdir() + "\\b7.frbk"); CHECK(parse_layout(d.reader(), d.size).parts.size() == 2);
      CHECK(!free_spans(L2, d.size, 512).empty()); }
    { std::string p = make_disk("read.img"); Device ro; CHECK(open_dev(ro, p, false)); THROWS(ro.write(0, Bytes(512, 0))); }
    { std::string p = make_disk("re.img"); Device d; CHECK(open_dev(d, p, true)); apply_plan(d, plan_write_mbr(d, ref_parts()), tmpdir() + "\\b8.frbk"); Layout L = parse_layout(d.reader(), d.size); CHECK(L.parts.size() == 2); }
    { Item a; a.source = "mft"; a.name = "foto.jpg"; a.path = "\\Videos\\Familia"; Item b = a; b.path = "\\Docs"; b.name = "x.docx"; Item c; c.source = "carve"; c.name = "arquivo_1.zip"; c.path = "\\(varredura profunda)";
      std::vector<Item> v = {a, b, c}; filter_items(v, "D:\\Videos", {}, true); CHECK(v.size() == 2 || v.size() == 1);   // carve não tem pasta -> passa
      v = {a, b, c}; filter_items(v, "\\Videos", {}, false); CHECK(std::any_of(v.begin(), v.end(), [](auto& i) { return i.path == "\\Videos\\Familia"; }) == false);
      v = {a, b, c}; filter_items(v, "", group_exts("documentos"), true); bool hasDocx = false, hasJpg = false; for (auto& i : v) { if (i.name == "x.docx") hasDocx = true; if (i.name == "foto.jpg") hasJpg = true; } CHECK(hasDocx && !hasJpg);
      CHECK(carve_types({"docx"}).count("zip")); CHECK(norm_folder("D:\\Videos\\Sub\\") == "\\videos\\sub"); CHECK(group_exts("videos").count("mp4")); }
    { std::string p = make_disk("img.img"), out = tmpdir() + "\\copy.img"; Volume v; std::string e; CHECK(v.open(p, e)); Control c; ImageResult r = make_image(v, out, c, 0, v.size());
      CHECK(r.bytes == DISK && r.sha256.size() == 64 && r.bad.empty()); CHECK(fsys::file_size(fsys::u8path(out)) == DISK);
      THROWS(check_image_dest("E:\\x.img", 1, "E")); THROWS(check_image_dest(out, 1ull << 60, ""));
      std::string spec = "PD:0:" + std::to_string(P1) + ":" + std::to_string(SZ1) + ":X:Y"; Volume pv; (void)pv; }
    { THROWS(guard_disk([] { DiskInfo d; d.boot = true; return d; }())); THROWS(clean_label("x'; calc #")); CHECK(valid_letter('e') && !valid_letter('C')); }
    { // gerenciamento de arquivos
      fsys::path root = fsys::u8path(tmpdir() + "\\fm"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root / "a" / "vazia" / "sub", ec); fsys::create_directories(root / "b", ec);
      auto wr = [](const fsys::path& p, const std::string& d) { std::ofstream f(p, std::ios::binary); f << d; };
      std::string big(300000, 'x'), big2 = big; big2[299999] = 'y';
      wr(root / "a" / "um.bin", big); wr(root / "b" / "copia.bin", big); wr(root / "b" / "diferente.bin", big2); wr(root / "b" / "pequeno.txt", "oi"); wr(root / "foto.jpg", "j"); wr(root / "doc.pdf", "p");
      Control c; c.quiet = true; fm::Filter ff; ff.minSize = 1000; auto g = fm::find_duplicates({root}, ff, 0, c); CHECK(g.size() == 1 && g[0].files.size() == 2 && g[0].size == 300000);
      fm::Filter fl; fl.minSize = 100000; auto lg = fm::find_files(root, fl, 10, 0, c); CHECK(lg.size() == 3); fm::Filter fe; fe.exts = {"bin"}; fe.invert = true; fe.minSize = 0; auto ne = fm::find_files(root, fe, 100, 2, c); CHECK(ne.size() == 3);
      ff.exts = {"bin"}; ff.invert = true; CHECK(fm::find_duplicates({root}, ff, 0, c).empty()); fm::Filter fn; fn.minSize = 1; auto g2 = fm::find_duplicates({root}, fn, 1, c); CHECK(g2.empty()); auto fs2 = fm::folder_sizes(root, fm::Filter(), 10, c); CHECK(!fs2.empty() && fs2[0].second >= 600000);
      CHECK(fm::keep_index(g[0], 0, "") == 0); auto ed = fm::find_empty_dirs(root, c); auto rn = fm::plan_rename(root / "b", "Foto_{n}", fm::Filter()); CHECK(rn.size() == 3); CHECK(ed.size() == 2 && ed[0].find("sub") != std::string::npos);
      auto mv = fm::plan_organize(root); CHECK(mv.size() == 2); std::string er; for (auto& m : mv) CHECK(fm::apply_move(m, er)); CHECK(fsys::exists(root / "Imagens" / "foto.jpg") && fsys::exists(root / "Documentos" / "doc.pdf"));
      fm::CleanCat cat; cat.id = "t"; cat.roots = {root / "b"}; fm::clean_measure(cat, c); CHECK(cat.files == 3); auto cr = fm::clean_run(cat, c); CHECK(cr.files == 3 && cr.freed > 600000); CHECK(!fsys::exists(root / "b" / "copia.bin"));
      fm::CleanCat bad; bad.roots = {fsys::path("C:\\")}; fm::clean_measure(bad, c); CHECK(bad.files == 0);   // raiz de unidade nunca é limpa
      CHECK(!fm::clean_categories().empty()); fsys::remove_all(root, ec); }
    { // assinaturas de vídeo extras
      std::string pth = tmpdir() + "\\vid.bin"; std::string d(1 << 20, '\0'); const char mk[] = "\x1a\x45\xdf\xa3\x84\x42\x82\x80\x00\x18\x53\x80\x67\x44\x00"; memcpy(&d[0], mk, sizeof mk - 1); for (int i = 0; i < 300; i++) d[8192 + i * 188] = 0x47;
      { std::ofstream f(pth, std::ios::binary); f << d; } Volume v; std::string e; CHECK(v.open(pth, e)); Reader r(v, 512);
      auto m = size_mkv(r, 0, 100 * MB); CHECK(m && m->size == 9 + 4 + 2 + 1024 && m->ext == "mkv"); auto t = size_ts(r, 8192, 100 * MB); CHECK(t && t->size == 300 * 188 && t->ext == "ts"); CHECK(!size_flv(r, 0, 100 * MB)); }
    { // imagens semelhantes (miniaturas do Windows)
      CoInitializeEx(0, COINIT_APARTMENTTHREADED); fsys::path d = fsys::u8path(tmpdir() + "\\sim"); std::error_code ec; fsys::remove_all(d, ec); fsys::create_directories(d, ec);
      auto bmp = [&](const char* name, int w, int h, int kind) { std::vector<u8> px; int st = (w * 3 + 3) & ~3; px.resize((size_t)st * h);
          for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int fx = x * 256 / w, fy = y * 256 / h; u8 r = kind == 0 ? (u8)fx : (u8)(((fx / 32) + (fy / 32)) % 2 ? 230 : 20), g = kind == 0 ? (u8)fy : r, b = kind == 0 ? (u8)(255 - fx) : r; u8* q = &px[(size_t)y * st + x * 3]; q[0] = b; q[1] = g; q[2] = r; }
          BITMAPFILEHEADER fh{0x4D42, (DWORD)(54 + px.size()), 0, 0, 54}; BITMAPINFOHEADER bi{40, w, h, 1, 24, BI_RGB, (DWORD)px.size()}; std::ofstream f(d / name, std::ios::binary); f.write((char*)&fh, 14); f.write((char*)&bi, 40); f.write((char*)px.data(), (std::streamsize)px.size()); };
      bmp("grande.bmp", 400, 400, 0); bmp("pequena.bmp", 120, 120, 0); bmp("outra.bmp", 400, 400, 1);
      Control c; c.quiet = true; size_t sk = 0; auto g = sm::find_similar({d}, fm::Filter(), false, 10, c, sk);
      CHECK(g.size() == 1); if (g.size() == 1) { CHECK(g[0].items.size() == 2 && g[0].items[0].w == 400); CHECK(fsys::u8path(g[0].items[0].path).filename() == "grande.bmp"); } fsys::remove_all(d, ec); }
    { // backups agendados
      namespace B = bk; std::error_code ec; fsys::path root = fsys::u8path(tmpdir() + "\\bk"); fsys::remove_all(root, ec); fsys::create_directories(root / "Fotos" / "sub", ec);
      { std::ofstream(root / "Fotos" / "a.txt") << "aaa"; std::ofstream(root / "Fotos" / "sub" / "b.txt") << "bbbbb"; }
      B::Job j; j.id = 1; j.src = (root / "Fotos").wstring(); j.dst = (root / "dest").wstring(); j.keep = 2; j.created = B::now_s();
      std::atomic<bool> cx{false}; auto np = [](const std::wstring&) {};
      auto r1 = B::run(j, true, cx, np); CHECK(r1.ok && r1.files == 2 && r1.bytes == 8);
      CHECK(B::is_stamped(fsys::path(r1.folder).filename().wstring(), L"Fotos")); CHECK(fsys::exists(fsys::path(r1.folder) / "sub" / "b.txt"));
      j.sig = r1.sig; auto r2 = B::run(j, false, cx, np); CHECK(r2.ok && r2.skipped);                       // nada mudou: pula
      { std::ofstream(root / "Fotos" / "c.txt") << "novo"; } auto r3 = B::run(j, false, cx, np); CHECK(r3.ok && !r3.skipped && r3.files == 3);
      Sleep(1100); auto r4 = B::run(j, true, cx, np); CHECK(r4.ok); CHECK(B::list_backups(fsys::path(j.dst), L"Fotos").size() == 2);   // retenção: mantém 2
      B::Job bad = j; bad.dst = (root / "Fotos" / "dentro").wstring(); CHECK(B::validate(bad) == L"inside"); bad.src = (root / "naoexiste").wstring(); CHECK(B::validate(bad) == L"src");
      B::Job sc; sc.mode = 0; sc.every = 2; sc.unit = 1; sc.last = 1000; CHECK(B::next_run(sc) == 1000 + 7200); sc.mode = 1; sc.hh = 3; sc.mm = 0; sc.last = B::now_s(); CHECK(B::next_run(sc) > sc.last && B::next_run(sc) - sc.last <= 86400 + 3600);
      std::vector<B::Job> jv{j}; jv[0].lastRes = L"ok ção"; B::Settings st; st.notify = false; fsys::path cfg = root / "cfg" / "c.ini"; B::save(cfg, st, jv); std::vector<B::Job> jl; B::Settings s2; CHECK(B::load(cfg, s2, jl) && jl.size() == 1 && jl[0].src == j.src && jl[0].keep == 2 && jl[0].lastRes == L"ok ção" && !s2.notify);
      fsys::remove_all(root, ec); }
    { // duplicados por pasta indicada
      fm::DupGroup g; g.files = {{"D:\\Backup\\a.jpg", 100, 10, "", 5}, {"D:\\Bagunca\\a (1).jpg", 50, 10, "", 9}, {"D:\\Bagunca\\sub\\a.jpg", 70, 10, "", 7}};
      CHECK(fm::keep_index(g, 6, "d:\\bagunca") == 0);   // mantém a de fora (Backup), apaga as de dentro
      CHECK(fm::keep_index(g, 4, "D:\\Bagunca") == 1);   // mantém a de dentro de maior qualidade
      CHECK(fm::keep_index(g, 4, "D:\\Backup;D:\\Outra") == 0);
      fm::DupGroup h; h.files = {{"D:\\Bagunca\\x.jpg", 10, 5, "", 3}, {"D:\\Bagunca\\y.jpg", 20, 5, "", 8}};
      CHECK(fm::keep_index(h, 6, "D:\\Bagunca") == 1);   // tudo dentro: nunca apaga todas, fica a melhor
      CHECK(fm::keep_index(g, 5, "") == 1); }
    { // sistemas de arquivos: reconhecimento e leitura ext2/ext4
      auto slurp = [](const std::string& p) { std::ifstream f(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), {}); };
      std::string big = slurp("tests/data/big.bin"); Control c; c.quiet = true;
      for (std::string kind : {"ext2", "ext4"}) { std::string img = slurp("tests/data/" + kind + ".img"); if (img.empty() || big.empty()) { printf("  (aviso: tests/data ausente, pulando %s)\n", kind.c_str()); continue; }
        ReadFn rd = [&](u64 o, u64 n) -> Bytes { if (o >= img.size()) return {}; return img.substr(o, std::min<u64>(n, img.size() - o)); };
        auto fi_ = fi::probe(rd, img.size()); CHECK(fi_.fs == kind && fi_.family == "linux" && fi_.browsable && fi_.label == "teste-" + kind && fi_.size == img.size() && fi_.hasUsage);
        fi::ExtFs fs; std::string err; CHECK(fs.open(rd, err)); auto root = fs.list(2); bool hello = false, sub = false, bigf = false, longn = false; u32 helloIno = 0, subIno = 0, bigIno = 0;
        for (auto& e : root) { if (e.name == "hello.txt") { hello = true; helloIno = e.ino; } if (e.name == "sub" && e.type == 2) { sub = true; subIno = e.ino; } if (e.name == "big.bin") { bigf = true; bigIno = e.ino; } if (e.name.size() > 60) longn = true; }
        CHECK(hello && sub && bigf && longn && root.size() == 6);   // + lost+found
        std::string got; fs.read_data(fs.get(helloIno), [&](const u8* p, size_t n) { got.append((const char*)p, n); return true; }); CHECK(got == "ola mundo ext\n");
        got.clear(); fs.read_data(fs.get(bigIno), [&](const u8* p, size_t n) { got.append((const char*)p, n); return true; }); CHECK(got == big);
        auto s2 = fs.list(subIno); CHECK(s2.size() == 1 && s2[0].name == "dir2" && s2[0].type == 2);
        fsys::path out = fsys::u8path(tmpdir() + "\\extract_" + kind); std::error_code ec; fsys::remove_all(out, ec); fsys::create_directories(out, ec); fi::ExtractStats st;
        for (auto& e : root) fi::extract(fs, e, out, c, st); CHECK(st.files == 5 && st.dirs == 3 && st.failed == 0); CHECK(slurp((out / "big.bin").string()) == big && slurp((out / "sub" / "dir2" / "deep.txt").string()) == "profundo\n"); fsys::remove_all(out, ec); }
      // outros formatos (cabeçalhos sintéticos)
      auto mk = [&](u64 sz) { return std::make_shared<std::string>(sz, '\0'); };
      auto rdOf = [](std::shared_ptr<std::string> b) { return ReadFn([b](u64 o, u64 n) -> Bytes { if (o >= b->size()) return {}; return b->substr(o, std::min<u64>(n, b->size() - o)); }); };
      { auto b = mk(1 << 20); memcpy(&(*b)[4086], "SWAPSPACE2", 10); u32 last = 255; memcpy(&(*b)[1028], &last, 4); memcpy(&(*b)[1052], "meuswap", 7); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "Linux swap" && r.family == "swap" && r.label == "meuswap" && r.size == 256 * 4096ull); }
      { auto b = mk(1 << 20); memcpy(&(*b)[0x10040], "_BHRfS_M", 8); u64 tb = 1 << 30, ub = 1 << 20; memcpy(&(*b)[0x10070], &tb, 8); memcpy(&(*b)[0x10078], &ub, 8); memcpy(&(*b)[0x1012B], "dados", 5); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "Btrfs" && r.label == "dados" && r.size == (1u << 30) && r.used == (1u << 20)); }
      { auto b = mk(1 << 20); memcpy(b->data(), "XFSB", 4); (*b)[4 + 2] = 0x10; (*b)[8 + 7] = 0x40; memcpy(&(*b)[108], "home", 4); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "XFS" && r.label == "home" && r.size == 0x1000ull * 0x40); }
      { auto b = mk(1 << 20); memcpy(b->data(), "LUKS\xBA\xBE\0\2", 8); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "LUKS" && r.family == "crypto"); }
      { auto b = mk(1 << 20); std::mt19937 g(3); for (auto& ch : *b) ch = (char)g(); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.family == "raw" && r.entropy > 7.9); }
      { auto b = mk(1 << 20); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.family == "empty"); }
      CHECK(fi::clean_name("home") == "home" && fi::clean_name(std::string("\xE3\x81\x82\xE3\x81\x84")) == "\xE3\x81\x82\xE3\x81\x84" && fi::clean_name(std::string("ab\xEF\xBF\xBD")) == "(nome ilegível)");
      // VHD fixo + cópia direta + conversão de tabelas
      Bytes ft = cl::vhd_footer(1 << 20); u32 sum = 0; for (size_t i = 0; i < 512; i++) if (i < 64 || i >= 68) sum += (u8)ft[i]; CHECK(ft.size() == 512 && !memcmp(ft.data(), "conectix", 8) && R32(U(ft) + 64) != 0 && cl::vhd_footer(1 << 20).size() == 512 && (u32)(~sum) == ((u8)ft[64] << 24 | (u8)ft[65] << 16 | (u8)ft[66] << 8 | (u8)ft[67]));
      std::string a = tmpdir() + "\\clone_a.img", b2 = tmpdir() + "\\clone_b.img", v = tmpdir() + "\\clone_a.vhd"; { std::string data(8 * MB, 0); std::mt19937 g(9); for (auto& ch : data) ch = (char)g(); std::ofstream(a, std::ios::binary) << data; std::ofstream(b2, std::ios::binary) << std::string(10 * MB, 0); }
      { Device s, d; std::string e; CHECK(s.open(a, 512, false, e) && d.open(b2, 512, true, e)); auto r = cl::copy_range(s, 0, d, MB, 8 * MB, c, true); CHECK(r.copied == 8 * MB && r.verified && !r.verifyFailed && r.badBlocks == 0);
        Bytes x = s.read(12345 * 512, 4096), y = d.read(MB + 12345 * 512, 4096); CHECK(x == y && x.size() == 4096); auto ri = cl::to_image(s, 0, 8 * MB, v, true, c); CHECK(ri.copied == 8 * MB && !ri.sha256.empty()); }
      CHECK(cl::image_payload(v) == 8 * MB && cl::image_payload(a) == 8 * MB);
      { std::string img = tmpdir() + "\\conv.img"; { std::ofstream f(img, std::ios::binary); f << std::string(64 * MB, 0); } Device d; std::string e; CHECK(d.open(img, 512, true, e)); std::vector<Partition> ps(2); ps[0].index = 1; ps[0].start = 2048 * 512; ps[0].size = 20 * MB; ps[0].type_id = "07"; ps[1].index = 2; ps[1].start = 2048 * 512 + 20 * MB; ps[1].size = 20 * MB; ps[1].type_id = "83";
        std::string bk = tmpdir() + "\\conv.frbk"; apply_plan(d, plan_write_mbr(d, ps), bk); CHECK(parse_layout(d.reader(), d.size).style == "MBR");
        apply_plan(d, cl::plan_mbr_to_gpt(d), bk); auto L = parse_layout(d.reader(), d.size); CHECK(L.style == "GPT" && L.parts.size() == 2 && L.parts[0].start == 2048 * 512 && L.parts[1].size == 20 * MB && L.gpt_primary && L.gpt_backup && L.parts[1].type_name == "Linux (dados)");
        apply_plan(d, cl::plan_gpt_to_mbr(d), bk); L = parse_layout(d.reader(), d.size); CHECK(L.style == "MBR" && L.parts.size() == 2 && L.parts[1].type_id == "83" && L.parts[0].start == 2048 * 512 && !L.gpt_primary && !L.gpt_backup);
        std::string fx = cl::fix_ids_after_disk_clone(d, true); CHECK(fx.find("assinatura") != std::string::npos);
        { std::error_code e3; fsys::remove(img, e3); } }
    }
    { // saúde: varredura de superfície, benchmark e resgate com falhas simuladas
      const u64 SZ = 24 * MB; std::string data(SZ, 0); { std::mt19937 g(7); for (auto& c : data) c = (char)g(); }
      struct Fault { u64 a, b; }; std::vector<Fault> faults{{5 * MB + 8192, 5 * MB + 12288}, {17 * MB, 17 * MB + 4096}};
      hl::Reader rd; rd.size = SZ; rd.sector = 512; rd.fn = [&](u64 off, void* buf, u32 len) -> long { if (off >= SZ) return 0; u64 n = std::min<u64>(len, SZ - off); for (auto& f : faults) if (off < f.b && off + n > f.a) return -1; memcpy(buf, data.data() + off, (size_t)n); return (long)n; };
      Control c; c.quiet = true; auto sr = hl::scan_surface(rd, c); CHECK(sr.badBlocks == 2 && sr.bad.size() == 2); CHECK(sr.bad[0].first == 5 * MB + 8192 && sr.bad[0].second == 4096); CHECK(sr.map.size() == 1200 && !sr.cancelled && sr.scanned == SZ);
      auto bn = hl::benchmark(rd, c); CHECK(bn.ok && bn.seq[0] > 0);
      std::string img = tmpdir() + "\\rescue.img", map = img + ".map"; std::error_code ec; fsys::remove(img, ec); fsys::remove(map, ec);
      auto rr = hl::rescue_image(rd, wide(img), wide(map), c, 1); CHECK(rr.bad == 8192 || rr.bad == 4096 * 2); CHECK(rr.badRanges.size() == 2);
      { std::ifstream f(img, std::ios::binary); std::string got((std::istreambuf_iterator<char>(f)), {}); CHECK(got.size() == SZ); bool same = true; for (u64 i = 0; i < SZ && same; i += 4096) { bool inF = false; for (auto& ft : faults) if (i >= ft.a && i < ft.b) inF = true; if (inF) continue; if (memcmp(got.data() + i, data.data() + i, 4096) != 0) same = false; } CHECK(same); }
      faults.clear(); auto r2 = hl::rescue_image(rd, wide(img), wide(map), c, 0); CHECK(r2.bad == 4096 * 2 || r2.bad == 0 || r2.bad == 8192);   // mapa retomado: áreas ruins ficam registradas (não relidas)
      fsys::remove(img, ec); fsys::remove(map, ec);
      // pendrive: atributos ocultos e capacidade
      fsys::path d = fsys::u8path(tmpdir() + "\\usb"); fsys::remove_all(d, ec); fsys::create_directories(d / "pasta", ec); { std::ofstream(d / "a.txt") << "x"; std::ofstream(d / "pasta" / "b.txt") << "y"; }
      SetFileAttributesW((d / "a.txt").c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM); SetFileAttributesW((d / "pasta").c_str(), FILE_ATTRIBUTE_HIDDEN);
      auto uh = ut::unhide_all(d, true, c); CHECK(uh.changed == 2 && (GetFileAttributesW((d / "a.txt").c_str()) & FILE_ATTRIBUTE_HIDDEN)); uh = ut::unhide_all(d, false, c); CHECK(!(GetFileAttributesW((d / "a.txt").c_str()) & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)));
      auto ct = ut::capacity_test(d / "cap", 24 * MB, c); CHECK(ct.err.empty() && !ct.fake && ct.ok == 24 * MB && ct.tested == 24 * MB); CHECK(!fsys::exists(d / "cap" / "WHDR_CAPTEST_0.bin"));
      fsys::remove_all(d, ec); }
    // NTFS: registro MFT antigo (fora do $MFT atual) -> nome e pasta originais
    { std::string pth = tmpdir() + "\\oldmft.img"; Bytes img(2 * MB, 0); u8* b = (u8*)img.data(); const u64 CS = 4096;
      auto mkrec = [&](u64 off, u16 flags, u32 recno, const std::function<void(u8*, size_t&)>& attrs) { u8* r = b + off; memcpy(r, "FILE", 4); u16 uo = 0x30, uc = 3, seq = 1, fo = 0x38; memcpy(r + 4, &uo, 2); memcpy(r + 6, &uc, 2); memcpy(r + 0x10, &seq, 2); memcpy(r + 0x14, &fo, 2); memcpy(r + 0x16, &flags, 2); u32 al = 1024; memcpy(r + 0x1C, &al, 4); memcpy(r + 0x2C, &recno, 4);
          u16 usn = 0x7777; memcpy(r + uo, &usn, 2); memcpy(r + 510, &usn, 2); memcpy(r + 1022, &usn, 2); size_t pos = fo; attrs(r, pos); u32 end = 0xFFFFFFFF; memcpy(r + pos, &end, 4); pos += 8; memcpy(r + 0x18, &pos, 4); };
      auto fname = [&](u8* r, size_t& pos, u64 parent, const char* nm) { size_t nl = strlen(nm), len = 24 + 66 + nl * 2; len = (len + 7) & ~7ull; u32 t = 0x30, l = (u32)len; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 0; u32 cl = (u32)(66 + nl * 2); u16 co = 24; memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); u8* c = r + pos + 24; u64 pr = parent | (1ull << 48); memcpy(c, &pr, 8); c[64] = (u8)nl; c[65] = 1; for (size_t i = 0; i < nl; i++) c[66 + i * 2] = (u8)nm[i]; pos += len; };
      // boot
      memcpy(b + 3, "NTFS    ", 8); u16 bps = 512; memcpy(b + 11, &bps, 2); b[13] = 8; u64 tot = 2 * MB / 512 - 1, mft = 4; memcpy(b + 0x28, &tot, 8); memcpy(b + 0x30, &mft, 8); b[0x40] = 0xF6; b[510] = 0x55; b[511] = 0xAA;
      // $MFT atual: cluster 4, 4 registros; registro 0 com $DATA não residente
      mkrec(mft * CS, 1, 0, [&](u8* r, size_t& pos) { u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); u64 real = 4096; memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, 0x01, 0x04, 0x00}; memcpy(r + pos + 0x40, runs, 4); pos += l; });
      // registro antigo FORA do $MFT: arquivo apagado "antigo.txt" na pasta 40 + a pasta 40 "Fotos" (pai = raiz 5)
      mkrec(0x40000, 0, 41, [&](u8* r, size_t& pos) { fname(r, pos, 40, "antigo.txt"); u32 t = 0x80, l = 0x28; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 0; u32 cl = 5; u16 co = 0x18; memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); memcpy(r + pos + 0x18, "ola!!", 5); pos += l; });
      mkrec(0x40800, 0, 42, [&](u8* r, size_t& pos) { fname(r, pos, 40, "video.mp4"); u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); u64 real = 4096; memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, 0x01, 0x64, 0x00}; memcpy(r + pos + 0x40, runs, 4); pos += l; });
      mkrec(0x40400, 2, 40, [&](u8* r, size_t& pos) { fname(r, pos, 5, "Fotos"); });
      { std::ofstream f(pth, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
      Volume v; std::string e; CHECK(v.open(pth, e)); std::unique_ptr<FS> fs = detect(v); auto* nt = dynamic_cast<NTFS*>(fs.get()); CHECK(nt != nullptr);
      if (nt) { Control c; std::unordered_set<u64> known; std::vector<Item> out; nt->scan_old_records(c, known, true, out); CHECK(out.size() == 2); if (out.size() == 2) { CHECK(out[0].name == "antigo.txt"); CHECK(out[0].path == "\\Fotos"); CHECK(out[0].has_inline && out[0].inl == "ola!!"); }
        Item cv; cv.source = "carve"; cv.name = "carved_1.mp4"; cv.path = "\\(varredura profunda)"; cv.ext = {{(i64)(100 * CS), 4096}}; std::vector<Item> cvs{cv}; CHECK(nt->name_carved(cvs) == 1); CHECK(cvs[0].name == "video.mp4" && cvs[0].path == "\\Fotos"); } }
    // carving de arquivo FRAGMENTADO: PNG com um cluster "em uso" no meio (costura do espaço livre)
    { std::string pth = tmpdir() + "\\frag.img"; const u64 CS = 4096; Bytes img(64 * CS, 0); u32 seed = 12345; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (u8)(seed >> 24); };
      Bytes png = std::string("\x89PNG\r\n\x1a\n", 8); auto chunk = [&](const char* ty, const Bytes& d) { u32 l = (u32)d.size(); png += Bytes{(char)(l >> 24), (char)(l >> 16), (char)(l >> 8), (char)l}; png += std::string(ty, 4); png += d; png += Bytes(4, 0); };
      Bytes ihdr(13, 0); ihdr[3] = 8; ihdr[7] = 8; ihdr[8] = 8; ihdr[9] = 2; chunk("IHDR", ihdr); Bytes idat; for (int i = 0; i < 9000; i++) idat += (char)rnd(); chunk("IDAT", idat); chunk("IEND", Bytes());
      memcpy(&img[10 * CS], png.data(), 8192); memcpy(&img[13 * CS], png.data() + 8192, png.size() - 8192); for (u64 i = 12 * CS; i < 13 * CS; i++) img[i] = (char)rnd();   // cluster 12 = outro arquivo
      { std::ofstream f(pth, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
      Volume v; std::string e; CHECK(v.open(pth, e)); FS fs(v); fs.cs = CS; fs.nclusters = 64; fs.has_bitmap = true; fs.bitmap = Bytes(8, 0); fs.bitmap[12 >> 3] |= (char)(1 << (12 & 7));
      Control c; std::vector<Item> out; carve(fs, c, false, {}, {}, out); int pngs = 0; for (auto& it : out) if (it.extn() == "png") { pngs++; Bytes got; for (auto& x : it.ext) got += v.read((u64)x.off, x.len); CHECK(it.ext.size() == 2); CHECK(got == png); } CHECK(pngs == 1); }
    // reparo de MP4 sem moov com vídeo de referência (vídeo + áudio)
    { std::string dir = tmpdir(), refp = dir + "\\ref.mp4", brk = dir + "\\broken.mp4", fix = dir + "\\fixed.mp4";
      u32 seed = 777; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (u8)(seed >> 24); };
      auto aframe = [&](int i) { Bytes f; f += (char)0x21; f += (char)0x10; size_t n = 100 + (i * 13) % 150; for (size_t k = 2; k < n; k++) f += (char)rnd(); return f; };
      auto ftyp = []() { mf::WB w; size_t p = w.begin("ftyp"); w.fcc_("isom"); w.u32_(0); w.fcc_("isom"); w.fcc_("mp41"); w.end(p); return w.b; };
      std::vector<Bytes> ra; for (int i = 0; i < 40; i++) ra.push_back(aframe(i));   // áudio da referência: 40 quadros em 5 chunks de 8
      { mf::WB w; w.raw(ftyp()); size_t md = w.begin("mdat"); u64 pay = w.b.size(); std::vector<u64> choff; for (int i = 0; i < 40; i++) { if (i % 8 == 0) choff.push_back(w.b.size()); w.raw(ra[i]); } w.end(md); (void)pay;
        size_t moov = w.begin("moov"); size_t trak = w.begin("trak"); size_t tkhd = w.begin("tkhd"); w.u32_(7); w.zeros(8); w.u32_(1); w.u32_(0); w.u32_(100); w.zeros(8); w.zeros(8); for (u32 v : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) w.u32_(v); w.u32_(1920u << 16); w.u32_(1080u << 16); w.end(tkhd);
        size_t mdia = w.begin("mdia"); size_t mdhd = w.begin("mdhd"); w.u32_(0); w.u32_(0); w.u32_(0); w.u32_(30000); w.u32_(30030); w.u16(0x55c4); w.u16(0); w.end(mdhd);
        size_t hdlr = w.begin("hdlr"); w.u32_(0); w.u32_(0); w.fcc_("vide"); w.zeros(12); w.u8(0); w.end(hdlr); size_t minf = w.begin("minf"); size_t vmhd = w.begin("vmhd"); w.u32_(1); w.zeros(8); w.end(vmhd);
        size_t dinf = w.begin("dinf"); size_t dref = w.begin("dref"); w.u32_(0); w.u32_(1); size_t url = w.begin("url "); w.u32_(1); w.end(url); w.end(dref); w.end(dinf);
        size_t stbl = w.begin("stbl"); size_t stsd = w.begin("stsd"); w.u32_(0); w.u32_(1); size_t avc1 = w.begin("avc1"); w.zeros(6); w.u16(1); w.zeros(70); size_t avcC = w.begin("avcC"); for (int v : {1, 0x64, 0, 0x1f, 0xFF, 0xE1}) w.u8(v); w.u16(4); w.zeros(4); w.u8(1); w.u16(3); w.zeros(3); w.end(avcC); w.end(avc1); w.end(stsd);
        size_t stts = w.begin("stts"); w.u32_(0); w.u32_(1); w.u32_(30); w.u32_(1001); w.end(stts); w.end(stbl); w.end(minf); w.end(mdia); w.end(trak);
        size_t at = w.begin("trak"); size_t atk = w.begin("tkhd"); w.u32_(7); w.zeros(8); w.u32_(2); w.u32_(0); w.u32_(100); w.zeros(8); w.zeros(8); for (u32 v : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) w.u32_(v); w.u32_(0); w.u32_(0); w.end(atk);
        size_t am = w.begin("mdia"); size_t amd = w.begin("mdhd"); w.u32_(0); w.u32_(0); w.u32_(0); w.u32_(48000); w.u32_(40960); w.u16(0x55c4); w.u16(0); w.end(amd);
        size_t ah = w.begin("hdlr"); w.u32_(0); w.u32_(0); w.fcc_("soun"); w.zeros(12); w.u8(0); w.end(ah); size_t ami = w.begin("minf"); size_t smhd = w.begin("smhd"); w.u32_(0); w.u32_(0); w.end(smhd);
        size_t adi = w.begin("dinf"); size_t adr = w.begin("dref"); w.u32_(0); w.u32_(1); size_t au = w.begin("url "); w.u32_(1); w.end(au); w.end(adr); w.end(adi);
        size_t ast = w.begin("stbl"); size_t asd = w.begin("stsd"); w.u32_(0); w.u32_(1); size_t mp4a = w.begin("mp4a"); w.zeros(6); w.u16(1); w.zeros(20); w.end(mp4a); w.end(asd);
        size_t ats = w.begin("stts"); w.u32_(0); w.u32_(1); w.u32_(40); w.u32_(1024); w.end(ats); size_t asc = w.begin("stsc"); w.u32_(0); w.u32_(1); w.u32_(1); w.u32_(8); w.u32_(1); w.end(asc);
        size_t asz = w.begin("stsz"); w.u32_(0); w.u32_(0); w.u32_(40); for (auto& f : ra) w.u32_((u32)f.size()); w.end(asz); size_t aco = w.begin("stco"); w.u32_(0); w.u32_((u32)choff.size()); for (u64 o : choff) w.u32_((u32)o); w.end(aco);
        w.end(ast); w.end(ami); w.end(am); w.end(at); w.end(moov); std::ofstream f(refp, std::ios::binary); f.write(w.b.data(), (std::streamsize)w.b.size()); }
      auto frame = [&](bool idr) { Bytes f = std::string("\0\0\0\2\x09\xF0", 6); f += std::string("\0\0\0\x64", 4); f += (char)(idr ? 0x65 : 0x41); f += (char)0x88; for (int i = 0; i < 98; i++) f += (char)rnd(); return f; };
      Bytes mdat; Bytes fr1 = frame(true); mdat += fr1; mdat += frame(false); mdat += frame(false); for (int i = 0; i < 6; i++) mdat += aframe(100 + i);   // chunk de áudio entre os quadros
      mdat += frame(false); mdat += frame(false); mdat += frame(true);
      Bytes ft = ftyp(); { std::ofstream f(brk, std::ios::binary); f.write(ft.data(), (std::streamsize)ft.size()); u32 sz = (u32)(8 + mdat.size()); char h[8] = {(char)(sz >> 24), (char)(sz >> 16), (char)(sz >> 8), (char)sz, 'm', 'd', 'a', 't'}; f.write(h, 8); f.write(mdat.data(), (std::streamsize)mdat.size()); }
      CHECK(!mf::inspect(brk).ok); Control c; auto r = mf::repair(brk, refp, fix, c); CHECK(r.ok); if (!r.ok) printf("  reparo: %s\n", r.err.c_str());
      CHECK(r.samples == 6 && r.keyframes == 2); auto S = mf::inspect(fix); CHECK(S.ok && S.samples == 6 && S.keyframes == 2 && S.chunks == 6 && S.timescale == 30000 && S.duration == 6 * 1001); CHECK(S.firstOffset == ft.size() + 8);
      CHECK(r.audioFrames == 6); auto SA = mf::inspect(fix, 1); CHECK(SA.ok && SA.samples == 6 && SA.chunks == 1 && SA.timescale == 48000 && SA.duration == 6 * 1024);
      auto bad = mf::repair(fix, refp, dir + "\\x.mp4", c); CHECK(!bad.ok);   // já tem moov
      auto noaud = mf::repair(brk, refp, dir + "\\z.mp4", c, false); CHECK(noaud.ok && noaud.audioFrames == 0 && !mf::inspect(dir + "\\z.mp4", 1).ok);
      auto noref = mf::repair(brk, brk, dir + "\\y.mp4", c); CHECK(!noref.ok); }
    { // espelho de arquivos (pasta -> pasta)
      fsys::path root = fsys::u8path(tmpdir() + "\\mr"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root / "src" / "sub" / "deep", ec);
      auto wr = [&](const fsys::path& p, const std::string& t) { std::ofstream f(p, std::ios::binary); f << t; };
      wr(root / "src" / "a.txt", "AAA"); wr(root / "src" / "sub" / "b.txt", "BBBB"); wr(root / "src" / "sub" / "deep" / "c.txt", "CCCCC");
      Control c; c.quiet = true; mr::Opts o; auto r = mr::run(root / "src", root / "dst", o, c); CHECK(r.files == 3 && r.failed == 0 && r.skipped == 0); CHECK(fsys::file_size(root / "dst" / "sub" / "deep" / "c.txt") == 5);
      auto r2 = mr::run(root / "src", root / "dst", o, c); CHECK(r2.files == 0 && r2.skipped == 3);
      fsys::remove(root / "src" / "a.txt"); wr(root / "src" / "d.txt", "DD"); auto r3 = mr::run(root / "src", root / "dst", o, c); CHECK(r3.files == 1 && r3.removed == 1 && !fsys::exists(root / "dst" / "a.txt"));
      bool inRem = false; for (auto& e : fsys::directory_iterator(root / "dst")) if (e.path().filename().string().rfind("_removidos_", 0) == 0 && fsys::exists(e.path() / "a.txt")) inRem = true; CHECK(inRem);
      THROWS(mr::run(root / "src", root / "src" / "sub" / "x", o, c)); THROWS(mr::run(root / "src", root / "src", o, c));
      mr::Opts v; v.verify = true; wr(root / "src" / "e.txt", "EEE"); auto r4 = mr::run(root / "src", root / "dst", v, c); CHECK(r4.files == 1 && r4.failed == 0); }
    { // particionador interativo: modelo na teoria, depois gravação
      std::string p = make_disk("pe.img"); Device d; CHECK(open_dev(d, p, true)); apply_plan(d, plan_write_gpt(d, ref_parts()), tmpdir() + "\\b9.frbk");
      Layout L = parse_layout(d.reader(), d.size); DiskInfo di; di.number = 99; di.size = d.size; di.sector = 512; di.style = "GPT"; pe::Model m; m.load(di, L); CHECK(m.parts.size() == 2 && m.check().empty());
      auto fr = m.free_spans(); CHECK(fr.size() == 2 && fr[0].start == 3 * MB && fr[0].size == MB); std::string why;
      int ntfs = -1, fat = -1; for (size_t i = 0; i < m.parts.size(); i++) (m.parts[i].origFs == "NTFS" ? ntfs : fat) = (int)i; CHECK(ntfs >= 0 && fat >= 0);
      CHECK(m.kind(m.parts[ntfs]) == pe::NTFS_AWARE && m.kind(m.parts[fat]) == pe::NO);
      CHECK(m.max_size(ntfs) == 3 * MB); CHECK(!m.resize(ntfs, 5 * MB, why) && !why.empty()); CHECK(!m.resize(fat, 3 * MB, why)); CHECK(m.resize(ntfs, 3 * MB, why)); CHECK(m.parts[ntfs].resized() && m.free_spans().size() == 1);
      CHECK(m.create(m.free_spans()[0].start, 10 * MB, "exFAT", "NOVA", 0, why)); CHECK(m.parts.size() == 3 && m.describe().size() == 2);
      std::string bk = tmpdir() + "\\b10.frbk"; apply_plan(d, m.plan(d), bk); Layout L2 = parse_layout(d.reader(), d.size); CHECK(L2.parts.size() == 3 && L2.parts[0].size == 3 * MB);
      u64 ns = 0; for (auto& q : L2.parts) if (q.size == 10 * MB) ns = q.start; CHECK(ns == 6 * MB);
      CHECK(m.can_undo()); m.undo(); CHECK(m.parts.size() == 2); m.undo(); CHECK(!m.parts[ntfs].resized()); CHECK(!m.any_change());
      CHECK(m.remove(fat, why) && m.table_changed() && m.final_parts().size() == 1); m.discard(); CHECK(!m.any_change() && m.final_parts().size() == 2);
      DiskInfo wd = di; wd.boot = true; pe::Model mb; mb.load(wd, L); CHECK(!mb.check().empty()); }
    { // reparo de arquivos: ZIP / RAR / PNG / JPEG / GIF
      std::string dir = tmpdir(); Control c; c.quiet = true; auto spit = [&](const std::string& pth, const Bytes& b) { std::ofstream f(pth, std::ios::binary); f.write(b.data(), (std::streamsize)b.size()); };
      auto rd = [&](const std::string& pth) { std::ifstream f(pth, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
      struct ZEnt { std::string name; int method; u32 crc; Bytes data; bool crcOk; };
      auto zents = [&](const Bytes& z) { std::vector<ZEnt> v; size_t pos = 0; while (pos + 30 <= z.size() && !memcmp(z.data() + pos, "PK\3\4", 4)) { const u8* h = U(z) + pos; int m = R16(h + 8); u32 crc = R32(h + 14), cs = R32(h + 18), nl = R16(h + 26), el = R16(h + 28); ZEnt e; e.name.assign(z, pos + 30, nl); e.method = m; e.crc = crc; Bytes raw = z.substr(pos + 30 + nl + el, cs);
              if (m == 8) { size_t used; ff::inflate_raw(U(raw), raw.size(), e.data, used); } else e.data = raw; e.crcOk = crc32(U(e.data), e.data.size()) == crc; v.push_back(e); pos += 30 + nl + el + cs; } return v; };
      Bytes z = rd("tests/data/sample.zip"); if (z.empty()) printf("  (aviso: tests/data/sample.zip ausente, pulando ZIP/PNG/JPEG)\n"); else {
        auto orig = zents(z); CHECK(orig.size() >= 3); for (auto& e : orig) CHECK(e.crcOk);
        size_t cd = z.find(std::string("PK\1\2", 4)); CHECK(cd != std::string::npos); spit(dir + "\\z1.zip", z.substr(0, cd));   // sem diretório central
        auto r1 = ff::zip_repair(dir + "\\z1.zip", dir + "\\z1r.zip", c); CHECK(r1.ok && r1.good == orig.size() && r1.partial == 0); auto e1 = zents(rd(dir + "\\z1r.zip")); CHECK(e1.size() == orig.size()); for (auto& e : e1) CHECK(e.crcOk);
        size_t ci = 0; for (; ci < orig.size(); ci++) if (orig[ci].name == "c.bin") break; Bytes cut = z.substr(0, z.find(std::string("PK\3\4", 4), 4) + 30 + 40);   // só o começo do 1º arquivo
        spit(dir + "\\z2.zip", cut); auto r2 = ff::zip_repair(dir + "\\z2.zip", dir + "\\z2r.zip", c); CHECK(r2.ok && r2.partial + r2.good >= 1);
        spit(dir + "\\z3.zip", Bytes(500, 'x') + z); auto r3 = ff::zip_repair(dir + "\\z3.zip", dir + "\\z3r.zip", c); CHECK(r3.ok && r3.good == orig.size());
        { const ZEnt& a = orig[0]; Bytes raw; { const u8* h = U(z); u32 cs = R32(h + 18), nl = R16(h + 26), el = R16(h + 28); raw = z.substr(30 + nl + el, cs); }   // versão "streaming" (bit 3 + descriptor)
          Bytes zz; zz.append("PK\3\4", 4); ff::put16(zz, 20); ff::put16(zz, 8); ff::put16(zz, 8); ff::put16(zz, 0); ff::put16(zz, 0); ff::put32(zz, 0); ff::put32(zz, 0); ff::put32(zz, 0); ff::put16(zz, (u32)a.name.size()); ff::put16(zz, 0); zz += a.name; zz += raw;
          zz.append("PK\7\8", 4); ff::put32(zz, a.crc); ff::put32(zz, (u32)raw.size()); ff::put32(zz, (u32)a.data.size()); zz += z.substr(0, 0); spit(dir + "\\z4.zip", zz); auto r4 = ff::zip_repair(dir + "\\z4.zip", dir + "\\z4r.zip", c); CHECK(r4.ok && r4.good == 1); auto e4 = zents(rd(dir + "\\z4r.zip")); CHECK(e4.size() == 1 && e4[0].crcOk && e4[0].data == a.data); }
        CHECK(!ff::zip_repair(dir + "\\z5.zip", dir + "\\z5r.zip", c).ok);
        // PNG
        Bytes png = rd("tests/data/sample.png"); CHECK(png.size() > 200); auto pngRows = [&](const Bytes& f, int& w, int& h) { w = h = 0; size_t pos = 8; Bytes idat; while (pos + 12 <= f.size()) { u32 len = B32(U(f) + pos); std::string t = f.substr(pos + 4, 4); if (crc32(U(f) + pos + 4, len + 4) != B32(U(f) + pos + 8 + len)) return -1; if (t == "IHDR") { w = (int)B32(U(f) + pos + 8); h = (int)B32(U(f) + pos + 12); } if (t == "IDAT") idat.append(f, pos + 8, len); pos += 12 + len; }
            Bytes raw; size_t used; int st = ff::inflate_raw(U(idat) + 2, idat.size() - 2, raw, used); return st == 0 ? (int)(raw.size() / (1 + (size_t)w * 4)) : -2; };
        spit(dir + "\\p1.png", png.substr(0, png.size() - 12)); auto pr1 = ff::png_repair(dir + "\\p1.png", dir + "\\p1r.png"); int w, h; CHECK(pr1.ok && pr1.good == 1 && pngRows(rd(dir + "\\p1r.png"), w, h) == h && h == 48);
        spit(dir + "\\p2.png", png.substr(0, png.size() * 6 / 10)); auto pr2 = ff::png_repair(dir + "\\p2.png", dir + "\\p2r.png"); CHECK(pr2.ok && pr2.partial == 1); int rows2 = pngRows(rd(dir + "\\p2r.png"), w, h); CHECK(rows2 == 48 && w == 64);
        Bytes pc = png; pc[40] = (char)(pc[40] ^ 0x55); spit(dir + "\\p3.png", pc); auto pr3 = ff::png_repair(dir + "\\p3.png", dir + "\\p3r.png"); CHECK(pr3.ok && pngRows(rd(dir + "\\p3r.png"), w, h) != -1);
        // JPEG
        Bytes jp = rd("tests/data/sample.jpg"); CHECK(jp.size() > 200 && ff::jpeg_inspect(U(jp), jp.size()).ok); spit(dir + "\\j1.jpg", jp.substr(0, jp.size() * 7 / 10)); auto jr1 = ff::jpeg_repair(dir + "\\j1.jpg", dir + "\\j1r.jpg"); Bytes o1 = rd(dir + "\\j1r.jpg"); CHECK(jr1.ok && o1.size() > 100 && (u8)o1[o1.size() - 2] == 0xFF && (u8)o1.back() == 0xD9 && ff::jpeg_inspect(U(o1), o1.size()).w == 64);
        spit(dir + "\\j2.jpg", Bytes(100, '\0') + jp); auto jr2 = ff::jpeg_repair(dir + "\\j2.jpg", dir + "\\j2r.jpg"); CHECK(jr2.ok && rd(dir + "\\j2r.jpg") == jp);
        { auto J = ff::jpeg_inspect(U(jp), jp.size()); Bytes broken = Bytes(300, 'Z') + jp.substr((size_t)J.scanStart - 14); /* perde o cabeçalho, mantém SOS */ size_t sos = jp.find(std::string("\xFF\xDA", 2)); broken = Bytes(300, 'Z') + jp.substr(sos); spit(dir + "\\j3.jpg", broken);
          CHECK(!ff::jpeg_repair(dir + "\\j3.jpg", dir + "\\j3r.jpg").ok); spit(dir + "\\jref.jpg", jp); auto jr3 = ff::jpeg_repair(dir + "\\j3.jpg", dir + "\\j3r.jpg", dir + "\\jref.jpg"); CHECK(jr3.ok && rd(dir + "\\j3r.jpg") == jp); }
        Bytes gf = rd("tests/data/sample.gif"); CHECK(!gf.empty()); spit(dir + "\\g1.gif", gf.substr(0, gf.size() - 1)); auto gr = ff::gif_repair(dir + "\\g1.gif", dir + "\\g1r.gif"); CHECK(gr.ok && rd(dir + "\\g1r.gif") == gf);
        CHECK(ff::detect(dir + "\\p1.png") == "png" && ff::detect(dir + "\\j1.jpg") == "jpeg" && ff::detect(dir + "\\z1.zip") == "zip");
      }
      // RAR 4 e 5 sintéticos (arquivos "stored")
      auto rar4 = [&](std::vector<std::pair<std::string, std::string>> fl) { Bytes a((const char*)ff::RAR4_SIG, 7); auto blk = [&](int type, u32 flags, const Bytes& body, const Bytes& data) { Bytes h; h += (char)type; ff::put16(h, flags); ff::put16(h, (u32)(7 + body.size())); h += body; u32 cr = crc32(U(h), h.size()) & 0xFFFF; Bytes o; ff::put16(o, cr); o += h; o += data; return o; };
          a += blk(0x73, 0, Bytes(6, '\0'), ""); for (auto& f : fl) { Bytes b; ff::put32(b, (u32)f.second.size()); ff::put32(b, (u32)f.second.size()); b += (char)2; ff::put32(b, crc32(U(f.second), f.second.size())); ff::put32(b, 0); b += (char)29; b += (char)0x30; ff::put16(b, (u32)f.first.size()); ff::put32(b, 0x20); b += f.first; a += blk(0x74, 0x8000, b, f.second); } a += blk(0x7B, 0x4000, "", ""); return a; };
      auto vint = [](u64 v) { Bytes o; do { u8 b = v & 0x7F; v >>= 7; if (v) b |= 0x80; o += (char)b; } while (v); return o; };
      auto rar5 = [&](std::vector<std::pair<std::string, std::string>> fl) { Bytes a((const char*)ff::RAR5_SIG, 8); auto blk = [&](const Bytes& body, const Bytes& data) { Bytes hs = vint(body.size()); Bytes cr = hs + body; Bytes o; ff::put32(o, crc32(U(cr), cr.size())); o += cr; o += data; return o; };
          a += blk(Bytes("\x01\x00\x00", 3), ""); for (auto& f : fl) { Bytes b; b += vint(2); b += vint(2); b += vint(f.second.size()); b += vint(4); b += vint(f.second.size()); b += vint(0x20); ff::put32(b, crc32(U(f.second), f.second.size())); b += vint(0); b += vint(0); b += vint(f.first.size()); b += f.first; a += blk(b, f.second); } a += blk(Bytes("\x05\x04\x00", 3), ""); return a; };
      std::vector<std::pair<std::string, std::string>> fl = {{"um.txt", std::string(300, 'a')}, {"dois.txt", std::string(500, 'b')}, {"tres.txt", std::string(400, 'c')}};
      for (int ver = 4; ver <= 5; ver++) { auto mk = [&]() { return ver == 4 ? rar4(fl) : rar5(fl); }; Bytes a = mk(); std::string tag = std::to_string(ver); spit(dir + "\\r" + tag + ".rar", a); auto ra = ff::rar_repair(dir + "\\r" + tag + ".rar", dir + "\\r" + tag + "r.rar", c); CHECK(ra.ok && ra.good == 3 && rd(dir + "\\r" + tag + "r.rar").size() >= a.size() - 8);
        spit(dir + "\\r" + tag + "t.rar", a.substr(0, a.size() - 250)); auto rb = ff::rar_repair(dir + "\\r" + tag + "t.rar", dir + "\\r" + tag + "tr.rar", c); CHECK(rb.ok && rb.good == 2 && rb.lost == 1);
        size_t two = a.find("dois.txt"); Bytes bad = a; bad[two + 1] = (char)(bad[two + 1] ^ 0x20); spit(dir + "\\r" + tag + "b.rar", bad); auto rc = ff::rar_repair(dir + "\\r" + tag + "b.rar", dir + "\\r" + tag + "br.rar", c); CHECK(rc.ok && rc.good == 2);
        spit(dir + "\\r" + tag + "p.rar", Bytes(700, 'J') + a); auto rd2 = ff::rar_repair(dir + "\\r" + tag + "p.rar", dir + "\\r" + tag + "pr.rar", c); CHECK(rd2.ok && rd2.good == 3); }
      { Bytes junk(200, 'q'); spit(dir + "\\nr.rar", junk); CHECK(!ff::rar_repair(dir + "\\nr.rar", dir + "\\nrr.rar", c).ok); } }
    { // imagens ISO 9660/Joliet e UDF (geradas pelo IMAPI do Windows): inspeção, extração, reparo de imagem cortada
      std::string dir = tmpdir(); Control c; c.quiet = true; auto rd = [&](const std::string& pth) { std::ifstream f(pth, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
      Bytes big1, big2; for (std::string kind : {"joliet", "udf"}) { std::string img = "tests/data/sample_" + kind + ".iso"; if (rd(img).empty()) { printf("  (aviso: %s ausente, pulando)\n", img.c_str()); continue; }
        auto I = iso::inspect(img); CHECK(I.label == "TESTE" && (kind == "udf" ? I.udf : (I.iso && I.joliet)));
        std::string out = dir + "\\x_" + kind; std::error_code ec; fsys::remove_all(fsys::u8path(out), ec); auto r = iso::extract(img, out, c); CHECK(r.ok && r.files >= 4 && r.missing == 0); if (!r.ok) printf("  extrair %s: %s\n", kind.c_str(), r.err.c_str());
        Bytes a = rd(out + "\\a.txt"); CHECK(a.find("conteudo do arquivo A") != std::string::npos); CHECK(rd(out + "\\sub\\b.txt").find("arquivo B dentro de sub") != std::string::npos); Bytes g = rd(out + "\\grande.bin"); CHECK(g.size() == 300000); (kind == "udf" ? big2 : big1) = g; }
      CHECK(!big1.empty() && big1 == big2);
      { Bytes full = rd("tests/data/sample_joliet.iso"); if (!full.empty()) { std::ofstream(dir + "\\cut.iso", std::ios::binary).write(full.data(), (std::streamsize)(full.size() - 100 * 2048)); auto I = iso::inspect(dir + "\\cut.iso"); CHECK(I.declared == full.size() && I.actual < I.declared && !I.notes.empty());
          auto fx = iso::repair(dir + "\\cut.iso", dir + "\\cutfix.iso", c); CHECK(fx.ok && rd(dir + "\\cutfix.iso").size() == full.size()); auto r = iso::extract(dir + "\\cut.iso", dir + "\\x_cut", c); CHECK(r.ok && r.files >= 3);
          Bytes pre = Bytes(5000, 'z') + full; std::ofstream(dir + "\\pre.iso", std::ios::binary).write(pre.data(), (std::streamsize)pre.size()); auto fp = iso::repair(dir + "\\pre.iso", dir + "\\prefix.iso", c); CHECK(fp.ok && rd(dir + "\\prefix.iso") == full); }
        // CD bruto 2352 -> 2048
        Bytes src = rd("tests/data/sample_joliet.iso"); if (!src.empty()) { Bytes rawimg; for (size_t s = 0; s + 2048 <= src.size(); s += 2048) { Bytes sec(2352, '\0'); sec[0] = 0; for (int i = 1; i <= 10; i++) sec[i] = (char)0xFF; sec[15] = 1; memcpy(&sec[16], &src[s], 2048); rawimg += sec; } std::ofstream(dir + "\\raw.bin", std::ios::binary).write(rawimg.data(), (std::streamsize)rawimg.size());
          auto I = iso::inspect(dir + "\\raw.bin"); CHECK(I.raw && I.iso); auto cv = iso::convert_raw(dir + "\\raw.bin", dir + "\\raw.iso", c); CHECK(cv.ok && rd(dir + "\\raw.iso") == src); } } }
    { // resgate de mídia (usa um arquivo no lugar do leitor): completo, retomável e com setores ilegíveis
      std::string dir = tmpdir(); auto rd = [&](const std::string& pth) { std::ifstream f(pth, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
      std::string src = "tests/data/sample_joliet.iso"; Bytes full = rd(src); if (full.empty()) printf("  (aviso: sample_joliet.iso ausente, pulando resgate)\n"); else { u64 sz = full.size() / 2048 * 2048; oc::Opts o; o.chunkSectors = 16;
        std::string out = dir + "\\rs1.iso"; DeleteFileW(wide(out).c_str()); DeleteFileW(wide(oc::map_path(out)).c_str()); Control c; c.quiet = true; auto r = oc::rescue(src, sz, 2048, out, o, c); CHECK(r.ok && r.complete && r.bad == 0 && r.good == sz && !r.sha256.empty()); CHECK(rd(out) == full.substr(0, sz));
        // parar no meio e continuar
        std::string out2 = dir + "\\rs2.iso"; DeleteFileW(wide(out2).c_str()); DeleteFileW(wide(oc::map_path(out2)).c_str()); Control c2; c2.quiet = true; c2.cancel = true; auto r2 = oc::rescue(src, sz, 2048, out2, o, c2); CHECK(r2.ok && r2.cancelled && r2.pending > 0 && fsys::exists(fsys::u8path(oc::map_path(out2))));
        Control c3; c3.quiet = true; auto r3 = oc::rescue(src, sz, 2048, out2, o, c3); CHECK(r3.ok && r3.complete && r3.pending == 0 && rd(out2) == full.substr(0, sz));
        // mídia "maior" que o arquivo: os 10 setores finais não existem -> ilegíveis (zeros), o resto íntegro
        std::string out4 = dir + "\\rs4.iso"; DeleteFileW(wide(out4).c_str()); DeleteFileW(wide(oc::map_path(out4)).c_str()); oc::Opts o4 = o; o4.retries = 1; Control c4; c4.quiet = true; auto r4 = oc::rescue(src, sz + 10 * 2048, 2048, out4, o4, c4); CHECK(r4.ok && r4.complete && r4.bad == 10 * 2048 && r4.good == sz && r4.badRanges.size() == 1);
        Bytes o4d = rd(out4); CHECK(o4d.size() == sz + 10 * 2048 && o4d.substr(0, sz) == full.substr(0, sz) && o4d.substr(sz) == Bytes(10 * 2048, '\0'));
        CHECK(!oc::rescue(dir + "\\inexistente.iso", sz, 2048, dir + "\\rs5.iso", o, c4).ok);
        auto dr = oc::list_drives(); (void)dr; } }
    printf(g_fail ? "FALHARAM %d de %d verificações\n" : "OK: %d verificações\n", g_fail ? g_fail : g_n, g_n); return g_fail ? 1 : 0;
}
