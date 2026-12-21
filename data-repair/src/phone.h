#pragma once
// Celulares/câmeras/tablets (MTP/PTP) via Windows Portable Devices (WPD): listar, ver armazenamento, navegar, copiar e fazer backup.
// Funciona com Android em modo "Transferência de arquivos" e com iPhone (fotos). Não recupera arquivos apagados do aparelho.
#include <windows.h>
#include <initguid.h>
#include <portabledeviceapi.h>
#include <portabledevice.h>
#include <oleauto.h>
#include <string>
#include <vector>
#include <functional>
#include <filesystem>
#include <cstdint>
#include <atomic>
#include <algorithm>

namespace ph {
namespace fs_ = std::filesystem; using u64 = unsigned long long;
template <class T> struct Com { T* p = nullptr; Com() {} ~Com() { if (p) p->Release(); } T** operator&() { if (p) { p->Release(); p = nullptr; } return &p; } T* operator->() const { return p; } operator T*() const { return p; } T* get() const { return p; } Com(const Com&) = delete; Com& operator=(const Com&) = delete; };

struct Dev { std::wstring id, name, maker, desc; };
struct Obj { std::wstring id, name; bool folder = false, storage = false; u64 size = 0; long long mtime = 0; };
struct Info { std::wstring model, maker, firmware, serial, type; int battery = -1; std::vector<std::wstring> storages; std::vector<std::pair<u64, u64>> space; };   // espaço: total, livre
struct Stats { u64 files = 0, bytes = 0, skipped = 0, failed = 0; std::vector<std::wstring> errs; };

inline std::wstring getStr(IPortableDeviceManager* m, HRESULT (STDMETHODCALLTYPE IPortableDeviceManager::*fn)(PCWSTR, WCHAR*, DWORD*), const std::wstring& id) {
    DWORD n = 0; (m->*fn)(id.c_str(), nullptr, &n); if (!n) return L""; std::wstring s(n, 0); if (FAILED((m->*fn)(id.c_str(), s.data(), &n))) return L""; s.resize(wcslen(s.c_str())); return s; }
inline std::vector<Dev> list_devices() {
    std::vector<Dev> v; Com<IPortableDeviceManager> m; if (FAILED(CoCreateInstance(CLSID_PortableDeviceManager, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m)))) return v; m->RefreshDeviceList();
    DWORD n = 0; if (FAILED(m->GetDevices(nullptr, &n)) || !n) return v; std::vector<PWSTR> ids(n); if (FAILED(m->GetDevices(ids.data(), &n))) return v;
    for (DWORD i = 0; i < n; i++) { Dev d; d.id = ids[i]; d.name = getStr(m, &IPortableDeviceManager::GetDeviceFriendlyName, d.id); d.maker = getStr(m, &IPortableDeviceManager::GetDeviceManufacturer, d.id); d.desc = getStr(m, &IPortableDeviceManager::GetDeviceDescription, d.id); if (d.name.empty()) d.name = d.desc; v.push_back(d); CoTaskMemFree(ids[i]); }
    return v;
}
inline std::wstring safe_name(std::wstring n) { for (auto& c : n) if (wcschr(L"<>:\"/\\|?*", c) || c < 32) c = L'_'; while (!n.empty() && (n.back() == L'.' || n.back() == L' ')) n.pop_back(); return n.empty() ? L"_" : n; }

