// WhiteHats File Manager — duplicates, empty folders, organizing, scheduled backups, encryption (crypt\), converting
// (converter\) and shredding (shredder\).
#include "fileman.h"
#include "similar.h"

#define APP_NAME L"WhiteHats File Manager"
#define APP_SHORT L"File Manager"
#define APP_FOOTER L"You review before anything is deleted."

enum { PG_DUPS, PG_EMPTY, PG_TOOLS, PG_MOVE, PG_RENAME, PG_BACKUP, PG_ENC, PG_DEC, PG_HIDE, PG_REVEAL, PG_SIGN, PG_HASH, PG_CODES, PG_ARC, PG_VIDEO, PG_AUDIO, PG_IMAGE, PG_DISKIMG, PG_DOCS, PG_SHRED, NPG };
#include "ui.h"

static LRESULT CALLBACK prevProc(HWND h, UINT m, WPARAM w, LPARAM l);
#include "gui_tools.h"
#include "gui_empty.h"
#include "gui_move.h"
#include "gui_rename.h"
#include "files_ui.h"
#include "converter_pages.h"
#include "shredder_pages.h"
#include "crypt_pages.h"
#include "backup_page.h"

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"FILE MANAGEMENT", -1}, {L"Duplicate files", PG_DUPS}, {L"Empty folders", PG_EMPTY}, {L"Move by type", PG_MOVE}, {L"Rename in bulk", PG_RENAME}, {L"Tools", PG_TOOLS}, {L"Scheduled backups", PG_BACKUP}, {L"ENCRYPT AND SIGN", -1}, {L"Encrypt", PG_ENC}, {L"Decrypt", PG_DEC}, {L"Hide in a file", PG_HIDE}, {L"Reveal", PG_REVEAL}, {L"Signatures", PG_SIGN}, {L"Hashes", PG_HASH}, {L"Codes and ciphers", PG_CODES}, {L"CONVERT", -1}, {L"Compressed files", PG_ARC}, {L"Video", PG_VIDEO}, {L"Audio", PG_AUDIO}, {L"Images", PG_IMAGE}, {L"Disk images", PG_DISKIMG}, {L"Documents and data", PG_DOCS}, {L"ERASE FOR GOOD", -1}, {L"Shred files", PG_SHRED}};
static const wchar_t* PAGE_NAMES[] = {L"dups", L"empty", L"tools", L"move", L"rename", L"backup", L"encrypt", L"decrypt", L"hide", L"reveal", L"sign", L"hash", L"codes", L"archives", L"video", L"audio", L"images", L"diskimages", L"documents", L"shred"};
// --encrypt / --decrypt / --convert / --shred <item> and <file.whz>: from the right-click menu and the .whz association;
// only adds to the list, nothing runs without a click
static void takeArgs(const std::vector<std::wstring>& a) { conv_ui::takeArgs(a); shred_ui::takeArgs(a); for (size_t i = 0; i + 1 < a.size(); i++) if (a[i] == L"--shred") showPage(PG_SHRED); crypt_ui::takeArgs(a); }
static void appInit(HINSTANCE hi) { WNDCLASSEXW wc{sizeof wc}; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.lpfnWndProc = prevProc; wc.lpszClassName = L"RcPrev"; RegisterClassExW(&wc);
    singleStart(L"WhiteHatsFileManager.single");
    buildDups(); buildEmpty(); buildTools(); buildMove(); tModeChanged(); ren_ui::build(); conv_ui::buildAll(); shred_ui::build(); crypt_ui::build(); bkp_ui::build(); bkp_ui::start();
    gOnArgs = takeArgs;
    gCanClose = [] { if (ren_ui::rBusy) return false; if (!conv_ui::vBusy && !shred_ui::tBusy && !crypt_ui::cBusy) return true; conv_ui::vClose = conv_ui::vBusy; shred_ui::tClose = shred_ui::tBusy; crypt_ui::cClose = crypt_ui::cBusy; conv_ui::vctl.cancel = true; shred_ui::sctl.cancel = true; crypt_ui::cctl.cancel = true; return false; };
}
// Started by Windows at logon (/tray): stays hidden, and ends at once when there is no backup task.
static void appStart() { takeArgs(argvW()); if (gStartHidden && bkp_ui::jobs.empty()) PostQuitMessage(0); }
static void appPageShown(int i) { if (i == PG_BACKUP) bkp_ui::refreshList(); }
static void appTimer(WPARAM w) { if (w == bkp_ui::TICK) bkp_ui::tick(); }
static void appCancel() { uctl.cancel = true; tctl.cancel = true; ectl.cancel = true; mctl.cancel = true; conv_ui::vctl.cancel = true; shred_ui::sctl.cancel = true; crypt_ui::cctl.cancel = true; bkp_ui::cancelAll = true; }
#include "ui_main.h"
