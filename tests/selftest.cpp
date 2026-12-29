// Self-tests (recover.exe selftest): synthetic MBR/GPT images, lost partitions, filters, image/SHA-256, partitioner. No administrator needed.
#include <winsock2.h>
#include "engine.h"
#include "preview.h"
#include "scanfile.h"
#include "partscan.h"
#include "diskfix.h"
#include "imaging.h"
#include "partitioner.h"
#include "fileman.h"
#include "similar.h"
#include "backup.h"
#include "health.h"
#include "usbtools.h"
#include "clone.h"
#include "mp4fix.h"
#include "mirror.h"
#include "ptedit.h"
#include "filefix.h"
#include "isofix.h"
#include "optical.h"
#include "floppy.h"
#include "memscan.h"
#include "whcrypt.h"
#include "update.h"
#include "shred.h"
#include "stego.h"
#include "sign.h"
#include "volumes.h"
#include "usbwriter.h"
#include "batch.h"
#include "rename.h"
#include "winfix.h"
#include "diskimage.h"
#include "moveby.h"
#include "documents.h"
#include "textdata.h"
#include "api.h"

static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; printf("  FAILED: %s (line %d)\n", #c, __LINE__); } } while (0)
#define THROWS(e) do { g_n++; bool t = false; try { e; } catch (std::exception&) { t = true; } if (!t) { g_fail++; printf("  FAILED (expected an error): %s (line %d)\n", #e, __LINE__); } } while (0)

static const u64 DISK = 80 * MB, P1 = 1 * MB, P2 = 4 * MB, SZ1 = 2 * MB, SZ2 = 2 * MB;
static std::string tmpdir() { wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); std::string d = utf8((const char16_t*)t, wcslen(t)) + "fr_selftest"; fsys::create_directories(fsys::u8path(d)); return d; }
static void put(FILE* f, u64 off, const void* d, size_t n) { _fseeki64(f, (long long)off, SEEK_SET); fwrite(d, 1, n, f); }
// 80 MB disk without a table, with a fake NTFS (1 MiB) and FAT32 (4 MiB) that have valid boot sectors
static std::string make_disk(const std::string& name) {
    std::string p = tmpdir() + "\\" + name; FILE* f = fopen(p.c_str(), "wb"); _fseeki64(f, DISK - 1, SEEK_SET); fputc(0, f);
    u8 n[512] = {}; memcpy(n + 3, "NTFS    ", 8); u16 bps = 512; memcpy(n + 11, &bps, 2); n[13] = 8; u64 tot = SZ1 / 512 - 1, mft = 4; memcpy(n + 0x28, &tot, 8); memcpy(n + 0x30, &mft, 8); n[510] = 0x55; n[511] = 0xAA;
    put(f, P1, n, 512); put(f, P1 + mft * 8 * 512, "FILE", 4);
    u8 fa[512] = {}; memcpy(fa + 0x0B, &bps, 2); fa[0x0D] = 1; fa[0x10] = 2; u32 t32 = (u32)(SZ2 / 512); memcpy(fa + 0x20, &t32, 4); memcpy(fa + 0x52, "FAT32   ", 8); memcpy(fa + 0x47, "MEUDISCO   ", 11); fa[510] = 0x55; fa[511] = 0xAA;
    put(f, P2, fa, 512); put(f, P2 + 6 * 512, fa, 512);   // boot copy at sector 6, like real FAT32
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
      // backup/restore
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
      std::vector<Item> v = {a, b, c}; filter_items(v, "D:\\Videos", {}, true); CHECK(v.size() == 2 || v.size() == 1);   // carve has no folder -> passes
      v = {a, b, c}; filter_items(v, "\\Videos", {}, false); CHECK(std::any_of(v.begin(), v.end(), [](auto& i) { return i.path == "\\Videos\\Familia"; }) == false);
      v = {a, b, c}; filter_items(v, "", group_exts("documents"), true); bool hasDocx = false, hasJpg = false; for (auto& i : v) { if (i.name == "x.docx") hasDocx = true; if (i.name == "foto.jpg") hasJpg = true; } CHECK(hasDocx && !hasJpg);
      CHECK(carve_types({"docx"}).count("zip")); CHECK(norm_folder("D:\\Videos\\Sub\\") == "\\videos\\sub"); CHECK(group_exts("videos").count("mp4")); }
    { std::string p = make_disk("img.img"), out = tmpdir() + "\\copy.img"; Volume v; std::string e; CHECK(v.open(p, e)); Control c; ImageResult r = make_image(v, out, c, 0, v.size());
      CHECK(r.bytes == DISK && r.sha256.size() == 64 && r.bad.empty()); CHECK(fsys::file_size(fsys::u8path(out)) == DISK);
      THROWS(check_image_dest("E:\\x.img", 1, "E")); THROWS(check_image_dest(out, 1ull << 60, ""));
      std::string spec = "PD:0:" + std::to_string(P1) + ":" + std::to_string(SZ1) + ":X:Y"; Volume pv; (void)pv; }
    { THROWS(guard_disk([] { DiskInfo d; d.boot = true; return d; }())); THROWS(clean_label("x'; calc #")); CHECK(valid_letter('e') && !valid_letter('C')); }
    { // file management
      fsys::path root = fsys::u8path(tmpdir() + "\\fm"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root / "a" / "vazia" / "sub", ec); fsys::create_directories(root / "b", ec);
      auto wr = [](const fsys::path& p, const std::string& d) { std::ofstream f(p, std::ios::binary); f << d; };
      std::string big(300000, 'x'), big2 = big; big2[299999] = 'y';
      wr(root / "a" / "um.bin", big); wr(root / "b" / "copia.bin", big); wr(root / "b" / "diferente.bin", big2); wr(root / "b" / "pequeno.txt", "oi"); wr(root / "foto.jpg", "j"); wr(root / "doc.pdf", "p");
      Control c; c.quiet = true; fm::Filter ff; ff.minSize = 1000; auto g = fm::find_duplicates({root}, ff, 0, c); CHECK(g.size() == 1 && g[0].files.size() == 2 && g[0].size == 300000);
      fm::Filter fl; fl.minSize = 100000; auto lg = fm::find_files(root, fl, 10, 0, c); CHECK(lg.size() == 3); fm::Filter fe; fe.exts = {"bin"}; fe.invert = true; fe.minSize = 0; auto ne = fm::find_files(root, fe, 100, 2, c); CHECK(ne.size() == 3);
      ff.exts = {"bin"}; ff.invert = true; CHECK(fm::find_duplicates({root}, ff, 0, c).empty()); fm::Filter fn; fn.minSize = 1; auto g2 = fm::find_duplicates({root}, fn, 1, c); CHECK(g2.empty()); auto fs2 = fm::folder_sizes(root, fm::Filter(), 10, c); CHECK(!fs2.empty() && fs2[0].second >= 600000);
      CHECK(fm::keep_index(g[0], 0, "") == 0); auto ed = fm::find_empty_dirs(root, c); auto rn = fm::plan_rename(root / "b", "Foto_{n}", fm::Filter()); CHECK(rn.size() == 3); CHECK(ed.size() == 2 && ed[0].find("sub") != std::string::npos);
      auto mv = fm::plan_organize(root); CHECK(mv.size() == 2); std::string er; for (auto& m : mv) CHECK(fm::apply_move(m, er)); CHECK(fsys::exists(root / "Images" / "foto.jpg") && fsys::exists(root / "Documents" / "doc.pdf"));
      fsys::remove_all(root, ec); }
    { // extra video signatures
      std::string pth = tmpdir() + "\\vid.bin"; std::string d(1 << 20, '\0'); const char mk[] = "\x1a\x45\xdf\xa3\x84\x42\x82\x80\x00\x18\x53\x80\x67\x44\x00"; memcpy(&d[0], mk, sizeof mk - 1); for (int i = 0; i < 300; i++) d[8192 + i * 188] = 0x47;
      { std::ofstream f(pth, std::ios::binary); f << d; } Volume v; std::string e; CHECK(v.open(pth, e)); Reader r(v, 512);
      auto m = size_mkv(r, 0, 100 * MB); CHECK(m && m->size == 9 + 4 + 2 + 1024 && m->ext == "mkv"); auto t = size_ts(r, 8192, 100 * MB); CHECK(t && t->size == 300 * 188 && t->ext == "ts"); CHECK(!size_flv(r, 0, 100 * MB)); }
    { // similar images (Windows thumbnails)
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
      Sleep(1100); auto r4 = B::run(j, true, cx, np); CHECK(r4.ok); CHECK(B::list_backups(fsys::path(j.dst), L"Fotos").size() == 2);   // retention: keeps 2
      B::Job bad = j; bad.dst = (root / "Fotos" / "dentro").wstring(); CHECK(B::validate(bad) == L"inside"); bad.src = (root / "naoexiste").wstring(); CHECK(B::validate(bad) == L"src");
      B::Job sc; sc.mode = 0; sc.every = 2; sc.unit = 1; sc.last = 1000; CHECK(B::next_run(sc) == 1000 + 7200); sc.mode = 1; sc.hh = 3; sc.mm = 0; sc.last = B::now_s(); CHECK(B::next_run(sc) > sc.last && B::next_run(sc) - sc.last <= 86400 + 3600);
      std::vector<B::Job> jv{j}; jv[0].lastRes = L"ok ção"; B::Settings st; st.notify = false; fsys::path cfg = root / "cfg" / "c.ini"; B::save(cfg, st, jv); std::vector<B::Job> jl; B::Settings s2; CHECK(B::load(cfg, s2, jl) && jl.size() == 1 && jl[0].src == j.src && jl[0].keep == 2 && jl[0].lastRes == L"ok ção" && !s2.notify);
      // verification, restore of chosen items and encrypted versions
      { fsys::remove_all(root / "dest", ec); B::Job v = j; v.keep = 0; v.sig = 0; auto a = B::run(v, true, cx, np); CHECK(a.ok && a.failed == 0);
        CHECK(B::same_content(root / "Fotos" / "a.txt", fsys::path(a.folder) / "a.txt", cx));
        { std::ofstream(root / "outro.txt") << "aab"; } CHECK(!B::same_content(root / "Fotos" / "a.txt", root / "outro.txt", cx));
        auto list = B::entries(a.folder, L"", cx); CHECK(list.size() == 4);   // a.txt, c.txt, sub, sub\b.txt
        auto x = B::restore(a.folder, L"", {L"sub"}, root / "volta", cx, np); CHECK(x.ok && x.files == 1 && fsys::exists(fsys::path(x.folder) / "sub" / "b.txt") && !fsys::exists(fsys::path(x.folder) / "a.txt"));
        auto y = B::restore(a.folder, L"", {}, root / "volta", cx, np); CHECK(y.ok && y.files == 3 && y.folder != x.folder);   // never into the same folder
        v.encrypt = true; v.secret = B::protect(L"backup-password-1"); CHECK(!v.secret.empty() && B::unprotect(v.secret) == L"backup-password-1");
        Sleep(1100); auto e = B::run(v, true, cx, np, 12); CHECK(e.ok && e.files == 3 && e.failed == 0 && B::is_encrypted(e.folder));
        CHECK(B::list_backups(fsys::path(v.dst), L"Fotos").size() == 2);
        auto el = B::entries(e.folder, L"backup-password-1", cx); CHECK(el.size() == 4); THROWS(B::entries(e.folder, L"wrong-password", cx));
        auto z = B::restore(e.folder, L"backup-password-1", {L"sub\\b.txt"}, root / "volta2", cx, np); CHECK(z.ok && z.files == 1);
        { std::ifstream f(fsys::path(z.folder) / "sub" / "b.txt"); std::string s; f >> s; CHECK(s == "bbbbb"); }
        CHECK(!fsys::exists(fsys::path(z.folder) / "a.txt"));
        v.keep = 1; Sleep(1100); auto k = B::run(v, true, cx, np, 12); CHECK(k.ok && B::list_backups(fsys::path(v.dst), L"Fotos").size() == 1); }
      // drive remembered by serial number, and the new settings survive saving
      { B::Job d = j; d.dst = (root / "dest").wstring(); d.volume = B::volume_of(d.dst); CHECK(B::resolve_dst(d) == d.dst);
        d.volume = 0x1234567812345678ull; CHECK(B::resolve_dst(d).empty() && !B::drive_ready(d)); auto n = B::run(d, true, cx, np); CHECK(!n.ok && n.error == L"nodrive");
        d.mode = 2; d.encrypt = true; d.verify = false; d.secret = L"ab12"; CHECK(!B::is_due(d, B::now_s() + 999999));
        fsys::path ini = root / "c2.ini"; B::save(ini, B::Settings(), {d}); std::vector<B::Job> back; B::Settings s3; CHECK(B::load(ini, s3, back) && back.size() == 1 && back[0].mode == 2 && back[0].encrypt && !back[0].verify && back[0].secret == L"ab12" && back[0].volume == d.volume); }
      // version numbers
      CHECK(upd::newer("2.10.0", "2.9.0") && upd::newer("3.0", "2.9.9") && !upd::newer("2.8.0", "2.8.0") && !upd::newer("<html>", "2.8.0") && !upd::valid("2.8.0-beta"));
      fsys::remove_all(root, ec); }
    { // duplicates by chosen folder
      fm::DupGroup g; g.files = {{"D:\\Backup\\a.jpg", 100, 10, "", 5}, {"D:\\Bagunca\\a (1).jpg", 50, 10, "", 9}, {"D:\\Bagunca\\sub\\a.jpg", 70, 10, "", 7}};
      CHECK(fm::keep_index(g, 6, "d:\\bagunca") == 0);   // keeps the one outside (Backup), deletes the ones inside
      CHECK(fm::keep_index(g, 4, "D:\\Bagunca") == 1);   // keeps the highest quality one inside
      CHECK(fm::keep_index(g, 4, "D:\\Backup;D:\\Outra") == 0);
      fm::DupGroup h; h.files = {{"D:\\Bagunca\\x.jpg", 10, 5, "", 3}, {"D:\\Bagunca\\y.jpg", 20, 5, "", 8}};
      CHECK(fm::keep_index(h, 6, "D:\\Bagunca") == 1);   // all inside: never delete them all, the best one stays
      CHECK(fm::keep_index(g, 5, "") == 1); }
    { // file systems: recognition and ext2/ext4 reading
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
      // other formats (synthetic headers)
      auto mk = [&](u64 sz) { return std::make_shared<std::string>(sz, '\0'); };
      auto rdOf = [](std::shared_ptr<std::string> b) { return ReadFn([b](u64 o, u64 n) -> Bytes { if (o >= b->size()) return {}; return b->substr(o, std::min<u64>(n, b->size() - o)); }); };
      { auto b = mk(1 << 20); memcpy(&(*b)[4086], "SWAPSPACE2", 10); u32 last = 255; memcpy(&(*b)[1028], &last, 4); memcpy(&(*b)[1052], "meuswap", 7); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "Linux swap" && r.family == "swap" && r.label == "meuswap" && r.size == 256 * 4096ull); }
      { auto b = mk(1 << 20); memcpy(&(*b)[0x10040], "_BHRfS_M", 8); u64 tb = 1 << 30, ub = 1 << 20; memcpy(&(*b)[0x10070], &tb, 8); memcpy(&(*b)[0x10078], &ub, 8); memcpy(&(*b)[0x1012B], "dados", 5); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "Btrfs" && r.label == "dados" && r.size == (1u << 30) && r.used == (1u << 20)); }
      { auto b = mk(1 << 20); memcpy(b->data(), "XFSB", 4); (*b)[4 + 2] = 0x10; (*b)[8 + 7] = 0x40; memcpy(&(*b)[108], "home", 4); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "XFS" && r.label == "home" && r.size == 0x1000ull * 0x40); }
      { auto b = mk(1 << 20); memcpy(b->data(), "LUKS\xBA\xBE\0\2", 8); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.fs == "LUKS" && r.family == "crypto"); }
      { auto b = mk(1 << 20); std::mt19937 g(3); for (auto& ch : *b) ch = (char)g(); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.family == "raw" && r.entropy > 7.9); }
      { auto b = mk(1 << 20); auto r = fi::probe(rdOf(b), b->size()); CHECK(r.family == "empty"); }
      CHECK(fi::clean_name("home") == "home" && fi::clean_name(std::string("\xE3\x81\x82\xE3\x81\x84")) == "\xE3\x81\x82\xE3\x81\x84" && fi::clean_name(std::string("ab\xEF\xBF\xBD")) == "(unreadable name)");
      // fixed VHD + direct copy + table conversion
      Bytes ft = cl::vhd_footer(1 << 20); u32 sum = 0; for (size_t i = 0; i < 512; i++) if (i < 64 || i >= 68) sum += (u8)ft[i]; CHECK(ft.size() == 512 && !memcmp(ft.data(), "conectix", 8) && R32(U(ft) + 64) != 0 && cl::vhd_footer(1 << 20).size() == 512 && (u32)(~sum) == ((u8)ft[64] << 24 | (u8)ft[65] << 16 | (u8)ft[66] << 8 | (u8)ft[67]));
      std::string a = tmpdir() + "\\clone_a.img", b2 = tmpdir() + "\\clone_b.img", v = tmpdir() + "\\clone_a.vhd"; { std::string data(8 * MB, 0); std::mt19937 g(9); for (auto& ch : data) ch = (char)g(); std::ofstream(a, std::ios::binary) << data; std::ofstream(b2, std::ios::binary) << std::string(10 * MB, 0); }
      { Device s, d; std::string e; CHECK(s.open(a, 512, false, e) && d.open(b2, 512, true, e)); auto r = cl::copy_range(s, 0, d, MB, 8 * MB, c, true); CHECK(r.copied == 8 * MB && r.verified && !r.verifyFailed && r.badBlocks == 0);
        Bytes x = s.read(12345 * 512, 4096), y = d.read(MB + 12345 * 512, 4096); CHECK(x == y && x.size() == 4096); auto ri = cl::to_image(s, 0, 8 * MB, v, true, c); CHECK(ri.copied == 8 * MB && !ri.sha256.empty()); }
      CHECK(cl::image_payload(v) == 8 * MB && cl::image_payload(a) == 8 * MB);
      { std::string img = tmpdir() + "\\conv.img"; { std::ofstream f(img, std::ios::binary); f << std::string(64 * MB, 0); } Device d; std::string e; CHECK(d.open(img, 512, true, e)); std::vector<Partition> ps(2); ps[0].index = 1; ps[0].start = 2048 * 512; ps[0].size = 20 * MB; ps[0].type_id = "07"; ps[1].index = 2; ps[1].start = 2048 * 512 + 20 * MB; ps[1].size = 20 * MB; ps[1].type_id = "83";
        std::string bk = tmpdir() + "\\conv.frbk"; apply_plan(d, plan_write_mbr(d, ps), bk); CHECK(parse_layout(d.reader(), d.size).style == "MBR");
        apply_plan(d, cl::plan_mbr_to_gpt(d), bk); auto L = parse_layout(d.reader(), d.size); CHECK(L.style == "GPT" && L.parts.size() == 2 && L.parts[0].start == 2048 * 512 && L.parts[1].size == 20 * MB && L.gpt_primary && L.gpt_backup && L.parts[1].type_name == "Linux (data)");
        apply_plan(d, cl::plan_gpt_to_mbr(d), bk); L = parse_layout(d.reader(), d.size); CHECK(L.style == "MBR" && L.parts.size() == 2 && L.parts[1].type_id == "83" && L.parts[0].start == 2048 * 512 && !L.gpt_primary && !L.gpt_backup);
        std::string fx = cl::fix_ids_after_disk_clone(d, true); CHECK(fx.find("signature") != std::string::npos);
        { std::error_code e3; fsys::remove(img, e3); } }
    }
    { // health: surface scan, benchmark and rescue with simulated failures
      const u64 SZ = 24 * MB; std::string data(SZ, 0); { std::mt19937 g(7); for (auto& c : data) c = (char)g(); }
      struct Fault { u64 a, b; }; std::vector<Fault> faults{{5 * MB + 8192, 5 * MB + 12288}, {17 * MB, 17 * MB + 4096}};
      hl::Reader rd; rd.size = SZ; rd.sector = 512; rd.fn = [&](u64 off, void* buf, u32 len) -> long { if (off >= SZ) return 0; u64 n = std::min<u64>(len, SZ - off); for (auto& f : faults) if (off < f.b && off + n > f.a) return -1; memcpy(buf, data.data() + off, (size_t)n); return (long)n; };
      Control c; c.quiet = true; auto sr = hl::scan_surface(rd, c); CHECK(sr.badBlocks == 2 && sr.bad.size() == 2); CHECK(sr.bad[0].first == 5 * MB + 8192 && sr.bad[0].second == 4096); CHECK(sr.map.size() == 1200 && !sr.cancelled && sr.scanned == SZ);
      auto bn = hl::benchmark(rd, c); CHECK(bn.ok && bn.seq[0] > 0);
      std::string img = tmpdir() + "\\rescue.img", map = img + ".map"; std::error_code ec; fsys::remove(img, ec); fsys::remove(map, ec);
      auto rr = hl::rescue_image(rd, wide(img), wide(map), c, 1); CHECK(rr.bad == 8192 || rr.bad == 4096 * 2); CHECK(rr.badRanges.size() == 2);
      { std::ifstream f(img, std::ios::binary); std::string got((std::istreambuf_iterator<char>(f)), {}); CHECK(got.size() == SZ); bool same = true; for (u64 i = 0; i < SZ && same; i += 4096) { bool inF = false; for (auto& ft : faults) if (i >= ft.a && i < ft.b) inF = true; if (inF) continue; if (memcmp(got.data() + i, data.data() + i, 4096) != 0) same = false; } CHECK(same); }
      faults.clear(); auto r2 = hl::rescue_image(rd, wide(img), wide(map), c, 0); CHECK(r2.bad == 4096 * 2 || r2.bad == 0 || r2.bad == 8192);   // resumed map: bad areas stay recorded (not read again)
      fsys::remove(img, ec); fsys::remove(map, ec);
      // pendrive: atributos ocultos e capacidade
      fsys::path d = fsys::u8path(tmpdir() + "\\usb"); fsys::remove_all(d, ec); fsys::create_directories(d / "pasta", ec); { std::ofstream(d / "a.txt") << "x"; std::ofstream(d / "pasta" / "b.txt") << "y"; }
      SetFileAttributesW((d / "a.txt").c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM); SetFileAttributesW((d / "pasta").c_str(), FILE_ATTRIBUTE_HIDDEN);
      auto uh = ut::unhide_all(d, true, c); CHECK(uh.changed == 2 && (GetFileAttributesW((d / "a.txt").c_str()) & FILE_ATTRIBUTE_HIDDEN)); uh = ut::unhide_all(d, false, c); CHECK(!(GetFileAttributesW((d / "a.txt").c_str()) & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)));
      auto ct = ut::capacity_test(d / "cap", 24 * MB, c); CHECK(ct.err.empty() && !ct.fake && ct.ok == 24 * MB && ct.tested == 24 * MB); CHECK(!fsys::exists(d / "cap" / "WHDR_CAPTEST_0.bin"));
      fsys::remove_all(d, ec); }
    // NTFS: old MFT record (outside the current $MFT) -> original name and folder
    { std::string pth = tmpdir() + "\\oldmft.img"; Bytes img(2 * MB, 0); u8* b = (u8*)img.data(); const u64 CS = 4096;
      auto mkrec = [&](u64 off, u16 flags, u32 recno, const std::function<void(u8*, size_t&)>& attrs) { u8* r = b + off; memcpy(r, "FILE", 4); u16 uo = 0x30, uc = 3, seq = 1, fo = 0x38; memcpy(r + 4, &uo, 2); memcpy(r + 6, &uc, 2); memcpy(r + 0x10, &seq, 2); memcpy(r + 0x14, &fo, 2); memcpy(r + 0x16, &flags, 2); u32 al = 1024; memcpy(r + 0x1C, &al, 4); memcpy(r + 0x2C, &recno, 4);
          u16 usn = 0x7777; memcpy(r + uo, &usn, 2); memcpy(r + 510, &usn, 2); memcpy(r + 1022, &usn, 2); size_t pos = fo; attrs(r, pos); u32 end = 0xFFFFFFFF; memcpy(r + pos, &end, 4); pos += 8; memcpy(r + 0x18, &pos, 4); };
      auto fname = [&](u8* r, size_t& pos, u64 parent, const char* nm) { size_t nl = strlen(nm), len = 24 + 66 + nl * 2; len = (len + 7) & ~7ull; u32 t = 0x30, l = (u32)len; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 0; u32 cl = (u32)(66 + nl * 2); u16 co = 24; memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); u8* c = r + pos + 24; u64 pr = parent | (1ull << 48); memcpy(c, &pr, 8); c[64] = (u8)nl; c[65] = 1; for (size_t i = 0; i < nl; i++) c[66 + i * 2] = (u8)nm[i]; pos += len; };
      // boot
      memcpy(b + 3, "NTFS    ", 8); u16 bps = 512; memcpy(b + 11, &bps, 2); b[13] = 8; u64 tot = 2 * MB / 512 - 1, mft = 4; memcpy(b + 0x28, &tot, 8); memcpy(b + 0x30, &mft, 8); b[0x40] = 0xF6; b[510] = 0x55; b[511] = 0xAA;
      // current $MFT: cluster 4, 4 records; record 0 with non-resident $DATA
      mkrec(mft * CS, 1, 0, [&](u8* r, size_t& pos) { u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); u64 real = 4096; memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, 0x01, 0x04, 0x00}; memcpy(r + pos + 0x40, runs, 4); pos += l; });
      // old record OUTSIDE $MFT: deleted file "antigo.txt" in folder 40 + folder 40 "Fotos" (parent = root 5)
      mkrec(0x40000, 0, 41, [&](u8* r, size_t& pos) { fname(r, pos, 40, "antigo.txt"); u32 t = 0x80, l = 0x28; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 0; u32 cl = 5; u16 co = 0x18; memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); memcpy(r + pos + 0x18, "ola!!", 5); pos += l; });
      mkrec(0x40800, 0, 42, [&](u8* r, size_t& pos) { fname(r, pos, 40, "video.mp4"); u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); u64 real = 4096; memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, 0x01, 0x64, 0x00}; memcpy(r + pos + 0x40, runs, 4); pos += l; });
      mkrec(0x40400, 2, 40, [&](u8* r, size_t& pos) { fname(r, pos, 5, "Fotos"); });
      { std::ofstream f(pth, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
      Volume v; std::string e; CHECK(v.open(pth, e)); std::unique_ptr<FS> fs = detect(v); auto* nt = dynamic_cast<NTFS*>(fs.get()); CHECK(nt != nullptr);
      if (nt) { Control c; std::unordered_set<u64> known; std::vector<Item> out; nt->scan_old_records(c, known, true, out); CHECK(out.size() == 2); if (out.size() == 2) { CHECK(out[0].name == "antigo.txt"); CHECK(out[0].path == "\\Fotos"); CHECK(out[0].has_inline && out[0].inl == "ola!!"); }
        Item cv; cv.source = "carve"; cv.name = "carved_1.mp4"; cv.path = "\\(varredura profunda)"; cv.ext = {{(i64)(100 * CS), 4096}}; std::vector<Item> cvs{cv}; CHECK(nt->name_carved(cvs) == 1); CHECK(cvs[0].name == "video.mp4" && cvs[0].path == "\\Fotos"); } }
    // carving of a FRAGMENTED file: PNG with a cluster "in use" in the middle (free space stitching)
    { std::string pth = tmpdir() + "\\frag.img"; const u64 CS = 4096; Bytes img(64 * CS, 0); u32 seed = 12345; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (u8)(seed >> 24); };
      Bytes png = std::string("\x89PNG\r\n\x1a\n", 8); auto chunk = [&](const char* ty, const Bytes& d) { u32 l = (u32)d.size(); png += Bytes{(char)(l >> 24), (char)(l >> 16), (char)(l >> 8), (char)l}; png += std::string(ty, 4); png += d; png += Bytes(4, 0); };
      Bytes ihdr(13, 0); ihdr[3] = 8; ihdr[7] = 8; ihdr[8] = 8; ihdr[9] = 2; chunk("IHDR", ihdr); Bytes idat; for (int i = 0; i < 9000; i++) idat += (char)rnd(); chunk("IDAT", idat); chunk("IEND", Bytes());
      memcpy(&img[10 * CS], png.data(), 8192); memcpy(&img[13 * CS], png.data() + 8192, png.size() - 8192); for (u64 i = 12 * CS; i < 13 * CS; i++) img[i] = (char)rnd();   // cluster 12 = another file
      { std::ofstream f(pth, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
      Volume v; std::string e; CHECK(v.open(pth, e)); FS fs(v); fs.cs = CS; fs.nclusters = 64; fs.has_bitmap = true; fs.bitmap = Bytes(8, 0); fs.bitmap[12 >> 3] |= (char)(1 << (12 & 7));
      Control c; std::vector<Item> out; carve(fs, c, false, {}, {}, out); int pngs = 0; for (auto& it : out) if (it.extn() == "png") { pngs++; Bytes got; for (auto& x : it.ext) got += v.read((u64)x.off, x.len); CHECK(it.ext.size() == 2); CHECK(got == png); } CHECK(pngs == 1); }
    // repair of MP4 without moov using a reference video (video + audio)
    { std::string dir = tmpdir(), refp = dir + "\\ref.mp4", brk = dir + "\\broken.mp4", fix = dir + "\\fixed.mp4";
      u32 seed = 777; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (u8)(seed >> 24); };
      auto aframe = [&](int i) { Bytes f; f += (char)0x21; f += (char)0x10; size_t n = 100 + (i * 13) % 150; for (size_t k = 2; k < n; k++) f += (char)rnd(); return f; };
      auto ftyp = []() { mf::WB w; size_t p = w.begin("ftyp"); w.fcc_("isom"); w.u32_(0); w.fcc_("isom"); w.fcc_("mp41"); w.end(p); return w.b; };
      std::vector<Bytes> ra; for (int i = 0; i < 40; i++) ra.push_back(aframe(i));   // reference audio: 40 frames in 5 chunks of 8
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
      Bytes mdat; Bytes fr1 = frame(true); mdat += fr1; mdat += frame(false); mdat += frame(false); for (int i = 0; i < 6; i++) mdat += aframe(100 + i);   // audio chunk between the frames
      mdat += frame(false); mdat += frame(false); mdat += frame(true);
      Bytes ft = ftyp(); { std::ofstream f(brk, std::ios::binary); f.write(ft.data(), (std::streamsize)ft.size()); u32 sz = (u32)(8 + mdat.size()); char h[8] = {(char)(sz >> 24), (char)(sz >> 16), (char)(sz >> 8), (char)sz, 'm', 'd', 'a', 't'}; f.write(h, 8); f.write(mdat.data(), (std::streamsize)mdat.size()); }
      CHECK(!mf::inspect(brk).ok); Control c; auto r = mf::repair(brk, refp, fix, c); CHECK(r.ok); if (!r.ok) printf("  reparo: %s\n", r.err.c_str());
      CHECK(r.samples == 6 && r.keyframes == 2); auto S = mf::inspect(fix); CHECK(S.ok && S.samples == 6 && S.keyframes == 2 && S.chunks == 6 && S.timescale == 30000 && S.duration == 6 * 1001); CHECK(S.firstOffset == ft.size() + 8);
      CHECK(r.audioFrames == 6); auto SA = mf::inspect(fix, 1); CHECK(SA.ok && SA.samples == 6 && SA.chunks == 1 && SA.timescale == 48000 && SA.duration == 6 * 1024);
      auto bad = mf::repair(fix, refp, dir + "\\x.mp4", c); CHECK(!bad.ok);   // já tem moov
      auto noaud = mf::repair(brk, refp, dir + "\\z.mp4", c, false); CHECK(noaud.ok && noaud.audioFrames == 0 && !mf::inspect(dir + "\\z.mp4", 1).ok);
      auto noref = mf::repair(brk, brk, dir + "\\y.mp4", c); CHECK(!noref.ok); }
    { // file mirror (folder -> folder)
      fsys::path root = fsys::u8path(tmpdir() + "\\mr"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root / "src" / "sub" / "deep", ec);
      auto wr = [&](const fsys::path& p, const std::string& t) { std::ofstream f(p, std::ios::binary); f << t; };
      wr(root / "src" / "a.txt", "AAA"); wr(root / "src" / "sub" / "b.txt", "BBBB"); wr(root / "src" / "sub" / "deep" / "c.txt", "CCCCC");
      Control c; c.quiet = true; mr::Opts o; auto r = mr::run(root / "src", root / "dst", o, c); CHECK(r.files == 3 && r.failed == 0 && r.skipped == 0); CHECK(fsys::file_size(root / "dst" / "sub" / "deep" / "c.txt") == 5);
      auto r2 = mr::run(root / "src", root / "dst", o, c); CHECK(r2.files == 0 && r2.skipped == 3);
      fsys::remove(root / "src" / "a.txt"); wr(root / "src" / "d.txt", "DD"); auto r3 = mr::run(root / "src", root / "dst", o, c); CHECK(r3.files == 1 && r3.removed == 1 && !fsys::exists(root / "dst" / "a.txt"));
      bool inRem = false; for (auto& e : fsys::directory_iterator(root / "dst")) if (e.path().filename().string().rfind("_removed_", 0) == 0 && fsys::exists(e.path() / "a.txt")) inRem = true; CHECK(inRem);
      THROWS(mr::run(root / "src", root / "src" / "sub" / "x", o, c)); THROWS(mr::run(root / "src", root / "src", o, c));
      mr::Opts v; v.verify = true; wr(root / "src" / "e.txt", "EEE"); auto r4 = mr::run(root / "src", root / "dst", v, c); CHECK(r4.files == 1 && r4.failed == 0); }
    { // interactive partitioner: model in theory, then writing
      std::string p = make_disk("pe.img"); Device d; CHECK(open_dev(d, p, true)); apply_plan(d, plan_write_gpt(d, ref_parts()), tmpdir() + "\\b9.frbk");
      Layout L = parse_layout(d.reader(), d.size); DiskInfo di; di.number = 99; di.size = d.size; di.sector = 512; di.style = "GPT"; pe::Model m; m.load(di, L); CHECK(m.parts.size() == 2 && m.check().empty());
      auto fr = m.free_spans(); CHECK(fr.size() == 2 && fr[0].start == 3 * MB && fr[0].size == MB); std::string why;
      int ntfs = -1, fat = -1; for (size_t i = 0; i < m.parts.size(); i++) (m.parts[i].origFs == "NTFS" ? ntfs : fat) = (int)i; CHECK(ntfs >= 0 && fat >= 0);
      CHECK(m.kind(m.parts[ntfs]) == pe::NTFS_AWARE && m.kind(m.parts[fat]) == pe::NO);
      CHECK(m.max_size(ntfs) == 3 * MB); CHECK(!m.resize(ntfs, 5 * MB, why) && !why.empty()); CHECK(!m.resize(fat, 3 * MB, why)); CHECK(m.resize(ntfs, 3 * MB, why)); CHECK(m.parts[ntfs].resized() && m.free_spans().size() == 1);
      CHECK(m.create(m.free_spans()[0].start, 10 * MB, "exFAT", "NEW", 0, why)); CHECK(m.parts.size() == 3 && m.describe().size() == 2);
      std::string bk = tmpdir() + "\\b10.frbk"; apply_plan(d, m.plan(d), bk); Layout L2 = parse_layout(d.reader(), d.size); CHECK(L2.parts.size() == 3 && L2.parts[0].size == 3 * MB);
      u64 ns = 0; for (auto& q : L2.parts) if (q.size == 10 * MB) ns = q.start; CHECK(ns == 6 * MB);
      CHECK(m.can_undo()); m.undo(); CHECK(m.parts.size() == 2); m.undo(); CHECK(!m.parts[ntfs].resized()); CHECK(!m.any_change());
      CHECK(m.remove(fat, why) && m.table_changed() && m.final_parts().size() == 1); m.discard(); CHECK(!m.any_change() && m.final_parts().size() == 2);
      DiskInfo wd = di; wd.boot = true; pe::Model mb; mb.load(wd, L); CHECK(!mb.check().empty()); }
    { // file repair: ZIP / RAR / PNG / JPEG / GIF
      std::string dir = tmpdir(); Control c; c.quiet = true; auto spit = [&](const std::string& pth, const Bytes& b) { std::ofstream f(pth, std::ios::binary); f.write(b.data(), (std::streamsize)b.size()); };
      auto rd = [&](const std::string& pth) { std::ifstream f(pth, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
      struct ZEnt { std::string name; int method; u32 crc; Bytes data; bool crcOk; };
      auto zents = [&](const Bytes& z) { std::vector<ZEnt> v; size_t pos = 0; while (pos + 30 <= z.size() && !memcmp(z.data() + pos, "PK\3\4", 4)) { const u8* h = U(z) + pos; int m = R16(h + 8); u32 crc = R32(h + 14), cs = R32(h + 18), nl = R16(h + 26), el = R16(h + 28); ZEnt e; e.name.assign(z, pos + 30, nl); e.method = m; e.crc = crc; Bytes raw = z.substr(pos + 30 + nl + el, cs);
              if (m == 8) { size_t used; ff::inflate_raw(U(raw), raw.size(), e.data, used); } else e.data = raw; e.crcOk = crc32(U(e.data), e.data.size()) == crc; v.push_back(e); pos += 30 + nl + el + cs; } return v; };
      Bytes z = rd("tests/data/sample.zip"); if (z.empty()) printf("  (aviso: tests/data/sample.zip ausente, pulando ZIP/PNG/JPEG)\n"); else {
        auto orig = zents(z); CHECK(orig.size() >= 3); for (auto& e : orig) CHECK(e.crcOk);
        size_t cd = z.find(std::string("PK\1\2", 4)); CHECK(cd != std::string::npos); spit(dir + "\\z1.zip", z.substr(0, cd));   // no central directory
        auto r1 = ff::zip_repair(dir + "\\z1.zip", dir + "\\z1r.zip", c); CHECK(r1.ok && r1.good == orig.size() && r1.partial == 0); auto e1 = zents(rd(dir + "\\z1r.zip")); CHECK(e1.size() == orig.size()); for (auto& e : e1) CHECK(e.crcOk);
        size_t ci = 0; for (; ci < orig.size(); ci++) if (orig[ci].name == "c.bin") break; Bytes cut = z.substr(0, z.find(std::string("PK\3\4", 4), 4) + 30 + 40);   // only the beginning of the 1st file
        spit(dir + "\\z2.zip", cut); auto r2 = ff::zip_repair(dir + "\\z2.zip", dir + "\\z2r.zip", c); CHECK(r2.ok && r2.partial + r2.good >= 1);
        spit(dir + "\\z3.zip", Bytes(500, 'x') + z); auto r3 = ff::zip_repair(dir + "\\z3.zip", dir + "\\z3r.zip", c); CHECK(r3.ok && r3.good == orig.size());
        { const ZEnt& a = orig[0]; Bytes raw; { const u8* h = U(z); u32 cs = R32(h + 18), nl = R16(h + 26), el = R16(h + 28); raw = z.substr(30 + nl + el, cs); }   // "streaming" variant (bit 3 + descriptor)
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
        { auto J = ff::jpeg_inspect(U(jp), jp.size()); Bytes broken = Bytes(300, 'Z') + jp.substr((size_t)J.scanStart - 14); /* loses the header, keeps SOS */ size_t sos = jp.find(std::string("\xFF\xDA", 2)); broken = Bytes(300, 'Z') + jp.substr(sos); spit(dir + "\\j3.jpg", broken);
          CHECK(!ff::jpeg_repair(dir + "\\j3.jpg", dir + "\\j3r.jpg").ok); spit(dir + "\\jref.jpg", jp); auto jr3 = ff::jpeg_repair(dir + "\\j3.jpg", dir + "\\j3r.jpg", dir + "\\jref.jpg"); CHECK(jr3.ok && rd(dir + "\\j3r.jpg") == jp); }
        Bytes gf = rd("tests/data/sample.gif"); CHECK(!gf.empty()); spit(dir + "\\g1.gif", gf.substr(0, gf.size() - 1)); auto gr = ff::gif_repair(dir + "\\g1.gif", dir + "\\g1r.gif"); CHECK(gr.ok && rd(dir + "\\g1r.gif") == gf);
        CHECK(ff::detect(dir + "\\p1.png") == "png" && ff::detect(dir + "\\j1.jpg") == "jpeg" && ff::detect(dir + "\\z1.zip") == "zip");
      }
      // synthetic RAR 4 and 5 ("stored" files)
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
    { // ISO 9660/Joliet and UDF images (generated by Windows IMAPI): inspection, extraction, repair of a truncated image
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
    { // media rescue (a file stands in for the drive): complete, resumable and with unreadable sectors
      std::string dir = tmpdir(); auto rd = [&](const std::string& pth) { std::ifstream f(pth, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
      std::string src = "tests/data/sample_joliet.iso"; Bytes full = rd(src); if (full.empty()) printf("  (aviso: sample_joliet.iso ausente, pulando resgate)\n"); else { u64 sz = full.size() / 2048 * 2048; oc::Opts o; o.chunkSectors = 16;
        std::string out = dir + "\\rs1.iso"; DeleteFileW(wide(out).c_str()); DeleteFileW(wide(oc::map_path(out)).c_str()); Control c; c.quiet = true; auto r = oc::rescue(src, sz, 2048, out, o, c); CHECK(r.ok && r.complete && r.bad == 0 && r.good == sz && !r.sha256.empty()); CHECK(rd(out) == full.substr(0, sz));
        // stop halfway and continue
        std::string out2 = dir + "\\rs2.iso"; DeleteFileW(wide(out2).c_str()); DeleteFileW(wide(oc::map_path(out2)).c_str()); Control c2; c2.quiet = true; c2.cancel = true; auto r2 = oc::rescue(src, sz, 2048, out2, o, c2); CHECK(r2.ok && r2.cancelled && r2.pending > 0 && fsys::exists(fsys::u8path(oc::map_path(out2))));
        Control c3; c3.quiet = true; auto r3 = oc::rescue(src, sz, 2048, out2, o, c3); CHECK(r3.ok && r3.complete && r3.pending == 0 && rd(out2) == full.substr(0, sz));
        // media "larger" than the file: the last 10 sectors do not exist -> unreadable (zeros), the rest intact
        std::string out4 = dir + "\\rs4.iso"; DeleteFileW(wide(out4).c_str()); DeleteFileW(wide(oc::map_path(out4)).c_str()); oc::Opts o4 = o; o4.retries = 1; Control c4; c4.quiet = true; auto r4 = oc::rescue(src, sz + 10 * 2048, 2048, out4, o4, c4); CHECK(r4.ok && r4.complete && r4.bad == 10 * 2048 && r4.good == sz && r4.badRanges.size() == 1);
        Bytes o4d = rd(out4); CHECK(o4d.size() == sz + 10 * 2048 && o4d.substr(0, sz) == full.substr(0, sz) && o4d.substr(sz) == Bytes(10 * 2048, '\0'));
        CHECK(!oc::rescue(dir + "\\inexistente.iso", sz, 2048, dir + "\\rs5.iso", o, c4).ok);
        auto dr = oc::list_drives(); (void)dr; } }
    // floppy: builds a 1.44 MB one with a file in a subfolder, damages the boot sector and the 1st FAT and recovers
    { fsys::path root = fsys::u8path(tmpdir() + "\\flp"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root, ec);
      Bytes d = flp::blank(2880); flp::Layout L = flp::guess_layout(d); std::string body; for (int i = 0; i < 1500; i++) body += (char)('a' + i % 26);
      auto entry = [&](size_t at, const char* name, u8 attr, u16 cl, u32 sz) { d.replace(at, 11, name, 11); d[at + 11] = (char)attr; flp::wr16(d, at + 26, cl); flp::wr16(d, at + 28, sz & 0xFFFF); flp::wr16(d, at + 30, sz >> 16); };
      auto clusterAt = [&](u32 c) { return (size_t)(L.dataStart() + (c - 2) * L.g.spc) * 512; };
      entry((size_t)L.rootStart() * 512, "DOCS       ", 0x10, 2, 0); entry(clusterAt(2), "CARTA   TXT", 0x20, 3, 1500); d.replace(clusterAt(3), body.size(), body);
      for (u32 n = 0; n < 2; n++) { Bytes fat = d.substr((size_t)L.fatStart(n) * 512, (size_t)L.g.spf * 512); flp::fat_set(fat, 2, 0xFFF); flp::fat_set(fat, 3, 4); flp::fat_set(fat, 4, 5); flp::fat_set(fat, 5, 0xFFF); d.replace((size_t)L.fatStart(n) * 512, fat.size(), fat); }
      flp::Image img; img.data = d; img.data.replace(0, 512, Bytes(512, '\xF6')); img.data.replace((size_t)L.fatStart(0) * 512, 512, Bytes(512, '\0'));
      Bytes fixed; auto r = flp::analyze(img, &fixed); CHECK(r.ok && r.layout.bootRebuilt && r.fatFixed >= 3 && r.files.size() == 2 && r.files[1].path == "DOCS\\CARTA.TXT" && !r.files[1].damaged);
      Control c; c.quiet = true; CHECK(flp::extract(img, r, root / "out", c) == 1); std::ifstream f(root / "out" / "DOCS" / "CARTA.TXT", std::ios::binary); std::string got((std::istreambuf_iterator<char>(f)), {}); CHECK(got == body);
      flp::Image again; again.data = fixed; auto r2 = flp::analyze(again); CHECK(r2.ok && !r2.layout.bootRebuilt && r2.files.size() == 2 && r2.fatFixed == 0);
      flp::Image hurt = img; hurt.bad.insert(L.dataStart() + 2); auto r3 = flp::analyze(hurt); CHECK(r3.ok && r3.files[1].damaged == 1);
      flp::Image tiny; tiny.data = Bytes(1000, 0); CHECK(!flp::analyze(tiny).ok); }
    // empty folders: system junk counts as empty only when asked; a folder with a file is never removed
    { fsys::path root = fsys::u8path(tmpdir() + "\\vz"); std::error_code ec; fsys::remove_all(root, ec); fsys::create_directories(root / "junk", ec); fsys::create_directories(root / "cheia", ec);
      std::ofstream(root / "junk" / "Thumbs.db") << "x"; std::ofstream(root / "cheia" / "foto.jpg") << "x"; Control c;
      CHECK(fm::find_empty_dirs(root, c).empty()); CHECK(fm::find_empty_dirs(root, c, true).size() == 1);
      CHECK(!fm::remove_empty_dir(root / "junk", false) && fsys::exists(root / "junk" / "Thumbs.db")); CHECK(!fm::remove_empty_dir(root / "cheia", true) && fsys::exists(root / "cheia" / "foto.jpg"));
      CHECK(fm::remove_empty_dir(root / "junk", true) && !fsys::exists(root / "junk")); }
    // memory: searches for a value in the own process, filters after the change and writes
    { ms::Scanner sc; std::string e; CHECK(sc.open(GetCurrentProcessId(), e)); auto mem = std::make_unique<volatile int[]>(4); mem[1] = 0x5EA7C0DE; u64 at = (u64)(uintptr_t)&mem[1];
      Bytes n; CHECK(ms::encode(ms::T_I32, std::to_string(0x5EA7C0DE), n)); Control c; CHECK(sc.first(ms::T_I32, ms::C_EXACT, n, true, c));
      auto has = [&] { for (auto& h : sc.hits) if (h.addr == at) return true; return false; }; CHECK(has());
      mem[1] = 0x5EA7C0DF; CHECK(sc.next(ms::C_UP, Bytes(), c) && has()); CHECK(sc.next(ms::C_UNCHANGED, Bytes(), c) && has());
      CHECK(ms::encode(ms::T_I32, "77", n) && sc.write(at, n) && mem[1] == 77); CHECK(sc.next(ms::C_EXACT, n, c) && has());
      CHECK(!ms::encode(ms::T_I8, "300", n) && !ms::encode(ms::T_I32, "abc", n) && ms::encode(ms::T_F32, "1,5", n)); }
    {   // Crypt: round trip with subfolders, wrong password, tampering, truncation and unsafe paths
        std::string dir = tmpdir() + "\\crypt"; fsys::remove_all(fsys::u8path(dir)); fsys::create_directories(fsys::u8path(dir + "\\Fotos\\sub\\vazia"));
        auto spit = [](const std::string& p, const std::string& d) { std::ofstream f(fsys::u8path(p), std::ios::binary); f.write(d.data(), d.size()); };
        auto rd = [](const std::wstring& p) { std::ifstream f(fsys::path(p), std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
        std::string big(3 * 1024 * 1024 + 123, 0); u32 x = 7; for (auto& ch : big) { x = x * 1103515245 + 12345; ch = (char)(x >> 16); }
        spit(dir + "\\Fotos\\a.txt", "ola mundo"); spit(dir + "\\Fotos\\sub\\grande.bin", big);
        Control c; c.quiet = true; std::wstring root = wide(dir + "\\Fotos");
        for (int gz = 0; gz < 2; gz++) {
            auto e = whc::encrypt({root}, L"strong-password-1", gz != 0, c, 12); CHECK(e.files == 2 && e.errors.empty() && e.output.size() > 3 && whc::exists(e.output));
            auto d = whc::decrypt(e.output, L"strong-password-1", c); CHECK(d.files == 2); CHECK(rd(d.output + L"\\Fotos\\a.txt") == "ola mundo"); CHECK(rd(d.output + L"\\Fotos\\sub\\grande.bin") == big); CHECK(whc::exists(d.output + L"\\Fotos\\sub\\vazia"));
            THROWS(whc::decrypt(e.output, L"wrong-password", c));
            CHECK(whc::ext_len(e.output) == 4);
            std::string data = rd(e.output); spit(dir + "\\antigo.wh", data); // made by 2.6.0 or older
            { auto o = whc::decrypt(wide(dir + "\\antigo.wh"), L"strong-password-1", c); CHECK(o.files == 2 && whc::name_of(o.output).find(L".wh") == std::wstring::npos); fsys::remove_all(fsys::path(o.output)); fsys::remove(fsys::u8path(dir + "\\antigo.wh")); }
            std::string bad = data; bad[bad.size() - 30] ^= 1; spit(dir + "\\ruim.whz", bad); THROWS(whc::decrypt(wide(dir + "\\ruim.whz"), L"strong-password-1", c));
            spit(dir + "\\cortado.whz", data.substr(0, data.size() - 100)); THROWS(whc::decrypt(wide(dir + "\\cortado.whz"), L"strong-password-1", c));
            CHECK(!whc::exists(wide(dir + "\\cortado (descriptografado)")) && !whc::exists(wide(dir + "\\ruim (descriptografado)")));
            fsys::remove_all(fsys::path(d.output)); fsys::remove(fsys::path(e.output));
        }
        for (const char* n : {"../x", "a/../x", "C:/x", "/x", "a\\b", "CON", "a/nul.txt", "x. ", ""}) THROWS(whc::safe_rel(n));
        CHECK(whc::safe_rel("a/b.txt") == L"a\\b.txt");
        // Shredder: erases files and folders, does not follow junctions, refuses system folders and hard links
        std::string s = dir + "\\junk", fora = dir + "\\fora"; fsys::create_directories(fsys::u8path(s + "\\sub")); fsys::create_directories(fsys::u8path(fora));
        spit(s + "\\sub\\a.bin", big); spit(s + "\\b.txt", "segredo"); spit(fora + "\\stays.txt", "stays"); SetFileAttributesA((s + "\\b.txt").c_str(), FILE_ATTRIBUTE_READONLY);
        system(("cmd /c mklink /J \"" + s + "\\atalho\" \"" + fora + "\" >nul").c_str());
        auto r = shd::shred({wide(s)}, 1, c); CHECK(r.errors.empty()); CHECK(!fsys::exists(fsys::u8path(s))); CHECK(rd(wide(fora + "\\stays.txt")) == "stays");
        spit(dir + "\\um.txt", "abc"); if (CreateHardLinkA((dir + "\\dois.txt").c_str(), (dir + "\\um.txt").c_str(), nullptr)) { auto h = shd::shred({wide(dir + "\\um.txt")}, 1, c); CHECK(h.files == 0 && h.errors.size() == 1); CHECK(rd(wide(dir + "\\dois.txt")) == "abc"); }
        for (const wchar_t* p : {L"C:\\", L"C:\\Windows", L"C:\\Windows\\System32", L"C:\\Users"}) CHECK(!shd::refused(p).empty());
        CHECK(shd::refused(wide(dir)).empty());
        fsys::remove_all(fsys::u8path(dir));
    }
    {   // drive letters: the Windows drive is listed and protected; nothing is changed here
        auto v = vol::list(); vol::Info win; for (auto& x : v) if (x.system) win = x;
        CHECK(win.system && win.letter == vol::windows_letter() && win.size > 0 && !win.fs.empty()); THROWS(vol::set_letter(win, 'Q')); THROWS(vol::set_letter(win, 0));
        vol::Info other; other.name = L"x"; THROWS(vol::set_letter(other, 'C')); THROWS(vol::set_letter(other, vol::windows_letter()));
    }
    {   // RAW NTFS: spare boot sector, rebuild from the $MFT, and writing the spare back
        const u64 CS = 4096, SZ = 2 * MB; Bytes img(SZ, 0); u8* b = (u8*)img.data();
        u8 bs[512] = {}; memcpy(bs + 3, "NTFS    ", 8); u16 bps = 512; memcpy(bs + 11, &bps, 2); bs[13] = 8; u64 tot = SZ / 512 - 1, mft = 4; memcpy(bs + 0x28, &tot, 8); memcpy(bs + 0x30, &mft, 8); bs[0x40] = 0xF6; bs[510] = 0x55; bs[511] = 0xAA;
        u8* r = b + mft * CS; memcpy(r, "FILE", 4); u16 uo = 0x30, uc = 3, seq = 1, fo = 0x38; memcpy(r + 4, &uo, 2); memcpy(r + 6, &uc, 2); memcpy(r + 0x10, &seq, 2); memcpy(r + 0x14, &fo, 2); r[0x16] = 1; u32 al = 1024; memcpy(r + 0x1C, &al, 4);
        u16 usn = 0x7777; memcpy(r + uo, &usn, 2); memcpy(r + 510, &usn, 2); memcpy(r + 1022, &usn, 2); size_t pos = fo;
        { u32 t = 0x30, l = 0x68, cl = 66 + 8; u16 co = 24; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); u8* c = r + pos + 24; c[0] = 5; c[64] = 4; c[65] = 3; const char* n = "$MFT"; for (int i = 0; i < 4; i++) c[66 + 2 * i] = (u8)n[i]; pos += l; }
        { u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); u64 real = 4096; memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, 0x01, 0x04, 0x00}; memcpy(r + pos + 0x40, runs, 4); pos += l; }
        u32 end = 0xFFFFFFFF; memcpy(r + pos, &end, 4); pos += 8; memcpy(r + 0x18, &pos, 4);
        auto save = [&](const std::string& p) { std::ofstream f(p, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); };
        std::string lost = tmpdir() + "\\raw_lost.img", spare = tmpdir() + "\\raw_spare.img"; save(lost);
        { Volume v; std::string e; CHECK(v.open(lost, e)); auto f = detect(v); CHECK(dynamic_cast<NTFS*>(f.get()) != nullptr && f->cs == CS); CHECK(v.boot_note.find("$MFT") != std::string::npos);
          Bytes first; std::ifstream in(lost, std::ios::binary); first.resize(512); in.read(&first[0], 512); CHECK(first == Bytes(512, 0)); }   // nothing written
        memcpy(b + SZ - 512, bs, 512); save(spare);
        { Volume v; std::string e; CHECK(v.open(spare, e)); auto f = detect(v); CHECK(dynamic_cast<NTFS*>(f.get()) != nullptr); CHECK(v.boot_note.find("spare copy") != std::string::npos); }
        { Device d; std::string e; CHECK(d.open(spare, 512, true, e)); Plan pl = rawfix::plan_repair_boot(d, 0, SZ); apply_plan(d, pl, tmpdir() + "\\raw.frbk"); CHECK(d.read(0, 512) == Bytes((char*)bs, 512)); THROWS(rawfix::plan_repair_boot(d, 0, SZ)); }
        { Device d; std::string e; CHECK(d.open(lost, 512, false, e)); THROWS(rawfix::plan_repair_boot(d, 0, SZ)); }
    }
    {   // files that were never deleted: listed on request, copied exactly, previewed, saved and opened again (FAT32)
        const u64 CS = 512; Bytes img(128 * CS, 0); u8* b = (u8*)img.data(); u16 bps = 512, res = 2; u32 total = 128, fatsz = 1, root = 2;
        memcpy(b + 11, &bps, 2); b[13] = 1; memcpy(b + 14, &res, 2); b[16] = 1; memcpy(b + 32, &total, 4); memcpy(b + 36, &fatsz, 4); memcpy(b + 44, &root, 4); memcpy(b + 0x52, "FAT32   ", 8); b[510] = 0x55; b[511] = 0xAA;
        auto fat = [&](u32 c, u32 v) { memcpy(b + 2 * CS + c * 4, &v, 4); }; auto cl = [&](u32 c) { return b + (3 + c - 2) * CS; };
        fat(2, 0x0FFFFFFF); fat(5, 9); fat(9, 0x0FFFFFFF);                       // the file is in clusters 5 and 9 (fragmented)
        auto entry = [&](int i, const char* name, u8 first, u32 start, u32 size) { u8* e = cl(2) + i * 32; memcpy(e, name, 11); if (first) e[0] = first; e[11] = 0x20; u16 lo = (u16)start; memcpy(e + 26, &lo, 2); memcpy(e + 28, &size, 4); };
        entry(0, "LIVE    TXT", 0, 5, 700); entry(1, "GONE    TXT", 0xE5, 12, 10);
        std::string text(700, 'a'); for (int i = 0; i < 700; i++) text[i] = i % 50 == 49 ? '\n' : (char)('a' + i % 26);
        memcpy(cl(5), text.data(), 512); memcpy(cl(9), text.data() + 512, 188); memcpy(cl(12), "gone gone!", 10);
        std::string p = tmpdir() + "\\live.img"; { std::ofstream f(p, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
        Volume v; std::string e; CHECK(v.open(p, e)); auto fs = detect(v); CHECK(fs->name == "FAT32"); Control c; c.quiet = true;
        std::vector<Item> only; quick_scan(*fs, c, "", {}, true, only); CHECK(only.size() == 1 && !only[0].live);
        std::vector<Item> all; quick_scan(*fs, c, "", {}, true, all, true); CHECK(all.size() == 2);
        const Item* live = nullptr; for (auto& it : all) if (it.live) live = &it; CHECK(live && live->ext.size() == 2 && live->chance == 100);
        if (live) {
            auto dest = fsys::u8path(tmpdir() + "\\live_out"); std::error_code ec; fsys::remove_all(dest, ec);
            Result r = recover_item(*fs, *live, dest, true, true); CHECK(r.ok && r.warn.empty());       // its clusters are in use and must not be blanked
            std::ifstream in(fsys::u8path(r.dest), std::ios::binary); std::string got((std::istreambuf_iterator<char>(in)), {}); CHECK(got == text);
            auto pr = pv::make(*fs, *live); CHECK(pr.kind == "text" && pr.text.find("abcdefg") == 0 && !pr.partial);
            sf::Scan s; s.spec = p; s.label = "x"; s.id = sf::identify(v); s.items = all; std::wstring sp = wide(tmpdir() + "\\one.whscan"); CHECK(sf::save(sp, s));
            sf::Scan back; CHECK(sf::load(sp, back).empty()); CHECK(back.id == s.id && back.items.size() == 2);
            if (back.items.size() == 2) for (size_t i = 0; i < 2; i++) { CHECK(back.items[i].name == all[i].name && back.items[i].live == all[i].live && back.items[i].size == all[i].size && back.items[i].ext.size() == all[i].ext.size()); }
            fsys::resize_file(fsys::path(sp), fsys::file_size(fsys::path(sp)) - 3, ec); CHECK(!sf::load(sp, back).empty());
            Item bad = *live; bad.src_path = "C:\\Windows\\win.ini"; s.items = {bad}; CHECK(sf::save(sp, s) && sf::load(sp, back).empty() && back.items[0].src_path.empty() && back.items[0].unsupported);
        }
        Item img1; img1.has_inline = true; img1.inl = std::string("\x89PNG\r\n\x1a\n....", 12); img1.size = img1.inl.size(); CHECK(pv::make(*fs, img1).kind == "image");
        Item bin; bin.has_inline = true; bin.inl = std::string("MZ\0\0\1\2", 6); bin.size = 6; CHECK(pv::make(*fs, bin).kind == "hex");
        std::string xml = "<w:document><w:p><w:t>Ol&amp;a</w:t></w:p></w:document>"; CHECK(pv::xml_text(xml) == "Ol&a\r\n");
    }
    {   // NTFS: files that exist are listed with their folders and copied exactly, even though their clusters are in use
        const u64 CS = 4096; Bytes img(64 * CS, 0); u8* b = (u8*)img.data();
        memcpy(b + 3, "NTFS    ", 8); u16 bps = 512; memcpy(b + 11, &bps, 2); b[13] = 8; u64 tot = 64 * CS / 512 - 1, mft = 4; memcpy(b + 0x28, &tot, 8); memcpy(b + 0x30, &mft, 8); b[0x40] = 0xF6; b[510] = 0x55; b[511] = 0xAA;
        auto attr = [](u8* r, size_t& pos, u32 type, const Bytes& value) { u32 len = (u32)((24 + value.size() + 7) & ~7ull), cl = (u32)value.size(); u16 co = 24; memcpy(r + pos, &type, 4); memcpy(r + pos + 4, &len, 4); memcpy(r + pos + 16, &cl, 4); memcpy(r + pos + 20, &co, 2); memcpy(r + pos + 24, value.data(), value.size()); pos += len; };
        auto data = [](u8* r, size_t& pos, u8 clusters, u8 lcn, u64 real) { u32 t = 0x80, l = 0x48; memcpy(r + pos, &t, 4); memcpy(r + pos + 4, &l, 4); r[pos + 8] = 1; u16 ro = 0x40; memcpy(r + pos + 32, &ro, 2); memcpy(r + pos + 48, &real, 8); u8 runs[] = {0x11, clusters, lcn, 0}; memcpy(r + pos + 0x40, runs, 4); pos += l; };
        auto fname = [](u64 parent, const char* nm) { size_t n = strlen(nm); Bytes v(66 + n * 2, 0); u64 ref = parent | (1ull << 48); memcpy(&v[0], &ref, 8); v[64] = (char)n; v[65] = 1; for (size_t i = 0; i < n; i++) v[66 + 2 * i] = nm[i]; return v; };
        auto record = [&](u32 no, u16 flags, const std::function<void(u8*, size_t&)>& fill) { u8* r = b + mft * CS + no * 1024; memcpy(r, "FILE", 4); u16 uo = 0x30, uc = 3, seq = 1, fo = 0x38; memcpy(r + 4, &uo, 2); memcpy(r + 6, &uc, 2); memcpy(r + 0x10, &seq, 2); memcpy(r + 0x14, &fo, 2); memcpy(r + 0x16, &flags, 2); u32 al = 1024; memcpy(r + 0x1C, &al, 4); memcpy(r + 0x2C, &no, 4);
            u16 usn = 0x7777; memcpy(r + uo, &usn, 2); memcpy(r + 510, &usn, 2); memcpy(r + 1022, &usn, 2); size_t pos = fo; fill(r, pos); u32 end = 0xFFFFFFFF; memcpy(r + pos, &end, 4); pos += 8; memcpy(r + 0x18, &pos, 4); };
        record(0, 1, [&](u8* r, size_t& pos) { data(r, pos, 8, 4, 32 * 1024); });
        record(6, 1, [&](u8* r, size_t& pos) { data(r, pos, 1, 40, 8); }); memset(b + 40 * CS, 0xFF, 8);      // $Bitmap: everything in use
        record(29, 3, [&](u8* r, size_t& pos) { attr(r, pos, 0x30, fname(5, "Docs")); });
        record(30, 1, [&](u8* r, size_t& pos) { attr(r, pos, 0x30, fname(29, "small.txt")); attr(r, pos, 0x80, Bytes("hello")); });
        record(31, 1, [&](u8* r, size_t& pos) { attr(r, pos, 0x30, fname(29, "big.bin")); data(r, pos, 2, 20, 6000); });
        for (int i = 0; i < 6000; i++) img[20 * CS + i] = (char)(i * 13 + 1);
        std::string p = tmpdir() + "\\live_ntfs.img"; { std::ofstream f(p, std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
        Volume v; std::string e; CHECK(v.open(p, e)); auto fs = detect(v); CHECK(fs->name == "NTFS" && fs->has_bitmap); Control c; c.quiet = true;
        std::vector<Item> only; quick_scan(*fs, c, "", {}, true, only); CHECK(only.empty());
        std::vector<Item> all; quick_scan(*fs, c, "", {}, true, all, true); CHECK(all.size() == 2);
        auto dest = fsys::u8path(tmpdir() + "\\live_ntfs_out"); std::error_code ec; fsys::remove_all(dest, ec);
        for (auto& it : all) { CHECK(it.live && it.chance == 100 && it.path == "\\Docs"); Result r = recover_item(*fs, it, dest, true, true); CHECK(r.ok && r.warn.empty());
            std::ifstream in(fsys::u8path(r.dest), std::ios::binary); std::string got((std::istreambuf_iterator<char>(in)), {}); CHECK(got == (it.name == "big.bin" ? img.substr(20 * CS, 6000) : Bytes("hello"))); }
    }
    {   // deep scan sizers: TIFF, PSD, AIFF, MIDI end exactly where the file ends
        auto run = [](const Bytes& file, const std::string& ext) { std::string p = tmpdir() + "\\sig.bin"; { std::ofstream f(p, std::ios::binary); Bytes all = file + Bytes(8192, 'z'); f.write(all.data(), (std::streamsize)all.size()); }
            Volume v; std::string e; if (!v.open(p, e)) return false; Reader r(v, 512); for (auto& s : sigs()) if (s.sizer && s.match(U(file) + s.lead, file.size() - s.lead)) { auto z = s.sizer(r, 0, s.lim); return z && z->size == file.size() && z->ext == ext; } return false; };
        auto le = [](u32 v, int n) { Bytes b; for (int i = 0; i < n; i++) b += (char)(v >> (8 * i)); return b; }; auto be = [](u32 v, int n) { Bytes b; for (int i = n - 1; i >= 0; i--) b += (char)(v >> (8 * i)); return b; };
        Bytes tif = Bytes("II*\0", 4) + le(8, 4) + le(2, 2) + le(273, 2) + le(4, 2) + le(1, 4) + le(38, 4) + le(279, 2) + le(4, 2) + le(1, 4) + le(100, 4) + le(0, 4) + Bytes(100, 'p'); CHECK(run(tif, "tif"));
        Bytes psd = Bytes("8BPS", 4) + be(1, 2) + Bytes(6, 0) + be(3, 2) + be(4, 4) + be(5, 4) + be(8, 2) + be(3, 2) + be(0, 4) + be(0, 4) + be(0, 4) + be(0, 2) + Bytes(60, 'c'); CHECK(run(psd, "psd"));
        Bytes aif = Bytes("FORM", 4) + be(40, 4) + Bytes("AIFF", 4) + Bytes(36, 's'); CHECK(run(aif, "aiff"));
        Bytes mid = Bytes("MThd", 4) + be(6, 4) + be(0, 2) + be(1, 2) + be(96, 2) + Bytes("MTrk", 4) + be(4, 4) + Bytes("\x00\xff\x2f\x00", 4); CHECK(run(mid, "mid"));
    }
    {   // Crypt: the result can go to another folder when the source folder refuses new files
        std::wstring base = wide(tmpdir()), src = base + L"\\wc_src", dst = base + L"\\wc_dst"; CreateDirectoryW(src.c_str(), 0); CreateDirectoryW(dst.c_str(), 0); { std::ofstream f(fsys::u8path(whc::u8s(src) + "\\a.txt"), std::ios::binary); f << "abc"; }
        CHECK(whc::can_write(dst) && !whc::can_write(base + L"\\wc_missing")); Control c; auto e = whc::encrypt({src + L"\\a.txt"}, L"password123", false, c, 10, dst); CHECK(whc::parent_of(e.output) == whc::full_path(dst));
        auto d = whc::decrypt(e.output, L"password123", c, src); CHECK(whc::parent_of(d.output) == whc::full_path(src));
    }
    {   // Converter: archives, audio and images, with what Windows ships
        namespace fsn = std::filesystem; Control c; fsn::path d = fsn::path(wide(tmpdir())) / L"conv"; fsn::remove_all(d); fsn::create_directories(d / L"pasta");
        auto spit = [](const fsn::path& p, const Bytes& b) { std::ofstream f(p, std::ios::binary); f.write(b.data(), (std::streamsize)b.size()); };
        auto slurp = [](const fsn::path& p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); };
        spit(d / L"pasta" / L"a b.txt", "hello hello hello");
        try {
            auto zip = cv::convert_archive(d / L"pasta", L"zip", d, c), sz = cv::convert_archive(zip, L"7z", d, c), tgz = cv::convert_archive(sz, L"tar.gz", d, c), dir = cv::convert_archive(tgz, L"folder", d, c);
            CHECK(slurp(dir / L"pasta" / L"a b.txt") == "hello hello hello");
            auto gz = cv::convert_archive(d / L"pasta" / L"a b.txt", L"gz", d, c), back = cv::convert_archive(gz, L"folder", d, c); CHECK(slurp(back / L"a b.txt") == "hello hello hello");
            auto again = cv::convert_archive(d / L"pasta", L"zip", d, c); CHECK(again != zip);   // never overwrites
            Bytes wav; auto le = [&](u32 v, int n) { for (int i = 0; i < n; i++) wav += (char)(v >> (8 * i)); }; const u32 N = 44100 * 4;
            wav += "RIFF"; le(36 + N, 4); wav += "WAVEfmt "; le(16, 4); le(1, 2); le(2, 2); le(44100, 4); le(44100 * 4, 4); le(4, 2); le(16, 2); wav += "data"; le(N, 4);
            for (u32 i = 0; i < N / 2; i++) le((u32)((i / 50 % 2) ? 3000 : -3000), 2); spit(d / L"tone.wav", wav);
            for (const wchar_t* f : {L"mp3", L"m4a", L"wma", L"flac"}) { auto o = cv::convert_media(d / L"tone.wav", f, d, c); auto w = cv::convert_media(o, L"wav", d, c); u64 n = fsn::file_size(w); CHECK(n > N * 9 / 10 && n < N * 12 / 10); }
            Bytes bmp = "BM"; auto lb = [&](u32 v, int n) { for (int i = 0; i < n; i++) bmp += (char)(v >> (8 * i)); }; lb(54 + 16, 4); lb(0, 4); lb(54, 4); lb(40, 4); lb(2, 4); lb(2, 4); lb(1, 2); lb(24, 2); lb(0, 4); lb(16, 4); lb(0, 4); lb(0, 4); lb(0, 4); lb(0, 4); bmp += Bytes(16, (char)200); spit(d / L"p.bmp", bmp);
            auto png = cv::convert_image(d / L"p.bmp", L"png", d); CHECK(slurp(png).substr(1, 3) == "PNG"); auto jpg = cv::convert_image(png, L"jpg", d); CHECK((u8)slurp(jpg)[0] == 0xFF); auto ico = slurp(cv::convert_image(png, L"ico", d)); CHECK(ico.size() > 100 && ico[2] == 1 && ico[4] == 4);
        } catch (std::exception& e) { printf("converter: %s\n", e.what()); CHECK(false); }
        // bulk rename: rules, filters, conflicts, shifted numbering and undo
        try {
            auto r = d / L"ren"; fsn::create_directories(r / L"sub");
            spit(d / L"ren\\F\u00e9rias  na Praia.JPG", "1"); spit(d / L"ren\\sub\\outra foto.jpg", "22"); spit(d / L"ren\\nota.txt", "3");
            rn::Filter f; f.exts = L"jpg"; rn::Rules ru; ru.noAccents = true; ru.spaces = 1; ru.casing = 1; ru.lowerExt = true; ru.number = 2;
            auto plan = rn::plan(r, f, ru, c); for (auto& it : plan) { for (wchar_t ch : it.from.filename().wstring() + L" -> " + it.to) printf(ch < 128 ? "%c" : "<%04X>", ch); printf("\n"); } CHECK(plan.size() == 2 && plan[0].to == L"ferias_na_praia - 001.jpg" && plan[1].to == L"outra_foto - 001.jpg");
            auto journal = d / L"undo.txt"; CHECK(rn::apply(plan, journal, c) == 2 && fsn::exists(r / L"sub" / L"outra_foto - 001.jpg"));
            CHECK(rn::undo(journal, c) == 2 && fsn::exists(r / L"sub" / L"outra foto.jpg") && !fsn::exists(journal)); THROWS(rn::undo(journal, c));
            // "1.txt" -> "2.txt" while "2.txt" -> "3.txt"
            auto n = d / L"shift"; fsn::create_directories(n); spit(d / L"shift\\1.txt", "one"); spit(d / L"shift\\2.txt", "two");
            rn::Rules sh; sh.regex = true; sh.find = L"^.*$"; sh.replace = L""; sh.number = 1; sh.start = 2; sh.digits = 1;
            CHECK(rn::apply(rn::plan(n, {}, sh, c), journal, c) == 2 && slurp(n / L"2.txt") == "one" && slurp(n / L"3.txt") == "two");
            // nothing is overwritten, and two files cannot get one name
            rn::Filter only; only.contains = L"2"; rn::Rules to3; to3.find = L"2"; to3.replace = L"3";
            auto blocked = rn::plan(n, only, to3, c); CHECK(blocked.size() == 1 && blocked[0].problem && rn::apply(blocked, journal, c) == 0);
            rn::Rules same; same.regex = true; same.find = L"\\d"; same.replace = L"x"; auto two = rn::plan(n, {}, same, c); CHECK(two.size() == 2 && !two[0].problem && two[1].problem);
            rn::Rules bad; bad.prefix = L"a:"; CHECK(rn::plan(n, {}, bad, c)[0].problem);
            rn::Filter big; big.minKb = 1; CHECK(rn::plan(n, big, ru, c).empty()); rn::Filter old; old.to = L"2000-01-01"; CHECK(rn::plan(n, old, ru, c).empty());
            rn::Rules broken; broken.regex = true; broken.find = L"("; THROWS(rn::plan(n, {}, broken, c)); THROWS(rn::plan(L"C:\\Windows\\System32", {}, ru, c));
        } catch (std::exception& e) { printf("rename: %s\n", e.what()); CHECK(false); }
        // mass conversion: the source tree is rebuilt in the destination and a second run converts nothing
        try {
            auto src = d / L"lote", out = d / L"saida"; fsn::create_directories(src / L"a" / L"b"); fsn::copy_file(d / L"tone.wav", src / L"um.wav"); fsn::copy_file(d / L"tone.wav", src / L"a" / L"b" / L"dois.wav"); fsn::copy_file(d / L"tone.wav", src / L"a" / L"b" / L"dois.flac");
            spit(d / L"lote\\a\\notes.txt", "x");
            {   // audio tracks: what FFmpeg prints, the choice by language and by position, and the fallback
                auto t = cv::parse_tracks("  Stream #0:0[0x1](und): Video: h264\n  Stream #0:1[0x2](por): Audio: aac, stereo (default)\n    Metadata:\n      title           : Dublado\n  Stream #0:2(eng): Audio: ac3\n  Stream #0:3: Audio: mp3\n  Stream #0:4(eng): Subtitle: subrip\n");
                CHECK(t.size() == 3 && t[0].lang == "por" && t[0].title == "Dublado" && t[1].lang == "eng" && t[2].lang.empty());
                CHECK(cv::track_key(t[2], 2) == "#3" && cv::lang_key("fra") == "fre");
                cv::MediaOpts m; m.tracks = {"eng", "#3"};
                auto a = cv::map_args(L"mp4", m, t);
                CHECK(std::find(a.begin(), a.end(), L"0:a:1") != a.end() && std::find(a.begin(), a.end(), L"0:a:2") != a.end() && std::find(a.begin(), a.end(), L"0:a:0") == a.end());
                m.tracks = {"jpn"}; CHECK(cv::map_args(L"mp4", m, t).empty());
                m.allTracks = true; CHECK(!cv::map_args(L"mkv", m, t).empty());
            }
            {   // after installing a program, PATH is read again: what was there stays, and the winget folder is added
                wchar_t before[32768] = {}; GetEnvironmentVariableW(L"PATH", before, 32768); cv::refresh_path();
                wchar_t after[32768] = {}; GetEnvironmentVariableW(L"PATH", after, 32768); std::wstring a = after;
                CHECK(a.rfind(before, 0) == 0 && a.find(L"\\Microsoft\\WinGet\\Links") != std::wstring::npos); SetEnvironmentVariableW(L"PATH", before);
            }
            cv::MediaOpts o; o.audioKbps = 128; o.channels = 1;
            auto jobs = cv::plan_media({src.wstring()}, out, L"mp3", false, true, c); CHECK(jobs.size() == 3);
            for (auto& j : jobs) CHECK(!cv::run_job(j, L"mp3", o, c).empty());
            CHECK(fsn::exists(out / L"um.mp3") && fsn::exists(out / L"a" / L"b" / L"dois.mp3") && fsn::exists(out / L"a" / L"b" / L"dois (2).mp3") && !fsn::exists(out / L"a" / L"notes.mp3"));
            for (auto& j : cv::plan_media({src.wstring()}, out, L"mp3", false, true, c)) CHECK(cv::run_job(j, L"mp3", o, c).empty());
            CHECK(cv::plan_media({src.wstring()}, out, L"mp3", false, false, c).size() == 1);
            THROWS(cv::plan_media({src.wstring()}, {}, L"mp3", false, true, c)); THROWS(cv::plan_media({src.wstring()}, src / L"x", L"mp3", false, true, c));
            { cv::Com com; o.sampleRate = 48000; cv::media_native(d / L"tone.wav", d / L"native.wav", L"wav", c, o); cv::media_native(d / L"tone.wav", d / L"native.mp3", L"mp3", c, o); CHECK(fsn::file_size(d / L"native.mp3") > 1000); }
            if (!cv::ffmpeg().empty()) {
                std::wstring ff = cv::ffmpeg(); CHECK(cv::run(ff, {L"-nostdin", L"-loglevel", L"error", L"-f", L"lavfi", L"-i", L"testsrc=size=1280x720:rate=60:duration=1", L"-pix_fmt", L"yuv420p", (d / L"clip.mp4").wstring()}, c) == 0);
                auto size = [&](const fsn::path& f) { std::string s; cv::run(ff, {L"-nostdin", L"-hide_banner", L"-i", f.wstring()}, c, &s); return s; };
                cv::MediaOpts v; v.maxSide = 360; v.maxFps = 30; v.quality = 3;
                // two audio languages: only the chosen one stays, and a language that is not there keeps the main audio
                CHECK(cv::run(ff, {L"-nostdin", L"-loglevel", L"error", L"-f", L"lavfi", L"-i", L"testsrc=size=320x240:rate=30:duration=1", L"-f", L"lavfi", L"-i", L"sine=duration=1", L"-f", L"lavfi", L"-i", L"sine=frequency=880:duration=1", L"-map", L"0", L"-map", L"1", L"-map", L"2", L"-metadata:s:a:0", L"language=por", L"-metadata:s:a:1", L"language=eng", L"-pix_fmt", L"yuv420p", (d / L"two.mkv").wstring()}, c) == 0);
                CHECK(cv::audio_tracks(d / L"two.mkv", c).size() == 2);
                bool missed = false; cv::MediaOpts k; k.tracks = {"eng"}; k.noTrack = &missed;
                auto kept = cv::audio_tracks(cv::convert_media(d / L"two.mkv", L"mp4", d, c, k), c); CHECK(kept.size() == 1 && cv::lang_key(kept[0].lang) == "eng" && !missed);
                k.tracks = {"jpn"}; CHECK(cv::audio_tracks(cv::convert_media(d / L"two.mkv", L"mov", d, c, k), c).size() == 1 && missed);
                cv::MediaOpts both; both.allTracks = true; CHECK(cv::audio_tracks(cv::convert_media(d / L"two.mkv", L"mkv", d, c, both, L"both"), c).size() == 2);
                for (const wchar_t* f : {L"m4v", L"mpg", L"ts", L"flv", L"3gp", L"gif"}) CHECK(fsn::file_size(cv::convert_media(d / L"two.mkv", f, d, c)) > 500);
                for (const wchar_t* f : {L"aac", L"m4b", L"aiff", L"ac3", L"mp2"}) CHECK(fsn::file_size(cv::convert_media(d / L"two.mkv", f, d, c)) > 500);
                for (const wchar_t* f : {L"webp", L"tga"}) CHECK(fsn::file_size(cv::convert_image(d / L"p.bmp", f, d)) > 10);
                auto a = size(cv::convert_media(d / L"clip.mp4", L"mp4", d, c, v)); CHECK(a.find("640x360") != std::string::npos && a.find("30 fps") != std::string::npos);
                { cv::Com com; cv::media_native(d / L"clip.mp4", d / L"native.mp4", L"mp4", c, v); } auto b = size(d / L"native.mp4"); CHECK(b.find("640x360") != std::string::npos && b.find("30 fps") != std::string::npos);
            }
        } catch (std::exception& e) { printf("batch: %s\n", e.what()); CHECK(false); }
        THROWS(cv::convert_media(d / L"p.bmp", L"mp3", d, c)); THROWS(cv::convert_archive(d / L"p.bmp", L"folder", d, c));
    }
    {   // Converter: disk images go to VHD, VHDX and VMDK and come back identical
        namespace fsn = std::filesystem; Control c; fsn::path d = fsn::path(wide(tmpdir())) / L"dimg"; fsn::remove_all(d); fsn::create_directories(d);
        Bytes img(8 * MB, 0); for (size_t i = 0; i < img.size(); i += 7) img[i] = (char)(i * 31 >> 3); { std::ofstream f(d / L"disk.img", std::ios::binary); f.write(img.data(), (std::streamsize)img.size()); }
        auto slurp = [](const fsn::path& p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); };
        for (const wchar_t* fmt : {L"vhd", L"vhdx", L"vmdk", L"img.gz"}) try {
            auto o = cv::convert_disk(d / L"disk.img", fmt, d, c); auto back = cv::convert_disk(o, L"img", d, c); CHECK(slurp(back) == img);
        } catch (std::exception& e) { printf("disk image %ls: %s\n", fmt, e.what()); CHECK(false); }
        int left = 0; for (auto& e : fsn::directory_iterator(d)) if (e.path().filename().wstring()[0] == L'~') left++; CHECK(left == 0);
        THROWS(cv::convert_disk(d / L"disk.img", L"iso", d, c));
    }
    {   // Move by type: keeps the tree or flattens with numbers, never overwrites, leaves other types alone
        namespace fsn = std::filesystem; Control c; fsn::path d = fsn::path(wide(tmpdir())) / L"mv"; fsn::remove_all(d); for (auto x : {L"src\\a", L"src\\b", L"tree", L"flat"}) fsn::create_directories(d / x);
        auto spit = [&](const fsn::path& p, const char* t) { std::ofstream f(d / p, std::ios::binary); f << t; }; auto slurp = [&](const fsn::path& p) { std::ifstream f(d / p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); };
        spit(L"src\\a\\v.MP4", "A"); spit(L"src\\b\\v.mp4", "B"); spit(L"src\\a\\note.txt", "n"); spit(L"flat\\v.MP4", "old"); std::vector<std::string> err;
        auto p = mv::plan(d / L"src", d / L"tree", {"mp4"}, true, c); CHECK(p.size() == 2); CHECK(mv::apply(p, c, err) == 2 && slurp(L"tree\\a\\v.MP4") == "A" && slurp(L"tree\\b\\v.mp4") == "B" && fsn::exists(d / L"src\\a\\note.txt"));
        auto q = mv::plan(d / L"tree", d / L"flat", {"mp4"}, false, c); CHECK(mv::apply(q, c, err) == 2 && slurp(L"flat\\v.MP4") == "old" && slurp(L"flat\\2_v.MP4") == "A" && slurp(L"flat\\3_v.mp4") == "B" && err.empty());
        THROWS(mv::plan(d / L"src", d / L"src", {"mp4"}, true, c)); THROWS(mv::plan(d / L"src", d / L"tree", {}, true, c));
    }
    {   // Converter: documents and data
        namespace fsn = std::filesystem; Control c; fsn::path d = fsn::path(wide(tmpdir())) / L"docs"; fsn::remove_all(d); fsn::create_directories(d);
        auto spit = [&](const wchar_t* n, const std::string& b) { std::ofstream f(d / n, std::ios::binary); f << b; return d / n; }; auto slurp = [](const fsn::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); };
        try {
            auto csv = spit(L"t.csv", "name;code;qty\r\n\"Ana; B\";007;12\r\n\"say \"\"hi\"\"\";x<y;3.5\r\n"); cv::Table orig = cv::parse_csv(slurp(csv)); CHECK(orig.size() == 3 && orig[1][0] == "Ana; B" && orig[2][0] == "say \"hi\"");
            auto js = cv::convert_file(csv, L"json", d, c); CHECK(cv::json_to_table(slurp(js)) == orig);
            auto xl = cv::convert_file(js, L"xlsx", d, c); CHECK(cv::xlsx_to_table(xl, d, c) == orig);
            CHECK(slurp(cv::convert_file(xl, L"html", d, c)).find("x&lt;y") != std::string::npos);
            CHECK(slurp(cv::convert_file(xl, L"xml", d, c)).find("x&lt;y") != std::string::npos);
            for (const wchar_t* f : {L"tsv", L"md", L"yaml", L"sql"}) CHECK(slurp(cv::convert_file(xl, f, d, c)).find("x<y") != std::string::npos);
            auto txt = spit(L"n.txt", "first & <second>\r\nthird\r\n"), docx = cv::convert_file(txt, L"docx", d, c); auto work = d / L"w"; fsn::create_directories(work); CHECK(cv::read_text(cv::docx_to_text(docx, work, c)).find("first & <second>\r\nthird") == 0);
            CHECK(slurp(cv::convert_file(spit(L"m.md", "# Title\n\n- one\n"), L"html", d, c)).find("<h1>Title</h1>\n<ul>\n<li>one</li>") != std::string::npos);
            CHECK(cv::html_to_text("<style>a{}</style><p>a &amp; b</p><p>c</p>") == "a & b\r\nc\r\n");
            auto vtt = cv::convert_file(spit(L"s.srt", "1\r\n00:00:01,500 --> 00:00:02,000\r\nhi\r\n"), L"vtt", d, c); CHECK(slurp(vtt).find("00:00:01.500 --> 00:00:02.000") != std::string::npos);
            CHECK(slurp(cv::convert_file(vtt, L"srt", d, c)).find("00:00:01,500 --> 00:00:02,000\r\nhi") != std::string::npos);
            Bytes bmp = "BM"; auto lb = [&](u32 v, int n) { for (int i = 0; i < n; i++) bmp += (char)(v >> (8 * i)); }; lb(70, 4); lb(0, 4); lb(54, 4); lb(40, 4); lb(2, 4); lb(2, 4); lb(1, 2); lb(24, 2); lb(0, 4); lb(16, 4); lb(0, 4); lb(0, 4); lb(0, 4); lb(0, 4); bmp += Bytes(16, (char)90);
            auto pdf = slurp(cv::image_to_pdf(spit(L"p.bmp", bmp), d)); CHECK(pdf.rfind("%PDF-1.4", 0) == 0 && pdf.find("/DCTDecode") != std::string::npos && pdf.find("%%EOF") != std::string::npos);
        } catch (std::exception& e) { printf("documents: %s\n", e.what()); CHECK(false); }
        THROWS(cv::convert_file(d / L"t.csv", L"srt", d, c)); THROWS(cv::json_to_table("{bad"));
    }
    { // steganography (both methods) and free space wipe
        namespace sfs = std::filesystem; std::error_code ec; sfs::path d = sfs::u8path(tmpdir() + "\\stego"); sfs::remove_all(d, ec); sfs::create_directories(d); Control c; c.quiet = true;
        auto slurp = [](const sfs::path& p) { std::ifstream f(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
        auto spit = [&](const wchar_t* n, const std::string& v) { std::ofstream(d / n, std::ios::binary) << v; return (d / n).wstring(); };
        try {
            auto secret = spit(L"secret.txt", "the secret"), video = spit(L"v.mp4", std::string(1000, 'v'));
            auto out = stg::hide(video, {secret}, "a message", L"password123", false, L"", c);
            CHECK(slurp(out).compare(0, 1000, std::string(1000, 'v')) == 0 && slurp(out).compare(1004, 4, "free") == 0);
            sfs::path got = stg::reveal(out, L"password123", L"", c); int found = 0;
            for (auto& e : sfs::recursive_directory_iterator(got.has_extension() ? got.parent_path() : got)) if (e.is_regular_file()) { auto t = slurp(e.path()); if (t == "the secret" || t == "a message") found++; }
            CHECK(found >= 2);
            std::string bmp = "BM"; auto lb = [&](u32 v, int n) { for (int i = 0; i < n; i++) bmp += (char)(v >> (8 * i)); }; lb(30054, 4); lb(0, 4); lb(54, 4); lb(40, 4); lb(100, 4); lb(100, 4); lb(1, 2); lb(24, 2); lb(0, 4); lb(30000, 4); lb(0, 4); lb(0, 4); lb(0, 4); lb(0, 4); bmp += std::string(30000, (char)90);
            auto png = stg::hide(spit(L"p.bmp", bmp), {secret}, "", L"password123", true, L"", c); CHECK(sfs::path(png).extension() == L".png");
            stg::Bytes pl; CHECK(!stg::from_end(png, pl) && stg::from_pixels(png, pl) && !pl.empty());
            THROWS(stg::reveal(png, L"wrong password", L"", c)); THROWS(stg::reveal(secret, L"password123", L"", c));
        } catch (std::exception& e) { printf("stego: %s\n", e.what()); CHECK(false); }
        auto w = shd::wipe_free_space(d.wstring(), c, 6u << 20); CHECK(w.bytes == (6u << 20) && w.errors.empty());
        for (auto& e : sfs::directory_iterator(d)) CHECK(e.path().filename().wstring().rfind(L"whitehats-wipe-", 0) != 0);
        sfs::remove_all(d, ec);
    }
    { // hashes, codes, ciphers and signatures
        namespace sfs = std::filesystem; std::error_code ec;
        try {
            auto dg = [](const std::string& t) { cdc::Bytes d(t.begin(), t.end()); return cdc::digests([d] { auto h = std::make_shared<cdc::Bytes>(d); auto r = cdc::mem_reader(*h); return std::function<size_t(u8*, size_t)>([h, r](u8* b, size_t n) { return r(b, n); }); }); };
            auto v = dg("abc"); auto val = [&](const char* n) { for (auto& x : v) if (!strcmp(x.name, n)) return x.value; return std::wstring(); };
            CHECK(val("MD5") == L"900150983cd24fb0d6963f7d28e17f72"); CHECK(val("SHA-1") == L"a9993e364706816aba3e25717850c26c9cd0d89d"); CHECK(val("SHA-256") == L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
            CHECK(val("SHA3-256") == L"3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532"); CHECK(val("CRC32") == L"352441c2");
            auto r = [](int m, const wchar_t* t, const wchar_t* k = L"", bool d = false) { return cdc::run(m, t, k, d); };
            CHECK(r(cdc::M_B64, L"hello") == L"aGVsbG8="); CHECK(r(cdc::M_B32, L"foo") == L"MZXW6==="); CHECK(r(cdc::M_MORSE, L"sos") == L"... --- ..."); CHECK(r(cdc::M_CAESAR, L"abc") == L"def");
            CHECK(r(cdc::M_VIGENERE, L"ATTACKATDAWN", L"LEMON") == L"LXFOPVEFRNHR"); CHECK(r(cdc::M_RAIL, L"WEAREDISCOVERED", L"3") == L"WECRERDSOEEAIVD"); CHECK(r(cdc::M_XOR, L"a", L"a") == L"00");
            const wchar_t* sample = L"Ola mundo 123"; int bad = 0;
            for (int m = 0; m < cdc::M_COUNT; m++) {
                const wchar_t* key = m == cdc::M_AFFINE ? L"5,8" : m == cdc::M_CAESAR || m == cdc::M_RAIL ? L"4" : L"segredo";
                std::wstring back = cdc::run(m, cdc::run(m, sample, key, false), key, true), want = sample;
                if (m == cdc::M_MORSE || m == cdc::M_NATO || m == cdc::M_A1Z26 || m == cdc::M_BRAILLE || m == cdc::M_BACON || m == cdc::M_POLYBIUS || m == cdc::M_PLAYFAIR || m == cdc::M_LEET) continue;   // these lose case, spaces or digits by design
                if (back != want) { bad++; printf("method %d failed\n", m); }
            }
            CHECK(bad == 0); CHECK(r(cdc::M_BRAILLE, r(cdc::M_BRAILLE, L"abc 12").c_str(), L"", true) == L"abc 12");
            THROWS(cdc::open_text(cdc::seal_text(0, L"x", L"right"), L"wrong"));
            sfs::path d = sfs::u8path(tmpdir() + "\\sign"); sfs::remove_all(d, ec); sfs::create_directories(d);
            std::ofstream(d / L"doc.txt") << "contract";
            auto fp = sig::create_keys(d, L"me", L"password123"); CHECK(fp.size() == 39);
            auto sf = sig::sign(d / L"doc.txt", d / L"me.whkey", L"password123"); auto ok = sig::verify(d / L"doc.txt", sf, d / L"me.whpub"); CHECK(ok.intact && ok.trusted && ok.signer == fp);
            sig::create_keys(d, L"other", L"password123"); auto o = sig::verify(d / L"doc.txt", sf, d / L"other.whpub"); CHECK(o.intact && !o.trusted);
            std::ofstream(d / L"doc.txt", std::ios::app) << "!"; CHECK(!sig::verify(d / L"doc.txt", sf).intact);
            THROWS(sig::sign(d / L"doc.txt", d / L"me.whkey", L"wrongpassword")); sfs::remove_all(d, ec);
        } catch (std::exception& e) { printf("codes: %s\n", e.what()); CHECK(false); }
    }
    {   // WhiteHats Devices: API answers, commands and the files of a board
        try {
            auto j = dv::parse(R"({"data":[{"uid":"01a","online":true,"reported":{"relay1":false,"temp":24.5},"name":"Port\u00e3o \ud83d\ude00"}],"interval":5})");
            CHECK(j["data"].arr.size() == 1 && j["data"].arr[0]["online"].b && j["interval"].str() == "5");
            CHECK(j["data"].arr[0]["reported"]["temp"].str() == "24.5" && j["data"].arr[0]["name"].str() == "Port\xC3\xA3o \xF0\x9F\x98\x80");
            CHECK(dv::parse(dv::quote("a\"b\\c\n\x01")).str() == "a\"b\\c\n\x01");
            THROWS(dv::parse("{\"a\":")); THROWS(dv::parse("<html>")); THROWS(dv::parse(std::string(500, '[')));
            CHECK(dv::parseServer("https://whitehats.com.br/").port == 443 && dv::parseServer("whitehats.com.br/x").https);
            CHECK(dv::parseServer("http://localhost:8000").port == 8000);
            THROWS(dv::parseServer("http://example.com")); THROWS(dv::parseServer("https://a b")); THROWS(dv::parseServer("https://user@host"));
            CHECK(dv::outputCommand("light01", "on") == "light 01 on" && dv::outputCommand("relay2", "off") == "relay 2 off");
            CHECK(dv::outputCommand("door", "on") == "door open" && dv::outputCommand("fan", "toggle") == "fan toggle" && dv::outputCommand("relay", "on") == "relay on");
            auto o = dv::parseOutputs("fan 5 low\r\n\r\nLED 2 pwm\r\n"); CHECK(o.size() == 2 && o[0].activeLow && !o[0].pwm && o[1].name == "led" && o[1].pwm);
            THROWS(dv::parseOutputs("fan")); THROWS(dv::parseOutputs("fan x")); THROWS(dv::parseOutputs("a 1\nb 1")); THROWS(dv::parseOutputs("status 4")); THROWS(dv::parseOutputs(""));
            dv::Board b{"net \"x\"", "p\\w", "https://whitehats.com.br", "Garage", "whk_abc", "-----BEGIN CERTIFICATE-----\r\nAAAA\r\n-----END CERTIFICATE-----\r\n", o};
            auto h = dv::secretsHeader(b);
            CHECK(h.find("#define WIFI_SSID \"net \\\"x\\\"\"") != std::string::npos && h.find("{\"fan\", 5, true, false, false},") != std::string::npos && h.find('\r') == std::string::npos);
            b.apiKey = "password"; THROWS(dv::secretsHeader(b)); b.apiKey = "whk_abc"; b.server = "http://localhost"; THROWS(dv::secretsHeader(b));
            std::filesystem::path f = std::filesystem::u8path(tmpdir() + "\\devices.dat"); dv::Session s{"https://x.test", "token123", "Me"}, r;
            CHECK(dv::saveSession(f, s) && dv::loadSession(f, r) && r.server == s.server && r.token == s.token && r.who == s.who);
            { std::ifstream in(f, std::ios::binary); std::string raw((std::istreambuf_iterator<char>(in)), {}); CHECK(raw.find("token123") == std::string::npos); }
            std::filesystem::remove(f);
        } catch (std::exception& e) { printf("devices: %s\n", e.what()); CHECK(false); }
    }
    {   // Bootable USB writer: target rules, image kind, raw copy + verification and the file copy
        try {
            DiskInfo d; d.number = 2; d.size = 16ull << 30; d.bus = "USB"; CHECK(usbw::target_problem(d).empty());
            d.boot = true; CHECK(!usbw::target_problem(d).empty()); d.boot = false;
            d.readonly = true; CHECK(!usbw::target_problem(d).empty()); d.readonly = false;
            d.bus = "SATA"; CHECK(!usbw::target_problem(d).empty()); d.removable = true; CHECK(usbw::target_problem(d).empty());
            d.size = 0; CHECK(!usbw::target_problem(d).empty());

            Bytes sec(512, 0); CHECK(!usbw::has_partition_table(sec) && !usbw::prefers_raw(L"x\\win.ISO", sec) && usbw::prefers_raw(L"x\\disk.img", sec));
            sec[510] = 0x55; sec[511] = (char)0xAA; CHECK(!usbw::has_partition_table(sec));
            sec[446] = (char)0x80; sec[450] = 0x17; sec[458] = 1; CHECK(usbw::has_partition_table(sec) && usbw::prefers_raw(L"linux.iso", sec));

            std::wstring a = wide(tmpdir() + "\\usb_src.img"), b = wide(tmpdir() + "\\usb_dst.img"); const u64 size = 2 * usbw::CHUNK + 777;
            { std::ofstream f(std::filesystem::path(a), std::ios::binary); for (u64 i = 0; i < size; i++) f.put((char)(i * 7 + i / 4096)); }
            auto open = [](const std::wstring& p, DWORD disp) { return usbw::File(CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, 0, disp, 0, 0)); };
            { usbw::File in = open(a, OPEN_EXISTING), out = open(b, CREATE_ALWAYS); Control c; c.quiet = true;
              usbw::raw_write(in.h, out.h, size, 512, c); usbw::raw_verify(in.h, out.h, size, 512, c);
              CHECK(usbw::file_size(out.h) == (size + 511) / 512 * 512);
              u8 bad = 0x5A; usbw::write_exact(out.h, usbw::CHUNK + 9, &bad, 1); THROWS(usbw::raw_verify(in.h, out.h, size, 512, c));
              c.cancel = true; THROWS(usbw::raw_write(in.h, out.h, size, 512, c)); }

            auto root = std::filesystem::u8path(tmpdir() + "\\usb_tree"); std::error_code ec; std::filesystem::remove_all(root, ec);
            std::filesystem::create_directories(root / L"src" / L"EFI" / L"BOOT"); std::filesystem::create_directories(root / L"src" / L"sources"); std::filesystem::create_directories(root / L"dst");
            std::ofstream(root / L"src" / L"EFI" / L"BOOT" / L"BOOTX64.EFI") << "boot"; std::ofstream(root / L"src" / L"sources" / L"install.wim") << "wim"; std::ofstream(root / L"src" / L"empty.txt");
            std::wstring from = (root / L"src").wstring() + L"\\", to = (root / L"dst").wstring() + L"\\";
            auto k = usbw::inspect(from); CHECK(k.windows && k.uefi && k.split.empty() && k.files.size() == 3 && k.total == 7);
            Control c; c.quiet = true; usbw::copy_tree(from, to, k, c); CHECK(usbw::inspect(to).total == 7);
            std::filesystem::remove_all(root, ec); std::filesystem::remove(a, ec); std::filesystem::remove(b, ec);
        } catch (std::exception& e) { printf("usb writer: %s\n", e.what()); CHECK(false); }
    }
    {   // Windows repair: output decoding (SFC writes UTF-16, DISM the console code page) and the fixed command list
        std::vector<std::pair<std::wstring, bool>> got;
        auto out = [&](const std::wstring& s, bool transient) { got.push_back({s, transient}); };
        winfix::Decoder a; const char u16[] = "\xFF\xFEO\0K\0 \0\xE9\0\r\0\n\0";
        a.feed(u16, 3, out); a.feed(u16 + 3, sizeof u16 - 4, out); a.flush(out);
        CHECK(got.size() == 1 && got[0].first == L"OK \x00E9" && !got[0].second);
        got.clear(); winfix::Decoder b; b.feed("10%\r20%\r\ndone", 14, out); b.flush(out);
        CHECK(got.size() == 3 && got[0].second && got[0].first == L"10%" && !got[1].second && got[2].first == L"done");
        for (const auto& op : winfix::OPS) CHECK(op.modifies == (std::string(op.id) == "sfc" || std::string(op.id) == "restore"));
    }
    printf(g_fail ? "%d of %d checks FAILED\n" : "OK: %d checks\n", g_fail ? g_fail : g_n, g_n); return g_fail ? 1 : 0;
}
