// Single installer of WhiteHats Tools (C++ / Win32). Each tool is a component: you choose which ones to install,
// and running it again, checking adds and unchecking removes.
// Options: /S (silent)  /COMPONENTS=shield,files,backup,converter,crypt,shredder,data,disk,memory  /D=folder (last)  /LANG=en|pt|es|ja|zh  /uninstall  /nodesktop
#include <windows.h>
#include <shlobj.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <set>
#include <filesystem>
namespace fs = std::filesystem;

#define APP L"WhiteHats Tools"
#define VER L"2.0.0"
#define UNI L"uninstall.exe"
#define REGKEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WhiteHatsTools"
#define APPKEY L"Software\\WhiteHatsTools"

struct File { int res; const wchar_t* name; };
struct Comp { const wchar_t* id; const wchar_t* title; const wchar_t* desc; const wchar_t* exe; std::vector<File> files; bool zip; };
// in order of expected use
static const Comp COMPS[] = {
    {L"shield", L"WhiteHats Shield", L"Computer security, cleanup and performance", L"Shield\\WhiteHats Shield.exe", {{107, L"shield.zip"}}, true},
    {L"files", L"WhiteHats File Manager", L"File manager: duplicates, empty folders, move by type", L"WhiteHatsFileManager.exe", {{104, L"WhiteHatsFileManager.exe"}}, false},
    {L"backup", L"WhiteHats Backup", L"Scheduled backups, in the background", L"WhiteHatsBackup.exe", {{105, L"WhiteHatsBackup.exe"}}, false},
    {L"converter", L"WhiteHats Converter", L"Converts compressed files, video, audio and images", L"WhiteHatsConverter.exe", {{110, L"WhiteHatsConverter.exe"}}, false},
    {L"crypt", L"WhiteHats Crypt", L"Encrypts files and folders with a password (.wh), from the right-click menu", L"WhiteHatsCrypt.exe", {{108, L"WhiteHatsCrypt.exe"}}, false},
    {L"shredder", L"WhiteHats Shredder", L"Erases files for good, from the right-click menu", L"WhiteHatsShredder.exe", {{109, L"WhiteHatsShredder.exe"}}, false},
    {L"data", L"WhiteHats Data Repair", L"Corrupted data repair: files and videos", L"WhiteHatsDataRepair.exe", {{103, L"WhiteHatsDataRepair.exe"}}, false},
    {L"disk", L"WhiteHats Disk Repair", L"Physical media repair: disks, USB drives, CD/DVD, phones", L"WhiteHatsDiskRepair.exe", {{101, L"WhiteHatsDiskRepair.exe"}, {102, L"recover.exe"}}, false},
    {L"network", L"WhiteHats Network", L"Network and IT tools: diagnostics, devices, ports, inventory", L"WhiteHatsNetwork.exe", {{111, L"WhiteHatsNetwork.exe"}}, false},
    {L"memory", L"WhiteHats Memory", L"Find and change values in program memory (advanced)", L"WhiteHatsMemory.exe", {{106, L"WhiteHatsMemory.exe"}}, false},
};
static const int NC = (int)(sizeof COMPS / sizeof *COMPS);

static HINSTANCE hInst; static HWND hWnd, eDir, cDesk, cMenu, bInst, bBrowse, pProg, sStat, lInst, cLang, cComp[NC], lComp[NC], lHead; static HFONT fN, fB, fT;
static std::set<std::wstring> installed; static std::wstring installedDir;

