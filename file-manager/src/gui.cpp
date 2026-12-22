// WhiteHats File Manager — file management: duplicates, empty folders, organizing.
#include "fileman.h"
#include "similar.h"

#define APP_NAME L"WhiteHats File Manager"
#define APP_SHORT L"File Manager"
#define APP_FOOTER L"You review before deleting."

enum { PG_DUPS, PG_EMPTY, PG_TOOLS, PG_MOVE, NPG };
#include "ui.h"

static LRESULT CALLBACK prevProc(HWND h, UINT m, WPARAM w, LPARAM l);
#include "gui_tools.h"
#include "gui_empty.h"
#include "gui_move.h"

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"FILE MANAGEMENT", -1}, {L"Duplicate files", PG_DUPS}, {L"Empty folders", PG_EMPTY}, {L"Move by type", PG_MOVE}, {L"Tools", PG_TOOLS}};
static const wchar_t* PAGE_NAMES[] = {L"dups", L"empty", L"tools", L"move"};
static void appInit(HINSTANCE hi) { WNDCLASSEXW wc{sizeof wc}; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW); wc.lpfnWndProc = prevProc; wc.lpszClassName = L"RcPrev"; RegisterClassExW(&wc);
    buildDups(); buildEmpty(); buildTools(); buildMove(); tModeChanged(); }
static void appStart() {}
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { uctl.cancel = true; tctl.cancel = true; ectl.cancel = true; mctl.cancel = true; }
#include "ui_main.h"
