// Instalador/desinstalador do WhiteHats Data Repair (C++ / Win32, sem dependências).
// O programa e a CLI vão embutidos como recursos (ver setup.rc). Opções: /S (silencioso)  /D=pasta  /uninstall  /nodesktop
#include <windows.h>
#include <shlobj.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <filesystem>
namespace fs = std::filesystem;

#define APP L"WhiteHats Data Repair"
#define VER L"1.0.0"
#define EXE L"WhiteHatsDataRepair.exe"
#define CLI L"recover.exe"
#define UNI L"uninstall.exe"
#define BKP L"WhiteHatsBackup.exe"
#define REGKEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WhiteHatsDataRepair"

static HINSTANCE hInst; static HWND hWnd, eDir, cDesk, cMenu, bInst, bBrowse, pProg, sStat; static HFONT fN, fB, fT; static bool silent = false;


// ---- idiomas: português é a chave; en/es/ja/zh na ordem das colunas
static const wchar_t* LCODE[] = {L"pt", L"en", L"es", L"ja", L"zh"}; static const wchar_t* LNAME[] = {L"Português", L"English", L"Español", L"日本語", L"中文"}; static int LG = 1;
static const wchar_t* TT[][5] = {
 {L"Recuperação de dados, discos e gerenciamento de arquivos", L"Data recovery, disks and file management", L"Recuperación de datos, discos y gestión de archivos", L"データ復元・ディスク・ファイル管理", L"数据恢复、磁盘与文件管理"},
 {L"Instalar em:", L"Install to:", L"Instalar en:", L"インストール先:", L"安装到："},
 {L"Procurar…", L"Browse…", L"Examinar…", L"参照…", L"浏览…"},
 {L"Criar atalho na Área de Trabalho", L"Create a desktop shortcut", L"Crear acceso directo en el escritorio", L"デスクトップにショートカットを作成", L"创建桌面快捷方式"},
 {L"Adicionar ao Menu Iniciar", L"Add to the Start Menu", L"Añadir al menú Inicio", L"スタートメニューに追加", L"添加到开始菜单"},
 {L"O programa pede permissão de administrador ao abrir (necessária para ler discos).", L"The program asks for administrator permission when opened (needed to read disks).", L"El programa pide permiso de administrador al abrirse (necesario para leer discos).", L"プログラムは起動時に管理者権限を要求します (ディスクの読み取りに必要)。", L"程序启动时会请求管理员权限（读取磁盘所必需）。"},
 {L"Instalar", L"Install", L"Instalar", L"インストール", L"安装"},
 {L" — Instalação", L" — Setup", L" — Instalación", L" — セットアップ", L" — 安装程序"},
 {L"Idioma:", L"Language:", L"Idioma:", L"言語:", L"语言："},
 {L"Pasta de instalação", L"Installation folder", L"Carpeta de instalación", L"インストール先フォルダー", L"安装文件夹"},
 {L"Falha na instalação", L"Installation failed", L"Error de instalación", L"インストールに失敗しました", L"安装失败"},
 {L"Instalação concluída.\n\nAbrir o WhiteHats Data Repair agora?", L"Installation complete.\n\nOpen WhiteHats Data Repair now?", L"Instalación completada.\n\n¿Abrir WhiteHats Data Repair ahora?", L"インストールが完了しました。\n\nWhiteHats Data Repair を今すぐ開きますか?", L"安装完成。\n\n现在打开 WhiteHats Data Repair 吗？"},
 {L"Copiando arquivos…", L"Copying files…", L"Copiando archivos…", L"ファイルをコピー中…", L"正在复制文件…"},
 {L"Copiando ferramenta de linha de comando…", L"Copying the command-line tool…", L"Copiando la herramienta de línea de comandos…", L"コマンドラインツールをコピー中…", L"正在复制命令行工具…"},
 {L"Criando desinstalador…", L"Creating the uninstaller…", L"Creando el desinstalador…", L"アンインストーラーを作成中…", L"正在创建卸载程序…"},
 {L"Criando atalhos…", L"Creating shortcuts…", L"Creando accesos directos…", L"ショートカットを作成中…", L"正在创建快捷方式…"},
 {L"Registrando no Windows…", L"Registering with Windows…", L"Registrando en Windows…", L"Windows に登録中…", L"正在向 Windows 注册…"},
 {L"Concluído.", L"Done.", L"Completado.", L"完了しました。", L"完成。"},
 {L"recurso ausente", L"missing resource", L"recurso ausente", L"リソースがありません", L"缺少资源"},
 {L"não foi possível gravar ", L"could not write ", L"no se pudo escribir ", L"書き込めません: ", L"无法写入 "},
 {L" (o programa está aberto?)", L" (is the program open?)", L" (¿está abierto el programa?)", L" (プログラムが開いていませんか?)", L"（程序是否正在运行？）"},
 {L"erro de gravação em ", L"write error at ", L"error de escritura en ", L"書き込みエラー: ", L"写入错误："},
 {L"não foi possível criar a pasta: ", L"could not create the folder: ", L"no se pudo crear la carpeta: ", L"フォルダーを作成できません: ", L"无法创建文件夹："},
 {L"não foi possível criar o desinstalador", L"could not create the uninstaller", L"no se pudo crear el desinstalador", L"アンインストーラーを作成できません", L"无法创建卸载程序"},
 {L"Desinstalar", L"Uninstall", L"Desinstalar", L"アンインストール", L"卸载"},
 {L"Desinstalar o WhiteHats Data Repair", L"Uninstall WhiteHats Data Repair", L"Desinstalar WhiteHats Data Repair", L"WhiteHats Data Repair をアンインストール", L"卸载 WhiteHats Data Repair"},
 {L"Remover o WhiteHats Data Repair de", L"Remove WhiteHats Data Repair from", L"¿Quitar WhiteHats Data Repair de", L"WhiteHats Data Repair を次から削除しますか:", L"从以下位置移除 WhiteHats Data Repair："},
 {L"Seus arquivos recuperados e backups (Documentos\\RecuperadorBackups) não serão apagados.", L"Your recovered files and backups (Documents\\RecuperadorBackups) will not be deleted.", L"Tus archivos recuperados y copias (Documentos\\RecuperadorBackups) no se borrarán.", L"復元したファイルとバックアップ (ドキュメント\\RecuperadorBackups) は削除されません。", L"已恢复的文件和备份（文档\\RecuperadorBackups）不会被删除。"},
 {L"Feche o WhiteHats Data Repair e tente de novo.", L"Close WhiteHats Data Repair and try again.", L"Cierra WhiteHats Data Repair e inténtalo de nuevo.", L"WhiteHats Data Repair を閉じてからもう一度お試しください。", L"请关闭 WhiteHats Data Repair 后重试。"},
 {L"Desinstalado.", L"Uninstalled.", L"Desinstalado.", L"アンインストールしました。", L"已卸载。"},
};
static std::wstring T(const wchar_t* pt) { if (LG > 0) for (auto& r : TT) if (!wcscmp(r[0], pt)) return r[LG]; return pt; }
static int detectLang() { wchar_t b[LOCALE_NAME_MAX_LENGTH] = {}; GetUserDefaultLocaleName(b, LOCALE_NAME_MAX_LENGTH); for (int i = 0; i < 5; i++) { size_t n = wcslen(LCODE[i]); if (!_wcsnicmp(b, LCODE[i], n) && (b[n] == 0 || b[n] == L'-')) return i; } return 1; }
static void saveLang() { for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) { HKEY k; if (RegCreateKeyExW(root, L"Software\\WhiteHatsDataRepair", 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) { RegSetValueExW(k, L"Lang", 0, REG_SZ, (const BYTE*)LCODE[LG], (DWORD)((wcslen(LCODE[LG]) + 1) * 2)); RegCloseKey(k); } } }