// ---- languages: English is the key; the other columns follow LCODE
static const wchar_t* LCODE[] = {L"en", L"pt", L"es", L"ja", L"zh"}; static const wchar_t* LNAME[] = {L"English", L"Português", L"Español", L"日本語", L"中文"}; static int LG = 0;
static const wchar_t* TT[][5] = {
 {L"WhiteHats Shredder", L"WhiteHats Triturador", L"WhiteHats Triturador", L"WhiteHats Shredder", L"WhiteHats Shredder"},
 {L"Security tools in one place", L"Ferramentas de segurança em um só lugar", L"Herramientas de seguridad en un solo lugar", L"セキュリティツールをひとつに", L"安全工具合集"},
 {L"Install to:", L"Instalar em:", L"Instalar en:", L"インストール先:", L"安装到："},
 {L"Browse…", L"Procurar…", L"Examinar…", L"参照…", L"浏览…"},
 {L"Create desktop shortcuts", L"Criar atalhos na Área de Trabalho", L"Crear accesos directos en el escritorio", L"デスクトップにショートカットを作成", L"创建桌面快捷方式"},
 {L"Add to the Start Menu", L"Adicionar ao Menu Iniciar", L"Añadir al menú Inicio", L"スタートメニューに追加", L"添加到开始菜单"},
 {L"Choose the tools:", L"Escolha as ferramentas:", L"Elija las herramientas:", L"ツールを選択:", L"选择工具："},
 {L"Check to install, uncheck to remove:", L"Marque para instalar, desmarque para remover:", L"Marque para instalar, desmarque para quitar:", L"チェックで追加、外すと削除:", L"勾选安装，取消勾选移除："},
 {L"Install", L"Instalar", L"Instalar", L"インストール", L"安装"},
 {L"Update", L"Atualizar", L"Actualizar", L"更新", L"更新"},
 {L" — Setup", L" — Instalação", L" — Instalación", L" — セットアップ", L" — 安装程序"},
 {L"Physical media repair: disks, USB drives, CD/DVD, phones", L"Reparo de mídias físicas: discos, pendrives, CD/DVD, celular", L"Reparación de medios físicos: discos, USB, CD/DVD, móviles", L"物理メディアの修復: ディスク、USB、CD/DVD、スマホ", L"物理介质修复：磁盘、U 盘、光盘、手机"},
 {L"Corrupted data repair: files and videos", L"Reparo de dados corrompidos: arquivos e vídeos", L"Reparación de datos dañados: archivos y vídeos", L"破損データの修復: ファイル、動画", L"损坏数据修复：文件、视频"},
 {L"File manager: duplicates, empty folders, move by type", L"Gerenciador de arquivos: duplicados, pastas vazias, mover por tipo", L"Gestor de archivos: duplicados, carpetas vacías, mover por tipo", L"ファイル管理: 重複、空フォルダー、種類別に移動", L"文件管理：重复文件、空文件夹、按类型移动"},
 {L"Scheduled backups, in the background", L"Backups agendados, em segundo plano", L"Copias programadas, en segundo plano", L"バックグラウンドでの定期バックアップ", L"后台定时备份"},
 {L"Encrypts files and folders with a password (.wh), from the right-click menu", L"Criptografa arquivos e pastas com senha (.wh), pelo botão direito", L"Cifra archivos y carpetas con contraseña (.wh), con clic derecho", L"右クリックでファイルやフォルダーをパスワード暗号化 (.wh)", L"右键用密码加密文件和文件夹 (.wh)"},
 {L"Erases files for good, from the right-click menu", L"Apaga arquivos sem volta, pelo botão direito", L"Borra archivos sin retorno, con clic derecho", L"右クリックでファイルを完全消去", L"右键彻底删除文件"},
 {L"Converts compressed files, video, audio and images", L"Converte compactados, vídeos, áudios e imagens", L"Convierte comprimidos, vídeos, audios e imágenes", L"圧縮ファイル、動画、音声、画像を変換", L"转换压缩包、视频、音频和图片"},
 {L"Convert with WhiteHats", L"Converter com WhiteHats", L"Convertir con WhiteHats", L"WhiteHats で変換", L"用 WhiteHats 转换"},
 {L"Encrypt with WhiteHats (.wh)", L"Criptografar com WhiteHats (.wh)", L"Cifrar con WhiteHats (.wh)", L"WhiteHats で暗号化 (.wh)", L"用 WhiteHats 加密 (.wh)"},
 {L"Decrypt with WhiteHats", L"Descriptografar com WhiteHats", L"Descifrar con WhiteHats", L"WhiteHats で復号", L"用 WhiteHats 解密"},
 {L"WhiteHats encrypted file", L"Arquivo criptografado do WhiteHats", L"Archivo cifrado de WhiteHats", L"WhiteHats 暗号化ファイル", L"WhiteHats 加密文件"},
 {L"Shred with WhiteHats", L"Triturar com WhiteHats", L"Triturar con WhiteHats", L"WhiteHats で完全消去", L"用 WhiteHats 粉碎"},
 {L"Find and change values in program memory (advanced)", L"Busca e altera valores na memória de programas (avançado)", L"Busca y cambia valores en la memoria de programas (avanzado)", L"プログラムのメモリ値を検索・変更 (上級者向け)", L"查找并修改程序内存中的数值（高级）"},
 {L"Computer security, cleanup and performance", L"Segurança, limpeza e desempenho do computador", L"Seguridad, limpieza y rendimiento del equipo", L"PC のセキュリティ、掃除、性能", L"电脑安全、清理与性能"},
 {L"Network and IT tools: diagnostics, devices, ports, inventory", L"Ferramentas de rede e TI: diagnóstico, aparelhos, portas, inventário", L"Herramientas de red y TI: diagnóstico, dispositivos, puertos, inventario", L"ネットワークと IT: 診断、機器、ポート、一覧", L"网络与 IT 工具：诊断、设备、端口、清单"},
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
// Windows 11 top menu: the signed sparse package built from shellext\. When the installer was built without the signing
// key, or Windows refuses the package, a classic "WhiteHats" submenu is registered instead ("Show more options").
static void regKey(const std::wstring& path, const wchar_t* name, const std::wstring& value) {
    HKEY k; if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, (L"Software\\Classes\\" + path).c_str(), 0, 0, 0, KEY_WRITE, 0, &k, 0) == ERROR_SUCCESS) { regStr(k, name, value); RegCloseKey(k); }
}
static std::wstring systemExe(const wchar_t* name) { wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH); return L"\"" + std::wstring(sys) + L"\\" + name + L"\""; }
static bool powershell(const std::wstring& command) { return run(systemExe(L"WindowsPowerShell\\v1.0\\powershell.exe") + L" -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + command + L"\""); }
static std::wstring psQuote(const std::wstring& v) { std::wstring o = L"'"; for (wchar_t c : v) { o += c; if (c == L'\'') o += c; } return o + L"'"; }

