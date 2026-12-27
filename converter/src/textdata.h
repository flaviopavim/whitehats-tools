#pragma once
// Text and data formats (included after documents.h): CSV, JSON, XLSX, DOCX, HTML, Markdown and subtitles.
// Everything is done here or with the Windows tar.exe; nothing else has to be installed.

namespace cv {

// any of UTF-8 (with or without BOM), UTF-16 with BOM or the Windows ANSI code page -> UTF-8
static std::string read_text(const fsn::path& p) {
    std::error_code ec; check(fsn::is_regular_file(p, ec), "File not found."); check(fsn::file_size(p, ec) <= 100 * MB, "This file is too large to convert as text.");
    std::ifstream in(p, std::ios::binary); std::string s((std::istreambuf_iterator<char>(in)), {});
    if (s.size() >= 3 && !s.compare(0, 3, "\xEF\xBB\xBF")) return s.substr(3);
    if (s.size() >= 2 && (!s.compare(0, 2, "\xFF\xFE") || !s.compare(0, 2, "\xFE\xFF"))) {
        std::u16string u; bool be = (u8)s[0] == 0xFE; for (size_t i = 2; i + 1 < s.size(); i += 2) u += (char16_t)(be ? ((u8)s[i] << 8 | (u8)s[i + 1]) : ((u8)s[i + 1] << 8 | (u8)s[i]));
        return u.empty() ? "" : utf8(u.c_str(), u.size());
    }
    if (!s.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), 0, 0)) {
        std::wstring w(s.size(), 0); w.resize(MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), w.data(), (int)w.size())); return utf8((const char16_t*)w.data(), w.size());
    }
    return s;
}
static void write_text(const fsn::path& p, const std::string& s) { std::ofstream o(p, std::ios::binary); check((bool)o.write(s.data(), (std::streamsize)s.size()), "The conversion failed (damaged file or disk full?)."); }
static void replace_all(std::string& s, const std::string& a, const std::string& b) { for (size_t p = s.find(a); p != std::string::npos; p = s.find(a, p + b.size())) s.replace(p, a.size(), b); }
static std::string xml_escape(const std::string& s) {
    std::string o; for (char c : s) { if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else if ((u8)c >= 32 || c == '\t' || c == '\n') o += c; } return o;
}
static std::string xml_unescape(std::string s) {
    for (size_t p = s.find("&#"); p != std::string::npos; p = s.find("&#", p + 1)) { size_t e = s.find(';', p); if (e == std::string::npos || e - p > 10) continue; bool hex = s[p + 2] == 'x'; unsigned long c = strtoul(s.c_str() + p + (hex ? 3 : 2), 0, hex ? 16 : 10);
        if (!c || c > 0x10FFFF) continue; char16_t u[2]; size_t n = 1; if (c > 0xFFFF) { u[0] = (char16_t)(0xD800 + ((c - 0x10000) >> 10)); u[1] = (char16_t)(0xDC00 + ((c - 0x10000) & 0x3FF)); n = 2; } else u[0] = (char16_t)c; std::string r = utf8(u, n); if (r == "&") r = "&amp;"; s.replace(p, e - p + 1, r); }
    replace_all(s, "&lt;", "<"); replace_all(s, "&gt;", ">"); replace_all(s, "&quot;", "\""); replace_all(s, "&apos;", "'"); replace_all(s, "&amp;", "&"); return s;
}
static std::vector<std::string> lines_of(std::string s) {
    replace_all(s, "\r\n", "\n"); std::vector<std::string> v; size_t a = 0, e; while ((e = s.find('\n', a)) != std::string::npos) { v.push_back(s.substr(a, e - a)); a = e + 1; } if (a < s.size()) v.push_back(s.substr(a)); return v;
}

