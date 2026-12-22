#pragma once
// Drive letters of every volume Windows knows about: disks, USB drives, cards, CD/DVD and floppies, with or without a
// letter, including RAW ones. Changing a letter only touches the mount point: nothing is written to the media.
#include "partitioner.h"

namespace vol {

struct Info { std::wstring name; char letter = 0; int disk = -1; u64 off = 0, size = 0; std::string fs, label; UINT type = 0; bool system = false; };

static char windows_letter() { wchar_t w[MAX_PATH] = {}; GetWindowsDirectoryW(w, MAX_PATH); return (char)towupper(w[0]); }

static std::vector<Info> list() {
    std::vector<Info> out; UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);   // no "insert a disk" popups for empty drives
    wchar_t name[MAX_PATH]; HANDLE f = FindFirstVolumeW(name, MAX_PATH);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            Info v; v.name = name; v.type = GetDriveTypeW(name);
            wchar_t paths[1024] = {}; DWORD n = 0;
            if (GetVolumePathNamesForVolumeNameW(name, paths, 1024, &n)) for (wchar_t* p = paths; *p; p += wcslen(p) + 1) if (wcslen(p) == 3 && p[1] == L':') { v.letter = (char)towupper(p[0]); break; }
            std::wstring dev = v.name; if (!dev.empty() && dev.back() == L'\\') dev.pop_back();
            VolExt e; if (volume_extent(dev, e)) { v.disk = e.disk; v.off = e.off; }
            wchar_t label[64] = {}, fs[32] = {};
            if (GetVolumeInformationW(name, label, 64, 0, 0, 0, fs, 32)) { v.label = utf8((const char16_t*)label, wcslen(label)); v.fs = utf8((const char16_t*)fs, wcslen(fs)); }
            else v.fs = GetLastError() == ERROR_UNRECOGNIZED_VOLUME ? "RAW" : "";
            ULARGE_INTEGER total{}; if (GetDiskFreeSpaceExW(name, 0, &total, 0)) v.size = total.QuadPart;
            if (!v.size) {   // RAW volumes: ask the device (needs administrator)
                HANDLE h = CreateFileW(dev.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
                if (h != INVALID_HANDLE_VALUE) { GET_LENGTH_INFORMATION len{}; DWORD r; if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, 0, 0, &len, sizeof len, &r, 0)) v.size = len.Length.QuadPart; CloseHandle(h); }
            }
            v.system = v.letter && v.letter == windows_letter();
            out.push_back(v);
        } while (FindNextVolumeW(f, name, MAX_PATH));
        FindVolumeClose(f);
    }
    SetErrorMode(old);
    std::sort(out.begin(), out.end(), [](const Info& a, const Info& b) { return (a.letter ? a.letter : 127) < (b.letter ? b.letter : 127); });
    return out;
}

// to = 0 removes the letter. If the new letter cannot be set, the old one is put back.
static void set_letter(const Info& v, char to) {
    if (v.system) throw std::runtime_error("The letter of the Windows drive cannot be changed.");
    if (to) { to = (char)toupper(to); if (!valid_letter(to)) throw std::runtime_error("Invalid letter (use D–Z)."); if (to == v.letter) return; if (letter_in_use(to)) throw std::runtime_error(std::string("The letter ") + to + ": is already in use."); }
    std::wstring old = v.letter ? std::wstring(1, (wchar_t)v.letter) + L":\\" : L"";
    if (!old.empty() && !DeleteVolumeMountPointW(old.c_str())) throw std::runtime_error("could not release the current letter (volume in use?).");
    if (!to) return;
    try { assign_letter(v.name, to); } catch (...) { if (!old.empty()) SetVolumeMountPointW(old.c_str(), v.name.c_str()); throw; }
}

}  // namespace vol