static void removePackage() { powershell(L"Get-AppxPackage -Name WhiteHatsTools.ShellExtension | Remove-AppxPackage"); }

static bool installPackage(const fs::path& dir) {
    if (!FindResourceW(0, MAKEINTRESOURCEW(120), RT_RCDATA)) return false;
    std::error_code ec; fs::path sx = dir / L"shellext"; fs::create_directories(sx, ec);
    const std::pair<int, const wchar_t*> files[] = {{120, L"WhiteHatsShell.dll"}, {121, L"WhiteHats.msix"}, {122, L"WhiteHats.cer"}};
    for (auto& f : files) {
        fs::path target = sx / f.second;
        // Explorer may still hold the previous DLL: a file in use can be renamed, not overwritten.
        if (fs::exists(target, ec) && !fs::remove(target, ec)) { fs::path old = target; old += L".old"; fs::remove(old, ec); fs::rename(target, old, ec); MoveFileExW(old.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT); }
        std::wstring err; if (!writeRes(f.first, target, err)) return false;
    }
    if (!run(systemExe(L"certutil.exe") + L" -addstore -f TrustedPeople \"" + (sx / L"WhiteHats.cer").wstring() + L"\"")) return false;
    return powershell(L"$ErrorActionPreference='Stop'; Add-AppxPackage -Path " + psQuote((sx / L"WhiteHats.msix").wstring()) + L" -ExternalLocation " + psQuote(dir.wstring()));
}

struct MenuItem { const wchar_t* comp; const wchar_t* key; const wchar_t* label; const wchar_t* flag; };
static const MenuItem MENU[] = {
    {L"shield", L"1scan", L"Scan files", L"\"--scan=%1\""},
    {L"crypt", L"2encrypt", L"Encrypt", L"--encrypt \"%1\""},
    {L"converter", L"3convert", L"Convert", L"--convert \"%1\""},
    {L"shredder", L"4shred", L"Shred", L"--shred \"%1\""},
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
            if (!wcscmp(m.comp, L"crypt") && root == L"*") regKey(key, L"AppliesTo", L"NOT System.FileExtension:=\".wh\"");
            regKey(key + L"\\command", nullptr, exe + L" " + m.flag);
        }
    }
}

static void updateMenu(const std::set<std::wstring>& done, const fs::path& dir) {
    removeMenu(); removePackage();
    bool any = false; for (auto& m : MENU) any = any || done.count(m.comp) > 0;
    if (any && !installPackage(dir)) classicMenu(done, dir);
}

