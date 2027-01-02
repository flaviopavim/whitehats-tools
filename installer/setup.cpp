// Single installer of WhiteHats Tools (C++ / Win32). Each tool is a component: you choose which ones to install,
// and running it again, checking adds and unchecking removes.
// Options: /S (silent)  /COMPONENTS=shield,files,disk,remote,devices,memory  /CLASSICMENU  /D=folder (last)
//          /LANG=en|pt|es|ja|zh  /uninstall  /nodesktop
#include <windows.h>
#include <shlobj.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <set>
#include <filesystem>
namespace fs = std::filesystem;

#define APP L"WhiteHats Tools"
#define VER L"2.9.0"
#define UNI L"uninstall.exe"
#define REGKEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WhiteHatsTools"
#define APPKEY L"Software\\WhiteHatsTools"

struct File { int res; const wchar_t* name; };
struct Comp { const wchar_t* id; const wchar_t* title; const wchar_t* desc; const wchar_t* exe; std::vector<File> files; bool zip; };
// in order of expected use
static const Comp COMPS[] = {
    {L"shield", L"WhiteHats Shield", L"Computer security, cleanup, performance and network tools", L"Shield\\WhiteHats Shield.exe", {{107, L"shield.zip"}}, true},
    {L"files", L"WhiteHats File Manager", L"Organize, back up, encrypt, convert and shred files", L"WhiteHatsFileManager.exe", {{104, L"WhiteHatsFileManager.exe"}}, false},
    {L"disk", L"WhiteHats Recovery", L"Recovers lost data and repairs disks, discs, USB drives, files and videos", L"WhiteHatsDiskRepair.exe", {{101, L"WhiteHatsDiskRepair.exe"}, {102, L"recover.exe"}}, false},
    {L"remote", L"WhiteHats Remote", L"Remote assistance: see and control another computer, with permission", L"WhiteHatsRemote.exe", {{113, L"WhiteHatsRemote.exe"}}, false},
    {L"devices", L"WhiteHats Devices", L"Control ESP32 boards and other devices over the internet", L"WhiteHatsDevices.exe", {{112, L"WhiteHatsDevices.exe"}}, false},
    {L"memory", L"WhiteHats Memory", L"Find and change values in program memory (advanced)", L"WhiteHatsMemory.exe", {{106, L"WhiteHatsMemory.exe"}}, false},
};
static const int NC = (int)(sizeof COMPS / sizeof *COMPS);
// Memory changes other programs' memory and Remote lets others into the computer: only for those who ask for them
static bool onByDefault(const wchar_t* id) { return wcscmp(id, L"memory") != 0 && wcscmp(id, L"remote") != 0; }

static HINSTANCE hInst; static HWND hWnd, eDir, cDesk, cMenu, cClassic, bInst, bBrowse, pProg, sStat, lInst, cLang, cComp[NC], lComp[NC], lHead; static HFONT fN, fB, fT;
static std::set<std::wstring> installed; static std::wstring installedDir;

