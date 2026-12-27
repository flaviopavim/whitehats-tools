#pragma once
#include "core.h"
// ================================================================== NTFS
struct Run { i64 lcn; u64 n; };
static std::vector<Run> decode_runs(const u8* b, size_t start, size_t end) {
    std::vector<Run> runs; size_t pos = start; i64 lcn = 0;
    while (pos < end) {
        u8 h = b[pos]; if (!h) break; int ls = h & 15, os = h >> 4; pos++;
        if (!ls || ls > 8 || os > 8 || pos + ls + os > end) break;
        u64 len = 0; memcpy(&len, b + pos, ls); pos += ls;
        if (!os) runs.push_back({-1, len});
        else { i64 d = 0; memcpy(&d, b + pos, os); if (b[pos + os - 1] & 0x80 && os < 8) d |= -(1ll << (os * 8)); pos += os; lcn += d; runs.push_back({lcn, len}); }
    }
    return runs;
}
static bool apply_fixup(Bytes& r) {
    if (r.size() < 48 || memcmp(r.data(), "FILE", 4)) return false;
    u8* p = (u8*)r.data(); u16 uo = R16(p + 4), uc = R16(p + 6);
    if (uc < 2 || uo + uc * 2 > r.size() || uc * 512 > r.size() + 512) return false;
    for (int i = 1; i < uc; i++) { size_t e = i * 512; if (e > r.size() || R16(p + e - 2) != R16(p + uo)) return false; memcpy(p + e - 2, p + uo + 2 * i, 2); }
    return true;
}
struct DataPiece { bool res = false; Bytes data; u16 flags = 0; u64 vcn = 0, real = 0; std::vector<Run> runs; };
struct NName { u8 ns; u64 parent; u16 pseq; std::string name; };
struct Rec {
    u64 no = 0, base = 0; u16 seq = 0, flags = 0; std::vector<NName> names; double mtime = 0, ctime = 0;
    std::optional<DataPiece> data; int al_kind = 0; Bytes al; std::vector<Run> al_runs; u64 al_real = 0;
};
static const u64 M48 = 0xFFFFFFFFFFFFull;
static std::optional<Rec> parse_record(Bytes& rb, u64 no) {
    if (!apply_fixup(rb)) return std::nullopt;
    const u8* r = U(rb); size_t N = rb.size(); Rec rec; rec.no = no; rec.flags = R16(r + 0x16); rec.seq = R16(r + 0x10); rec.base = R64(r + 0x20) & M48;
    size_t used = std::min<size_t>(R32(r + 0x18), N), off = R16(r + 0x14);
    while (off + 16 <= used) {
        u32 t = R32(r + off); if (t == 0xFFFFFFFFu) break;
        u32 ln = R32(r + off + 4); if (ln < 16 || off + ln > N) break;
        u8 nonres = r[off + 8];
        if (t == 0x10 && !nonres) { size_t c = off + R16(r + off + 20); if (c + 32 <= N) { rec.ctime = ft_epoch(R64(r + c)); rec.mtime = ft_epoch(R64(r + c + 8)); } }
        else if (t == 0x30 && !nonres) {
            size_t c = off + R16(r + off + 20);
            if (c + 66 <= N) { u64 par = R64(r + c); u8 nl = r[c + 64]; if (c + 66 + nl * 2 <= N) rec.names.push_back({r[c + 65], par & M48, (u16)(par >> 48), utf8(r + c + 66, nl)}); }
        } else if (t == 0x80 && r[off + 9] == 0) {
            DataPiece d; d.flags = R16(r + off + 12);
            if (!nonres) { u32 cl = R32(r + off + 16); u16 co = R16(r + off + 20); d.res = true; if (off + co + cl <= N) d.data.assign((const char*)r + off + co, cl); d.real = cl; }
            else { d.vcn = R64(r + off + 16); d.real = R64(r + off + 48); u16 ro = R16(r + off + 32); if (ro < ln) d.runs = decode_runs(r, off + ro, off + ln); }
            if (!rec.data || d.vcn < rec.data->vcn) rec.data = std::move(d);
        } else if (t == 0x20) {
            if (!nonres) { size_t c = off + R16(r + off + 20); u32 cl = R32(r + off + 16); rec.al_kind = 1; if (c + cl <= N) rec.al.assign((const char*)r + c, cl); }
            else { rec.al_kind = 2; u16 ro = R16(r + off + 32); rec.al_runs = decode_runs(r, off + ro, off + ln); rec.al_real = R64(r + off + 48); }
        }
        off += ln;
    }
    return rec;
}
struct IInfo { std::string path; u64 size; double when; };
static std::optional<IInfo> parse_recycle_i(const Bytes& d) {
    if (d.size() < 28) return std::nullopt; const u8* p = U(d); u64 ver = R64(p);
    const u8* s; size_t nch;
    if (ver == 2) { u32 n = R32(p + 24); if (28 + n * 2 > d.size()) return std::nullopt; s = p + 28; nch = n; }
    else if (ver == 1) { s = p + 24; nch = std::min<size_t>(260, (d.size() - 24) / 2); } else return std::nullopt;
    std::string path = utf8(s, nch); auto z = path.find('\0'); if (z != std::string::npos) path.resize(z);
    if (path.empty()) return std::nullopt; return IInfo{path, R64(p + 8), ft_epoch(R64(p + 16))};
}

