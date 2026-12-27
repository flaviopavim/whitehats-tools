#pragma once
// Documents (included after convert.h). Without any office suite: pictures to PDF and the text of a DOCX.
// PDF, DOC, DOCX, ODT and RTF conversions with layout need LibreOffice or Microsoft Word installed.

namespace cv {

static std::wstring soffice() {
    for (const wchar_t* v : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) { wchar_t b[MAX_PATH]; if (GetEnvironmentVariableW(v, b, MAX_PATH)) { std::wstring p = std::wstring(b) + L"\\LibreOffice\\program\\soffice.exe"; if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p; } }
    return L"";
}
static bool has_word() { HKEY k; if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Word.Application\\CurVer", 0, KEY_READ, &k) != ERROR_SUCCESS) return false; RegCloseKey(k); return true; }

// ---- one PDF page per picture, stored as JPEG, at 96 dpi
static fsn::path image_to_pdf(const fsn::path& src, const fsn::path& outDir) {
    std::error_code ec; fsn::path work = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), L""); check(fsn::create_directory(work, ec), "Could not create the temporary folder.");
    fsn::path out;
    try {
        fsn::path jpg = convert_image(src, L"jpg", work); UINT w = 0, h = 0; int colors = 3;
        {
            Com com; Ref<IWICImagingFactory> f; mf(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f), "Windows imaging is not available.");
            Ref<IWICBitmapDecoder> dec; mf(f->CreateDecoderFromFilename(jpg.c_str(), 0, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec), "Windows cannot read this image."); Ref<IWICBitmapFrameDecode> fr; mf(dec->GetFrame(0, &fr), "Windows cannot read this image."); fr->GetSize(&w, &h);
            WICPixelFormatGUID pf{}; fr->GetPixelFormat(&pf); if (pf == GUID_WICPixelFormat8bppGray) colors = 1;
        }
        std::ifstream in(jpg, std::ios::binary); std::string data((std::istreambuf_iterator<char>(in)), {}); check(!data.empty(), "Windows cannot read this image.");
        double pw = w * 0.75, ph = h * 0.75, fit = std::min(1.0, 14400.0 / std::max(pw, ph)); pw *= fit; ph *= fit;
        char draw[128]; int dn = snprintf(draw, sizeof draw, "q %.2f 0 0 %.2f 0 0 cm /I Do Q", pw, ph);
        std::string pdf = "%PDF-1.4\n"; std::vector<size_t> at;
        auto obj = [&](const std::string& body) { at.push_back(pdf.size()); pdf += std::to_string(at.size()) + " 0 obj\n" + body + "\nendobj\n"; };
        obj("<< /Type /Catalog /Pages 2 0 R >>"); obj("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        char box[160]; snprintf(box, sizeof box, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Contents 4 0 R /Resources << /XObject << /I 5 0 R >> >> >>", pw, ph); obj(box);
        obj("<< /Length " + std::to_string(dn) + " >>\nstream\n" + draw + "\nendstream");
        obj("<< /Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " + std::to_string(h) + " /ColorSpace " + (colors == 1 ? "/DeviceGray" : "/DeviceRGB") + " /BitsPerComponent 8 /Filter /DCTDecode /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream");
        size_t xref = pdf.size(); pdf += "xref\n0 " + std::to_string(at.size() + 1) + "\n0000000000 65535 f \n";
        for (size_t o : at) { char line[32]; snprintf(line, sizeof line, "%010zu 00000 n \n", o); pdf += line; }
        pdf += "trailer\n<< /Size " + std::to_string(at.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
        out = free_name(outDir, src.stem().wstring(), L"pdf"); std::ofstream o(out, std::ios::binary); check((bool)o.write(pdf.data(), (std::streamsize)pdf.size()), "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove_all(work, ec); if (!out.empty()) fsn::remove(out, ec); throw; }
    fsn::remove_all(work, ec); return out;
}

// ---- text of a DOCX (a ZIP with word/document.xml); layout, pictures and headers are left out
static std::string docx_xml_to_text(const std::string& x) {
    std::string out;
    for (size_t i = 0; i < x.size();) {
        if (x[i] == '<') {
            size_t e = x.find('>', i); if (e == std::string::npos) break; std::string tag = x.substr(i + 1, e - i - 1); i = e + 1;
            std::string name = tag.substr(0, tag.find_first_of(" /", tag.empty() || tag[0] != '/' ? 0 : 1));
            if (name == "/w:p" || name == "w:br" || name == "w:cr") out += "\r\n"; else if (name == "w:tab") out += '\t';
            else if (name == "w:t") { size_t c = x.find("</w:t>", i); if (c == std::string::npos) break; if (tag.back() != '/') { out += x.substr(i, c - i); i = c; } }
        } else i++;
    }
    static const std::pair<const char*, const char*> ENT[] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (auto& [from, to] : ENT) for (size_t p = out.find(from); p != std::string::npos; p = out.find(from, p + 1)) out.replace(p, strlen(from), to);
    return out;
}
static fsn::path docx_to_text(const fsn::path& src, const fsn::path& outDir, Control& ctl) {
    std::error_code ec; fsn::path work = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), L""); check(fsn::create_directory(work, ec), "Could not create the temporary folder.");
    fsn::path out;
    try {
        check(run(system_tar(), {L"-xf", src.wstring(), L"-C", work.wstring(), L"word/document.xml"}, ctl) == 0, "This is not a valid DOCX file.");
        std::ifstream in(work / L"word" / L"document.xml", std::ios::binary); std::string xml((std::istreambuf_iterator<char>(in)), {}); in.close(); check(!xml.empty(), "This is not a valid DOCX file.");
        out = free_name(outDir, src.stem().wstring(), L"txt"); std::ofstream o(out, std::ios::binary); std::string t = "\xEF\xBB\xBF" + docx_xml_to_text(xml); check((bool)o.write(t.data(), (std::streamsize)t.size()), "The conversion failed (damaged file or disk full?).");
    } catch (...) { fsn::remove_all(work, ec); if (!out.empty()) fsn::remove(out, ec); throw; }
    fsn::remove_all(work, ec); return out;
}