// ---- languages: English is the key; the other columns follow LCODE
static const wchar_t* LCODE[] = {L"en", L"pt", L"es", L"ja", L"zh"}; static const wchar_t* LNAME[] = {L"English", L"Português", L"Español", L"日本語", L"中文"}; static int LG = 0;
static const wchar_t* TT[][5] = {
 {L"Security tools in one place", L"Ferramentas de segurança em um só lugar", L"Herramientas de seguridad en un solo lugar", L"セキュリティツールをひとつに", L"安全工具合集"},
 {L"Install to:", L"Instalar em:", L"Instalar en:", L"インストール先:", L"安装到："},
 {L"Browse…", L"Procurar…", L"Examinar…", L"参照…", L"浏览…"},
 {L"Create desktop shortcuts", L"Criar atalhos na Área de Trabalho", L"Crear accesos directos en el escritorio", L"デスクトップにショートカットを作成", L"创建桌面快捷方式"},
 {L"Classic right-click menu: shows WhiteHats on the first menu of Windows 11", L"Menu clássico no botão direito: mostra o WhiteHats no primeiro menu do Windows 11", L"Menú clásico del clic derecho: muestra WhiteHats en el primer menú de Windows 11", L"従来の右クリックメニュー: Windows 11 の最初のメニューに WhiteHats を表示", L"经典右键菜单：在 Windows 11 的第一层菜单显示 WhiteHats"},
 {L"Sign out of Windows and in again to apply the right-click menu.", L"Saia da conta do Windows e entre de novo para aplicar o menu do botão direito.", L"Cierre la sesión de Windows y vuelva a entrar para aplicar el menú.", L"右クリックメニューを反映するには、サインアウトしてから再度サインインしてください。", L"请注销并重新登录 Windows 以应用右键菜单。"},
 {L"Control ESP32 boards and other devices over the internet", L"Controla placas ESP32 e outros dispositivos pela internet", L"Controla placas ESP32 y otros dispositivos por internet", L"ESP32 などのデバイスをインターネット経由で操作", L"通过互联网控制 ESP32 开发板和其他设备"},
 {L"Add to the Start Menu", L"Adicionar ao Menu Iniciar", L"Añadir al menú Inicio", L"スタートメニューに追加", L"添加到开始菜单"},
 {L"Choose the tools:", L"Escolha as ferramentas:", L"Elija las herramientas:", L"ツールを選択:", L"选择工具："},
 {L"Check to install, uncheck to remove:", L"Marque para instalar, desmarque para remover:", L"Marque para instalar, desmarque para quitar:", L"チェックで追加、外すと削除:", L"勾选安装，取消勾选移除："},
 {L"Install", L"Instalar", L"Instalar", L"インストール", L"安装"},
 {L"Update", L"Atualizar", L"Actualizar", L"更新", L"更新"},
 {L" — Setup", L" — Instalação", L" — Instalación", L" — セットアップ", L" — 安装程序"},
 {L"Recovers lost data and repairs disks, discs, USB drives, files and videos", L"Recupera dados perdidos e repara discos, CD/DVD, pendrives, arquivos e vídeos", L"Recupera datos perdidos y repara discos, CD/DVD, USB, archivos y vídeos", L"失われたデータを復元し、ディスク、CD/DVD、USB、ファイル、動画を修復", L"恢复丢失的数据，修复磁盘、光盘、U 盘、文件和视频"},
 {L"Organize, back up, encrypt, convert and shred files", L"Organizar, fazer backup, criptografar, converter e triturar arquivos", L"Organizar, copiar, cifrar, convertir y triturar archivos", L"ファイルの整理、バックアップ、暗号化、変換、完全消去", L"整理、备份、加密、转换和粉碎文件"},
 {L"Scan files", L"Verificar arquivos", L"Analizar archivos", L"ファイルを検査", L"扫描文件"},
 {L"Encrypt", L"Criptografar", L"Cifrar", L"暗号化", L"加密"},
 {L"Convert", L"Converter", L"Convertir", L"変換", L"转换"},
 {L"Shred", L"Triturar", L"Triturar", L"完全消去", L"粉碎"},
 {L"Convert with WhiteHats", L"Converter com WhiteHats", L"Convertir con WhiteHats", L"WhiteHats で変換", L"用 WhiteHats 转换"},
 {L"Encrypt with WhiteHats (.whz)", L"Criptografar com WhiteHats (.whz)", L"Cifrar con WhiteHats (.whz)", L"WhiteHats で暗号化 (.whz)", L"用 WhiteHats 加密 (.whz)"},
 {L"Decrypt with WhiteHats", L"Descriptografar com WhiteHats", L"Descifrar con WhiteHats", L"WhiteHats で復号", L"用 WhiteHats 解密"},
 {L"WhiteHats encrypted file", L"Arquivo criptografado do WhiteHats", L"Archivo cifrado de WhiteHats", L"WhiteHats 暗号化ファイル", L"WhiteHats 加密文件"},
 {L"Shred with WhiteHats", L"Triturar com WhiteHats", L"Triturar con WhiteHats", L"WhiteHats で完全消去", L"用 WhiteHats 粉碎"},
 {L"Remote assistance: see and control another computer, with permission", L"Assistência remota: ver e controlar outro computador, com permissão", L"Asistencia remota: ver y controlar otro equipo, con permiso", L"リモートサポート: 許可を得て別の PC を閲覧・操作", L"远程协助：经许可查看和控制另一台电脑"},
 {L"Find and change values in program memory (advanced)", L"Busca e altera valores na memória de programas (avançado)", L"Busca y cambia valores en la memoria de programas (avanzado)", L"プログラムのメモリ値を検索・変更 (上級者向け)", L"查找并修改程序内存中的数值（高级）"},
 {L"Computer security, cleanup, performance and network tools", L"Segurança, limpeza, desempenho e ferramentas de rede", L"Seguridad, limpieza, rendimiento y herramientas de red", L"セキュリティ、掃除、性能、ネットワークツール", L"安全、清理、性能与网络工具"},
 {L"Select at least one tool (to remove everything, use Uninstall).", L"Marque pelo menos uma ferramenta (para tirar tudo, use Desinstalar).", L"Marque al menos una herramienta (para quitar todo, use Desinstalar).", L"ツールを 1 つ以上選んでください (すべて削除する場合はアンインストール)。", L"请至少选择一个工具（全部移除请使用卸载）。"},
 {L"Close the WhiteHats programs and try again. In use: ", L"Feche os programas do WhiteHats e tente de novo. Em uso: ", L"Cierre los programas de WhiteHats e inténtelo de nuevo. En uso: ", L"WhiteHats のプログラムを閉じて再試行してください。使用中: ", L"请关闭 WhiteHats 程序后重试。正在使用："},
 {L"Installation failed", L"Falha na instalação", L"Error de instalación", L"インストールに失敗しました", L"安装失败"},
 {L"Done.", L"Concluído.", L"Completado.", L"完了しました。", L"完成。"},
 {L"Copying ", L"Copiando ", L"Copiando ", L"コピー中: ", L"正在复制 "},
 {L"Removing ", L"Removendo ", L"Quitando ", L"削除中: ", L"正在移除 "},
 {L"missing resource", L"recurso ausente", L"recurso ausente", L"リソースがありません", L"缺少资源"},
 {L"could not write ", L"não foi possível gravar ", L"no se pudo escribir ", L"書き込めません: ", L"无法写入 "},
 {L"Uninstall", L"Desinstalar", L"Desinstalar", L"アンインストール", L"卸载"},
 {L"Remove all WhiteHats Tools from", L"Remover todas as ferramentas do WhiteHats Tools de", L"¿Quitar todas las herramientas de WhiteHats Tools de", L"次の場所の WhiteHats Tools をすべて削除しますか:", L"从以下位置移除所有 WhiteHats Tools："},
 {L"Your files, recoveries and backups will not be deleted.", L"Seus arquivos, recuperações e backups não serão apagados.", L"Sus archivos, recuperaciones y copias no se borrarán.", L"ファイル、復元結果、バックアップは削除されません。", L"您的文件、恢复结果和备份不会被删除。"},
 {L"Uninstalled.", L"Desinstalado.", L"Desinstalado.", L"アンインストールしました。", L"已卸载。"},
};
static std::wstring T(const wchar_t* en) { if (LG > 0) for (auto& r : TT) if (!wcscmp(r[0], en)) return r[LG]; return en; }
static int detectLang() { wchar_t b[LOCALE_NAME_MAX_LENGTH] = {}; GetUserDefaultLocaleName(b, LOCALE_NAME_MAX_LENGTH); for (int i = 0; i < 5; i++) { size_t n = wcslen(LCODE[i]); if (!_wcsnicmp(b, LCODE[i], n) && (b[n] == 0 || b[n] == L'-')) return i; } return 0; }
static void regStr(HKEY k, const wchar_t* n, const std::wstring& v) { RegSetValueExW(k, n, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)); }
static std::wstring regGet(HKEY root, const wchar_t* key, const wchar_t* name) { wchar_t b[1024] = {}; DWORD n = sizeof b - 2; return RegGetValueW(root, key, name, RRF_RT_REG_SZ, 0, b, &n) == ERROR_SUCCESS ? std::wstring(b) : L""; }
static void saveLang() { for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) { HKEY k; if (RegCreateKeyExW(root, APPKEY, 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) { regStr(k, L"Lang", LCODE[LG]); RegCloseKey(k); } } }
static std::set<std::wstring> splitList(const std::wstring& s) { std::set<std::wstring> r; std::wstring cur; for (wchar_t c : s + L",") { if (c == L',') { if (!cur.empty()) r.insert(cur); cur.clear(); } else if (c != L' ') cur += (wchar_t)towlower(c); } return r; }

