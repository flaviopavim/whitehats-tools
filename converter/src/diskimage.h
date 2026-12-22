#pragma once
// Disk image conversion (included after convert.h). Every input becomes a raw image, then the requested format.
// VHD/VHDX are read and VHDX is written by Windows itself (virtdisk.dll). Contents are copied sector by sector:
// partitions and file systems are not touched.
#include <virtdisk.h>

namespace cv {

static const GUID VENDOR_MS = {0xec984aec, 0xa0f9, 0x47e9, {0x90, 0x1f, 0x71, 0x41, 0x5a, 0x66, 0x34, 0x5b}};
static bool is_disk_image(const std::wstring& e) { return e == L"img" || e == L"raw" || e == L"dd" || e == L"vhd" || e == L"vhdx" || e == L"vmdk"; }

// Copy of a virtual disk as a new VHD (fixed, so the data is a plain run of sectors) or VHDX (dynamic).
static void virtual_copy(const fsn::path& src, const fsn::path& out, bool vhdx) {
    std::wstring se = ext_of(src);
    VIRTUAL_STORAGE_TYPE st{(ULONG)(vhdx ? VIRTUAL_STORAGE_TYPE_DEVICE_VHDX : VIRTUAL_STORAGE_TYPE_DEVICE_VHD), VENDOR_MS};
    CREATE_VIRTUAL_DISK_PARAMETERS p{}; p.Version = CREATE_VIRTUAL_DISK_VERSION_2; std::wstring source = fsn::absolute(src).wstring(); p.Version2.SourcePath = source.c_str();
    p.Version2.SourceVirtualStorageType = {(ULONG)(se == L"vhdx" ? VIRTUAL_STORAGE_TYPE_DEVICE_VHDX : VIRTUAL_STORAGE_TYPE_DEVICE_VHD), VENDOR_MS};
    HANDLE h = INVALID_HANDLE_VALUE; DWORD r = CreateVirtualDisk(&st, fsn::absolute(out).c_str(), VIRTUAL_DISK_ACCESS_NONE, 0, vhdx ? CREATE_VIRTUAL_DISK_FLAG_NONE : CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION, 0, &p, 0, &h);
    if (r != ERROR_SUCCESS) throw Error("Windows could not convert this virtual disk (error " + std::to_string(r) + ").");
    CloseHandle(h);
}
static void copy_bytes(const fsn::path& from, u64 bytes, const fsn::path& to, Control& ctl) {
    std::ifstream in(from, std::ios::binary); std::ofstream out(to, std::ios::binary); check(in && out, "Could not open the file.");
    std::vector<char> buf(1 << 20);
    for (u64 done = 0; done < bytes;) {
        check(!ctl.cancel, "Cancelled."); size_t n = (size_t)std::min<u64>(buf.size(), bytes - done);
        check((bool)in.read(buf.data(), n) && (bool)out.write(buf.data(), n), "The conversion failed (damaged file or disk full?)."); done += n; ctl.progress(done, bytes, "Converting…");
    }
    out.close(); check(!out.fail(), "The conversion failed (damaged file or disk full?).");
}
// 512-byte footer that turns a raw image into a fixed VHD (size is padded to 1 MiB, as Hyper-V expects)
static void append_vhd_footer(const fsn::path& file) {
    std::error_code ec; u64 size = fsn::file_size(file, ec), padded = (size + MB - 1) / MB * MB; fsn::resize_file(file, padded, ec); check(!ec && padded, "The conversion failed (damaged file or disk full?).");
    u8 f[512] = {}; auto be = [&](int at, u64 v, int n) { for (int i = 0; i < n; i++) f[at + i] = (u8)(v >> (8 * (n - 1 - i))); };
    memcpy(f, "conectix", 8); be(8, 2, 4); be(12, 0x00010000, 4); be(16, ~0ull, 8); be(24, (u64)time(nullptr) - 946684800, 4); memcpy(f + 28, "wh  ", 4); be(32, 0x00010000, 4); memcpy(f + 36, "Wi2k", 4); be(40, padded, 8); be(48, padded, 8);
    u64 sectors = std::min<u64>(padded / 512, 65535ull * 16 * 255), spt, heads, ct;   // CHS geometry from the VHD specification
    if (sectors >= 65535ull * 16 * 63) { spt = 255; heads = 16; ct = sectors / spt; }
    else { spt = 17; ct = sectors / spt; heads = std::max<u64>(4, (ct + 1023) / 1024); if (ct >= heads * 1024 || heads > 16) { spt = 31; heads = 16; ct = sectors / spt; } if (ct >= heads * 1024) { spt = 63; heads = 16; ct = sectors / spt; } }
    be(56, ct / heads, 2); f[58] = (u8)heads; f[59] = (u8)spt; be(60, 2, 4); GUID id; CoCreateGuid(&id); memcpy(f + 68, &id, 16);
    u32 sum = 0; for (u8 c : f) sum += c; be(64, (u32)~sum, 4);
    std::ofstream o(file, std::ios::binary | std::ios::app); check((bool)o.write((char*)f, 512), "The conversion failed (damaged file or disk full?).");
}
// the data file named by a "flat" VMDK descriptor
static fsn::path vmdk_flat(const fsn::path& src) {
    std::ifstream in(src, std::ios::binary); std::string head(4096, 0); in.read(&head[0], head.size()); head.resize((size_t)in.gcount());
    check(head.rfind("# Disk DescriptorFile", 0) == 0, "This VMDK is not a flat one (descriptor plus data file); only flat VMDK can be read.");
    size_t first = head.find("\nRW "), q = first == std::string::npos ? first : head.find('"', first), e = q == std::string::npos ? q : head.find('"', q + 1);
    check(e != std::string::npos && head.find("FLAT", first) < q && head.find("\nRW ", e) == std::string::npos, "This VMDK is not a flat one (descriptor plus data file); only flat VMDK can be read.");
    fsn::path name = fsn::u8path(head.substr(q + 1, e - q - 1)); check(name == name.filename(), "This VMDK points outside its folder."); return src.parent_path() / name;
}
// format: img, img.gz, vhd, vhdx, vmdk
static fsn::path convert_disk(const fsn::path& src, const std::wstring& format, const fsn::path& outDir, Control& ctl) {
    std::error_code ec; check(fsn::is_regular_file(src, ec), "File not found.");
    std::wstring se = ext_of(src), lower = src.filename().wstring(); for (auto& c : lower) c = towlower(c);
    bool gz = lower.size() > 7 && !lower.compare(lower.size() - 7, 7, L".img.gz");
    check(gz || is_disk_image(se) || se == L"iso" || se == L"bin", "This is not a disk image.");
    std::wstring stem = stem_of(src); if (gz) stem = fsn::path(stem).stem().wstring();
    std::vector<fsn::path> temps; fsn::path out, extent;
    auto temp = [&](const wchar_t* ext) { fsn::path t = free_name(outDir, L"~wh-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount()), ext); temps.push_back(t); return t; };
    auto cleanup = [&] { for (auto& t : temps) fsn::remove(t, ec); };
    try {
        // 1) get a raw image (file + number of bytes to take from it)
        fsn::path raw = src; u64 bytes = 0;
        if (gz) { raw = temp(L"img"); ctl.progress(0, 0, "Extracting…"); gzip_copy(src, raw, false, ctl); bytes = fsn::file_size(raw, ec); }
        else if (se == L"vhd" || se == L"vhdx") { raw = temp(L"vhd"); ctl.progress(0, 0, "Converting…"); virtual_copy(src, raw, false); bytes = fsn::file_size(raw, ec) - 512; }
        else { if (se == L"vmdk") raw = vmdk_flat(src); bytes = fsn::file_size(raw, ec); check(!ec, "File not found."); }
        check(bytes >= 512, "This is not a disk image.");
        // 2) write the requested format
        if (format == L"img") { out = free_name(outDir, stem, L"img"); copy_bytes(raw, bytes, out, ctl); }
        else if (format == L"img.gz") { fsn::path t = temp(L"img"); copy_bytes(raw, bytes, t, ctl); out = free_name(outDir, stem, L"img.gz"); gzip_copy(t, out, true, ctl); }
        else if (format == L"vhd") { out = free_name(outDir, stem, L"vhd"); copy_bytes(raw, bytes, out, ctl); append_vhd_footer(out); }
        else if (format == L"vhdx") { fsn::path t = temp(L"vhd"); copy_bytes(raw, bytes, t, ctl); append_vhd_footer(t); out = free_name(outDir, stem, L"vhdx"); ctl.progress(0, 0, "Converting…"); virtual_copy(t, out, true); }
        else if (format == L"vmdk") {
            out = free_name(outDir, stem, L"vmdk"); extent = free_name(outDir, out.stem().wstring() + L"-flat", L"vmdk"); copy_bytes(raw, bytes, extent, ctl);
            u64 sectors = (bytes + 511) / 512; fsn::resize_file(extent, sectors * 512, ec);
            std::ofstream d(out, std::ios::binary); d << "# Disk DescriptorFile\nversion=1\nCID=fffffffe\nparentCID=ffffffff\ncreateType=\"monolithicFlat\"\n\nRW " << sectors << " FLAT \"" << extent.filename().u8string() << "\" 0\n\nddb.virtualHWVersion = \"4\"\nddb.geometry.cylinders = \"" << std::min<u64>(sectors / (255 * 63), 16383) << "\"\nddb.geometry.heads = \"255\"\nddb.geometry.sectors = \"63\"\nddb.adapterType = \"lsilogic\"\n";
            check((bool)d, "The conversion failed (damaged file or disk full?).");
        } else throw Error("Unknown format.");
    } catch (...) { cleanup(); if (!out.empty()) fsn::remove(out, ec); if (!extent.empty()) fsn::remove(extent, ec); throw; }
    cleanup(); return out;
}

}  // namespace cv