// Word through COM, driven by PowerShell. Paths travel in environment variables, never inside the script; macros are off.
static void word_save(const fsn::path& src, const fsn::path& out, int wdFormat, Control& ctl) {
    SetEnvironmentVariableW(L"WH_SRC", src.c_str()); SetEnvironmentVariableW(L"WH_OUT", out.c_str());
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring script = L"$ErrorActionPreference='Stop';$w=New-Object -ComObject Word.Application;try{$w.DisplayAlerts=0;$w.AutomationSecurity=3;$d=$w.Documents.Open($env:WH_SRC,$false,$true,$false);$d.SaveAs2($env:WH_OUT," + std::to_wstring(wdFormat) + L");$d.Close($false)}finally{$w.Quit($false)}";
    check(run(std::wstring(sys) + L"\\WindowsPowerShell\\v1.0\\powershell.exe", {L"-NoProfile", L"-NonInteractive", L"-Command", script}, ctl) == 0, "Word could not convert this file.");
}

// format: pdf, docx, doc, odt, rtf, txt
static fsn::path convert_document(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl) {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found."); std::wstring e = ext_of(src);
    check(e != format, "The file is already in that format.");
    for (const wchar_t* k : {L"jpg", L"jpeg", L"png", L"bmp", L"gif", L"tif", L"tiff", L"webp", L"heic", L"ico"}) if (e == k) { check(format == L"pdf", "Pictures can only become PDF here."); return image_to_pdf(src, outDir); }
    std::wstring lo = soffice(); bool word = has_word();
    if (e == L"docx" && format == L"txt" && lo.empty() && !word) return docx_to_text(src, outDir, ctl);
    check(!lo.empty() || word, "This conversion needs LibreOffice (free) or Microsoft Word installed.");
    fsn::path out = free_name(outDir, src.stem().wstring(), format); ctl.progress(0, 0, "Converting…");
    try {
        if (word) word_save(fsn::absolute(src), fsn::absolute(out), format == L"pdf" ? 17 : format == L"docx" ? 16 : format == L"doc" ? 0 : format == L"odt" ? 23 : format == L"rtf" ? 6 : 7, ctl);
        else {
            fsn::path work = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), L""); check(fsn::create_directory(work, ec), "Could not create the temporary folder.");
            std::vector<std::wstring> a = {L"--headless", L"--norestore"}; if (e == L"pdf") a.push_back(L"--infilter=writer_pdf_import"); a.insert(a.end(), {L"--convert-to", format, L"--outdir", work.wstring(), src.wstring()});
            run(lo, a, ctl); fsn::path made = work / (src.stem().wstring() + L"." + format); bool ok = fsn::exists(made, ec); if (ok) fsn::rename(made, out); fsn::remove_all(work, ec); check(ok, "The conversion failed (damaged file or unsupported format).");
        }
        check(fsn::exists(out, ec), "The conversion failed (damaged file or unsupported format).");
    } catch (...) { fsn::remove(out, ec); throw; }
    return out;
}

}  // namespace cv