static void registerMenus(const Comp& c, const fs::path& dir) {
    if (wcscmp(c.id, L"crypt")) return;
    fs::path exe = dir / c.exe;
    regKey(L".wh", nullptr, L"WhiteHats.wh"); regKey(L"WhiteHats.wh", nullptr, T(L"WhiteHats encrypted file"));
    regKey(L"WhiteHats.wh\\DefaultIcon", nullptr, L"\"" + exe.wstring() + L"\",0");
    regKey(L"WhiteHats.wh\\shell\\open", L"MUIVerb", T(L"Decrypt with WhiteHats"));
    regKey(L"WhiteHats.wh\\shell\\open\\command", nullptr, L"\"" + exe.wstring() + L"\" --decrypt \"%1\"");
}
static void removeMenus(const Comp& c) {
    if (wcscmp(c.id, L"crypt")) return;
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\WhiteHats.wh");
    if (regGet(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.wh", nullptr) == L"WhiteHats.wh") RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.wh");
}

// removes only what the installer itself put there
static void removeComp(const Comp& c, const fs::path& dir) {
    std::error_code ec;
    if (c.zip) { if (fs::exists(dir / c.exe, ec)) fs::remove_all(dir / L"Shield", ec); }
    else for (auto& f : c.files) fs::remove(dir / f.name, ec);
    fs::remove(menuDir() / (T(c.title) + L".lnk"), ec); fs::remove(deskLink(c), ec);
    if (!wcscmp(c.id, L"shredder")) for (const wchar_t* n : {L"WhiteHats Triturador.lnk", L"WhiteHats Shredder.lnk"}) { fs::remove(menuDir() / n, ec); fs::remove(fs::path(folder(CSIDL_COMMON_DESKTOPDIRECTORY)) / n, ec); }
    removeMenus(c);
    if (!wcscmp(c.id, L"backup")) {
        HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, L"WhiteHatsBackup"); RegCloseKey(k); }
    }
    if (!wcscmp(c.id, L"shield"))
        for (auto key : {L"Software\\Classes\\*\\shell\\WhiteHatsShield", L"Software\\Classes\\Directory\\shell\\WhiteHatsShield", L"Software\\Classes\\whitehats-shield"}) RegDeleteTreeW(HKEY_CURRENT_USER, key);
}

static std::wstring busyFile(const fs::path& dir) {
    for (auto& c : COMPS) { if (c.zip) { if (inUse(dir / c.exe)) return c.title; } else for (auto& f : c.files) if (inUse(dir / f.name)) return f.name; }
    return L"";
}

