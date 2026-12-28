// Windows 11 top context menu (before "Show more options"): "WhiteHats" > Check files / Encrypt / Convert / Shred.
// Explorer loads it through dllhost because of the signed sparse MSIX package the installer registers.
// It only builds a command line and starts the tool; a command whose tool is not installed is hidden.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <new>
#include <string>
#include <vector>

// {B3F0A9D2-6C41-4F7B-8E25-9D7A1C4E6B52}
static const CLSID CLSID_WhiteHatsMenu = {0xb3f0a9d2, 0x6c41, 0x4f7b, {0x8e, 0x25, 0x9d, 0x7a, 0x1c, 0x4e, 0x6b, 0x52}};

static HMODULE g_module = nullptr;
static LONG g_objects = 0;

static std::wstring ModuleDir() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(g_module, buf, ARRAYSIZE(buf));
    PathRemoveFileSpecW(buf);
    return buf;
}

struct Verb { const wchar_t* exe; const wchar_t* flag; const wchar_t* pt; const wchar_t* es; const wchar_t* ja; const wchar_t* zh; const wchar_t* en; };
static const Verb VERBS[] = {
    {L"Shield\\WhiteHats Shield.exe", L"--scan=", L"Verificar arquivos", L"Analizar archivos", L"\u30d5\u30a1\u30a4\u30eb\u3092\u30b9\u30ad\u30e3\u30f3", L"\u626b\u63cf\u6587\u4ef6", L"Scan files"},
    {L"WhiteHatsFileManager.exe", L"--encrypt", L"Criptografar", L"Cifrar", L"\u6697\u53f7\u5316", L"\u52a0\u5bc6", L"Encrypt"},
    {L"WhiteHatsFileManager.exe", L"--convert", L"Converter", L"Convertir", L"\u5909\u63db", L"\u8f6c\u6362", L"Convert"},
    {L"WhiteHatsFileManager.exe", L"--shred", L"Triturar", L"Triturar", L"\u5b8c\u5168\u524a\u9664", L"\u7c89\u788e", L"Shred"},
};
static const int ROOT = -1, COUNT = (int)(sizeof VERBS / sizeof *VERBS);

// The DLL lives in <install>\\shellext; the tools are in <install>.
static std::wstring ExePath(int kind) {
    std::wstring rel = ModuleDir() + L"\\..\\" + (kind < 0 ? L"uninstall.exe" : VERBS[kind].exe);
    wchar_t out[MAX_PATH * 2] = {};
    PathCanonicalizeW(out, rel.c_str());
    return out;
}

static bool Installed(int kind) { return PathFileExistsW(ExePath(kind).c_str()) != FALSE; }

// Language chosen in the installer, otherwise the user's Windows language.
static std::wstring Language() {
    wchar_t buf[LOCALE_NAME_MAX_LENGTH] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\WhiteHatsTools", L"Lang", RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) {
        size = sizeof(buf);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\WhiteHatsTools", L"Lang", RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
            GetUserDefaultLocaleName(buf, ARRAYSIZE(buf));
    }
    return std::wstring(buf).substr(0, 2);
}

static const wchar_t* Title(int kind) {
    if (kind == ROOT) return L"WhiteHats";
    const Verb& v = VERBS[kind];
    const std::wstring l = Language();
    return l == L"pt" ? v.pt : l == L"es" ? v.es : l == L"ja" ? v.ja : l == L"zh" ? v.zh : v.en;
}

static std::vector<std::wstring> PathsOf(IShellItemArray* items) {
    std::vector<std::wstring> out;
    if (!items) return out;
    DWORD n = 0;
    if (FAILED(items->GetCount(&n))) return out;
    for (DWORD i = 0; i < n && out.size() < 200; i++) {
        IShellItem* it = nullptr;
        if (FAILED(items->GetItemAt(i, &it))) continue;
        PWSTR p = nullptr;
        if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
            std::wstring s = p;
            if (s.size() > 3 && s.find(L'"') == std::wstring::npos) out.push_back(s); // skips drive roots and odd paths
            CoTaskMemFree(p);
        }
        it->Release();
    }
    return out;
}

static bool EveryItemIsEncrypted(IShellItemArray* items) {
    auto paths = PathsOf(items);
    if (paths.empty()) return false;
    for (auto& p : paths)
        if (_wcsicmp(PathFindExtensionW(p.c_str()), L".whz") != 0) return false;
    return true;
}