static std::wstring folder(int csidl) { wchar_t p[MAX_PATH] = {}; SHGetFolderPathW(0, csidl, 0, 0, p); return p; }
static bool writeRes(int id, const fs::path& to, std::wstring& err) {
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), RT_RCDATA); if (!r) { err = T(L"missing resource"); return false; }
    HGLOBAL g = LoadResource(0, r); DWORD n = SizeofResource(0, r); const void* d = LockResource(g);
    HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { err = T(L"could not write ") + to.wstring(); return false; }
    DWORD w = 0; bool ok = WriteFile(h, d, n, &w, 0) && w == n; CloseHandle(h); if (!ok) err = T(L"could not write ") + to.wstring(); return ok;
}
static bool run(std::wstring cmd) {
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{}; if (!CreateProcessW(0, cmd.data(), 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, INFINITE); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return code == 0;
}
static bool inUse(const fs::path& p) {
    if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return true; CloseHandle(h); return false;
}
static bool makeLink(const fs::path& lnk, const fs::path& target, const std::wstring& desc) {
    IShellLinkW* sl = nullptr; if (FAILED(CoCreateInstance(CLSID_ShellLink, 0, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) return false;
    sl->SetPath(target.c_str()); sl->SetWorkingDirectory(target.parent_path().c_str()); sl->SetDescription(desc.c_str()); sl->SetIconLocation(target.c_str(), 0);
    IPersistFile* pf = nullptr; bool ok = false; if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); } sl->Release(); return ok;
}
static void status(const std::wstring& s, int pct) { if (sStat) SetWindowTextW(sStat, s.c_str()); if (pProg) SendMessage(pProg, PBM_SETPOS, pct, 0); if (hWnd) UpdateWindow(hWnd); }

static fs::path menuDir() { return fs::path(folder(CSIDL_COMMON_PROGRAMS)) / APP; }
static fs::path deskLink(const Comp& c) { return fs::path(folder(CSIDL_COMMON_DESKTOPDIRECTORY)) / (T(c.title) + L".lnk"); }

// ---- Explorer right-click menu "WhiteHats" (all users).
// A classic "WhiteHats" submenu, under "Show more options" on Windows 11. The top menu of Windows 11 needs a signed
// package (shellext\\); installing it meant trusting our own certificate and running PowerShell, which antivirus
// programs rightly distrust, so it waits for a code signing certificate from a recognized authority.
static void regKey(const std::wstring& path, const wchar_t* name, const std::wstring& value) {
    HKEY k; if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, (L"Software\\Classes\\" + path).c_str(), 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) { regStr(k, name, value); RegCloseKey(k); }
}
struct MenuItem { const wchar_t* comp; const wchar_t* key; const wchar_t* label; const wchar_t* flag; };
static const MenuItem MENU[] = {
    {L"shield", L"1scan", L"Scan files", L"\"--scan=%1\""},
    {L"files", L"2encrypt", L"Encrypt", L"--encrypt \"%1\""},
    {L"files", L"3convert", L"Convert", L"--convert \"%1\""},
    {L"files", L"4shred", L"Shred", L"--shred \"%1\""},
};