struct Session {
    Com<IPortableDevice> dev; Com<IPortableDeviceContent> content; Com<IPortableDeviceProperties> props;
    bool open(const std::wstring& id, std::wstring& err) {
        Com<IPortableDeviceValues> ci; if (FAILED(CoCreateInstance(CLSID_PortableDeviceValues, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ci)))) { err = L"WPD indisponível"; return false; }
        ci->SetStringValue(WPD_CLIENT_NAME, L"WhiteHats Data Repair"); ci->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 1); ci->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 0); ci->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0);
        ci->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION); ci->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, GENERIC_READ);
        if (FAILED(CoCreateInstance(CLSID_PortableDeviceFTM, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dev)))) { err = L"não foi possível criar o dispositivo"; return false; }
        HRESULT hr = dev->Open(id.c_str(), ci); if (FAILED(hr)) { err = hr == E_ACCESSDENIED ? L"acesso negado — desbloqueie o celular e escolha “Transferência de arquivos” (MTP) na notificação USB" : L"não foi possível abrir o dispositivo (desbloqueie o celular e escolha Transferência de arquivos)"; return false; }
        if (FAILED(dev->Content(&content)) || FAILED(content->Properties(&props))) { err = L"não foi possível ler o conteúdo"; return false; } return true;
    }
    std::vector<Obj> list(const std::wstring& parent) {
        std::vector<Obj> out; Com<IEnumPortableDeviceObjectIDs> en; if (FAILED(content->EnumObjects(0, parent.c_str(), nullptr, &en))) return out;
        Com<IPortableDeviceKeyCollection> keys; CoCreateInstance(CLSID_PortableDeviceKeyCollection, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&keys));
        keys->Add(WPD_OBJECT_NAME); keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME); keys->Add(WPD_OBJECT_CONTENT_TYPE); keys->Add(WPD_OBJECT_SIZE); keys->Add(WPD_OBJECT_DATE_MODIFIED);
        for (;;) { PWSTR ids[32]; DWORD got = 0; HRESULT hr = en->Next(32, ids, &got); if (FAILED(hr) || !got) break;
            for (DWORD i = 0; i < got; i++) { Obj o; o.id = ids[i]; CoTaskMemFree(ids[i]); Com<IPortableDeviceValues> v; if (SUCCEEDED(props->GetValues(o.id.c_str(), keys, &v))) {
                    PWSTR nm = nullptr; if (SUCCEEDED(v->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &nm)) && nm) { o.name = nm; CoTaskMemFree(nm); } else if (SUCCEEDED(v->GetStringValue(WPD_OBJECT_NAME, &nm)) && nm) { o.name = nm; CoTaskMemFree(nm); }
                    GUID ct{}; if (SUCCEEDED(v->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &ct))) { o.folder = ct == WPD_CONTENT_TYPE_FOLDER || ct == WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT; o.storage = ct == WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT; }
                    ULONGLONG sz = 0; if (SUCCEEDED(v->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &sz))) o.size = sz;
                    PROPVARIANT pv; PropVariantInit(&pv); if (SUCCEEDED(v->GetValue(WPD_OBJECT_DATE_MODIFIED, &pv)) && pv.vt == VT_DATE) { SYSTEMTIME st; if (VariantTimeToSystemTime(pv.date, &st)) { FILETIME ft; SystemTimeToFileTime(&st, &ft); o.mtime = (long long)(((((unsigned long long)ft.dwHighDateTime) << 32) | ft.dwLowDateTime) / 10000000ULL) - 11644473600LL; } } PropVariantClear(&pv); }
                if (o.name.empty()) o.name = o.id; out.push_back(o); } }
        std::sort(out.begin(), out.end(), [](const Obj& a, const Obj& b) { if (a.folder != b.folder) return a.folder; return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; }); return out;
    }
    Info info() {
        Info I; Com<IPortableDeviceKeyCollection> keys; CoCreateInstance(CLSID_PortableDeviceKeyCollection, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&keys)); keys->Add(WPD_DEVICE_MODEL); keys->Add(WPD_DEVICE_MANUFACTURER); keys->Add(WPD_DEVICE_FIRMWARE_VERSION); keys->Add(WPD_DEVICE_SERIAL_NUMBER); keys->Add(WPD_DEVICE_POWER_LEVEL);
        Com<IPortableDeviceValues> v; if (SUCCEEDED(props->GetValues(WPD_DEVICE_OBJECT_ID, keys, &v))) { auto S = [&](REFPROPERTYKEY k, std::wstring& o) { PWSTR s = nullptr; if (SUCCEEDED(v->GetStringValue(k, &s)) && s) { o = s; CoTaskMemFree(s); } }; S(WPD_DEVICE_MODEL, I.model); S(WPD_DEVICE_MANUFACTURER, I.maker); S(WPD_DEVICE_FIRMWARE_VERSION, I.firmware); S(WPD_DEVICE_SERIAL_NUMBER, I.serial); ULONG pl = 0; if (SUCCEEDED(v->GetUnsignedIntegerValue(WPD_DEVICE_POWER_LEVEL, &pl))) I.battery = (int)pl; }
        for (auto& s : list(WPD_DEVICE_OBJECT_ID)) { if (!s.storage) continue; Com<IPortableDeviceKeyCollection> k2; CoCreateInstance(CLSID_PortableDeviceKeyCollection, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&k2)); k2->Add(WPD_STORAGE_CAPACITY); k2->Add(WPD_STORAGE_FREE_SPACE_IN_BYTES); Com<IPortableDeviceValues> sv; u64 cap = 0, fr = 0;
            if (SUCCEEDED(props->GetValues(s.id.c_str(), k2, &sv))) { ULONGLONG x = 0; if (SUCCEEDED(sv->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &x))) cap = x; if (SUCCEEDED(sv->GetUnsignedLargeIntegerValue(WPD_STORAGE_FREE_SPACE_IN_BYTES, &x))) fr = x; } I.storages.push_back(s.name); I.space.push_back({cap, fr}); }
        return I;
    }
    // copia um arquivo do aparelho; escreve em .part e renomeia ao terminar
    bool copy_file(const Obj& o, const fs_::path& dst, std::atomic<bool>& cancel, u64& bytes) {
        Com<IPortableDeviceResources> res; if (FAILED(content->Transfer(&res))) return false; Com<IStream> st; DWORD opt = 0; if (FAILED(res->GetStream(o.id.c_str(), WPD_RESOURCE_DEFAULT, STGM_READ, &opt, &st))) return false;
        std::error_code ec; fs_::create_directories(dst.parent_path(), ec); fs_::path part = dst; part += L".part"; HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0); if (h == INVALID_HANDLE_VALUE) return false;
        std::vector<char> buf(std::max<DWORD>(opt, 256 * 1024)); bool ok = true; u64 total = 0; for (;;) { ULONG rd = 0; HRESULT hr = st->Read(buf.data(), (ULONG)buf.size(), &rd); if (FAILED(hr)) { ok = false; break; } if (!rd) break; DWORD w; if (!WriteFile(h, buf.data(), rd, &w, 0) || w != rd) { ok = false; break; } total += rd; if (cancel) { ok = false; break; } if (hr == S_FALSE) break; }
        if (ok && o.mtime > 0) { FILETIME ft; unsigned long long t = ((unsigned long long)o.mtime + 11644473600ULL) * 10000000ULL; ft.dwLowDateTime = (DWORD)t; ft.dwHighDateTime = (DWORD)(t >> 32); SetFileTime(h, 0, 0, &ft); }
        CloseHandle(h); if (!ok) { fs_::remove(part, ec); return false; } fs_::rename(part, dst, ec); if (ec) { fs_::remove(dst, ec); fs_::rename(part, dst, ec); } bytes += total; return !ec;
    }
    // backup recursivo: pula arquivos que já existem com o mesmo tamanho (permite repetir/retomar)
    void backup(const std::wstring& parent, const fs_::path& dst, std::atomic<bool>& cancel, Stats& S, const std::function<void(const std::wstring&)>& prog) {
        std::error_code ec; fs_::create_directories(dst, ec);
        for (auto& o : list(parent)) { if (cancel) return; fs_::path p = dst / safe_name(o.name);
            if (o.folder) { backup(o.id, p, cancel, S, prog); continue; }
            std::error_code e2; if (fs_::exists(p, e2) && (u64)fs_::file_size(p, e2) == o.size) { S.skipped++; continue; }
            u64 b = 0; if (copy_file(o, p, cancel, b)) { S.files++; S.bytes += b; if ((S.files & 7) == 0) prog(o.name); } else if (!cancel) { S.failed++; if (S.errs.size() < 30) S.errs.push_back(p.wstring()); } }
    }
};
}  // namespace ph