class Cmd : public IExplorerCommand {
public:
    explicit Cmd(int k) : kind_(k) { InterlockedIncrement(&g_objects); }
    ~Cmd() { InterlockedDecrement(&g_objects); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IExplorerCommand) { *ppv = static_cast<IExplorerCommand*>(this); AddRef(); return S_OK; }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (!r) delete this;
        return r;
    }

    IFACEMETHODIMP GetTitle(IShellItemArray*, PWSTR* name) override { return SHStrDupW(Title(kind_), name); }
    IFACEMETHODIMP GetIcon(IShellItemArray*, PWSTR* icon) override {
        std::wstring s = ExePath(kind_) + L",0";
        return SHStrDupW(s.c_str(), icon);
    }
    IFACEMETHODIMP GetToolTip(IShellItemArray*, PWSTR* tip) override { *tip = nullptr; return E_NOTIMPL; }
    IFACEMETHODIMP GetCanonicalName(GUID* g) override { *g = GUID_NULL; return E_NOTIMPL; }
    IFACEMETHODIMP GetState(IShellItemArray* items, BOOL, EXPCMDSTATE* state) override {
        const bool hidden = kind_ != ROOT && (!Installed(kind_) || (std::wstring(VERBS[kind_].flag) == L"--encrypt" && EveryItemIsEncrypted(items)));
        *state = hidden ? ECS_HIDDEN : ECS_ENABLED;
        return S_OK;
    }
    IFACEMETHODIMP GetFlags(EXPCMDFLAGS* flags) override {
        *flags = kind_ == ROOT ? ECF_HASSUBCOMMANDS : ECF_DEFAULT;
        return S_OK;
    }
    IFACEMETHODIMP EnumSubCommands(IEnumExplorerCommand** e) override;

    IFACEMETHODIMP Invoke(IShellItemArray* items, IBindCtx*) override {
        if (kind_ == ROOT) return E_NOTIMPL;
        auto paths = PathsOf(items);
        if (paths.empty()) return S_OK;
        std::wstring exe = ExePath(kind_);
        if (!PathFileExistsW(exe.c_str())) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        // Shield takes every path at once (--scan=...), Shredder and Converter repeat the flag, Crypt opens one window per item.
        const std::wstring flag = VERBS[kind_].flag;
        std::vector<std::wstring> commands;
        std::wstring all = L"\"" + exe + L"\"";
        for (auto& p : paths) {
            if (flag == L"--encrypt") commands.push_back(all + L" " + flag + L" \"" + p + L"\"");
            else if (flag.back() == L'=') all += L" \"" + flag + p + L"\"";
            else all += L" " + flag + L" \"" + p + L"\"";
        }
        if (commands.empty()) commands.push_back(all);
        for (auto& cmd : commands) {
            STARTUPINFOW si = {sizeof(si)};
            PROCESS_INFORMATION pi = {};
            std::vector<wchar_t> buf(cmd.begin(), cmd.end());
            buf.push_back(0);
            if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return HRESULT_FROM_WIN32(GetLastError());
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        return S_OK;
    }

private:
    LONG ref_ = 1;
    int kind_;
};

class SubEnum : public IEnumExplorerCommand {
public:
    SubEnum() { InterlockedIncrement(&g_objects); }
    ~SubEnum() { InterlockedDecrement(&g_objects); }
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IEnumExplorerCommand) { *ppv = static_cast<IEnumExplorerCommand*>(this); AddRef(); return S_OK; }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (!r) delete this;
        return r;
    }
    IFACEMETHODIMP Next(ULONG celt, IExplorerCommand** out, ULONG* fetched) override {
        ULONG got = 0;
        while (got < celt && pos_ < (ULONG)COUNT) {
            out[got++] = new (std::nothrow) Cmd((int)pos_);
            if (!out[got - 1]) { got--; break; }
            pos_++;
        }
        if (fetched) *fetched = got;
        return got == celt ? S_OK : S_FALSE;
    }
    IFACEMETHODIMP Skip(ULONG n) override { pos_ += n; return pos_ <= (ULONG)COUNT ? S_OK : S_FALSE; }
    IFACEMETHODIMP Reset() override { pos_ = 0; return S_OK; }
    IFACEMETHODIMP Clone(IEnumExplorerCommand** e) override { auto* c = new (std::nothrow) SubEnum(); if (!c) return E_OUTOFMEMORY; c->pos_ = pos_; *e = c; return S_OK; }
private:
    LONG ref_ = 1;
    ULONG pos_ = 0;
};

IFACEMETHODIMP Cmd::EnumSubCommands(IEnumExplorerCommand** e) {
    *e = nullptr;
    if (kind_ != ROOT) return E_NOTIMPL;
    *e = new (std::nothrow) SubEnum();
    return *e ? S_OK : E_OUTOFMEMORY;
}

class Factory : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IClassFactory) { *ppv = static_cast<IClassFactory*>(this); AddRef(); return S_OK; }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (!r) delete this;
        return r;
    }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Cmd* c = new (std::nothrow) Cmd(ROOT);
        if (!c) return E_OUTOFMEMORY;
        HRESULT hr = c->QueryInterface(riid, ppv);
        c->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL) override { return S_OK; }
private:
    LONG ref_ = 1;
};

extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_module = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    *ppv = nullptr;
    if (clsid != CLSID_WhiteHatsMenu) return CLASS_E_CLASSNOTAVAILABLE;
    Factory* f = new (std::nothrow) Factory();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

extern "C" HRESULT WINAPI DllCanUnloadNow() { return g_objects == 0 ? S_OK : S_FALSE; }