static void removeMenu() {
    // "WhiteHatsCrypt/Convert/Shred" are the separate entries of earlier versions
    for (std::wstring root : {L"*", L"Directory"})
        for (const wchar_t* key : {L"WhiteHats", L"WhiteHatsCrypt", L"WhiteHatsConvert", L"WhiteHatsShred"}) RegDeleteTreeW(HKEY_LOCAL_MACHINE, (L"Software\\Classes\\" + root + L"\\shell\\" + key).c_str());
}

static void classicMenu(const std::set<std::wstring>& done, const fs::path& dir) {
    for (std::wstring root : {L"*", L"Directory"}) {
        std::wstring top = root + L"\\shell\\WhiteHats";
        for (auto& m : MENU) {
            if (!done.count(m.comp)) continue;
            const Comp* c = nullptr; for (auto& k : COMPS) if (!wcscmp(k.id, m.comp)) c = &k;
            std::wstring exe = L"\"" + (dir / c->exe).wstring() + L"\"", key = top + L"\\shell\\" + m.key;
            regKey(top, L"MUIVerb", L"WhiteHats"); regKey(top, L"SubCommands", L""); regKey(top, L"Icon", exe);
            regKey(key, L"MUIVerb", T(m.label)); regKey(key, L"Icon", exe); regKey(key, L"MultiSelectModel", L"Player");
            if (!wcscmp(m.key, L"2encrypt") && root == L"*") regKey(key, L"AppliesTo", L"NOT System.FileExtension:=\".whz\"");
            regKey(key + L"\\command", nullptr, exe + L" " + m.flag);
        }
    }
}

static void updateMenu(const std::set<std::wstring>& done, const fs::path& dir) {
    removeMenu();
    classicMenu(done, dir);
}

// Up to 2.6.0 the encrypted files were .wh: drop that association (only if it is still ours).
static void removeOldType() {
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\WhiteHats.wh");
    if (regGet(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.wh", nullptr) == L"WhiteHats.wh") RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.wh");
}

static void registerMenus(const Comp& c, const fs::path& dir) {
    if (wcscmp(c.id, L"files")) return;
    fs::path exe = dir / c.exe;
    removeOldType();
    regKey(L".whz", nullptr, L"WhiteHats.whz"); regKey(L"WhiteHats.whz", nullptr, T(L"WhiteHats encrypted file"));
    regKey(L"WhiteHats.whz\\DefaultIcon", nullptr, L"\"" + exe.wstring() + L"\",0");
    regKey(L"WhiteHats.whz\\shell\\open", L"MUIVerb", T(L"Decrypt with WhiteHats"));
    regKey(L"WhiteHats.whz\\shell\\open\\command", nullptr, L"\"" + exe.wstring() + L"\" --decrypt \"%1\"");
}
static void removeMenus(const Comp& c) {
    if (wcscmp(c.id, L"files")) return;
    removeOldType();
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\WhiteHats.whz");
    if (regGet(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.whz", nullptr) == L"WhiteHats.whz") RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.whz");
}

// ---- Windows 11: bring back the classic right-click menu, where the WhiteHats submenu is on the first level.
// It is a setting of the whole menu of the user, so it is off unless asked for, and only undone if we turned it on
// (or the user unchecks it).
#define CLASSIC L"Software\\Classes\\CLSID\\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}"
static bool signOutNeeded = false;
static bool windows11() { return _wtoi(regGet(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber").c_str()) >= 22000; }
static bool classicOn() { HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, CLASSIC L"\\InprocServer32", 0, KEY_READ, &k) != ERROR_SUCCESS) return false; RegCloseKey(k); return true; }
static void setClassic(bool on) {
    if (on == classicOn()) return;
    HKEY k;
    if (on) {
        if (RegCreateKeyExW(HKEY_CURRENT_USER, CLASSIC L"\\InprocServer32", 0, 0, 0, KEY_WRITE, 0, &k, 0) != ERROR_SUCCESS) return;
        regStr(k, nullptr, L""); RegCloseKey(k);
    } else RegDeleteTreeW(HKEY_CURRENT_USER, CLASSIC);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, REGKEY, 0, KEY_WRITE, &k) == ERROR_SUCCESS) { if (on) regStr(k, L"ClassicMenu", L"1"); else RegDeleteValueW(k, L"ClassicMenu"); RegCloseKey(k); }
    signOutNeeded = true;
}

// removes only what the installer itself put there
static void removeComp(const Comp& c, const fs::path& dir) {
    std::error_code ec;
    if (c.zip) { if (fs::exists(dir / c.exe, ec)) fs::remove_all(dir / L"Shield", ec); }
    else for (auto& f : c.files) fs::remove(dir / f.name, ec);
    fs::remove(menuDir() / (T(c.title) + L".lnk"), ec); fs::remove(deskLink(c), ec);
    removeMenus(c);
    if (!wcscmp(c.id, L"files")) {     // the scheduled backups that start with Windows
        HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, L"WhiteHatsBackup"); RegCloseKey(k); }
    }
    if (!wcscmp(c.id, L"remote")) {     // Remote starting with Windows
        HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, L"WhiteHatsRemote"); RegCloseKey(k); }
    }
    if (!wcscmp(c.id, L"shield")) {     // what Shield itself creates for the current user
        HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, L"WhiteHatsShield"); RegCloseKey(k); }
        for (auto key : {L"Software\\Classes\\*\\shell\\WhiteHatsShield", L"Software\\Classes\\Directory\\shell\\WhiteHatsShield", L"Software\\Classes\\whitehats-shield"}) RegDeleteTreeW(HKEY_CURRENT_USER, key);
    }
}