struct NTFS : FS {
    u64 rec_size = 1024, mft_off = 0, mirr_off = 0, mft_size = 0, mft_records = 0, total_bytes = 0;
    struct MExt { u64 lo, ph, len; }; std::vector<MExt> mext;
    struct Dir { u64 par; u16 pseq; std::string name; u16 seq; bool inuse; };
    std::unordered_map<u64, Dir> dirs;
    struct NRef { u64 par; u16 pseq; std::string name; double mtime; };
    std::unordered_map<u64, NRef> by_off;   // offset of the 1st data cluster -> name/folder (existing and deleted files)
    void index_rec(const Rec& r, const NName* nm) { if (!nm || !r.data || r.data->res || r.data->vcn || r.data->runs.empty() || r.data->runs[0].lcn < 0) return; by_off.emplace((u64)r.data->runs[0].lcn * cs, NRef{nm->parent, nm->pseq, nm->name, r.mtime}); }
    explicit NTFS(Volume& v) : FS(v) {
        name = "NTFS"; Bytes b = v.read(0, 512); const u8* p = U(b);
        u32 bps = R16(p + 11), spc = p[13]; if (spc > 128) spc = 1u << (256 - spc);
        if ((bps != 512 && bps != 1024 && bps != 2048 && bps != 4096) || !spc) throw std::runtime_error("invalid NTFS boot sector");
        cs = (u64)bps * spc; total_bytes = R64(p + 0x28) * bps; nclusters = total_bytes / cs;
        int cpr = (int8_t)p[0x40]; rec_size = cpr > 0 ? cpr * cs : 1ull << -cpr;
        mft_off = R64(p + 0x30) * cs; mirr_off = R64(p + 0x38) * cs;
        load_mft(); load_bitmap();
    }
    Bytes read_runs(const std::vector<Run>& runs, u64 real, u64 limit = ~0ull) {
        Bytes out; u64 want = std::min(real, limit);
        for (auto& r : runs) { if (out.size() >= want) break; u64 take = std::min<u64>(r.n * cs, want - out.size()); out += r.lcn < 0 ? Bytes(take, 0) : vol.read(r.lcn * cs, take); }
        return out;
    }
    void load_mft() {
        std::optional<Rec> rec;
        for (u64 off : {mft_off, mirr_off}) { Bytes b = vol.read(off, rec_size); auto r = parse_record(b, 0); if (r && r->data && !r->data->runs.empty()) { rec = r; break; } }
        if (!rec) throw std::runtime_error("unreadable $MFT");
        mft_size = rec->data->real; u64 lo = 0;
        for (auto& r : rec->data->runs) { u64 ln = r.n * cs; if (r.lcn >= 0) mext.push_back({lo, r.lcn * cs, ln}); lo += ln; }
        mft_records = mft_size / rec_size;
    }
    Bytes read_mft(u64 logical, u64 n) {
        Bytes out;
        while (n) {
            auto it = std::upper_bound(mext.begin(), mext.end(), logical, [](u64 v, const MExt& e) { return v < e.lo; });
            if (it == mext.begin()) break; --it; if (logical >= it->lo + it->len) break;
            u64 take = std::min(n, it->lo + it->len - logical); out += vol.read(it->ph + logical - it->lo, take); logical += take; n -= take;
        }
        return out;
    }
    std::optional<Rec> read_record(u64 no) { Bytes b = read_mft(no * rec_size, rec_size); if (b.size() < rec_size) return std::nullopt; return parse_record(b, no); }
    void load_bitmap() {
        try { auto r = read_record(6); if (r && r->data && !r->data->runs.empty()) { Bytes bm = read_runs(r->data->runs, r->data->real); if (bm.size() * 8 >= nclusters) { bitmap = bm; has_bitmap = true; } } } catch (...) {}
    }
    struct Full { DataPiece base; std::vector<Run> runs; bool incomplete; };
    std::optional<Full> full_data(Rec& r) {
        std::vector<DataPiece> pieces; if (r.data) pieces.push_back(*r.data); bool inc = false;
        if (r.al_kind) {
            Bytes al = r.al_kind == 1 ? r.al : read_runs(r.al_runs, r.al_real, 4 * MB); std::set<u64> seen{r.no}; size_t pos = 0;
            while (pos + 26 <= al.size()) {
                const u8* e = U(al) + pos; u32 t = R32(e); u16 rl = R16(e + 4); u8 nl = e[6]; if (rl < 26) break; u64 ref = R64(e + 16) & M48;
                if (t == 0x80 && nl == 0 && !seen.count(ref)) { seen.insert(ref); auto ext = read_record(ref); if (ext && ext->base == r.no && ext->data) pieces.push_back(*ext->data); else inc = true; }
                pos += rl;
            }
        }
        if (pieces.empty()) return std::nullopt;
        std::sort(pieces.begin(), pieces.end(), [](auto& a, auto& b) { return a.vcn < b.vcn; });
        Full f; f.base = pieces[0]; f.incomplete = inc;
        if (!f.base.res) { for (auto& p : pieces) f.runs.insert(f.runs.end(), p.runs.begin(), p.runs.end()); if (f.base.vcn) f.incomplete = true; }
        return f;
    }
    static const NName* best_name(const std::vector<NName>& n) { for (auto& x : n) if (x.ns != 2) return &x; return n.empty() ? nullptr : &n[0]; }

