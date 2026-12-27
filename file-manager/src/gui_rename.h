#pragma once
// "Rename in bulk" page. Include after ui.h; the program's page enum has PG_RENAME.
#include "rename.h"

namespace ren_ui {
enum { R_DIR = 100, R_PICK, R_SUB, R_EXT, R_HAS, R_HASRE, R_MIN, R_MAX, R_FROM, R_TO,
       R_FIND, R_REPL, R_RE, R_PRE, R_SUF, R_CASE, R_SPACES, R_DATE, R_NUM, R_START, R_DIGITS, R_ACC, R_LEXT,
       R_PREVIEW, R_RUN, R_UNDO, R_LIST, R_STATUS };
static std::vector<rn::Item> items; static bool rBusy = false; static Control rctl;

static std::filesystem::path journal() {
    wchar_t b[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, MAX_PATH);
    return std::filesystem::path(std::wstring(b, n)) / L"WhiteHats" / L"rename-undo.txt";
}
static HWND c(int id) { return ctl_(PG_RENAME, id); }
static void busy(bool b) {
    rBusy = b; for (int id = R_DIR; id <= R_UNDO; id++) EnableWindow(c(id), !b);
    if (!b) EnableWindow(c(R_RUN), std::any_of(items.begin(), items.end(), [](const rn::Item& i) { return !i.problem; }));
}
static void invalidate() {   // any change of folder, filter or rule makes the preview stale
    if (rBusy || items.empty()) return;
    items.clear(); ListView_DeleteAllItems(c(R_LIST)); setText(c(R_STATUS), ""); EnableWindow(c(R_RUN), FALSE);
}
static std::wstring field(int id) { return W(text(c(id))); }
static u32 number(int id, u32 fallback) { std::wstring s = field(id); return s.empty() || !iswdigit(s[0]) ? fallback : (u32)std::min<unsigned long long>(wcstoull(s.c_str(), nullptr, 10), 1000000000); }

static void preview() {
    rn::Filter f; rn::Rules r;
    std::filesystem::path dir = field(R_DIR);
    f.exts = field(R_EXT); f.contains = field(R_HAS); f.regex = checked(c(R_HASRE)); f.subfolders = checked(c(R_SUB)); f.minKb = number(R_MIN, 0); f.maxKb = number(R_MAX, 0); f.from = field(R_FROM); f.to = field(R_TO);
    r.find = field(R_FIND); r.replace = field(R_REPL); r.regex = checked(c(R_RE)); r.prefix = field(R_PRE); r.suffix = field(R_SUF);
    r.casing = std::max(0, cursel(c(R_CASE))); r.spaces = std::max(0, cursel(c(R_SPACES))); r.date = std::max(0, cursel(c(R_DATE))); r.number = std::max(0, cursel(c(R_NUM)));
    r.start = number(R_START, 1); r.digits = std::min<u32>(number(R_DIGITS, 3), 10); r.noAccents = checked(c(R_ACC)); r.lowerExt = checked(c(R_LEXT));
    items.clear(); ListView_DeleteAllItems(c(R_LIST)); busy(true); rctl = Control();
    thread([dir, f, r] {
        std::vector<rn::Item> found; std::string error;
        try { found = rn::plan(dir, f, r, rctl); } catch (std::exception& e) { error = e.what(); }
        postFn([found, error, dir] {
            items = found; HWND l = c(R_LIST); size_t ok = 0; SendMessage(l, WM_SETREDRAW, FALSE, 0);
            for (auto& i : items) {
                if (!i.problem) ok++;
                if (ListView_GetItemCount(l) < 5000) lvAdd(l, {i.from.filename().u8string(), rn::fsn::path(i.to).u8string(), i.from.parent_path().lexically_relative(dir).u8string(), i.problem ? tr(std::string(i.problem)) : ""});
            }
            SendMessage(l, WM_SETREDRAW, TRUE, 0); InvalidateRect(l, 0, TRUE); busy(false);
            if (!error.empty()) { warn(error); return; }
            SetWindowTextW(c(R_STATUS), W(tr(std::string("To rename: ")) + std::to_string(ok) + "   " + tr(std::string("Skipped: ")) + std::to_string(items.size() - ok)).c_str());
        });
    });
}
static void apply(bool undoing) {
    if (!undoing && items.empty()) return;
    if (!ask(undoing ? "Give the files of the last renaming their old names back?" : "Rename the files as shown in the list?")) return;
    auto list = items; busy(true); rctl = Control();
    thread([list, undoing] {
        size_t done = 0; std::string error;
        try { done = undoing ? rn::undo(journal(), rctl) : rn::apply(list, journal(), rctl); } catch (std::exception& e) { error = e.what(); }
        postFn([done, error, undoing] {
            items.clear(); ListView_DeleteAllItems(c(R_LIST)); busy(false);
            if (!error.empty()) { setText(c(R_STATUS), ""); warn(error); return; }
            SetWindowTextW(c(R_STATUS), W(tr(std::string(undoing ? "Old names restored: " : "Renamed: ")) + std::to_string(done)).c_str());
        });
    });
}

static void build() {
    int p = PG_RENAME; building = p; pg[p].title = L"Rename in bulk"; pg[p].sub = L"Renames many files at once. See every new name before applying; nothing is overwritten and the last renaming can be undone.";
    static std::vector<std::pair<HWND, int>> labels; // label, position in the grid
    auto label = [&](const wchar_t* t) { return mkLbl(t); };
    HWND lDir = label(L"Folder:"); mkEdit(R_DIR); mkBtn(L"Choose…", R_PICK); mkCheck(L"Include subfolders", R_SUB, true);
    HWND lExt = label(L"Extensions:"); mkEdit(R_EXT); HWND lHas = label(L"Name contains:"); mkEdit(R_HAS); mkCheck(L"Regular expression (advanced)", R_HASRE);
    HWND lSize = label(L"Size (KB):"); mkEdit(R_MIN, ES_NUMBER); mkEdit(R_MAX, ES_NUMBER); HWND lDate = label(L"Modified:"); mkEdit(R_FROM); mkEdit(R_TO);
    HWND lFind = label(L"Find:"); mkEdit(R_FIND); HWND lRepl = label(L"Replace with:"); mkEdit(R_REPL); mkCheck(L"Regular expression (advanced)", R_RE);
    HWND lPre = label(L"Prefix:"); mkEdit(R_PRE); HWND lSuf = label(L"Suffix:"); mkEdit(R_SUF);
    auto combo = [](int id, std::initializer_list<const char*> v) { HWND h = mkCombo(id); for (auto x : v) comboAdd(h, x); SendMessage(h, CB_SETCURSEL, 0, 0); };
    HWND lCase = label(L"Letters:"); combo(R_CASE, {"Keep", "lowercase", "UPPERCASE", "Title Case"});
    HWND lSp = label(L"Spaces:"); combo(R_SPACES, {"Keep", "Replace with _", "Replace with -", "Remove extra spaces"});
    HWND lFd = label(L"File date:"); combo(R_DATE, {"Do not add", "Before the name", "After the name"});
    HWND lNum = label(L"Numbering:"); combo(R_NUM, {"Do not add", "Before the name", "After the name"});
    HWND lStart = label(L"Start at:"); mkEdit(R_START, ES_NUMBER); HWND lDig = label(L"Digits:"); mkEdit(R_DIGITS, ES_NUMBER);
    mkCheck(L"Remove accents", R_ACC); mkCheck(L"Lowercase extension", R_LEXT);
    mkBtn(L"Preview", R_PREVIEW, 1); mkBtn(L"Rename", R_RUN, 1); mkBtn(L"Undo last renaming", R_UNDO); EnableWindow(ctl_(p, R_RUN), FALSE);
    HWND l = mkList(R_LIST); lvInit(l, {{L"Current name", 300}, {L"New name", 320}, {L"Folder", 160}, {L"Problem", 220}});
    mk(L"STATIC", L"", SS_NOPREFIX, R_STATUS);
    auto cue = [p](int id, const wchar_t* t) { SendMessageW(ctl_(p, id), EM_SETCUEBANNER, TRUE, (LPARAM)tr(t).c_str()); };
    cue(R_EXT, L"all (e.g. jpg, png)"); cue(R_MIN, L"from"); cue(R_MAX, L"to"); cue(R_FROM, L"from YYYY-MM-DD"); cue(R_TO, L"to YYYY-MM-DD"); cue(R_START, L"1"); cue(R_DIGITS, L"3");

    pg[p].layout = [=](int w, int h) {
        const int P = PG_RENAME; pg[P].cards.clear();
        card(P, 24, 82, w - 48, 144, L"Which files", L"1"); card(P, 24, 234, w - 48, 176, L"New name", L"2"); card(P, 24, 418, w - 48, h - 430, L"Preview", L"3");
        const int col = (w - 76) / 3;   // three columns: label + field
        auto X = [&](int i) { return 38 + i * col; };
        auto pair = [&](HWND lb, int id, int i, int y) { at(lb, X(i), y + 3, 100, 20); if (id == R_CASE || id == R_SPACES || id == R_DATE || id == R_NUM) atc(c(id), X(i) + 102, y, col - 116); else at(c(id), X(i) + 102, y, col - 116, 24); };
        int y = 118; at(lDir, 38, y + 3, 100, 20); at(c(R_DIR), 140, y, std::max(160, w - 450), 24); at(c(R_PICK), w - 300, y - 2, 102, 28); at(c(R_SUB), w - 186, y + 1, 150, 22);
        y += 34; pair(lExt, R_EXT, 0, y); pair(lHas, R_HAS, 1, y); at(c(R_HASRE), X(2), y + 1, col - 14, 22);
        y += 32; at(lSize, X(0), y + 3, 100, 20); int half = (col - 122) / 2; at(c(R_MIN), X(0) + 102, y, half, 24); at(c(R_MAX), X(0) + 108 + half, y, half, 24);
        at(lDate, X(1), y + 3, 100, 20); int wide = (2 * col - 122) / 2; at(c(R_FROM), X(1) + 102, y, wide, 24); at(c(R_TO), X(1) + 108 + wide, y, wide, 24);
        y = 270; pair(lFind, R_FIND, 0, y); pair(lRepl, R_REPL, 1, y); at(c(R_RE), X(2), y + 1, col - 14, 22);
        y += 32; pair(lPre, R_PRE, 0, y); pair(lSuf, R_SUF, 1, y); pair(lCase, R_CASE, 2, y);
        y += 32; pair(lSp, R_SPACES, 0, y); pair(lFd, R_DATE, 1, y); pair(lNum, R_NUM, 2, y);
        y += 32; at(c(R_ACC), X(0), y + 1, col - 14, 22); at(c(R_LEXT), X(1), y + 1, col - 14, 22);
        at(lStart, X(2), y + 3, 100, 20); at(c(R_START), X(2) + 102, y, 60, 24); at(lDig, X(2) + 170, y + 3, 60, 20); at(c(R_DIGITS), X(2) + 232, y, 44, 24);
        at(l, 38, 454, w - 76, std::max(80, h - 520)); int by = h - 56;
        at(c(R_PREVIEW), 38, by, 150, 34); at(c(R_RUN), 196, by, 150, 34); at(c(R_UNDO), 354, by, 200, 34); at(c(R_STATUS), 570, by + 8, w - 608, 20);
    };
    pg[p].cmd = [](int id, int code) {
        if (id == R_PICK) { std::string d = pickFolder(L"Folder"); if (!d.empty()) SetWindowTextW(c(R_DIR), W(d).c_str()); }
        else if (id == R_PREVIEW) preview();
        else if (id == R_RUN) apply(false);
        else if (id == R_UNDO) apply(true);
        else if (id >= R_DIR && id <= R_LEXT && (code == EN_CHANGE || code == CBN_SELCHANGE || code == BN_CLICKED)) invalidate();
    };
}
}