// Programs that are now part of another one: whoever had them gets the program that absorbed them.
struct Merged { const wchar_t* id; const wchar_t* into; const wchar_t* exe; std::vector<const wchar_t*> links; };
static const Merged MERGED[] = {
    {L"converter", L"files", L"WhiteHatsConverter.exe", {L"WhiteHats Converter"}},
    {L"shredder", L"files", L"WhiteHatsShredder.exe", {L"WhiteHats Shredder", L"WhiteHats Triturador"}},
    {L"data", L"disk", L"WhiteHatsDataRepair.exe", {L"WhiteHats Data Repair"}},
    {L"network", L"shield", L"WhiteHatsNetwork.exe", {L"WhiteHats Network"}},
    {L"crypt", L"files", L"WhiteHatsCrypt.exe", {L"WhiteHats Crypt"}},
    {L"backup", L"files", L"WhiteHatsBackup.exe", {L"WhiteHats Backup"}},
    {L"", L"disk", nullptr, {L"WhiteHats Disk Repair"}},   // renamed to WhiteHats Recovery
};
static std::set<std::wstring> migrate(std::set<std::wstring> ids) {
    for (auto& m : MERGED) if (ids.erase(m.id)) ids.insert(m.into);
    return ids;
}
static void removeMerged(const fs::path& dir) {
    std::error_code ec;
    for (auto& m : MERGED) {
        if (m.exe) fs::remove(dir / m.exe, ec);
        for (const wchar_t* n : m.links) for (const fs::path& where : {menuDir(), fs::path(folder(CSIDL_COMMON_DESKTOPDIRECTORY))}) fs::remove(where / (std::wstring(n) + L".lnk"), ec);
    }
}

// WhiteHats Backup is now part of File Manager: a "start with Windows" entry of the old program moves to the new one.
static void moveBackupStartup(const fs::path& dir) {
    const wchar_t* run = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (regGet(HKEY_CURRENT_USER, run, L"WhiteHatsBackup").find(L"WhiteHatsBackup.exe") == std::wstring::npos) return;
    HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, run, 0, KEY_WRITE, &k) == ERROR_SUCCESS) { regStr(k, L"WhiteHatsBackup", L"\"" + (dir / L"WhiteHatsFileManager.exe").wstring() + L"\" /tray"); RegCloseKey(k); }
}

static std::wstring busyFile(const fs::path& dir) {
    for (auto& m : MERGED) if (m.exe && inUse(dir / m.exe)) return m.exe;
    for (auto& c : COMPS) { if (c.zip) { if (inUse(dir / c.exe)) return c.title; } else for (auto& f : c.files) if (inUse(dir / f.name)) return f.name; }
    return L"";
}