    void scan(Control& ctl, std::vector<Item>& out) override {
        u64 rs = rec_size, per = std::max<u64>(1, MB / rs); struct Pend { Item it; u64 par; u16 pseq; }; std::vector<Pend> pend; u64 found = 0;
        for (u64 first = 0; first < mft_records && !ctl.cancel; first += per) {
            u64 cnt = std::min(per, mft_records - first); Bytes chunk = read_mft(first * rs, cnt * rs);
            for (u64 k = 0; k < chunk.size() / rs; k++) {
                const char* rp = chunk.data() + k * rs; if (memcmp(rp, "FILE", 4)) continue;
                u16 fl = R16((const u8*)rp + 0x16);
                u64 no = first + k; Bytes rb(rp, rs); auto r = parse_record(rb, no); if (!r || r->base) continue;
                const NName* nm = best_name(r->names); if (!nm) continue;
                if (!(fl & 2)) index_rec(*r, nm);
                bool live = fl & 1;
                if (live && !(fl & 2) && !list_existing) continue;
                if (fl & 2) { dirs[no] = {nm->parent, nm->pseq, nm->name, r->seq, (bool)(fl & 1)}; continue; }
                if (no < 24) continue;
                Item it; if (!make_item(*r, nm->name, no, it, live)) continue; pend.push_back({std::move(it), nm->parent, nm->pseq}); found++;
            }
            ctl.progress(first + cnt, mft_records, "MFT: " + std::to_string(found) + (list_existing ? " files found" : " deleted found"));
        }
        finish(pend, out);
    }
    // Looks for MFT records ("FILE") OUTSIDE the current $MFT: remains of old MFTs (after a quick format, reinstall,
    // defragmentation or damaged $MFT). Returns original names and folders, like the normal scan().
    bool in_cur_mft(u64 off) const { for (auto& e : mext) if (off >= e.ph && off < e.ph + e.len) return true; return false; }
    void scan_old_records(Control& ctl, std::unordered_set<u64>& known, bool whole, std::vector<Item>& out) {
        if (dirs.empty()) { std::vector<Item> tmp; scan(ctl, tmp); }
        struct Pend { Item it; u64 par; u16 pseq; }; std::vector<Pend> pend; std::set<std::string> seenKey; u64 rs = rec_size, CH = 8 * MB, found = 0;
        for (u64 base = 0; base < total_bytes && !ctl.cancel; base += CH) {
            u64 n = std::min(CH, total_bytes - base); Bytes chunk = vol.read(base, n);
            for (u64 o = 0; o + rs <= chunk.size(); o += rs) {
                const char* rp = chunk.data() + o; if (memcmp(rp, "FILE", 4)) continue; u64 abs = base + o;
                if (in_cur_mft(abs)) continue; if (!whole && has_bitmap) { u64 c = abs / cs; if (c < nclusters && (bitmap[c >> 3] >> (c & 7) & 1)) continue; }
                const u8* hp = (const u8*)rp; u16 uo = R16(hp + 4); if (uo < 0x28 || uo > 0x40) continue;   // NTFS 3.x header
                u64 no = R16(hp + 0x14) >= 0x30 ? R32(hp + 0x2C) : 0; Bytes rb(rp, rs); auto r = parse_record(rb, no); if (!r || r->base) continue;
                const NName* nm = best_name(r->names); if (!nm) continue; u16 fl = r->flags;
                if (fl & 2) { dirs.emplace(no, Dir{nm->parent, nm->pseq, nm->name, r->seq, false}); continue; }
                index_rec(*r, nm);
                Item it; if (!make_item(*r, nm->name, no, it)) continue; if (it.unsupported) continue;
                if (!it.ext.empty() && it.ext[0].off >= 0 && known.count((u64)it.ext[0].off)) continue;
                std::string key = std::to_string(nm->parent) + "/" + nm->name + "/" + std::to_string(it.size) + "/" + std::to_string(it.ext.empty() ? 0 : it.ext[0].off); if (!seenKey.insert(key).second) continue;
                it.note = std::string("old MFT record (reformatted volume or moved MFT)") + (it.note.empty() ? "" : "; " + it.note); pend.push_back({std::move(it), nm->parent, nm->pseq}); found++;
            }
            ctl.progress(base + n, total_bytes, "Old MFT records: " + std::to_string(found) + " files with names");
        }
        size_t before = out.size(); finish(pend, out); for (size_t i = before; i < out.size(); i++) if (!out[i].ext.empty() && out[i].ext[0].off >= 0) known.insert((u64)out[i].ext[0].off);
    }
    std::string path_of(u64 no, u16 pseq) {
        std::vector<std::string> parts; u64 cur = no; u16 cs_ = pseq; std::set<u64> seen;
        while (cur != 5) { auto d = dirs.find(cur); bool ok = d != dirs.end() && !seen.count(cur) && parts.size() < 64; if (ok) ok = d->second.inuse ? d->second.seq == cs_ : std::abs((int)d->second.seq - (int)cs_) <= 1;
            if (!ok) { parts.push_back("<lost folder #" + std::to_string(cur) + ">"); break; } parts.push_back(d->second.name); seen.insert(cur); cur = d->second.par; cs_ = d->second.pseq; }
        std::string p = "\\"; for (int i = (int)parts.size() - 1; i >= 0; i--) { p += parts[i]; if (i) p += "\\"; } return p;
    }
    // Signature finds that start at a cluster known to the MFT get the original name and folder.
    size_t name_carved(std::vector<Item>& v, size_t from = 0) {
        size_t n = 0; for (size_t i = from; i < v.size(); i++) { Item& it = v[i]; if (it.source != "carve" || it.ext.empty() || it.ext[0].off < 0) continue;
            auto f = by_off.find((u64)it.ext[0].off); if (f == by_off.end()) continue; std::string ext = it.extn(), nm = f->second.name; auto d = nm.rfind('.');
            if (!ext.empty() && (d == std::string::npos || lower(nm.substr(d + 1)) != ext)) nm += "." + ext;   // the content decides the type
            it.name = nm; it.path = path_of(f->second.par, f->second.pseq); if (f->second.mtime) it.mtime = f->second.mtime; it.note += std::string(it.note.empty() ? "" : "; ") + "name and folder recovered from the MFT"; n++; }
        return n;
    }
    template <class P> void finish(std::vector<P>& pend, std::vector<Item>& out) {
        std::map<std::pair<std::string, std::string>, IInfo> ri; std::map<std::pair<u64, u16>, std::string> cache;
        auto dir_path = [&](u64 no, u16 pseq) {
            auto key = std::make_pair(no, pseq); auto c = cache.find(key); if (c != cache.end()) return c->second;
            std::vector<std::string> parts; u64 cur = no; u16 cs_ = pseq; std::set<u64> seen;
            while (cur != 5) {
                auto d = dirs.find(cur); bool ok = d != dirs.end() && !seen.count(cur) && parts.size() < 64;
                if (ok) ok = d->second.inuse ? d->second.seq == cs_ : std::abs((int)d->second.seq - (int)cs_) <= 1;
                if (!ok) { parts.push_back("<lost folder #" + std::to_string(cur) + ">"); break; }
                parts.push_back(d->second.name); seen.insert(cur); cur = d->second.par; cs_ = d->second.pseq;
            }
            std::string p = "\\"; for (int i = (int)parts.size() - 1; i >= 0; i--) { p += parts[i]; if (i) p += "\\"; }
            return cache[key] = p;
        };
        auto split = [](const std::string& p) { std::vector<std::string> v; size_t s = 0; for (;;) { size_t e = p.find('\\', s); v.push_back(p.substr(s, e == std::string::npos ? e : e - s)); if (e == std::string::npos) break; s = e + 1; } return v; };
        for (auto& p : pend) {
            p.it.path = dir_path(p.par, p.pseq);
            if (lower(p.it.path).rfind("\\$recycle.bin\\", 0) == 0 && p.it.name.rfind("$I", 0) == 0 && p.it.has_inline) {
                auto c = split(p.it.path); auto info = parse_recycle_i(p.it.inl);
                if (info && c.size() > 2) { std::string tail = p.it.name.substr(2); for (auto& ch : tail) ch = (char)toupper((u8)ch); ri[{lower(c[2]), tail}] = *info; }
            }
        }
        for (auto& p : pend) {
            Item& it = p.it;
            if (lower(it.path).rfind("\\$recycle.bin\\", 0) == 0) {
                if (it.name.rfind("$I", 0) == 0) continue;
                auto c = split(it.path); std::string sid = c.size() > 2 ? lower(c[2]) : ""; const IInfo* info = nullptr;
                auto look = [&](std::string t) { for (auto& ch : t) ch = (char)toupper((u8)ch); auto f = ri.find({sid, t}); return f == ri.end() ? nullptr : &f->second; };
                if (c.size() > 3 && c[3].rfind("$R", 0) == 0) {
                    if ((info = look(c[3].substr(2)))) { std::string np = info->path; for (size_t i = 4; i < c.size(); i++) np += "\\" + c[i]; it.path = np; it.note = "Recycle Bin emptied" + (it.note.empty() ? "" : "; " + it.note); }
                } else if (it.name.rfind("$R", 0) == 0 && (info = look(it.name.substr(2)))) {
                    auto s = info->path.rfind('\\'); it.path = info->path.substr(0, s); it.name = info->path.substr(s + 1); it.note = "Recycle Bin emptied" + (it.note.empty() ? "" : "; " + it.note); if (!it.mtime) it.mtime = info->when;
                }
            }
            if (it.path.size() > 1 && it.path[1] == ':') it.path = it.path.substr(2);
            out.push_back(std::move(it));
        }
    }
    bool make_item(Rec& r, const std::string& name, u64 no, Item& item, bool live = false) {
        auto fd = full_data(r); if (!fd) return false;
        item.source = "mft"; item.name = name; item.mtime = r.mtime; item.ref = no; item.live = live;
        if (fd->base.res) {
            if (fd->base.data.empty() && !live && name.rfind("$I", 0) != 0) return false;
            item.size = fd->base.real; item.has_inline = true; item.inl = fd->base.data; item.chance = 100; item.note = "data inside the MFT record itself"; return true;
        }
        u64 size = fd->base.real; if (!size && !live) return false; item.size = size;
        if (fd->base.flags & 0x4001) { item.unsupported = true; item.note = (fd->base.flags & 1) ? "compressed file" : "encrypted file (EFS)"; item.chance = 0; }
        u64 tot = 0, alloc = 0, covered = 0;
        for (auto& r2 : fd->runs) {
            covered += r2.n;
            if (r2.lcn < 0) { item.ext.push_back({-1, r2.n * cs}); continue; }
            if ((u64)r2.lcn + r2.n > nclusters + 1) return false;
            item.ext.push_back({(i64)(r2.lcn * cs), r2.n * cs}); tot += r2.n;
            if (has_bitmap && !live) alloc += count_set(bitmap, r2.lcn, std::min<u64>(r2.lcn + r2.n, nclusters));
        }
        if (item.ext.empty() && size) return false;
        if (live) item.chance = 100;          // its own clusters are of course in use
        else if (!tot) item.chance = item.unsupported ? 0 : 100;
        else if (!has_bitmap) { item.chance = 50; item.note = "no $Bitmap: chance unknown"; }
        else { item.chance = (int)((100 * (tot - alloc) + tot / 2) / tot); if (alloc) item.note = std::to_string(alloc * 100 / tot) + "% of clusters already reused"; }
        if (covered * cs + cs < size || fd->incomplete) { item.chance = std::min(item.chance, 25); item.note += (item.note.empty() ? "" : "; ") + std::string("missing fragments"); }
        if (item.unsupported) item.chance = 0;
        return true;
    }
};

