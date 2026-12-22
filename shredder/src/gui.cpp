// WhiteHats Shredder — erases files and folders for good.
#include "shred.h"

#define APP_NAME L"WhiteHats Shredder"
#define APP_SHORT L"Shredder"
#define APP_FOOTER L"Shredded is gone."

enum { PG_SHRED, NPG };
#include "ui.h"
#include "files_ui.h"

enum { T_ADD = 100, T_DIR, T_DEL, T_CLR, T_LIST, T_PASSES, T_RUN, T_STOP, T_PROG, T_LOG };
static PathList tFiles; static HWND tPasses, tProg, tStatus, tLog; static bool tBusy = false, tClose = false; static Control sctl;

static void busy(bool b) {
    tBusy = b; for (int id : {T_ADD, T_DIR, T_DEL, T_CLR, T_RUN, T_PASSES}) EnableWindow(ctl_(PG_SHRED, id), !b); EnableWindow(ctl_(PG_SHRED, T_STOP), b);
    if (!b && tClose) PostMessage(hMain, WM_CLOSE, 0, 0);
}
static void run() {
    if (tBusy) return; if (tFiles.items.empty()) { warn("Add the files or folders."); return; }
    auto paths = tFiles.items; int passes = cursel(tPasses) == 1 ? 3 : 1;
    std::string list; for (size_t i = 0; i < paths.size() && i < 60; i++) list += shd::u8s(paths[i]) + "\r\n"; if (paths.size() > 60) list += "…\r\n";
    list += "\r\n" + tr(std::string("Files (and everything inside folders) are overwritten and erased, bypassing the Recycle Bin. This cannot be undone."));
    if (!confirmDialog("Shred for good", list, L"SHRED", "Shred")) return;
    busy(true); SetWindowTextW(tLog, L""); sctl = Control();
    sctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(tProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); SetWindowTextW(tStatus, W(m).c_str()); }); };
    thread([paths, passes] {
        shd::Result r; std::string err; try { r = shd::shred(paths, passes, sctl); } catch (std::exception& e) { err = e.what(); }
        postFn([r, err] {
            SendMessage(tProg, PBM_SETPOS, r.errors.empty() && err.empty() ? 100 : 0, 0);
            setText(tStatus, "Shredded: " + std::to_string(r.files) + " file(s), " + std::to_string(r.dirs) + " folder(s), " + fmt_size(r.bytes) + (sctl.cancel ? " (cancelled)" : ""));
            std::string log = err; for (auto& e : r.errors) log += e + "\r\n"; setText(tLog, log);
            auto left = tFiles.items; tFiles.clear(); for (auto& p : left) tFiles.add(p);   // only what still exists stays in the list
            busy(false);
        });
    });
}
static void build() {
    int p = PG_SHRED; building = p; pg[p].title = L"Shred files"; pg[p].sub = L"Overwrites with random data, renames and deletes. For when nobody must recover the content.";
    tFiles.list = mkList(T_LIST); lvInit(tFiles.list, {{L"Path", 620}, {L"Type", 100}});
    mkBtn(L"Add files…", T_ADD); mkBtn(L"Add folder…", T_DIR); mkBtn(L"Remove", T_DEL); mkBtn(L"Clear list", T_CLR);
    HWND l = mkLbl(L"Passes:"); tPasses = mkCombo(T_PASSES); comboAdd(tPasses, "1 pass (fast)"); comboAdd(tPasses, "3 passes (slow)"); SendMessage(tPasses, CB_SETCURSEL, 0, 0);
    HWND note = mkLbl(L"On SSDs, USB drives and cards, overwriting does not guarantee every trace is gone. Cloud copies, backups and previous versions are not erased.", cWARN);
    mkBtn(L"Shred", T_RUN, 2); mkBtn(L"Stop", T_STOP); EnableWindow(ctl_(p, T_STOP), FALSE);
    tProg = mk(PROGRESS_CLASSW, L"", 0, T_PROG); tStatus = mkLbl(L"", cMUTED, SS_PATHELLIPSIS | SS_NOPREFIX); tLog = mkInfo(T_LOG);
    pg[p].layout = [l, note](int w, int h) {
        const int P = PG_SHRED; pg[P].cards.clear(); int bottom = 330, top = h - bottom - 12;
        card(P, 24, 82, w - 48, top - 90, L"What to shred", L"1"); card(P, 24, top, w - 48, bottom, L"Shred", L"2");
        at(tFiles.list, 38, 120, w - 76, std::max(80, top - 176)); int by = top - 46;
        at(ctl_(P, T_ADD), 38, by, 160, 28); at(ctl_(P, T_DIR), 206, by, 150, 28); at(ctl_(P, T_DEL), 364, by, 100, 28); at(ctl_(P, T_CLR), 472, by, 90, 28);
        int y = top + 44; at(l, 38, y + 3, 80, 20); atc(tPasses, 126, y, 220); y += 34; at(note, 38, y, w - 76, 36); y += 42;
        at(ctl_(P, T_RUN), 38, y, 200, 34); at(ctl_(P, T_STOP), 246, y, 80, 34); at(tProg, 340, y + 9, w - 378, 16); y += 44; at(tStatus, 38, y, w - 76, 20); at(tLog, 38, y + 26, w - 76, std::max(40, h - y - 52));
    };
    pg[p].cmd = [](int id, int) {
        if (id == T_ADD) for (auto& f : pickFiles(L"All files\0*.*\0")) tFiles.add(f);
        else if (id == T_DIR) { std::string d = pickFolder(L"Folder"); if (!d.empty()) tFiles.add(W(d)); }
        else if (id == T_DEL) tFiles.removeSelected(); else if (id == T_CLR) tFiles.clear(); else if (id == T_RUN) run(); else if (id == T_STOP) sctl.cancel = true;
    };
}
// --shred <item>: only adds to the list; nothing is erased without confirmation
static void takeArgs(const std::vector<std::wstring>& a) { for (size_t i = 0; i + 1 < a.size(); i++) if (a[i] == L"--shred" && !tBusy) tFiles.add(a[++i]); }

struct NavItem { const wchar_t* text; int page; };
static const NavItem NAV[] = {{L"ERASE FOR GOOD", -1}, {L"Shred files", PG_SHRED}};
static const wchar_t* PAGE_NAMES[] = {L"shred"};
static void appInit(HINSTANCE) {
    singleStart(L"WhiteHatsShredder.single"); build();
    gOnArgs = takeArgs; gCanClose = [] { if (!tBusy) return true; tClose = true; sctl.cancel = true; return false; };
}
static void appStart() { takeArgs(argvW()); }
static void appPageShown(int) {}
static void appTimer(WPARAM) {}
static void appCancel() { sctl.cancel = true; }
#include "ui_main.h"