static bool install(const fs::path& dir, const std::set<std::wstring>& want, bool desktop, bool menu, int classic, std::wstring& err) {   // classic: 1 on, 0 off, -1 leave
    std::wstring busy = busyFile(dir); if (!busy.empty()) { err = T(L"Close the WhiteHats programs and try again. In use: ") + busy; return false; }
    std::error_code ec; fs::create_directories(dir, ec); if (ec) { err = T(L"could not write ") + dir.wstring(); return false; }
    fs::create_directories(menuDir(), ec);
    removeMerged(dir);
    std::set<std::wstring> done = installed; int i = 0; ULONGLONG kb = 0;
    auto record = [&]() {   // records what is installed at each step, so a failure halfway does not lose track
        std::wstring list; for (auto& c : COMPS) if (done.count(c.id)) list += (list.empty() ? L"" : L",") + std::wstring(c.id);
        HKEY k; if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REGKEY, 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) {
            regStr(k, L"DisplayName", APP); regStr(k, L"DisplayVersion", VER); regStr(k, L"Publisher", L"WhiteHats"); regStr(k, L"InstallLocation", dir.wstring()); regStr(k, L"Components", list);
            regStr(k, L"DisplayIcon", (dir / UNI).wstring()); regStr(k, L"UninstallString", L"\"" + (dir / UNI).wstring() + L"\" /uninstall"); regStr(k, L"ModifyPath", L"\"" + (dir / UNI).wstring() + L"\" /modify");
            DWORD one = 1, size = (DWORD)kb; RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (BYTE*)&one, 4); RegSetValueExW(k, L"EstimatedSize", 0, REG_DWORD, (BYTE*)&size, 4); RegCloseKey(k); } };
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH);
    if (!fs::equivalent(self, dir / UNI, ec)) { fs::copy_file(self, dir / UNI, fs::copy_options::overwrite_existing, ec); if (ec) { err = T(L"could not write ") + (dir / UNI).wstring(); return false; } }
    record();
    for (auto& c : COMPS) {
        int pct = 5 + 90 * i++ / NC;
        if (!want.count(c.id)) { if (done.count(c.id)) { status(T(L"Removing ") + T(c.title), pct); removeComp(c, dir); done.erase(c.id); record(); } continue; }
        status(T(L"Copying ") + T(c.title), pct);
        bool fromSelf = FindResourceW(0, MAKEINTRESOURCEW(c.files[0].res), RT_RCDATA) != nullptr;
        // the uninstaller is this very file: when changing the installation it keeps what is already there
        if (!fromSelf && done.count(c.id) && fs::exists(dir / c.exe, ec)) continue;
        if (c.zip) {
            fs::path tmp = dir / L"Shield.new", zip = dir / L"shield.zip"; fs::remove_all(tmp, ec); fs::create_directories(tmp, ec);
            if (!writeRes(c.files[0].res, zip, err)) return false;
            wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
            bool ok = run(L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf \"" + zip.wstring() + L"\" -C \"" + tmp.wstring() + L"\""); fs::remove(zip, ec);
            if (!ok) { fs::remove_all(tmp, ec); err = T(L"could not write ") + tmp.wstring(); return false; }
            fs::remove_all(dir / L"Shield", ec); fs::rename(tmp, dir / L"Shield", ec); if (ec) { err = T(L"could not write ") + (dir / L"Shield").wstring(); return false; }
        } else for (auto& f : c.files) { if (!writeRes(f.res, dir / f.name, err)) return false; kb += fs::file_size(dir / f.name, ec) / 1024; }
        if (menu) makeLink(menuDir() / (T(c.title) + L".lnk"), dir / c.exe, T(c.title).c_str());
        registerMenus(c, dir);
        if (desktop) makeLink(deskLink(c), dir / c.exe, T(c.title).c_str());
        done.insert(c.id); record();
    }
    status(T(L"Updating the right-click menu"), 96); updateMenu(done, dir);
    if (classic >= 0) setClassic(classic == 1);
    if (done.count(L"files")) moveBackupStartup(dir);
    if (menu) makeLink(menuDir() / (T(L"Uninstall") + L".lnk"), dir / UNI, APP);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    saveLang(); installed = done; installedDir = dir.wstring(); status(T(L"Done."), 100); return true;
}
static void uninstall(bool quiet) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH); fs::path dir = fs::path(self).parent_path();
    if (!quiet && MessageBoxW(0, (T(L"Remove all WhiteHats Tools from") + L"\n" + dir.wstring() + L" ?\n\n" + T(L"Your files, recoveries and backups will not be deleted.")).c_str(), T(L"Uninstall").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::wstring busy = busyFile(dir); if (!busy.empty()) { if (!quiet) MessageBoxW(0, (T(L"Close the WhiteHats programs and try again. In use: ") + busy).c_str(), APP, MB_ICONWARNING); return; }
    for (auto& c : COMPS) removeComp(c, dir);
    removeMenu(); removeMerged(dir);
    { std::error_code e; fs::remove_all(dir / L"shellext", e); }
    if (regGet(HKEY_LOCAL_MACHINE, REGKEY, L"ClassicMenu") == L"1") setClassic(false);
    std::error_code ec; fs::remove_all(menuDir(), ec); RegDeleteKeyW(HKEY_LOCAL_MACHINE, REGKEY);
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 >nul & del /f /q \"" + std::wstring(self) + L"\" & rmdir \"" + dir.wstring() + L"\""; STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{};
    if (CreateProcessW(0, cmd.data(), 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    if (!quiet) MessageBoxW(0, T(L"Uninstalled.").c_str(), APP, MB_ICONINFORMATION);
}

static std::wstring head() { return T(installed.empty() ? L"Choose the tools:" : L"Check to install, uncheck to remove:"); }
static std::wstring action() { return T(installed.empty() ? L"Install" : L"Update"); }
static void relabel() {
    SetWindowTextW(lInst, T(L"Install to:").c_str()); SetWindowTextW(bBrowse, T(L"Browse…").c_str()); SetWindowTextW(cDesk, T(L"Create desktop shortcuts").c_str()); SetWindowTextW(cMenu, T(L"Add to the Start Menu").c_str());
    if (cClassic) SetWindowTextW(cClassic, T(L"Classic right-click menu: shows WhiteHats on the first menu of Windows 11").c_str());
    SetWindowTextW(lHead, head().c_str()); for (int i = 0; i < NC; i++) SetWindowTextW(lComp[i], T(COMPS[i].desc).c_str()); SetWindowTextW(bInst, action().c_str()); SetWindowTextW(hWnd, (std::wstring(APP) + T(L" — Setup")).c_str()); InvalidateRect(hWnd, 0, TRUE);
}
static std::wstring text(HWND h) { wchar_t b[1024] = {}; GetWindowTextW(h, b, 1023); return b; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkColor((HDC)w, RGB(255, 255, 255)); SetTextColor((HDC)w, RGB(17, 24, 39)); return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); RECT hd{0, 0, r.right, 92}; HBRUSH b = CreateSolidBrush(RGB(15, 23, 42)); FillRect(dc, &hd, b); DeleteObject(b);
        HICON ic = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(2), IMAGE_ICON, 56, 56, 0); if (ic) { DrawIconEx(dc, 24, 18, ic, 56, 56, 0, 0, DI_NORMAL); DestroyIcon(ic); }
        SetBkMode(dc, TRANSPARENT); SelectObject(dc, fT); SetTextColor(dc, RGB(255, 255, 255)); RECT t{96, 20, r.right, 56}; DrawTextW(dc, APP, -1, &t, DT_SINGLELINE); SelectObject(dc, fN); SetTextColor(dc, RGB(148, 163, 184)); RECT t2{96, 54, r.right, 80}; DrawTextW(dc, T(L"Security tools in one place").c_str(), -1, &t2, DT_SINGLELINE); EndPaint(h, &ps); return 0; }
    case WM_COMMAND:
        if (LOWORD(w) == 15 && HIWORD(w) == CBN_SELCHANGE) { int i = (int)SendMessage(cLang, CB_GETCURSEL, 0, 0); if (i >= 0) { LG = i; relabel(); } return 0; }
        if (LOWORD(w) == 11) { BROWSEINFOW bi{}; bi.hwndOwner = h; bi.ulFlags = BIF_NEWDIALOGSTYLE | BIF_RETURNONLYFSDIRS; if (PIDLIST_ABSOLUTE p = SHBrowseForFolderW(&bi)) { wchar_t b[MAX_PATH]; if (SHGetPathFromIDListW(p, b)) SetWindowTextW(eDir, (std::wstring(b) + L"\\" + APP).c_str()); CoTaskMemFree(p); } }
        if (LOWORD(w) == 10) {
            std::set<std::wstring> want; for (int i = 0; i < NC; i++) if (SendMessage(cComp[i], BM_GETCHECK, 0, 0) == BST_CHECKED) want.insert(COMPS[i].id);
            if (want.empty()) { MessageBoxW(h, T(L"Select at least one tool (to remove everything, use Uninstall).").c_str(), APP, MB_ICONINFORMATION); return 0; }
            EnableWindow(bInst, FALSE); std::wstring err; bool ok = install(text(eDir), want, SendMessage(cDesk, BM_GETCHECK, 0, 0) == BST_CHECKED, SendMessage(cMenu, BM_GETCHECK, 0, 0) == BST_CHECKED, cClassic ? SendMessage(cClassic, BM_GETCHECK, 0, 0) == BST_CHECKED : -1, err);
            if (!ok) { MessageBoxW(h, err.c_str(), T(L"Installation failed").c_str(), MB_ICONERROR); EnableWindow(bInst, TRUE); status(L"", 0); }
            else { MessageBoxW(h, (T(L"Done.") + (signOutNeeded ? L"\n\n" + T(L"Sign out of Windows and in again to apply the right-click menu.") : L"")).c_str(), APP, MB_ICONINFORMATION); DestroyWindow(h); } }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static HWND mk(const wchar_t* cls, const std::wstring& t, DWORD st, int x, int y, int w, int h, int id, DWORD ex = 0) { HWND c = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | st, x, y, w, h, hWnd, (HMENU)(INT_PTR)id, hInst, 0); SendMessage(c, WM_SETFONT, (WPARAM)fN, TRUE); return c; }
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmd, int show) {
    hInst = hi; std::wstring c = cmd ? cmd : L""; CoInitialize(0); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    // /D= is always the last argument, to accept spaces; the other options are read only before it
    std::wstring dir; size_t d = c.find(L"/D="); if (d != std::wstring::npos) { dir = c.substr(d + 3); c = c.substr(0, d); while (!dir.empty() && (dir.back() == L' ' || dir.back() == L'"')) dir.pop_back(); if (!dir.empty() && dir[0] == L'"') dir.erase(0, 1); }
    auto has = [&](const wchar_t* s) { return (L" " + c + L" ").find(std::wstring(L" ") + s + L" ") != std::wstring::npos; };
    auto value = [&](const std::wstring& k) { size_t q = c.find(k); if (q == std::wstring::npos) return std::wstring(); std::wstring v = c.substr(q + k.size()); return v.substr(0, v.find(L' ')); };
    bool silent = has(L"/S") || has(L"/s");
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH);
    LG = detectLang(); std::wstring sv = regGet(HKEY_CURRENT_USER, APPKEY, L"Lang"), arg = value(L"/LANG="); for (int i = 0; i < 5; i++) { if (sv == LCODE[i]) LG = i; } for (int i = 0; i < 5; i++) { if (arg == LCODE[i]) LG = i; }
    if (has(L"/uninstall") || (fs::path(self).filename() == UNI && !has(L"/modify"))) { uninstall(silent); return 0; }
    installed = migrate(splitList(regGet(HKEY_LOCAL_MACHINE, REGKEY, L"Components"))); installedDir = regGet(HKEY_LOCAL_MACHINE, REGKEY, L"InstallLocation");
    if (dir.empty()) dir = !installedDir.empty() ? installedDir : folder(CSIDL_PROGRAM_FILES) + L"\\" + APP;
    std::set<std::wstring> preset = migrate(splitList(value(L"/COMPONENTS=")));
    if (silent) {
        std::set<std::wstring> want = !preset.empty() ? preset : installed; if (want.empty()) for (auto& k : COMPS) if (onByDefault(k.id)) want.insert(k.id);
        std::wstring err; bool ok = install(dir, want, !has(L"/nodesktop"), true, has(L"/CLASSICMENU") ? 1 : -1, err); if (!ok) { fwprintf(stderr, L"%ls\n", err.c_str()); return 1; } return 0;
    }
    fN = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fB = CreateFontW(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fT = CreateFontW(-26, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); wc.lpszClassName = L"WhtSetup"; wc.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, 0); RegisterClassExW(&wc);
    RECT r{0, 0, 600, 600}; AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE); hWnd = CreateWindowExW(0, L"WhtSetup", (std::wstring(APP) + T(L" — Setup")).c_str(), WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2, (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2, r.right - r.left, r.bottom - r.top, 0, 0, hi, 0);
    lHead = mk(L"STATIC", head(), 0, 24, 108, 552, 20, 0);
    for (int i = 0; i < NC; i++) {
        int y = 134 + i * 44; cComp[i] = mk(L"BUTTON", T(COMPS[i].title).c_str(), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y, 552, 22, 100 + i); SendMessage(cComp[i], WM_SETFONT, (WPARAM)fB, TRUE);
        lComp[i] = mk(L"STATIC", T(COMPS[i].desc), 0, 44, y + 21, 532, 20, 0);
        bool on = !preset.empty() ? preset.count(COMPS[i].id) > 0 : installed.empty() ? onByDefault(COMPS[i].id) : installed.count(COMPS[i].id) > 0; SendMessage(cComp[i], BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    int y = 134 + NC * 44 + 8;
    lInst = mk(L"STATIC", T(L"Install to:"), 0, 24, y, 300, 20, 0); eDir = mk(L"EDIT", dir, ES_AUTOHSCROLL | WS_TABSTOP, 24, y + 22, 452, 26, 12, WS_EX_CLIENTEDGE); bBrowse = mk(L"BUTTON", T(L"Browse…"), WS_TABSTOP, 486, y + 21, 90, 28, 11);
    if (!installed.empty()) { EnableWindow(eDir, FALSE); EnableWindow(bBrowse, FALSE); }
    cDesk = mk(L"BUTTON", T(L"Create desktop shortcuts"), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y + 60, 500, 22, 13); SendMessage(cDesk, BM_SETCHECK, BST_CHECKED, 0); cMenu = mk(L"BUTTON", T(L"Add to the Start Menu"), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y + 86, 500, 22, 14); SendMessage(cMenu, BM_SETCHECK, BST_CHECKED, 0);
    if (windows11()) { cClassic = mk(L"BUTTON", T(L"Classic right-click menu: shows WhiteHats on the first menu of Windows 11"), BS_AUTOCHECKBOX | BS_MULTILINE | WS_TABSTOP, 24, y + 112, 552, 40, 16); SendMessage(cClassic, BM_SETCHECK, classicOn() ? BST_CHECKED : BST_UNCHECKED, 0); y += 44; }
    cLang = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 464, 12, 112, 200, 15); for (auto n : LNAME) SendMessageW(cLang, CB_ADDSTRING, 0, (LPARAM)n); SendMessage(cLang, CB_SETCURSEL, LG, 0);
    pProg = mk(PROGRESS_CLASSW, L"", 0, 24, y + 124, 552, 12, 0); sStat = mk(L"STATIC", L"", 0, 24, y + 146, 440, 20, 0); bInst = mk(L"BUTTON", action(), BS_DEFPUSHBUTTON | WS_TABSTOP, 486, y + 142, 90, 32, 10); SendMessage(bInst, WM_SETFONT, (WPARAM)fB, TRUE);
    SetWindowPos(hWnd, 0, 0, 0, r.right - r.left, y + 190 + (r.bottom - r.top) - 600, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(hWnd, show); UpdateWindow(hWnd); MSG m; while (GetMessage(&m, 0, 0, 0)) { if (!IsDialogMessage(hWnd, &m)) { TranslateMessage(&m); DispatchMessage(&m); } } return 0;
}
