#pragma once
// Preview of a file before recovering it. Reads only the beginning of the file from the source, never writes.
#include "recover.h"
#include <zlib.h>

namespace pv {

static const u64 LIMIT = 32 * MB;           // enough for a photo or an office document
static const size_t MAX_TEXT = 200000;

struct Preview { std::string kind, text; Bytes data; bool partial = false; };   // kind: image | text | hex

static Bytes head_of(FS& fs, const Item& it, u64 limit) {
    Bytes out;
    if (!it.src_path.empty()) {             // still in the Recycle Bin: an ordinary file
        if (FILE* f = _wfopen(wide(it.src_path).c_str(), L"rb")) { out.resize((size_t)std::min<u64>(it.size, limit)); out.resize(fread(out.data(), 1, out.size(), f)); fclose(f); }
        return out;
    }
    iter_item(fs, it, true, limit, [&](const Bytes& b) { out += b; return out.size() < limit; });
    if (out.size() > limit) out.resize((size_t)limit);
    return out;
}

static bool is_image(const Bytes& d) {
    auto starts = [&](const char* m, size_t n) { return d.size() >= n && !memcmp(d.data(), m, n); };
    return starts("\xff\xd8\xff", 3) || starts("\x89PNG", 4) || starts("GIF8", 4) || starts("BM", 2) || starts("II*\0", 4) || starts("MM\0*", 4) || starts("\0\0\1\0", 4)
        || (starts("RIFF", 4) && d.size() > 12 && !memcmp(d.data() + 8, "WEBP", 4));
}

// ---- text inside zip based documents (docx, xlsx, pptx, odt, ods, odp)
static Bytes unzip_entry(const Bytes& z, size_t local, u32 csize, u16 method, size_t cap) {
    if (local + 30 > z.size()) return {};
    size_t at = local + 30 + R16(U(z) + local + 26) + R16(U(z) + local + 28); if (at > z.size()) return {};
    size_t have = std::min<size_t>(csize, z.size() - at);
    if (method == 0) return z.substr(at, std::min(have, cap));
    if (method != 8) return {};
    Bytes out(cap, 0); z_stream s{}; if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return {};
    s.next_in = (Bytef*)(z.data() + at); s.avail_in = (uInt)have; s.next_out = (Bytef*)out.data(); s.avail_out = (uInt)cap;
    inflate(&s, Z_SYNC_FLUSH); out.resize(cap - s.avail_out); inflateEnd(&s); return out;
}
static std::string xml_text(const Bytes& x) {
    std::string out; size_t i = 0;
    while (i < x.size() && out.size() < MAX_TEXT) {
        char c = x[i];
        if (c == '<') {
            size_t e = x.find('>', i); if (e == std::string::npos) break; std::string tag = x.substr(i + 1, e - i - 1);
            if (tag == "/w:p" || tag == "/text:p" || tag == "/text:h" || tag == "/a:p" || tag == "/si" || tag == "/table:table-row") out += "\r\n";
            else if (tag == "w:tab/" || tag == "text:tab/" || tag == "/table:table-cell") out += '\t';
            i = e + 1; continue;
        }
        if (c == '&') {
            static const std::pair<const char*, char> ENT[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
            bool hit = false; for (auto& [name, ch] : ENT) if (!x.compare(i, strlen(name), name)) { out += ch; i += strlen(name); hit = true; break; }
            if (hit) continue;
        }
        out += c; i++;
    }
    return out;
}
static std::string office_text(const Bytes& z) {
    if (z.size() < 22 || memcmp(z.data(), "PK\x03\x04", 4)) return "";
    size_t eocd = z.rfind("PK\x05\x06"); if (eocd == std::string::npos || eocd + 22 > z.size()) return "";
    size_t p = R32(U(z) + eocd + 16); std::string out;
    while (p + 46 <= z.size() && !memcmp(z.data() + p, "PK\x01\x02", 4) && out.size() < MAX_TEXT) {
        u16 method = R16(U(z) + p + 10), nl = R16(U(z) + p + 28), el = R16(U(z) + p + 30), cl = R16(U(z) + p + 32); u32 csize = R32(U(z) + p + 20), local = R32(U(z) + p + 42);
        if (p + 46 + nl > z.size()) break;
        std::string n = z.substr(p + 46, nl);
        if (n == "word/document.xml" || n == "content.xml" || n == "xl/sharedStrings.xml" || (n.rfind("ppt/slides/slide", 0) == 0 && n.size() > 4 && n.compare(n.size() - 4, 4, ".xml") == 0))
            out += xml_text(unzip_entry(z, local, csize, method, 2 * MB));
        p += 46ull + nl + el + cl;
    }
    return out;
}

static bool looks_like_text(const Bytes& d) {
    size_t n = std::min<size_t>(d.size(), 4096), odd = 0; if (!n) return false;
    for (size_t i = 0; i < n; i++) { u8 c = (u8)d[i]; if (!c) return false; if (c < 32 && c != '\r' && c != '\n' && c != '\t' && c != '\f') odd++; }
    return odd * 50 < n;
}
// UTF-8 as is; anything that is not valid UTF-8 is read with the Windows code page.
static std::string to_utf8(const Bytes& d) {
    if (d.size() >= 2 && (u8)d[0] == 0xFF && (u8)d[1] == 0xFE) return utf8((const char16_t*)(d.data() + 2), (d.size() - 2) / 2);
    size_t skip = d.size() >= 3 && !memcmp(d.data(), "\xEF\xBB\xBF", 3) ? 3 : 0; const char* s = d.data() + skip; int n = (int)(d.size() - skip);
    if (!n) return "";
    UINT cp = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, n, 0, 0) || d.size() >= MAX_TEXT ? CP_UTF8 : CP_ACP;
    int w = MultiByteToWideChar(cp, 0, s, n, 0, 0); std::wstring ws(w, 0); MultiByteToWideChar(cp, 0, s, n, ws.data(), w);
    return utf8((const char16_t*)ws.data(), ws.size());
}
static std::string crlf(const std::string& s) { std::string o; o.reserve(s.size()); for (size_t i = 0; i < s.size(); i++) { if (s[i] == '\n' && (!i || s[i - 1] != '\r')) o += '\r'; o += s[i]; } return o; }
static std::string hex_dump(const Bytes& d) {
    std::string out; char b[24];
    for (size_t i = 0; i < std::min<size_t>(d.size(), 512); i += 16) {
        snprintf(b, sizeof b, "%06zx  ", i); out += b; std::string txt;
        for (size_t k = 0; k < 16; k++) { if (i + k < d.size()) { u8 c = (u8)d[i + k]; snprintf(b, sizeof b, "%02x ", c); out += b; txt += c >= 32 && c < 127 ? (char)c : '.'; } else out += "   "; }
        out += " " + txt + "\r\n";
    }
    return out;
}

static Preview make(FS& fs, const Item& it) {
    Preview p;
    if (it.unsupported) { p.kind = "text"; p.text = "No preview: " + it.note; return p; }
    Bytes d = head_of(fs, it, LIMIT); p.partial = it.size > d.size();
    if (d.empty()) { p.kind = "text"; p.text = it.size ? "The content could not be read." : "The file is empty."; return p; }
    if (d.find_first_not_of('\0') == std::string::npos) { p.kind = "text"; p.text = "The content is all zeros: erased (TRIM), overwritten or unreadable."; return p; }
    if (is_image(d)) { p.kind = "image"; p.data = std::move(d); return p; }
    std::string doc = office_text(d);
    if (!doc.empty()) { p.kind = "text"; p.text = doc; return p; }
    bool utf16 = d.size() >= 2 && (u8)d[0] == 0xFF && (u8)d[1] == 0xFE;
    if (utf16 || (memcmp(d.data(), "%PDF", std::min<size_t>(4, d.size())) && looks_like_text(d))) { p.kind = "text"; p.text = crlf(to_utf8(d.substr(0, MAX_TEXT))); return p; }
    p.kind = "hex"; p.text = hex_dump(d); return p;
}
}  // namespace pv