// ---------------------------------------------------------------- tables
using Table = std::vector<std::vector<std::string>>;
static Table parse_csv(const std::string& s) {
    std::string head = s.substr(0, s.find('\n')); char sep = ','; size_t best = std::count(head.begin(), head.end(), ',');
    for (char c : {';', '\t'}) { size_t n = std::count(head.begin(), head.end(), c); if (n > best) { best = n; sep = c; } }
    Table t; std::vector<std::string> row; std::string cell; bool quoted = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (quoted) { if (c != '"') cell += c; else if (i + 1 < s.size() && s[i + 1] == '"') { cell += '"'; i++; } else quoted = false; }
        else if (c == '"' && cell.empty()) quoted = true;
        else if (c == sep) { row.push_back(cell); cell.clear(); }
        else if (c == '\n') { row.push_back(cell); cell.clear(); t.push_back(row); row.clear(); }
        else if (c != '\r') cell += c;
    }
    if (!cell.empty() || !row.empty()) { row.push_back(cell); t.push_back(row); }
    return t;
}
static std::string to_csv(const Table& t, char sep) {
    std::string o = "\xEF\xBB\xBF";
    for (auto& r : t) { for (size_t i = 0; i < r.size(); i++) { if (i) o += sep; const std::string& c = r[i];
                if (c.find_first_of(std::string("\"\r\n") + sep) == std::string::npos) o += c; else { std::string q = c; replace_all(q, "\"", "\"\""); o += "\"" + q + "\""; } }
        o += "\r\n"; }
    return o;
}
static char list_separator() { wchar_t b[8] = {}; GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SLIST, b, 8); return b[0] == L';' ? ';' : ','; }

// ---- JSON
static std::string json_string(const std::string& s) {
    std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t"; else if ((u8)c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += c; }
    return o + "\"";
}
static std::string table_to_json(const Table& t) {
    check(!t.empty(), "The file is empty."); std::string o = "[";
    for (size_t r = 1; r < t.size(); r++) { o += r > 1 ? ",\n  {" : "\n  {"; for (size_t i = 0; i < t[0].size(); i++) o += (i ? ", " : "") + json_string(t[0][i]) + ": " + json_string(i < t[r].size() ? t[r][i] : ""); o += "}"; }
    return o + "\n]\n";
}
// a list of objects (columns = their keys) or a list of lists; nested values are kept as JSON text
struct Json {
    const std::string& s; size_t i = 0; int depth = 0;
    void ws() { while (i < s.size() && isspace((u8)s[i])) i++; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { i++; return true; } return false; }
    void need(char c) { check(eat(c), "This is not a valid JSON file."); }
    std::string str() {
        need('"'); std::u16string high; std::string o;
        while (i < s.size() && s[i] != '"') {
            if (s[i] != '\\') { o += s[i++]; continue; }
            check(i + 1 < s.size(), "This is not a valid JSON file."); char c = s[++i]; i++;
            if (c == 'n') o += '\n'; else if (c == 't') o += '\t'; else if (c == 'r') o += '\r'; else if (c == 'b') o += '\b'; else if (c == 'f') o += '\f';
            else if (c == 'u') { check(i + 4 <= s.size(), "This is not a valid JSON file."); char16_t u = (char16_t)strtoul(s.substr(i, 4).c_str(), 0, 16); i += 4;
                if (u >= 0xD800 && u < 0xDC00) high = std::u16string(1, u); else { std::u16string p = high + u; high.clear(); o += utf8(p.c_str(), p.size()); } }
            else o += c;
        }
        check(i < s.size(), "This is not a valid JSON file."); i++; return o;
    }
    std::string value() {   // returns the cell text of the next value
        ws(); check(i < s.size() && ++depth < 200, "This is not a valid JSON file."); std::string o;
        if (s[i] == '"') o = str();
        else if (s[i] == '{' || s[i] == '[') { size_t a = i; char close = s[i] == '{' ? '}' : ']'; i++; if (!eat(close)) { do { if (close == '}') { str(); need(':'); } value(); } while (eat(',')); need(close); } o = s.substr(a, i - a); }
        else { size_t a = i; while (i < s.size() && (isalnum((u8)s[i]) || strchr("+-.", s[i]))) i++; o = s.substr(a, i - a); check(!o.empty(), "This is not a valid JSON file."); if (o == "null") o.clear(); }
        depth--; return o;
    }
};
static Table json_to_table(const std::string& text) {
    Json j{text}; Table t; std::vector<std::string> keys; std::vector<std::map<std::string, std::string>> objs; j.need('[');
    if (!j.eat(']')) { do {
            if (j.eat('{')) { std::map<std::string, std::string> o; if (!j.eat('}')) { do { std::string k = j.str(); j.need(':'); if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k); o[k] = j.value(); } while (j.eat(',')); j.need('}'); } objs.push_back(o); }
            else { j.need('['); std::vector<std::string> row; if (!j.eat(']')) { do row.push_back(j.value()); while (j.eat(',')); j.need(']'); } t.push_back(row); }
        } while (j.eat(',')); j.need(']'); }
    check(objs.empty() || t.empty(), "This JSON mixes objects and lists.");
    if (!objs.empty()) { t.push_back(keys); for (auto& o : objs) { std::vector<std::string> row; for (auto& k : keys) row.push_back(o[k]); t.push_back(row); } }
    check(!t.empty(), "The file is empty."); return t;
}