static bool install(const fs::path& dir, const std::set<std::wstring>& want, bool desktop, bool menu, std::wstring& err) {
    std::wstring busy = busyFile(dir); if (!busy.empty()) { err = T(L"Close the WhiteHats programs and try again. In use: ") + busy; return false; }
    std::error_code ec; fs::create_directories(dir, ec); if (ec) { err = T(L"could not write ") + dir.wstring(); return false; }
    fs::create_directories(menuDir(), ec);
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
    if (menu) makeLink(menuDir() / (T(L"Uninstall") + L".lnk"), dir / UNI, APP);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    saveLang(); installed = done; installedDir = dir.wstring(); status(T(L"Done."), 100); return true;
}
static void uninstall(bool quiet) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(0, self, MAX_PATH); fs::path dir = fs::path(self).parent_path();
    if (!quiet && MessageBoxW(0, (T(L"Remove all WhiteHats Tools from") + L"\n" + dir.wstring() + L" ?\n\n" + T(L"Your files, recoveries and backups will not be deleted.")).c_str(), T(L"Uninstall").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::wstring busy = busyFile(dir); if (!busy.empty()) { if (!quiet) MessageBoxW(0, (T(L"Close the WhiteHats programs and try again. In use: ") + busy).c_str(), APP, MB_ICONWARNING); return; }
    for (auto& c : COMPS) removeComp(c, dir);
    removeMenu(); removePackage();
    { std::error_code e; fs::remove_all(dir / L"shellext", e); }
    std::error_code ec; fs::remove_all(menuDir(), ec); RegDeleteKeyW(HKEY_LOCAL_MACHINE, REGKEY);
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 >nul & del /f /q \"" + std::wstring(self) + L"\" & rmdir \"" + dir.wstring() + L"\""; STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{};
    if (CreateProcessW(0, cmd.data(), 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    if (!quiet) MessageBoxW(0, T(L"Uninstalled.").c_str(), APP, MB_ICONINFORMATION);
}

static std::wstring head() { return T(installed.empty() ? L"Choose the tools:" : L"Check to install, uncheck to remove:"); }
static std::wstring action() { return T(installed.empty() ? L"Install" : L"Update"); }
static void relabel() {
    SetWindowTextW(lInst, T(L"Install to:").c_str()); SetWindowTextW(bBrowse, T(L"Browse…").c_str()); SetWindowTextW(cDesk, T(L"Create desktop shortcuts").c_str()); SetWindowTextW(cMenu, T(L"Add to the Start Menu").c_str());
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
            EnableWindow(bInst, FALSE); std::wstring err; bool ok = install(text(eDir), want, SendMessage(cDesk, BM_GETCHECK, 0, 0) == BST_CHECKED, SendMessage(cMenu, BM_GETCHECK, 0, 0) == BST_CHECKED, err);
            if (!ok) { MessageBoxW(h, err.c_str(), T(L"Installation failed").c_str(), MB_ICONERROR); EnableWindow(bInst, TRUE); status(L"", 0); }
            else { MessageBoxW(h, T(L"Done.").c_str(), APP, MB_ICONINFORMATION); DestroyWindow(h); } }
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
    installed = splitList(regGet(HKEY_LOCAL_MACHINE, REGKEY, L"Components")); installedDir = regGet(HKEY_LOCAL_MACHINE, REGKEY, L"InstallLocation");
    if (dir.empty()) dir = !installedDir.empty() ? installedDir : folder(CSIDL_PROGRAM_FILES) + L"\\" + APP;
    std::set<std::wstring> preset = splitList(value(L"/COMPONENTS="));
    if (silent) {
        std::set<std::wstring> want = !preset.empty() ? preset : installed; if (want.empty()) for (auto& k : COMPS) want.insert(k.id);
        std::wstring err; bool ok = install(dir, want, !has(L"/nodesktop"), true, err); if (!ok) { fwprintf(stderr, L"%ls\n", err.c_str()); return 1; } return 0;
    }
    fN = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fB = CreateFontW(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); fT = CreateFontW(-26, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    WNDCLASSEXW wc{sizeof wc}; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); wc.lpszClassName = L"WhtSetup"; wc.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, 0); RegisterClassExW(&wc);
    RECT r{0, 0, 600, 600}; AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE); hWnd = CreateWindowExW(0, L"WhtSetup", (std::wstring(APP) + T(L" — Setup")).c_str(), WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2, (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2, r.right - r.left, r.bottom - r.top, 0, 0, hi, 0);
    lHead = mk(L"STATIC", head(), 0, 24, 108, 552, 20, 0);
    for (int i = 0; i < NC; i++) {
        int y = 134 + i * 44; cComp[i] = mk(L"BUTTON", T(COMPS[i].title).c_str(), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y, 552, 22, 100 + i); SendMessage(cComp[i], WM_SETFONT, (WPARAM)fB, TRUE);
        lComp[i] = mk(L"STATIC", T(COMPS[i].desc), 0, 44, y + 21, 532, 20, 0);
        bool on = !preset.empty() ? preset.count(COMPS[i].id) > 0 : installed.empty() ? true : installed.count(COMPS[i].id) > 0; SendMessage(cComp[i], BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    int y = 134 + NC * 44 + 8;
    lInst = mk(L"STATIC", T(L"Install to:"), 0, 24, y, 300, 20, 0); eDir = mk(L"EDIT", dir, ES_AUTOHSCROLL | WS_TABSTOP, 24, y + 22, 452, 26, 12, WS_EX_CLIENTEDGE); bBrowse = mk(L"BUTTON", T(L"Browse…"), WS_TABSTOP, 486, y + 21, 90, 28, 11);
    if (!installed.empty()) { EnableWindow(eDir, FALSE); EnableWindow(bBrowse, FALSE); }
    cDesk = mk(L"BUTTON", T(L"Create desktop shortcuts"), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y + 60, 500, 22, 13); SendMessage(cDesk, BM_SETCHECK, BST_CHECKED, 0); cMenu = mk(L"BUTTON", T(L"Add to the Start Menu"), BS_AUTOCHECKBOX | WS_TABSTOP, 24, y + 86, 500, 22, 14); SendMessage(cMenu, BM_SETCHECK, BST_CHECKED, 0);
    cLang = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 464, 12, 112, 200, 15); for (auto n : LNAME) SendMessageW(cLang, CB_ADDSTRING, 0, (LPARAM)n); SendMessage(cLang, CB_SETCURSEL, LG, 0);
    pProg = mk(PROGRESS_CLASSW, L"", 0, 24, y + 124, 552, 12, 0); sStat = mk(L"STATIC", L"", 0, 24, y + 146, 440, 20, 0); bInst = mk(L"BUTTON", action(), BS_DEFPUSHBUTTON | WS_TABSTOP, 486, y + 142, 90, 32, 10); SendMessage(bInst, WM_SETFONT, (WPARAM)fB, TRUE);
    SetWindowPos(hWnd, 0, 0, 0, r.right - r.left, y + 190 + (r.bottom - r.top) - 600, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(hWnd, show); UpdateWindow(hWnd); MSG m; while (GetMessage(&m, 0, 0, 0)) { if (!IsDialogMessage(hWnd, &m)) { TranslateMessage(&m); DispatchMessage(&m); } } return 0;
}