static std::wstring folder(int csidl) { wchar_t p[MAX_PATH] = {}; SHGetFolderPathW(0, csidl, 0, 0, p); return p; }
static bool writeRes(int id, const fs::path& to, std::wstring& err) {
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), RT_RCDATA); if (!r) { err = T(L"recurso ausente"); return false; }
    HGLOBAL g = LoadResource(0, r); DWORD n = SizeofResource(0, r); const void* d = LockResource(g);
    HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { err = T(L"não foi possível gravar ") + to.wstring() + T(L" (o programa está aberto?)"); return false; }
    DWORD w = 0; bool ok = WriteFile(h, d, n, &w, 0) && w == n; CloseHandle(h); if (!ok) err = T(L"erro de gravação em ") + to.wstring(); return ok;
}
static bool makeLink(const fs::path& lnk, const fs::path& target, const std::wstring& desc) {
    IShellLinkW* sl = nullptr; if (FAILED(CoCreateInstance(CLSID_ShellLink, 0, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) return false;
    sl->SetPath(target.c_str()); sl->SetWorkingDirectory(target.parent_path().c_str()); sl->SetDescription(desc.c_str()); sl->SetIconLocation(target.c_str(), 0);
    IPersistFile* pf = nullptr; bool ok = false; if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); } sl->Release(); return ok;
}
static void regStr(HKEY k, const wchar_t* n, const std::wstring& v) { RegSetValueExW(k, n, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)); }
static void status(const std::wstring& s, int pct) { if (sStat) SetWindowTextW(sStat, s.c_str()); if (pProg) SendMessage(pProg, PBM_SETPOS, pct, 0); if (hWnd) UpdateWindow(hWnd); }