// ---- other ways to write a table
static std::string table_to_md(const Table& t) {
    check(!t.empty(), "The file is empty."); size_t cols = 0; for (auto& r : t) cols = std::max(cols, r.size()); std::string o;
    for (size_t r = 0; r < t.size(); r++) {
        o += "|"; for (size_t i = 0; i < cols; i++) { std::string c = i < t[r].size() ? t[r][i] : ""; replace_all(c, "|", "\\|"); replace_all(c, "\r", ""); replace_all(c, "\n", " "); o += " " + c + " |"; } o += "\n";
        if (!r) { o += "|"; for (size_t i = 0; i < cols; i++) o += " --- |"; o += "\n"; }
    }
    return o;
}
static std::string table_to_yaml(const Table& t) {   // JSON strings are valid YAML
    check(!t.empty(), "The file is empty."); std::string o;
    for (size_t r = 1; r < t.size(); r++) for (size_t i = 0; i < t[0].size(); i++) o += (i ? "  " : "- ") + json_string(t[0][i]) + ": " + json_string(i < t[r].size() ? t[r][i] : "") + "\n";
    return o.empty() ? "[]\n" : o;
}
static std::string table_to_xml(const Table& t) {   // column names go in an attribute: any text is a valid name there
    check(!t.empty(), "The file is empty."); std::string o = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rows>\n";
    for (size_t r = 1; r < t.size(); r++) { o += "  <row>\n"; for (size_t i = 0; i < t[0].size(); i++) o += "    <field name=\"" + xml_escape(t[0][i]) + "\">" + xml_escape(i < t[r].size() ? t[r][i] : "") + "</field>\n"; o += "  </row>\n"; }
    return o + "</rows>\n";
}
static std::string table_to_sql(const Table& t, std::string name) {
    check(!t.empty() && !t[0].empty(), "The file is empty.");
    auto quoted = [](std::string s, const char* q) { std::string two = std::string(q) + q; replace_all(s, q, two); return q + s + q; };
    name = quoted(name, "\""); std::string o = "CREATE TABLE " + name + " (";
    for (size_t i = 0; i < t[0].size(); i++) o += (i ? ", " : "") + quoted(t[0][i], "\"") + " TEXT";
    o += ");\n";
    for (size_t r = 1; r < t.size(); r++) { o += "INSERT INTO " + name + " VALUES ("; for (size_t i = 0; i < t[0].size(); i++) o += (i ? ", " : "") + quoted(i < t[r].size() ? t[r][i] : "", "'"); o += ");\n"; }
    return o;
}

