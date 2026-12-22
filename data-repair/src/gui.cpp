// WhiteHats Data Repair — repair of corrupted data: files and videos.
#define APP_NAME L"WhiteHats Data Repair"
#define APP_SHORT L"Data Repair"
#define APP_FOOTER L"The original is never changed."

enum { PG_FIXF, PG_VREPAIR, NPG };
#include "ui.h"
#include "gui_files.h"
#include "gui_video.h"

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"REPAIR", -1}, {L"Repair files", PG_FIXF}, {L"Repair videos", PG_VREPAIR}};
static const wchar_t* PAGE_NAMES[] = {L"fixfiles", L"vrepair"};
static void appInit(HINSTANCE) { buildFixFiles(); buildVRepair(); }
static void appStart() {}
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { fxctl.cancel = true; vrctl.cancel = true; }
#include "ui_main.h"
