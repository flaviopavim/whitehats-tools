#pragma once
// For the tools started from the right-click menu: single instance (Explorer starts one process per selected item and
// all of them hand their item to the first window), item list and multi-file picker. Include after ui.h.
#include <algorithm>

static std::function<void(const std::vector<std::wstring>&)> gOnArgs;
static std::function<bool()> gCanClose;   // false = there is work in progress (it gets cancelled before closing)
static WNDPROC gOrigProc = nullptr;
static const ULONG_PTR WH_ARGS = 0x57485447;

static std::vector<std::wstring> argvW() {
    int n = 0; LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n); std::vector<std::wstring> v;
    for (int i = 1; a && i < n; i++) v.push_back(a[i]);
    if (a) LocalFree(a); return v;
}
static LRESULT CALLBACK toolProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COPYDATA) {
        auto* c = (COPYDATASTRUCT*)l; if (c->dwData != WH_ARGS) return FALSE;
        std::wstring all((const wchar_t*)c->lpData, c->cbData / sizeof(wchar_t)); std::vector<std::wstring> v; size_t p = 0, e;
        while ((e = all.find(L'\n', p)) != std::wstring::npos) { v.push_back(all.substr(p, e - p)); p = e + 1; }
        postFn([v] {
            for (auto& a : v) if (a == L"/tray") return;      // a second start at logon: stay as we are
            if (gOnArgs) gOnArgs(v); ShowWindow(hMain, IsIconic(hMain) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(hMain); });
        return TRUE;
    }
    if (m == WM_CLOSE && gCanClose && !gCanClose()) return 0;
    return CallWindowProcW(gOrigProc, h, m, w, l);
}
// called from appInit; if a window is already open, hands the arguments to it and ends this process
static void singleStart(const wchar_t* name) {
    if (!shotMode) {
        CreateMutexW(nullptr, FALSE, name);
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            struct Find { const wchar_t* name; HWND hw; } f{name, nullptr};
            for (int i = 0; i < 100 && !f.hw; i++) {
                EnumWindows([](HWND h, LPARAM p) -> BOOL { auto* x = (Find*)p; if (GetPropW(h, x->name)) { x->hw = h; return FALSE; } return TRUE; }, (LPARAM)&f);
                if (!f.hw) Sleep(100);
            }
            if (f.hw) {
                std::wstring all; for (auto& a : argvW()) all += a + L"\n";
                COPYDATASTRUCT c{WH_ARGS, (DWORD)(all.size() * sizeof(wchar_t)), all.data()};
                DWORD pid = 0; GetWindowThreadProcessId(f.hw, &pid); AllowSetForegroundWindow(pid);
                if (SendMessageW(f.hw, WM_COPYDATA, 0, (LPARAM)&c)) ExitProcess(0);
            }
        }
        SetPropW(hMain, name, (HANDLE)1);
    }
    gOrigProc = (WNDPROC)SetWindowLongPtrW(hMain, GWLP_WNDPROC, (LONG_PTR)toolProc);
}

// list of chosen files and folders
struct PathList {
    HWND list = nullptr; std::vector<std::wstring> items;
    void add(const std::wstring& p) {
        std::wstring full(32768, 0); full.resize(GetFullPathNameW(p.c_str(), 32768, full.data(), nullptr));
        DWORD a = GetFileAttributesW((full.size() < MAX_PATH ? full : L"\\\\?\\" + full).c_str()); if (full.empty() || a == INVALID_FILE_ATTRIBUTES) return;
        for (auto& i : items) if (!_wcsicmp(i.c_str(), full.c_str())) return;
        items.push_back(full); lvAdd(list, {U8(full), a & FILE_ATTRIBUTE_DIRECTORY ? tr(std::string("Folder")) : tr(std::string("File"))});
    }
    void removeSelected() { for (int i = (int)items.size() - 1; i >= 0; i--) if (ListView_GetItemState(list, i, LVIS_SELECTED)) { ListView_DeleteItem(list, i); items.erase(items.begin() + i); } }
    void clear() { items.clear(); ListView_DeleteAllItems(list); }
};
static std::vector<std::wstring> pickFiles(const wchar_t* filter) {
    std::vector<wchar_t> b(65536, 0); OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = hMain; o.lpstrFile = b.data(); o.nMaxFile = (DWORD)b.size(); o.lpstrFilter = filter;
    o.Flags = OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    std::vector<std::wstring> v; if (!GetOpenFileNameW(&o)) return v;
    std::wstring first = b.data(); const wchar_t* p = b.data() + first.size() + 1;
    if (!*p) return {first};
    while (*p) { std::wstring n = p; v.push_back(first + L"\\" + n); p += n.size() + 1; }
    return v;
}