// ---- Office packages (DOCX, XLSX) are ZIP files of XML
static fsn::path temp_dir(const fsn::path& outDir) {
    std::error_code ec; fsn::path d = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), L""); check(fsn::create_directory(d, ec), "Could not create the temporary folder."); return d;
}
static void zip_parts(const fsn::path& out, const std::vector<std::pair<std::wstring, std::string>>& parts, Control& ctl) {
    fsn::path work = temp_dir(out.parent_path()); std::error_code ec;
    try {
        std::vector<std::wstring> a = {L"--format", L"zip", L"-cf", out.wstring(), L"-C", work.wstring()};
        for (auto& [name, data] : parts) { fsn::path p = work / name; fsn::create_directories(p.parent_path(), ec); write_text(p, data); a.push_back(name); }
        check(run(system_tar(), a, ctl) == 0, "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove_all(work, ec); throw; }
    fsn::remove_all(work, ec);
}
static const char* XML_HEAD = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
static std::string types_xml(const std::string& main, const std::string& type, const std::string& extra = "") {
    return XML_HEAD + std::string("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/") + main + "\" ContentType=\"application/vnd.openxmlformats-officedocument." + type + "\"/>" + extra + "</Types>";
}
static std::string rels_xml(const std::string& type, const std::string& target) {
    return XML_HEAD + std::string("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/") + type + "\" Target=\"" + target + "\"/></Relationships>";
}
static void text_to_docx(const std::string& text, const fsn::path& out, Control& ctl) {
    std::string body; for (auto& l : lines_of(text)) body += "<w:p><w:r><w:t xml:space=\"preserve\">" + xml_escape(l) + "</w:t></w:r></w:p>";
    zip_parts(out, {{L"[Content_Types].xml", types_xml("word/document.xml", "wordprocessingml.document.main+xml")}, {L"_rels/.rels", rels_xml("officeDocument", "word/document.xml")},
        {L"word/document.xml", XML_HEAD + std::string("<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>") + body + "</w:body></w:document>"}}, ctl);
}
static std::string column_name(size_t i) { std::string n; for (i++; i; i = (i - 1) / 26) n.insert(n.begin(), (char)('A' + (i - 1) % 26)); return n; }
static void table_to_xlsx(const Table& t, const fsn::path& out, Control& ctl) {
    check(t.size() <= 1048576, "Too many rows for an Excel sheet.");
    std::string rows; for (size_t r = 0; r < t.size(); r++) { rows += "<row r=\"" + std::to_string(r + 1) + "\">"; for (size_t i = 0; i < t[r].size(); i++) {
            const std::string& c = t[r][i]; if (c.empty()) continue; std::string ref = column_name(i) + std::to_string(r + 1); char* end = 0; strtod(c.c_str(), &end);
            bool number = c.size() < 16 && !*end && c.find_first_not_of("-0123456789.") == std::string::npos && !(c.size() > 1 && c[0] == '0' && c[1] != '.');   // "007" stays text
            rows += number ? "<c r=\"" + ref + "\"><v>" + c + "</v></c>" : "<c r=\"" + ref + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">" + xml_escape(c) + "</t></is></c>"; }
        rows += "</row>"; }
    zip_parts(out, {{L"[Content_Types].xml", types_xml("xl/workbook.xml", "spreadsheetml.sheet.main+xml", "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>")},
        {L"_rels/.rels", rels_xml("officeDocument", "xl/workbook.xml")}, {L"xl/_rels/workbook.xml.rels", rels_xml("worksheet", "worksheets/sheet1.xml")},
        {L"xl/workbook.xml", XML_HEAD + std::string("<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>")},
        {L"xl/worksheets/sheet1.xml", XML_HEAD + std::string("<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>") + rows + "</sheetData></worksheet>"}}, ctl);
}
// text of every <t> inside a fragment (a shared string may be split in several runs)
static std::string t_text(const std::string& x) {
    std::string o; for (size_t p = x.find("<t"); p != std::string::npos; p = x.find("<t", p + 2)) { if (p + 2 >= x.size() || (x[p + 2] != '>' && x[p + 2] != ' ')) continue; size_t a = x.find('>', p), e = x.find("</t>", p); if (a == std::string::npos || e == std::string::npos) break; if (x[a - 1] != '/' && e > a) o += x.substr(a + 1, e - a - 1); }
    return xml_unescape(o);
}
static std::vector<std::string> elements(const std::string& x, const std::string& tag) {   // whole <tag ...>…</tag> or <tag .../>
    std::vector<std::string> v; for (size_t p = x.find("<" + tag); p != std::string::npos; p = x.find("<" + tag, p + 1)) {
        char next = p + tag.size() + 1 < x.size() ? x[p + tag.size() + 1] : 0; if (next != ' ' && next != '>' && next != '/') continue;
        size_t gt = x.find('>', p); if (gt == std::string::npos) break; if (x[gt - 1] == '/') { v.push_back(x.substr(p, gt + 1 - p)); continue; }
        size_t e = x.find("</" + tag + ">", gt); if (e == std::string::npos) break; v.push_back(x.substr(p, e + tag.size() + 3 - p)); }
    return v;
}
static std::string attr(const std::string& el, const std::string& name) { size_t gt = el.find('>'), p = el.find(" " + name + "=\""); if (p == std::string::npos || p > gt) return ""; p += name.size() + 3; return el.substr(p, el.find('"', p) - p); }
// first sheet only; dates and formulas come out as the stored values
static Table xlsx_to_table(const fsn::path& src, const fsn::path& outDir, Control& ctl) {
    fsn::path work = temp_dir(outDir); std::error_code ec; Table t;
    try {
        check(run(system_tar(), {L"-xf", src.wstring(), L"-C", work.wstring()}, ctl) == 0 && fsn::exists(work / L"xl" / L"worksheets" / L"sheet1.xml", ec), "This is not a valid XLSX file.");
        std::vector<std::string> shared; if (fsn::exists(work / L"xl" / L"sharedStrings.xml", ec)) for (auto& s : elements(read_text(work / L"xl" / L"sharedStrings.xml"), "si")) shared.push_back(t_text(s));
        for (auto& row : elements(read_text(work / L"xl" / L"worksheets" / L"sheet1.xml"), "row")) {
            size_t rn = strtoul(attr(row, "r").c_str(), 0, 10); if (!rn) rn = t.size() + 1; check(rn <= 1048576, "This is not a valid XLSX file."); if (t.size() < rn) t.resize(rn); auto& out = t[rn - 1];
            for (auto& c : elements(row, "c")) {
                std::string ref = attr(c, "r"), type = attr(c, "t"), v; size_t col = 0; for (char ch : ref) { if (ch < 'A' || ch > 'Z') break; col = col * 26 + (ch - 'A' + 1); } col = col ? col - 1 : out.size(); check(col < 16384, "This is not a valid XLSX file.");
                if (type == "inlineStr") v = t_text(c); else { auto ve = elements(c, "v"); if (!ve.empty() && ve[0].size() > 7) v = xml_unescape(ve[0].substr(3, ve[0].size() - 7)); if (type == "s") { size_t n = strtoul(v.c_str(), 0, 10); v = n < shared.size() ? shared[n] : ""; } }
                if (out.size() <= col) out.resize(col + 1); out[col] = v;
            }
        }
    } catch (...) { fsn::remove_all(work, ec); throw; }
    fsn::remove_all(work, ec); check(!t.empty(), "The file is empty."); return t;
}

// ---- web pages, Markdown and subtitles
static std::string html_page(const std::string& title, const std::string& body) {
    return "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>" + xml_escape(title) + "</title>\n</head>\n<body>\n" + body + "</body>\n</html>\n";
}
static std::string table_to_html(const Table& t) { std::string o = "<table border=\"1\">\n"; for (auto& r : t) { o += "<tr>"; for (auto& c : r) o += "<td>" + xml_escape(c) + "</td>"; o += "</tr>\n"; } return o + "</table>\n"; }
static std::string md_to_html(const std::string& text) {   // headings, lists, code blocks and paragraphs
    std::string o; bool list = false, code = false, para = false;
    auto closeAll = [&] { if (list) o += "</ul>\n"; if (para) o += "</p>\n"; list = para = false; };
    for (auto& l : lines_of(text)) {
        if (l.rfind("```", 0) == 0) { closeAll(); o += code ? "</code></pre>\n" : "<pre><code>"; code = !code; continue; }
        if (code) { o += xml_escape(l) + "\n"; continue; }
        size_t h = l.find_first_not_of('#');
        if (l.empty()) closeAll();
        else if (h != std::string::npos && h >= 1 && h <= 6 && l[h] == ' ') { closeAll(); std::string n = std::to_string(h); o += "<h" + n + ">" + xml_escape(l.substr(h + 1)) + "</h" + n + ">\n"; }
        else if (l.rfind("- ", 0) == 0 || l.rfind("* ", 0) == 0) { if (!list) { closeAll(); o += "<ul>\n"; list = true; } o += "<li>" + xml_escape(l.substr(2)) + "</li>\n"; }
        else { if (!para) { closeAll(); o += "<p>"; para = true; } else o += "\n"; o += xml_escape(l); }
    }
    closeAll(); if (code) o += "</code></pre>\n"; return o;
}
static std::string html_to_text(const std::string& h) {
    std::string low = lower(h), o; bool space = false;
    for (size_t i = 0; i < h.size();) {
        if (h[i] == '<') {
            bool skipped = false; for (const char* s : {"script", "style"}) if (low.compare(i + 1, strlen(s), s) == 0) { size_t e = low.find(std::string("</") + s, i); i = e == std::string::npos ? h.size() : low.find('>', e) + 1; skipped = true; break; }
            if (skipped) { if (!i) break; continue; }
            size_t e = h.find('>', i); if (e == std::string::npos) break; std::string tag = low.substr(i + 1, e - i - 1); std::string name = tag.substr(tag[0] == '/' ? 1 : 0); name = name.substr(0, name.find_first_of(" /\t\r\n"));
            if (name == "br" || name == "p" || name == "div" || name == "tr" || name == "li" || (name.size() == 2 && name[0] == 'h' && isdigit((u8)name[1]))) { if (!o.empty() && o.back() != '\n') o += "\n"; space = false; }
            else if (name == "td" || name == "th") space = true;
            i = e + 1;
        } else if (isspace((u8)h[i])) { space = true; i++; }
        else { if (space && !o.empty() && o.back() != '\n') o += ' '; space = false; o += h[i++]; }
    }
    replace_all(o, "&nbsp;", " "); o = xml_unescape(o); replace_all(o, "\n", "\r\n"); return o;
}
static std::string srt_to_vtt(const std::string& s) { std::string o = "WEBVTT\n\n"; for (auto l : lines_of(s)) { if (l.find("-->") != std::string::npos) replace_all(l, ",", "."); o += l + "\n"; } return o; }
static std::string vtt_to_srt(const std::string& s) {
    std::string o; int n = 0; auto v = lines_of(s);
    for (size_t i = 0; i < v.size(); i++) { if (v[i].find("-->") == std::string::npos) continue;
        std::string t = v[i]; size_t arrow = t.find("-->"), end = t.find(' ', arrow + 4); if (end != std::string::npos) t.resize(end);   // drops position settings
        auto stamp = [](std::string a) { a = trim_s(a); if (std::count(a.begin(), a.end(), ':') == 1) a = "00:" + a; replace_all(a, ".", ","); return a; };
        o += std::to_string(++n) + "\r\n" + stamp(t.substr(0, t.find("-->"))) + " --> " + stamp(t.substr(t.find("-->") + 3)) + "\r\n";
        for (i++; i < v.size() && !v[i].empty(); i++) o += v[i] + "\r\n"; o += "\r\n"; }
    check(n > 0, "No subtitles found in this file."); return o;
}

// ---------------------------------------------------------------- entry point of the "Documents and data" page
static fsn::path convert_file(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl) {
    std::wstring e = ext_of(src); if (e == L"htm") e = L"html"; if (e == L"markdown") e = L"md";
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found."); check(e != format, "The file is already in that format.");
    auto is = [&](std::initializer_list<const wchar_t*> l, const std::wstring& x) { for (auto k : l) if (x == k) return true; return false; };
    bool table = is({L"csv", L"tsv", L"json", L"xlsx"}, e) && is({L"csv", L"tsv", L"json", L"xlsx", L"html", L"md", L"xml", L"yaml", L"sql"}, format);
    bool textual = (is({L"txt", L"md", L"html", L"docx"}, e) && is({L"txt", L"html", L"docx"}, format)) && !((e == L"docx" || format == L"docx") && e != L"txt" && e != L"md" && (!soffice().empty() || has_word()));
    bool subs = (e == L"srt" && format == L"vtt") || (e == L"vtt" && format == L"srt");
    bool ass = (e == L"ass" && (format == L"srt" || format == L"vtt")) || ((e == L"srt" || e == L"vtt") && format == L"ass");
    if (ass) {
        std::wstring ff = ffmpeg(); check(!ff.empty(), "That format needs FFmpeg (put ffmpeg.exe next to the program).");
        fsn::path made = free_name(outDir, src.stem().wstring(), format);
        if (run(ff, {L"-nostdin", L"-n", L"-loglevel", L"error", L"-i", src.wstring(), made.wstring()}, ctl) != 0) { fsn::remove(made, ec); throw Error("No subtitles found in this file."); }
        return made;
    }
    if (!table && !textual && !subs) return convert_document(src, format, outDir, ctl);
    fsn::path out = free_name(outDir, src.stem().wstring(), format);
    try {
        if (subs) write_text(out, format == L"vtt" ? srt_to_vtt(read_text(src)) : vtt_to_srt(read_text(src)));
        else if (table) {
            Table t = e == L"xlsx" ? xlsx_to_table(src, outDir, ctl) : e == L"json" ? json_to_table(read_text(src)) : parse_csv(read_text(src));
            if (format == L"csv") write_text(out, to_csv(t, list_separator())); else if (format == L"json") write_text(out, table_to_json(t)); else if (format == L"xlsx") table_to_xlsx(t, out, ctl); else if (format == L"tsv") write_text(out, to_csv(t, '\t')); else if (format == L"md") write_text(out, table_to_md(t));
            else if (format == L"yaml") write_text(out, table_to_yaml(t)); else if (format == L"xml") write_text(out, table_to_xml(t)); else if (format == L"sql") write_text(out, table_to_sql(t, src.stem().u8string()));
            else write_text(out, html_page(src.stem().u8string(), table_to_html(t)));
        } else {
            std::string text;
            if (e == L"docx") { fsn::path work = temp_dir(outDir); try { text = read_text(docx_to_text(src, work, ctl)); } catch (...) { fsn::remove_all(work, ec); throw; } fsn::remove_all(work, ec); }
            else text = read_text(src);
            if (e == L"html") { text = html_to_text(text); }
            if (format == L"docx") text_to_docx(text, out, ctl);
            else if (format == L"txt") write_text(out, "\xEF\xBB\xBF" + text);
            else write_text(out, html_page(src.stem().u8string(), e == L"md" ? md_to_html(text) : "<pre>" + xml_escape(text) + "</pre>\n"));
        }
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

}  // namespace cv