static bool install(const fs::path& dir, bool desktop, bool menu, std::wstring& err) {
    std::error_code ec; fs::create_directories(dir, ec); if (ec) { err = T(L"não foi possível criar a pasta: ") + dir.wstring(); return false; }
    status(T(L"Copiando arquivos…"), 15); if (!writeRes(3, dir / EXE, err)) return false;
    status(T(L"Copiando ferramenta de linha de comando…"), 40); if (!writeRes(4, dir / CLI, err)) return false; if (!writeRes(5, dir / BKP, err)) return false;
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH); status(T(L"Criando desinstalador…"), 55);
    fs::copy_file(self, dir / UNI, fs::copy_options::overwrite_existing, ec); if (ec) { err = T(L"não foi possível criar o desinstalador"); return false; }
    status(T(L"Criando atalhos…"), 70);
    if (menu) { fs::path m = fs::path(folder(CSIDL_COMMON_PROGRAMS)) / APP; fs::create_directories(m, ec); makeLink(m / (std::wstring(APP) + L".lnk"), dir / EXE, APP); makeLink(m / L"WhiteHats Backup.lnk", dir / BKP, L"WhiteHats Backup"); makeLink(m / (T(L"Desinstalar") + L".lnk"), dir / UNI, T(L"Desinstalar o WhiteHats Data Repair")); }
    if (desktop) makeLink(fs::path(folder(CSIDL_COMMON_DESKTOPDIRECTORY)) / (std::wstring(APP) + L".lnk"), dir / EXE, APP);
    saveLang(); status(T(L"Registrando no Windows…"), 85); HKEY k; if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REGKEY, 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) {
        regStr(k, L"DisplayName", APP); regStr(k, L"DisplayVersion", VER); regStr(k, L"Publisher", L"WhiteHats"); regStr(k, L"InstallLocation", dir.wstring()); regStr(k, L"DisplayIcon", (dir / EXE).wstring());
        regStr(k, L"UninstallString", L"\"" + (dir / UNI).wstring() + L"\" /uninstall"); DWORD one = 1, kb = (DWORD)((fs::file_size(dir / EXE, ec) + fs::file_size(dir / CLI, ec) + fs::file_size(dir / BKP, ec) + fs::file_size(dir / UNI, ec)) / 1024);
        RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (BYTE*)&one, 4); RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (BYTE*)&one, 4); RegSetValueExW(k, L"EstimatedSize", 0, REG_DWORD, (BYTE*)&kb, 4); RegCloseKey(k); }
    status(T(L"Concluído."), 100); return true;
}
static void uninstall(bool quiet) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH); fs::path dir = fs::path(self).parent_path();
    if (!quiet && MessageBoxW(0, (T(L"Remover o WhiteHats Data Repair de") + L"\n" + dir.wstring() + L" ?\n\n" + T(L"Seus arquivos recuperados e backups (Documentos\\RecuperadorBackups) não serão apagados.")).c_str(), T(L"Desinstalar").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::error_code ec; bool locked = false;
    for (auto n : {EXE, CLI, BKP}) { fs::remove(dir / n, ec); if (fs::exists(dir / n)) locked = true; }
    if (locked) { if (!quiet) MessageBoxW(0, T(L"Feche o WhiteHats Data Repair e tente de novo.").c_str(), T(L"Desinstalar").c_str(), MB_ICONWARNING); return; }
    fs::remove_all(fs::path(folder(CSIDL_COMMON_PROGRAMS)) / APP, ec); fs::remove(fs::path(folder(CSIDL_COMMON_DESKTOPDIRECTORY)) / (std::wstring(APP) + L".lnk"), ec); RegDeleteKeyW(HKEY_LOCAL_MACHINE, REGKEY); { HKEY rk; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &rk) == ERROR_SUCCESS) { RegDeleteValueW(rk, L"WhiteHatsBackup"); RegCloseKey(rk); } }
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 >nul & del /f /q \"" + std::wstring(self) + L"\" & rmdir \"" + dir.wstring() + L"\""; STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{};
    if (CreateProcessW(0, cmd.data(), 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    if (!quiet) MessageBoxW(0, T(L"Desinstalado.").c_str(), APP, MB_ICONINFORMATION);
}

static HWND cLang, lInst, lNote;
static void relabel() { SetWindowTextW(lInst, T(L"Instalar em:").c_str()); SetWindowTextW(bBrowse, T(L"Procurar…").c_str()); SetWindowTextW(cDesk, T(L"Criar atalho na Área de Trabalho").c_str()); SetWindowTextW(cMenu, T(L"Adicionar ao Menu Iniciar").c_str()); SetWindowTextW(lNote, T(L"O programa pede permissão de administrador ao abrir (necessária para ler discos).").c_str()); SetWindowTextW(bInst, T(L"Instalar").c_str()); SetWindowTextW(hWnd, (std::wstring(APP) + T(L" — Instalação")).c_str()); InvalidateRect(hWnd, 0, TRUE); }
static std::wstring text(HWND h) { wchar_t b[1024] = {}; GetWindowTextW(h, b, 1023); return b; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkColor((HDC)w, RGB(255, 255, 255)); SetTextColor((HDC)w, RGB(17, 24, 39)); return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); RECT hd{0, 0, r.right, 92}; HBRUSH b = CreateSolidBrush(RGB(15, 23, 42)); FillRect(dc, &hd, b); DeleteObject(b);
        HICON ic = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, 56, 56, 0); if (ic) { DrawIconEx(dc, 24, 18, ic, 56, 56, 0, 0, DI_NORMAL); DestroyIcon(ic); }
        SetBkMode(dc, TRANSPARENT); SelectObject(dc, fT); SetTextColor(dc, RGB(255, 255, 255)); RECT t{96, 20, r.right, 56}; DrawTextW(dc, APP, -1, &t, DT_SINGLELINE); SelectObject(dc, fN); SetTextColor(dc, RGB(148, 163, 184)); RECT t2{96, 54, r.right, 80}; DrawTextW(dc, T(L"Recuperação de dados, discos e gerenciamento de arquivos").c_str(), -1, &t2, DT_SINGLELINE); EndPaint(h, &ps); return 0; }
    case WM_COMMAND:
        if (LOWORD(w) == 15 && HIWORD(w) == CBN_SELCHANGE) { int i = (int)SendMessage(cLang, CB_GETCURSEL, 0, 0); if (i >= 0) { LG = i; relabel(); } return 0; }
        if (LOWORD(w) == 11) { BROWSEINFOW bi{}; bi.hwndOwner = h; std::wstring ttl = T(L"Pasta de instalação"); bi.lpszTitle = ttl.c_str(); bi.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS; if (PIDLIST_ABSOLUTE p = SHBrowseForFolderW(&bi)) { wchar_t b[MAX_PATH]; if (SHGetPathFromIDListW(p, b)) SetWindowTextW(eDir, (std::wstring(b) + L"\\" + APP).c_str()); CoTaskMemFree(p); } }
        if (LOWORD(w) == 10) { EnableWindow(bInst, FALSE); std::wstring err; bool ok = install(text(eDir), SendMessage(cDesk, BM_GETCHECK, 0, 0) == BST_CHECKED, SendMessage(cMenu, BM_GETCHECK, 0, 0) == BST_CHECKED, err);
            if (!ok) { MessageBoxW(h, err.c_str(), T(L"Falha na instalação").c_str(), MB_ICONERROR); EnableWindow(bInst, TRUE); status(L"", 0); }
            else if (MessageBoxW(h, T(L"Instalação concluída.\n\nAbrir o WhiteHats Data Repair agora?").c_str(), APP, MB_YESNO | MB_ICONINFORMATION) == IDYES) { ShellExecuteW(0, L"open", (fs::path(text(eDir)) / EXE).c_str(), 0, 0, SW_SHOWNORMAL); DestroyWindow(h); } else DestroyWindow(h); }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static HWND mk(const wchar_t* cls, const wchar_t* t, DWORD st, int x, int y, int w, int h, int id, DWORD ex = 0) { HWND c = CreateWindowExW(ex, cls, t, WS_CHILD | WS_VISIBLE | st, x, y, w, h, hWnd, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(c, WM_SETFONT, (WPARAM)fN, TRUE); return c; }
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmd, int show) {
    hInst = hi; std::wstring c = cmd ? cmd : L""; CoInitialize(0); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    auto has = [&](const wchar_t* s) { return c.find(s) != std::wstring::npos; }; silent = has(L"/S") || has(L"/s");
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH); bool isUn = fs::path(self).filename() == UNI || has(L"/uninstall");
    LG = detectLang(); { wchar_t sv[16] = {}; DWORD n = sizeof sv; if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\WhiteHatsDataRepair", L"Lang", RRF_RT_REG_SZ, 0, sv, &n) == ERROR_SUCCESS && isUn) for (int i = 0; i < 5; i++) if (!wcscmp(sv, LCODE[i])) LG = i; }
    { size_t q = c.find(L"/LANG="); if (q != std::wstring::npos) for (int i = 0; i < 5; i++) if (!_wcsnicmp(c.c_str() + q + 6, LCODE[i], 2)) LG = i; }
    if (isUn) { uninstall(silent); return 0; }
    std::wstring dir = folder(CSIDL_PROGRAM_FILES) + L"\\" + APP; size_t d = c.find(L"/D="); if (d != std::wstring::npos) { dir = c.substr(d + 3); if (dir.size() > 1 && dir.front() == L'"') dir = dir.substr(1, dir.find(L'"', 1) - 1); else { size_t e = dir.find(L" /"); if (e != std::wstring::npos) dir = dir.substr(0, e); } while (!dir.empty() && dir.back() == L' ') dir.pop_back(); }
    if (silent) { std::wstring err; bool ok = install(dir, !has(L"/nodesktop"), true, err); if (!ok) { fwprintf(stderr, L"%ls\n", err.c_str()); return 1; } return 0; }
    fN = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fB = CreateFontW(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fT = CreateFontW(-26, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HICON big = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, 0);
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); wc.lpszClassName = L"WhdrSetup"; wc.hIcon = big; RegisterClassExW(&wc);
    RECT r{0, 0, 560, 360}; AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE); hWnd = CreateWindowExW(0, L"WhdrSetup", (std::wstring(APP) + T(L" — Instalação")).c_str(), WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2, (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2, r.right - r.left, r.bottom - r.top, 0, 0, hi, 0);
    lInst = mk(L"STATIC", T(L"Instalar em:").c_str(), 0, 24, 112, 200, 20, 0); eDir = mk(L"EDIT", dir.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 24, 136, 410, 26, 12, WS_EX_CLIENTEDGE); bBrowse = mk(L"BUTTON", T(L"Procurar…").c_str(), WS_TABSTOP, 446, 135, 90, 28, 11);
    cDesk = mk(L"BUTTON", T(L"Criar atalho na Área de Trabalho").c_str(), BS_AUTOCHECKBOX | WS_TABSTOP, 24, 182, 400, 24, 13); SendMessage(cDesk, BM_SETCHECK, BST_CHECKED, 0); cMenu = mk(L"BUTTON", T(L"Adicionar ao Menu Iniciar").c_str(), BS_AUTOCHECKBOX | WS_TABSTOP, 24, 212, 400, 24, 14); SendMessage(cMenu, BM_SETCHECK, BST_CHECKED, 0);
    lNote = mk(L"STATIC", T(L"O programa pede permissão de administrador ao abrir (necessária para ler discos).").c_str(), 0, 24, 248, 520, 20, 0);
    cLang = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 424, 12, 112, 200, 15); for (auto n : LNAME) SendMessageW(cLang, CB_ADDSTRING, 0, (LPARAM)n); SendMessage(cLang, CB_SETCURSEL, LG, 0);
    pProg = mk(PROGRESS_CLASSW, L"", 0, 24, 282, 512, 12, 0); sStat = mk(L"STATIC", L"", 0, 24, 300, 340, 20, 0); bInst = mk(L"BUTTON", T(L"Instalar").c_str(), BS_DEFPUSHBUTTON | WS_TABSTOP, 446, 296, 90, 32, 10); SendMessage(bInst, WM_SETFONT, (WPARAM)fB, TRUE);
    ShowWindow(hWnd, show); UpdateWindow(hWnd); MSG m; while (GetMessage(&m, 0, 0, 0)) { if (!IsDialogMessage(hWnd, &m)) { TranslateMessage(&m); DispatchMessage(&m); } } return 0;
}
